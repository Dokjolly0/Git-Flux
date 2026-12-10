#include "desktop/viewmodels/diff_viewmodel_internal.hpp"
#include "desktop/services/author_avatar_helper.hpp"

#include "core/modules/git/bl/git_diff_service.hpp"
#include "core/modules/syntax/language_detector.hpp"
#include "core/modules/syntax/syntax_highlighter.hpp"
#include "core/shared/utf8_path.hpp"

#include <QCoreApplication>
#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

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
            fetch.diff.reset();
            return;
        }
        if (!fetch.diff || !*fetch.diff)
        {
            fetch.ok = false;
            fetch.diff.reset();
            return;
        }

        fetch.ok = true;
        const auto& diff = **fetch.diff;
        const DiffFingerprint fp = computeDiffFingerprint(diff, fetch.maxDiffLines);

        // Binary diffs only say "Binary files differ" with no hunks, so we cannot tell from FileDiff
        // alone whether the underlying file bytes changed on disk; always re-inspect binary/rich files.
        if (!fetch.inspectedRichFile && !diff.isBinary &&
            fetch.comparedFingerprint.has_value() && *fetch.comparedFingerprint == fp)
        {
            fetch.unchanged = true; // periodic reload of an unchanged file: nothing to rebuild
            fetch.diff.reset();
            return;
        }

        fetch.prepared.emplace();
        fetch.prepared->oldPath = QString::fromStdString(diff.oldPath);
        fetch.prepared->additionsCount = diff.additionsCount;
        fetch.prepared->deletionsCount = diff.deletionsCount;
        fetch.prepared->isBinary = diff.isBinary;
        fetch.prepared->isNewFile = diff.isNewFile;
        fetch.prepared->isDeletedFile = diff.isDeletedFile;
        fetch.prepared->isRenamed = diff.isRenamed;
        fetch.prepared->isEmpty = diff.empty();
        fetch.prepared->fingerprint = fp;

        std::vector<gf::core::syntax::MarkdownLineState> seedStates;
        if (fetch.markdownContent)
        {
            if (isCurrent && !isCurrent())
            {
                fetch.skipped = true;
                fetch.prepared.reset();
                fetch.diff.reset();
                return;
            }
            prepareMarkdown(*fetch.markdownContent, fetch.deletedNotice, diff, *fetch.prepared, seedStates);
            fetch.markdownContent.reset();
        }
        if (fetch.inspectedRichFile)
        {
            if (isCurrent && !isCurrent())
            {
                fetch.skipped = true;
                fetch.prepared.reset();
                fetch.diff.reset();
                return;
            }
            fetch.prepared->inspection = DiffFileInspector::inspect(
                fetch.inspectPath, fetch.oldBlob, fetch.newBlob);
            fetch.oldBlob.reset();
            fetch.newBlob.reset();
        }
        if (isCurrent && !isCurrent())
        {
            fetch.skipped = true;
            fetch.prepared.reset();
            fetch.diff.reset();
            return;
        }
        prepareFileDiff(diff, fetch.maxDiffLines, seedStates.empty() ? nullptr : &seedStates, *fetch.prepared, isCurrent);

        // Release raw FileDiff immediately on the worker thread so large diffs are never kept in RAM.
        fetch.diff.reset();

        if (!fetch.prepared->prepared)
        {
            fetch.skipped = true;
            fetch.prepared.reset();
        }
    }

    bool DiffViewModel::isShowingDiff(const QString& repoPath, const QString& filePath, const QString& revision,
                                      const QString& scope, int contextLines, int maxDiffLines) const
    {
        const bool sameScope = m_lastScope.compare(scope, Qt::CaseInsensitive) == 0;
        return m_lastFingerprint.has_value() &&
            m_currentRepoPath == repoPath &&
            m_filePath == filePath &&
            m_currentRevision == revision &&
            sameScope &&
            m_lastContextLines == contextLines &&
            m_lastMaxDiffLines == maxDiffLines;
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

        resetContextForTarget(repoPath + QLatin1Char('\n') + filePath);
        const auto id = m_diffRequest.next();
        cancelPendingBlame();
        setLoadingFilePath(filePath);
        setLoading(true);

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::string fPath = filePath.toStdString();
        const int contextLines = m_contextLines;
        const int maxDiffLines = m_maxDiffLines;
        const auto comparedFp = isShowingDiff(repoPath, filePath, QString(), scope, contextLines, maxDiffLines)
                                    ? m_lastFingerprint
                                    : std::nullopt;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, diffScope, contextLines,
                                maxDiffLines, comparedFp]()
                            {
                                DiffFetch fetch;
                                fetch.maxDiffLines = maxDiffLines;
                                fetch.comparedFingerprint = comparedFp;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                fetch.diff = service.getFileDiff(rPath, fPath, diffScope, contextLines);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    fetch.diff.reset();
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
                                                QCoreApplication::translate("DiffViewModel",
                                                                            "File deleted in staging — showing the version in HEAD.")
                                                    .toStdString();
                                        }
                                        else
                                        {
                                            fetch.markdownContent = readMarkdownContent(
                                                service, rPath, fPath, diff, diff.isDeletedFile ? ":0" : "",
                                                diff.isDeletedFile ? "HEAD" : "");
                                            fetch.deletedNotice =
                                                QCoreApplication::translate("DiffViewModel",
                                                                            "File deleted in the working tree — showing the last tracked version.")
                                                    .toStdString();
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            fetch.diff.reset();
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
                                                fetch.diff.reset();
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
                                                fetch.diff.reset();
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
                                            fetch.diff.reset();
                                            return fetch;
                                        }
                                    }
                                }
                                prepareFetch(fetch, isCurrent);
                                return fetch;
                            },
                            [this, id, repoPath, filePath, scope, contextLines, maxDiffLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, QString(), scope, contextLines, maxDiffLines, fetch);
                            });
        return true;
    }

    void DiffViewModel::applyFetchedDiff(const QString& repoPath, const QString& filePath, const QString& revision,
                                         const QString& scope, int contextLines, int maxDiffLines, DiffFetch& fetch)
    {
        setLoadingFilePath({});
        setLoading(false);
        if (!fetch.ok)
        {
            clear();
            return;
        }

        if (fetch.unchanged && isShowingDiff(repoPath, filePath, revision, scope, contextLines, maxDiffLines))
        {
            return;
        }
        if (!fetch.prepared)
        {
            clear();
            return;
        }

        m_currentRepoPath = repoPath;
        m_currentRevision = revision;
        m_filePath = filePath;
        m_lastScope = scope; // "staged"..., "range:<base>", "lines:<start>,<end>", or empty for a commit
        m_lastContextLines = contextLines;
        m_lastMaxDiffLines = maxDiffLines;

        applyPreparedDiff(*fetch.prepared);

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

        resetContextForTarget(repoPath + QLatin1Char('\n') + commitSha + QLatin1Char('\n') + filePath);
        const auto id = m_diffRequest.next();
        cancelPendingBlame();
        setLoadingFilePath(filePath);
        setLoading(true);

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::string fPath = filePath.toStdString();
        const std::string shaStr = commitSha.toStdString();
        const int contextLines = m_contextLines;
        const int maxDiffLines = m_maxDiffLines;
        const auto comparedFp = isShowingDiff(repoPath, filePath, commitSha, QString(), contextLines, maxDiffLines)
                                    ? m_lastFingerprint
                                    : std::nullopt;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, shaStr, contextLines,
                                maxDiffLines, comparedFp]()
                            {
                                DiffFetch fetch;
                                fetch.maxDiffLines = maxDiffLines;
                                fetch.comparedFingerprint = comparedFp;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                fetch.diff = service.getCommitFileDiff(rPath, shaStr, fPath, contextLines);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    fetch.diff.reset();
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
                                            QCoreApplication::translate("DiffViewModel",
                                                                        "File deleted in this commit — showing the version from the previous commit.")
                                                .toStdString();
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            fetch.diff.reset();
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
                                            fetch.diff.reset();
                                            return fetch;
                                        }
                                        if (!diff.isDeletedFile)
                                        {
                                            fetch.newBlob = readSideBlob(service, rPath, shaStr, "", newP);
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            fetch.diff.reset();
                                            return fetch;
                                        }
                                    }
                                }
                                prepareFetch(fetch, isCurrent);
                                return fetch;
                            },
                            [this, id, repoPath, commitSha, filePath, contextLines, maxDiffLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, commitSha, QString(), contextLines, maxDiffLines, fetch);
                            });
        return true;
    }

    bool DiffViewModel::loadCommitLineRangeDiff(const QString& repoPath, const QString& commitSha,
                                                const QString& filePath, const int startLine, const int endLine)
    {
        if (repoPath.isEmpty() || commitSha.isEmpty() || filePath.isEmpty() || startLine <= 0 || endLine < startLine)
        {
            clear();
            return false;
        }

        const QString scope = QStringLiteral("lines:%1,%2").arg(startLine).arg(endLine);
        resetContextForTarget(repoPath + QLatin1Char('\n') + commitSha + QLatin1Char('\n') + filePath + QLatin1Char('\n') + scope);
        const auto id = m_diffRequest.next();
        cancelPendingBlame();
        setLoadingFilePath(filePath);
        setLoading(true);

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::string fPath = filePath.toStdString();
        const std::string shaStr = commitSha.toStdString();
        const int contextLines = m_contextLines;
        const int maxDiffLines = m_maxDiffLines;
        const auto comparedFp = isShowingDiff(repoPath, filePath, commitSha, scope, contextLines, maxDiffLines)
                                    ? m_lastFingerprint
                                    : std::nullopt;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, shaStr, startLine, endLine,
                                maxDiffLines, comparedFp]()
                            {
                                DiffFetch fetch;
                                fetch.maxDiffLines = maxDiffLines;
                                fetch.comparedFingerprint = comparedFp;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                // Text only: no Markdown document or rich preview for a piece of a file
                                fetch.diff = service.getCommitLineRangeDiff(rPath, shaStr, fPath, startLine, endLine);
                                prepareFetch(fetch, isCurrent);
                                if (fetch.prepared) fetch.prepared->isMarkdown = false;
                                return fetch;
                            },
                            [this, id, repoPath, commitSha, filePath, scope, contextLines, maxDiffLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, commitSha, scope, contextLines, maxDiffLines, fetch);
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

        resetContextForTarget(repoPath + QLatin1Char('\n') + baseRevision + QStringLiteral("..") + headSha
                              + QLatin1Char('\n') + filePath);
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
        const int maxDiffLines = m_maxDiffLines;
        const QString rangeScope = QStringLiteral("range:") + baseRevision;
        const auto comparedFp = isShowingDiff(repoPath, filePath, headSha, rangeScope, contextLines, maxDiffLines)
                                    ? m_lastFingerprint
                                    : std::nullopt;

        m_readExecutor->run(this,
                            [&service, isCurrent = m_diffRequest.guard(id), rPath, fPath, baseStr, headStr,
                                contextLines, maxDiffLines, comparedFp]()
                            {
                                DiffFetch fetch;
                                fetch.maxDiffLines = maxDiffLines;
                                fetch.comparedFingerprint = comparedFp;
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    return fetch;
                                }
                                fetch.diff = service.getCommitRangeFileDiff(rPath, baseStr, headStr, fPath, contextLines);
                                if (!isCurrent())
                                {
                                    fetch.skipped = true;
                                    fetch.diff.reset();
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
                                            QCoreApplication::translate("DiffViewModel",
                                                                        "File deleted in the selected range — showing the previous version.")
                                                .toStdString();
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            fetch.diff.reset();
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
                                            fetch.diff.reset();
                                            return fetch;
                                        }
                                        if (!diff.isDeletedFile)
                                        {
                                            fetch.newBlob = readSideBlob(service, rPath, headStr, "", newP);
                                        }
                                        if (!isCurrent())
                                        {
                                            fetch.skipped = true;
                                            fetch.diff.reset();
                                            return fetch;
                                        }
                                    }
                                }
                                prepareFetch(fetch, isCurrent);
                                return fetch;
                            },
                            [this, id, repoPath, headSha, rangeScope, filePath, contextLines, maxDiffLines](DiffFetch fetch)
                            {
                                if (!m_diffRequest.isCurrent(id) || fetch.skipped)
                                {
                                    return;
                                }
                                applyFetchedDiff(repoPath, filePath, headSha, rangeScope, contextLines, maxDiffLines, fetch);
                            });
        return true;
    }

    bool DiffViewModel::loadBlame(const QString& repoPath, const QString& revision, const QString& filePath)
    {
        if (repoPath.isEmpty() || filePath.isEmpty())
        {
            m_blameRequest.invalidate();
            m_isBlameLoading = false;
            m_blameModel.clear();
            emit blameLoaded();
            return false;
        }

        const auto id = m_blameRequest.next();
        m_isBlameLoading = true;
        emit blameLoaded();

        auto& service = m_diffService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const int maxDiffLines = m_maxDiffLines;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_blameRequest.guard(id), rPath,
                                rev = revision.toStdString(), path = filePath.toStdString(), maxDiffLines]()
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
                                fetch.language = langInfo.language;
                                const bool isMd = (langInfo.language == gf::core::syntax::Language::Markdown);

                                const std::size_t lineCap = (maxDiffLines <= 0)
                                    ? std::numeric_limits<std::size_t>::max()
                                    : static_cast<std::size_t>(maxDiffLines);
                                const std::size_t count = std::min(result->size(), lineCap);
                                fetch.lines.reserve(count);
                                if (isMd)
                                {
                                    fetch.mdStates.reserve(count);
                                }

                                // Intern unique commit metadata once per commit SHA (~98% RAM reduction on large files).
                                std::unordered_map<std::string, std::uint32_t> commitIndexBySha;
                                gf::core::syntax::MarkdownLineState mdState{};
                                for (std::size_t idx = 0; idx < count; ++idx)
                                {
                                    if ((idx & 255U) == 0 && !isCurrent())
                                    {
                                        fetch.skipped = true;
                                        fetch.commits.clear();
                                        fetch.lines.clear();
                                        fetch.mdStates.clear();
                                        return fetch;
                                    }
                                    auto& bl = (*result)[idx];
                                    fetch.maxLineLength = std::max(
                                        fetch.maxLineLength, computeVisualLineLength(bl.content));

                                    std::uint32_t commitIdx = 0;
                                    if (const auto it = commitIndexBySha.find(bl.commitSha); it != commitIndexBySha.end())
                                    {
                                        commitIdx = it->second;
                                    }
                                    else
                                    {
                                        commitIdx = static_cast<std::uint32_t>(fetch.commits.size());
                                        commitIndexBySha.emplace(bl.commitSha, commitIdx);
                                        const QString authorQ = QString::fromStdString(bl.author);
                                        const QString emailQ = QString::fromStdString(bl.authorEmail);
                                        fetch.commits.push_back(BlameCommitMeta{
                                            .commitSha = QString::fromStdString(bl.commitSha),
                                            .shortSha = QString::fromStdString(bl.shortSha),
                                            .author = authorQ,
                                            .authorEmail = emailQ,
                                            .date = QString::fromStdString(bl.date),
                                            .avatarUrl = AuthorAvatarHelper::isOnlineAvatarsEnabled()
                                                ? AuthorAvatarHelper::computeAvatarUrl(authorQ, emailQ)
                                                : QString(),
                                            .initials = AuthorAvatarHelper::computeInitials(authorQ),
                                            .color = AuthorAvatarHelper::computeColorForKey(authorQ)
                                        });
                                    }

                                    if (isMd)
                                    {
                                        fetch.mdStates.push_back(mdState);
                                        (void)gf::core::syntax::SyntaxHighlighter::tokenizeMarkdownLine(
                                            bl.content, mdState);
                                    }

                                    fetch.lines.push_back(BlameLineEntry{
                                        .commitIndex = commitIdx,
                                        .lineNumber = bl.lineNumber,
                                        .content = std::move(bl.content)
                                    });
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
                                if (fetch.ok)
                                {
                                    m_languageName = fetch.languageName;
                                    m_languageIcon = fetch.languageIcon;
                                    m_blameModel.setRows(std::move(fetch.commits),
                                                         std::move(fetch.lines),
                                                         fetch.language,
                                                         std::move(fetch.mdStates));
                                    m_maxLineLength = std::max(m_maxLineLength, fetch.maxLineLength);
                                }
                                else
                                {
                                    m_blameModel.clear();
                                }
                                emit blameLoaded();
                            });
        return true;
    }
} // namespace gf::desktop
