#include "desktop/viewmodels/diff_viewmodel_internal.hpp"
#include "desktop/services/author_avatar_helper.hpp"

#include "core/modules/git/bl/git_diff_service.hpp"
#include "core/modules/syntax/language_detector.hpp"
#include "core/modules/syntax/syntax_highlighter.hpp"
#include "core/shared/utf8_path.hpp"

#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
        // Worker thread: reads the full content of a Markdown file for the rendered preview.
        // `primary` / `fallback` are revisions for `git show <rev>:<path>` ("" = working tree).
        std::expected<std::string, gf::git::ports::GitOpsError>
        readMarkdownContent(gf::git::bl::GitDiffService& service, const std::filesystem::path& repoPath,
                            const std::string& filePath, const gf::git::bo::FileDiff& diff,
                            const std::string& primary, const std::string& fallback)
        {
            const std::string targetPath = diff.isDeletedFile
                                               ? (diff.oldPath.empty() ? filePath : diff.oldPath)
                                               : (diff.newPath.empty() ? filePath : diff.newPath);
            auto contentRes = service.getFileContent(repoPath, primary, targetPath);
            if (!contentRes && !fallback.empty())
            {
                contentRes = service.getFileContent(repoPath, fallback, targetPath);
            }
            return contentRes;
        }

        bool isMarkdownDiff(const gf::git::bo::FileDiff& diff, const std::string& filePath)
        {
            const auto langInfo = gf::core::syntax::LanguageDetector::detect(
                diff.displayPath().empty() ? filePath : diff.displayPath());
            return langInfo.language == gf::core::syntax::Language::Markdown && !diff.isBinary;
        }

        bool shouldInspectRichFile(const gf::git::bo::FileDiff& diff, const std::string& filePath)
        {
            if (diff.isBinary) return true;
            const std::string& path = diff.displayPath().empty() ? filePath : diff.displayPath();
            return DiffFileInspector::isSvgPath(path) && DiffFileInspector::canDecodeSvg();
        }

        std::optional<gf::git::bo::FileBlob> readSideBlob(gf::git::bl::GitDiffService& service,
                                                          const std::filesystem::path& repoPath,
                                                          const std::string& primaryRev,
                                                          const std::string& fallbackRev,
                                                          const std::string& targetPath)
        {
            if (targetPath.empty()) return std::nullopt;
            auto res = service.getFileBlob(repoPath, primaryRev, targetPath, DiffFileInspector::kMaxBlobBytes);
            if (!res && !fallbackRev.empty())
            {
                res = service.getFileBlob(repoPath, fallbackRev, targetPath, DiffFileInspector::kMaxBlobBytes);
            }
            if (res)
            {
                return std::move(*res);
            }
            return std::nullopt;
        }
    } // namespace

    void DiffViewModel::prepareFetch(DiffFetch& fetch, const std::function<bool()>& isCurrent)
    {
        if (isCurrent && !isCurrent())
        {
            fetch.skipped = true;
            return;
        }
        if (!fetch.diff || !*fetch.diff)
        {
            return;
        }
        const auto& diff = **fetch.diff;
        // Binary diffs only say "Binary files differ" with no hunks, so we cannot tell from FileDiff
        // alone whether the underlying file bytes changed on disk; always re-inspect binary/rich files.
        if (!fetch.inspectedRichFile && !diff.isBinary && fetch.comparedWith && *fetch.comparedWith == diff)
        {
            fetch.unchanged = true; // periodic reload of an unchanged file: nothing to rebuild
            return;
        }

        fetch.prepared.emplace();
        std::vector<gf::core::syntax::MarkdownLineState> seedStates;
        if (fetch.markdownContent)
        {
            if (isCurrent && !isCurrent())
            {
                fetch.skipped = true;
                fetch.prepared.reset();
                return;
            }
            prepareMarkdown(*fetch.markdownContent, fetch.deletedNotice, diff, *fetch.prepared, seedStates);
        }
        if (fetch.inspectedRichFile)
        {
            if (isCurrent && !isCurrent())
            {
                fetch.skipped = true;
                fetch.prepared.reset();
                return;
            }
            fetch.prepared->inspection = DiffFileInspector::inspect(
                fetch.inspectPath, fetch.oldBlob, fetch.newBlob);
        }
        if (isCurrent && !isCurrent())
        {
            fetch.skipped = true;
            fetch.prepared.reset();
            return;
        }
        prepareFileDiff(diff, seedStates.empty() ? nullptr : &seedStates, *fetch.prepared, isCurrent);
        if (!fetch.prepared->prepared)
        {
            fetch.skipped = true;
            fetch.prepared.reset();
        }
    }

    bool DiffViewModel::isShowingDiff(const QString& repoPath, const QString& filePath, const QString& revision,
                                      const QString& scope, int contextLines) const
    {
        const bool sameScope = revision.isEmpty() ? (m_lastScope.compare(scope, Qt::CaseInsensitive) == 0) : true;
        return m_lastDiff &&
            m_currentRepoPath == repoPath &&
            m_filePath == filePath &&
            m_currentRevision == revision &&
            sameScope &&
            m_lastContextLines == contextLines;
    }

    bool DiffViewModel::loadDiff(const QString& repoPath, const QString& filePath, const QString& scope)
    {
        if (repoPath.isEmpty() || filePath.isEmpty())
        {
            clear();
            return false;
        }

        gf::git::bo::DiffScope diffScope = gf::git::bo::DiffScope::Unstaged;
        if (scope.compare(QStringLiteral("staged"), Qt::CaseInsensitive) == 0)
        {
            diffScope = gf::git::bo::DiffScope::Staged;
        }
        else if (scope.compare(QStringLiteral("untracked"), Qt::CaseInsensitive) == 0)
        {
            diffScope = gf::git::bo::DiffScope::Untracked;
        }

        const auto id = m_diffRequest.next();
        cancelPendingBlame();
        setLoadingFilePath(filePath);
        setLoading(true);

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::string fPath = filePath.toStdString();
        const int contextLines = m_contextLines;
        auto comparedWith = isShowingDiff(repoPath, filePath, QString(), scope, contextLines) ? m_lastDiff : nullptr;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, diffScope, contextLines,
                                comparedWith = std::move(comparedWith)]()
                            {
                                DiffFetch fetch;
                                fetch.comparedWith = comparedWith;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                fetch.diff = service.getFileDiff(rPath, fPath, diffScope, contextLines);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                if (*fetch.diff)
                                {
                                    const auto& diff = **fetch.diff;
                                    if (isMarkdownDiff(diff, fPath))
                                    {
                                        if (diffScope == gf::git::bo::DiffScope::Staged)
                                        {
                                            fetch.markdownContent = readMarkdownContent(
                                                service, rPath, fPath, diff, diff.isDeletedFile ? "HEAD" : ":0", "");
                                            fetch.deletedNotice =
                                                "File eliminato nello stage — visualizzata la versione in HEAD.";
                                        }
                                        else
                                        {
                                            fetch.markdownContent = readMarkdownContent(
                                                service, rPath, fPath, diff, diff.isDeletedFile ? ":0" : "",
                                                diff.isDeletedFile ? "HEAD" : "");
                                            fetch.deletedNotice =
                                                QCoreApplication::translate("DiffViewModel", "File deleted in the working tree — showing the last tracked version.").toStdString();
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                    }
                                    if (shouldInspectRichFile(diff, fPath))
                                    {
                                        fetch.inspectedRichFile = true;
                                        fetch.inspectPath = diff.displayPath().empty() ? fPath : diff.displayPath();
                                        const std::string oldP = diff.oldPath.empty() ? fPath : diff.oldPath;
                                        const std::string newP = diff.newPath.empty() ? fPath : diff.newPath;

                                        if (diffScope == gf::git::bo::DiffScope::Untracked)
                                        {
                                            fetch.newBlob = readSideBlob(service, rPath, "WORKTREE", "", newP);
                                        }
                                        else if (diffScope == gf::git::bo::DiffScope::Staged)
                                        {
                                            if (!diff.isNewFile)
                                            {
                                                fetch.oldBlob = readSideBlob(service, rPath, "HEAD", "", oldP);
                                            }
                                            if (!isCurrent())
                                            {
                                                fetch.skipped = true;
                                                return fetch;
                                            }
                                            if (!diff.isDeletedFile)
                                            {
                                                fetch.newBlob = readSideBlob(service, rPath, ":0", "", newP);
                                            }
                                        }
                                        else
                                        {
                                            if (!diff.isNewFile)
                                            {
                                                fetch.oldBlob = readSideBlob(service, rPath, ":0", "HEAD", oldP);
                                            }
                                            if (!isCurrent())
                                            {
                                                fetch.skipped = true;
                                                return fetch;
                                            }
                                            if (!diff.isDeletedFile)
                                            {
                                                fetch.newBlob = readSideBlob(service, rPath, "WORKTREE", "", newP);
                                            }
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                    }
                                }
                                prepareFetch(fetch, isCurrent);
                                return fetch;
                            },
                            [this, id, repoPath, filePath, scope, contextLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, QString(), scope, contextLines, fetch);
                            });
        return true;
    }

    void DiffViewModel::applyFetchedDiff(const QString& repoPath, const QString& filePath, const QString& revision,
                                         const QString& scope, int contextLines, DiffFetch& fetch)
    {
        setLoadingFilePath({});
        setLoading(false);
        auto& result = *fetch.diff;
        if (!result)
        {
            clear();
            return;
        }

        if (!fetch.inspectedRichFile && !result->isBinary &&
            isShowingDiff(repoPath, filePath, revision, scope, contextLines))
        {
            const bool comparedWithShown = fetch.comparedWith == m_lastDiff;
            if (comparedWithShown ? fetch.unchanged : (*m_lastDiff == *result))
            {
                return;
            }
        }
        if (!fetch.prepared)
        {
            fetch.comparedWith.reset();
            prepareFetch(fetch);
        }

        m_currentRepoPath = repoPath;
        m_currentRevision = revision;
        m_filePath = filePath;
        m_lastScope = revision.isEmpty() ? scope : QString();
        m_lastContextLines = contextLines;
        m_lastDiff = std::make_shared<const gf::git::bo::FileDiff>(std::move(*result));

        applyPreparedDiff(*m_lastDiff, *fetch.prepared);

        if (m_viewMode == QStringLiteral("blame"))
        {
            loadBlame(repoPath, revision, filePath);
        }
    }

    bool DiffViewModel::loadCommitFileDiff(const QString& repoPath, const QString& commitSha, const QString& filePath)
    {
        if (repoPath.isEmpty() || commitSha.isEmpty() || filePath.isEmpty())
        {
            clear();
            return false;
        }

        const auto id = m_diffRequest.next();
        cancelPendingBlame();
        setLoadingFilePath(filePath);
        setLoading(true);

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::string fPath = filePath.toStdString();
        const std::string shaStr = commitSha.toStdString();
        const int contextLines = m_contextLines;
        auto comparedWith = isShowingDiff(repoPath, filePath, commitSha, QString(), contextLines) ? m_lastDiff : nullptr;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, shaStr, contextLines,
                                comparedWith = std::move(comparedWith)]()
                            {
                                DiffFetch fetch;
                                fetch.comparedWith = comparedWith;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                fetch.diff = service.getCommitFileDiff(rPath, shaStr, fPath, contextLines);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                if (*fetch.diff)
                                {
                                    const auto& diff = **fetch.diff;
                                    if (isMarkdownDiff(diff, fPath))
                                    {
                                        fetch.markdownContent = readMarkdownContent(
                                            service, rPath, fPath, diff, diff.isDeletedFile ? (shaStr + "^") : shaStr, "");
                                        fetch.deletedNotice =
                                            QCoreApplication::translate("DiffViewModel", "File deleted in this commit — showing the version from the previous commit.").toStdString();
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                    }
                                    if (shouldInspectRichFile(diff, fPath))
                                    {
                                        fetch.inspectedRichFile = true;
                                        fetch.inspectPath = diff.displayPath().empty() ? fPath : diff.displayPath();
                                        const std::string oldP = diff.oldPath.empty() ? fPath : diff.oldPath;
                                        const std::string newP = diff.newPath.empty() ? fPath : diff.newPath;
                                        if (!diff.isNewFile)
                                        {
                                            fetch.oldBlob = readSideBlob(service, rPath, shaStr + "^", "", oldP);
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                        if (!diff.isDeletedFile)
                                        {
                                            fetch.newBlob = readSideBlob(service, rPath, shaStr, "", newP);
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                    }
                                }
                                prepareFetch(fetch, isCurrent);
                                return fetch;
                            },
                            [this, id, repoPath, commitSha, filePath, contextLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, commitSha, QString(), contextLines, fetch);
                            });
        return true;
    }

    bool DiffViewModel::loadCommitRangeFileDiff(const QString& repoPath,
                                                const QString& baseRevision,
                                                const QString& headSha,
                                                const QString& filePath)
    {
        if (repoPath.isEmpty() || baseRevision.isEmpty() || headSha.isEmpty() || filePath.isEmpty())
        {
            clear();
            return false;
        }

        const auto id = m_diffRequest.next();
        cancelPendingBlame();
        setLoadingFilePath(filePath);
        setLoading(true);

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::string fPath = filePath.toStdString();
        const std::string baseStr = baseRevision.toStdString();
        const std::string headStr = headSha.toStdString();
        const int contextLines = m_contextLines;
        const QString rangeScope = QStringLiteral("range:") + baseRevision;
        auto comparedWith = isShowingDiff(repoPath, filePath, headSha, rangeScope, contextLines) ? m_lastDiff : nullptr;

        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, baseStr, headStr,
                                contextLines, comparedWith = std::move(comparedWith)]()
                            {
                                DiffFetch fetch;
                                fetch.comparedWith = comparedWith;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                fetch.diff = service.getCommitRangeFileDiff(rPath, baseStr, headStr, fPath, contextLines);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                if (*fetch.diff)
                                {
                                    const auto& diff = **fetch.diff;
                                    constexpr std::string_view kEmptyTree = "4b825dc642cb6eb9a060e54bf8d69288fbee4904";
                                    if (isMarkdownDiff(diff, fPath))
                                    {
                                        const std::string mdRev = diff.isDeletedFile ? baseStr : headStr;
                                        if (mdRev != kEmptyTree)
                                        {
                                            fetch.markdownContent = readMarkdownContent(
                                                service, rPath, fPath, diff, mdRev, "");
                                        }
                                        fetch.deletedNotice =
                                            QCoreApplication::translate("DiffViewModel", "File deleted in the selected range — showing the previous version.").toStdString();
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                    }
                                    if (shouldInspectRichFile(diff, fPath))
                                    {
                                        fetch.inspectedRichFile = true;
                                        fetch.inspectPath = diff.displayPath().empty() ? fPath : diff.displayPath();
                                        const std::string oldP = diff.oldPath.empty() ? fPath : diff.oldPath;
                                        const std::string newP = diff.newPath.empty() ? fPath : diff.newPath;
                                        if (!diff.isNewFile && baseStr != kEmptyTree)
                                        {
                                            fetch.oldBlob = readSideBlob(service, rPath, baseStr, "", oldP);
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                        if (!diff.isDeletedFile)
                                        {
                                            fetch.newBlob = readSideBlob(service, rPath, headStr, "", newP);
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            return fetch;
                                        }
                                    }
                                }
                                prepareFetch(fetch, isCurrent);
                                return fetch;
                            },
                            [this, id, repoPath, headSha, rangeScope, filePath, contextLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, headSha, rangeScope, contextLines, fetch);
                            });
        return true;
    }

    bool DiffViewModel::loadBlame(const QString& repoPath, const QString& revision, const QString& filePath)
    {
        if (repoPath.isEmpty() || filePath.isEmpty())
        {
            m_blameRequest.invalidate();
            m_isBlameLoading = false;
            m_blameLines.clear();
            emit blameLoaded();
            return false;
        }

        const auto id = m_blameRequest.next();
        m_isBlameLoading = true;
        emit blameLoaded();

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        m_readExecutor->run(this,
                            [&service, isCurrent = m_blameRequest.guard(id), rPath,
                                rev = revision.toStdString(), path = filePath.toStdString()]()
                            {
                                BlameFetch fetch;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                auto result = service.getFileBlame(rPath, rev, path);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                if (!result)
                                {
                                    return fetch;
                                }
                                fetch.ok = true;

                                const auto langInfo = gf::core::syntax::LanguageDetector::detect(path);
                                fetch.languageName = QString::fromStdString(langInfo.name);
                                fetch.languageIcon = QString::fromStdString(langInfo.icon);

                                const std::size_t count = std::min(result->size(), kMaxRenderedDiffLines);
                                fetch.lines.reserve(static_cast<qsizetype>(count));
                                gf::core::syntax::MarkdownLineState mdState{};
                                for (std::size_t idx = 0; idx < count; ++idx)
                                {
                                    if ((idx & 63U) == 0 && !isCurrent())
                                    {
                                        fetch.skipped = true;
                                        fetch.lines.clear();
                                        return fetch;
                                    }
                                    const auto& bl = (*result)[idx];
                                    fetch.maxLineLength = std::max(
                                        fetch.maxLineLength, computeVisualLineLength(bl.content));

                                    QVariantMap map;
                                    map[QStringLiteral("commitSha")] = QString::fromStdString(bl.commitSha);
                                    map[QStringLiteral("shortSha")] = QString::fromStdString(bl.shortSha);
                                    map[QStringLiteral("author")] = QString::fromStdString(bl.author);
                                    map[QStringLiteral("authorEmail")] = QString::fromStdString(bl.authorEmail);
                                    map[QStringLiteral("date")] = QString::fromStdString(bl.date);
                                    map[QStringLiteral("lineNumber")] = bl.lineNumber;
                                    map[QStringLiteral("content")] = QString::fromStdString(bl.content);
                                    map[QStringLiteral("richContent")] = QString::fromStdString(
                                        gf::core::syntax::SyntaxHighlighter::highlightLine(
                                            bl.content, langInfo.language, mdState));
                                    map[QStringLiteral("avatarUrl")] = AuthorAvatarHelper::computeAvatarUrl(
                                        QString::fromStdString(bl.author), QString::fromStdString(bl.authorEmail));
                                    map[QStringLiteral("initials")] = AuthorAvatarHelper::computeInitials(
                                        QString::fromStdString(bl.author));
                                    map[QStringLiteral("color")] = AuthorAvatarHelper::computeColorForKey(
                                        QString::fromStdString(bl.author));
                                    fetch.lines.append(map);
                                }
                                return fetch;
                            },
                            [this, id](BlameFetch fetch)
                            {
                                if (!m_blameRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                m_isBlameLoading = false;
                                m_blameLines.clear();
                                if (fetch.ok)
                                {
                                    m_languageName = fetch.languageName;
                                    m_languageIcon = fetch.languageIcon;
                                    m_blameLines = std::move(fetch.lines);
                                    m_maxLineLength = fetch.maxLineLength;
                                }
                                emit blameLoaded();
                            });
        return true;
    }
} // namespace gf::desktop
