#include "desktop/viewmodels/branch_manager_internal.hpp"
#include "desktop/i18n/core_message_translator.hpp"

#include "core/modules/git/bl/git_history_service.hpp"

#include <QCoreApplication>
#include <QDateTime>

#include <algorithm>
#include <optional>
#include <string>
#include <unordered_set>

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] LineHistoryInfo toLineInfo(const git::bo::LineHistoryCommit& c)
        {
            return LineHistoryInfo{
                .path = QString::fromStdString(c.path),
                .startLine = c.startLine,
                .endLine = c.endLine,
                .additions = c.additions,
                .deletions = c.deletions,
                .touchesBlock = true,
                .blockDeleted = c.blockDeleted
            };
        }

        [[nodiscard]] QDateTime commitDate(const git::bo::GitCommitLogItem& c)
        {
            return QDateTime::fromString(QString::fromStdString(c.committerDateIso), Qt::ISODate);
        }

        [[nodiscard]] QString noHistoryMessage()
        {
            return QCoreApplication::translate("BranchManagerViewModel", "These lines have no history yet");
        }
    } // namespace

    void BranchManagerViewModel::stopLineHistoryWork()
    {
        m_lineHistoryStop.request_stop();
        m_lineHistoryStop = std::stop_source{};
        m_lineHistoryRequest.invalidate();
        setLoadingLineHistory(false);
    }

    void BranchManagerViewModel::resetLineHistoryState()
    {
        m_lineHistory = {};
        m_lineHistoryShowAll = false;
        m_lineHistoryCommits.clear();
        m_lineHistoryCommits.shrink_to_fit();
        m_lineHistoryFileCommits.clear();
        m_lineHistoryFileCommits.shrink_to_fit();
        m_lineHistoryFileCommitsLoaded = false;
        m_lineHistoryBranches.clear();
    }

    void BranchManagerViewModel::setLoadingLineHistory(const bool loading)
    {
        if (m_isLoadingLineHistory == loading) return;
        m_isLoadingLineHistory = loading;
        emit lineHistoryLoadingChanged();
    }

    bool BranchManagerViewModel::loadLineHistory(const QString& filePath, const int startLine, const int endLine,
                                                 const QString& revision)
    {
        QString cleanPath = filePath.trimmed();
        cleanPath.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (m_repoPath.empty() || cleanPath.isEmpty() || startLine <= 0 || endLine < startLine)
        {
            return false;
        }

        stopLineHistoryWork();
        m_fileHistoryRequest.invalidate(); // a file history still loading must not replace this one

        const bool fromIndex = revision == QLatin1String("INDEX");
        const QString anchor = (revision.trimmed().isEmpty() || fromIndex) ? QStringLiteral("HEAD") : revision.trimmed();

        const auto id = m_lineHistoryRequest.next();
        ++m_pendingOperations;
        setLoadingLineHistory(true);
        updateBusy();

        struct Fetched
        {
            std::vector<git::bo::LineHistoryCommit> commits;
            std::unordered_map<std::string, InferredBranchInfo> branches;
            int startLine = 0;
            int endLine = 0;
            bool noHistory = false;
            std::optional<std::string> error;
        };

        auto& service = m_historyService;
        const auto repoPath = m_repoPath;
        m_readExecutor->run(
            this,
            [this, &service, isCurrent = m_lineHistoryRequest.guard(id), stop = m_lineHistoryStop.get_token(), repoPath,
                path = cleanPath.toStdString(), anchor = anchor.toStdString(), startLine, endLine, fromIndex,
                remotes = m_commitHistoryModel.knownRemotes()]()
            {
                Fetched fetched{.startLine = startLine, .endLine = endLine};
                if (!isCurrent() || stop.stop_requested()) return std::optional<Fetched>{};

                if (fromIndex)
                {
                    // Line numbers of the staged version: move them to HEAD first
                    auto mapped = service.mapIndexRangeToHead(repoPath, path, startLine, endLine);
                    if (!mapped)
                    {
                        fetched.error = mapped.error().message;
                        return std::optional<Fetched>{std::move(fetched)};
                    }
                    if (!*mapped)
                    {
                        fetched.noHistory = true;
                        return std::optional<Fetched>{std::move(fetched)};
                    }
                    fetched.startLine = (*mapped)->first;
                    fetched.endLine = (*mapped)->second;
                }

                const git::bo::LineHistoryOptions options{
                    .path = path, .startLine = fetched.startLine, .endLine = fetched.endLine, .startRevision = anchor
                };
                auto res = service.getLineHistory(
                    repoPath, options,
                    [&fetched](git::bo::LineHistoryCommit&& c) { fetched.commits.push_back(std::move(c)); }, stop);
                if (!isCurrent() || stop.stop_requested()) return std::optional<Fetched>{};
                if (!res)
                {
                    fetched.error = res.error().message;
                    return std::optional<Fetched>{std::move(fetched)};
                }
                if (fetched.commits.empty())
                {
                    fetched.noHistory = true;
                    return std::optional<Fetched>{std::move(fetched)};
                }
                std::vector<std::string> shas;
                shas.reserve(fetched.commits.size());
                for (const auto& c : fetched.commits) shas.push_back(c.commit.sha);
                fetched.branches = inferFileHistoryBranches(repoPath, shas, remotes);
                return std::optional<Fetched>{std::move(fetched)};
            },
            [this, id, repoPath, cleanPath, anchor](std::optional<Fetched> fetched)
            {
                --m_pendingOperations;
                if (!m_lineHistoryRequest.isCurrent(id) || repoPath != m_repoPath)
                {
                    updateBusy();
                    return;
                }
                setLoadingLineHistory(false);
                if (!fetched)
                {
                    updateBusy();
                    return;
                }
                if (fetched->error || fetched->noHistory)
                {
                    const QString message = fetched->error ? translateCoreMessage(*fetched->error) : noHistoryMessage();
                    setStatusMessage(message);
                    emit lineHistoryUnavailable(message);
                    updateBusy();
                    return;
                }

                ++m_generation; // a reload in flight carries the previous list
                const bool hadFileHistory = !m_fileHistoryPath.isEmpty();
                m_fileHistoryPath.clear();
                m_fileHistoryRequest.invalidate();
                resetLineHistoryState();
                m_lineHistory = {
                    .path = cleanPath, .startLine = fetched->startLine, .endLine = fetched->endLine, .revision = anchor
                };
                m_lineHistoryCommits = std::move(fetched->commits);
                m_lineHistoryBranches = std::move(fetched->branches);
                applyLineHistoryList();
                if (hadFileHistory) emit fileHistoryPathChanged();
                emit lineHistoryChanged();
                updateBusy();
            });
        return true;
    }

    void BranchManagerViewModel::clearLineHistory()
    {
        const bool wasActive = lineHistoryActive();
        stopLineHistoryWork();
        if (!wasActive) return;
        ++m_generation;
        resetLineHistoryState();
        emit lineHistoryChanged();
        refresh();
    }

    void BranchManagerViewModel::setLineHistoryShowAll(const bool showAll)
    {
        if (!lineHistoryActive() || showAll == m_lineHistoryShowAll) return;
        if (!showAll || m_lineHistoryFileCommitsLoaded)
        {
            m_lineHistoryShowAll = showAll;
            applyLineHistoryList();
            emit lineHistoryChanged();
            return;
        }

        // First use: the file's commits from the same starting point (a superset of the block's ones)
        const auto id = m_lineHistoryRequest.next();
        ++m_pendingOperations;
        setLoadingLineHistory(true);
        updateBusy();

        struct Fetched
        {
            std::vector<git::bo::FileHistoryCommit> commits;
            std::unordered_map<std::string, InferredBranchInfo> branches;
            std::optional<std::string> error;
        };
        std::vector<std::string> touchedShas;
        touchedShas.reserve(m_lineHistoryCommits.size());
        for (const auto& c : m_lineHistoryCommits) touchedShas.push_back(c.commit.sha);

        auto& service = m_historyService;
        const auto repoPath = m_repoPath;
        m_readExecutor->run(
            this,
            [this, &service, isCurrent = m_lineHistoryRequest.guard(id), stop = m_lineHistoryStop.get_token(), repoPath,
                path = m_lineHistory.path.toStdString(), anchor = m_lineHistory.revision.toStdString(),
                touchedShas = std::move(touchedShas), remotes = m_commitHistoryModel.knownRemotes()]() mutable
            {
                Fetched fetched;
                if (!isCurrent() || stop.stop_requested()) return std::optional<Fetched>{};
                auto res = service.getFileHistoryWithPaths(repoPath, anchor, path, stop);
                if (!isCurrent() || stop.stop_requested()) return std::optional<Fetched>{};
                if (!res)
                {
                    fetched.error = res.error().message;
                    return std::optional<Fetched>{std::move(fetched)};
                }
                fetched.commits = std::move(*res);
                for (const auto& c : fetched.commits) touchedShas.push_back(c.commit.sha);
                fetched.branches = inferFileHistoryBranches(repoPath, touchedShas, remotes);
                return std::optional<Fetched>{std::move(fetched)};
            },
            [this, id, repoPath](std::optional<Fetched> fetched)
            {
                --m_pendingOperations;
                if (!m_lineHistoryRequest.isCurrent(id) || repoPath != m_repoPath || !lineHistoryActive())
                {
                    updateBusy();
                    return;
                }
                setLoadingLineHistory(false);
                if (fetched && fetched->error)
                {
                    setStatusMessage(translateCoreMessage(*fetched->error));
                }
                else if (fetched)
                {
                    m_lineHistoryFileCommits = std::move(fetched->commits);
                    m_lineHistoryFileCommitsLoaded = true;
                    m_lineHistoryBranches = std::move(fetched->branches);
                    m_lineHistoryShowAll = true;
                    applyLineHistoryList();
                    emit lineHistoryChanged();
                }
                updateBusy();
            });
    }

    void BranchManagerViewModel::applyLineHistoryList()
    {
        std::vector<git::bo::GitCommitLogItem> items;
        std::unordered_map<std::string, LineHistoryInfo> info;
        if (!m_lineHistoryShowAll)
        {
            items.reserve(m_lineHistoryCommits.size());
            info.reserve(m_lineHistoryCommits.size());
            for (const auto& c : m_lineHistoryCommits)
            {
                items.push_back(c.commit);
                info.emplace(c.commit.sha, toLineInfo(c));
            }
        }
        else
        {
            std::unordered_map<std::string, const git::bo::LineHistoryCommit*> touched;
            touched.reserve(m_lineHistoryCommits.size());
            for (const auto& c : m_lineHistoryCommits) touched.emplace(c.commit.sha, &c);

            items.reserve(m_lineHistoryFileCommits.size() + m_lineHistoryCommits.size());
            info.reserve(items.capacity());
            for (const auto& f : m_lineHistoryFileCommits)
            {
                items.push_back(f.commit);
                if (const auto it = touched.find(f.commit.sha); it != touched.end())
                {
                    info.emplace(f.commit.sha, toLineInfo(*it->second));
                    touched.erase(it);
                }
                else
                {
                    info.emplace(f.commit.sha, LineHistoryInfo{.path = QString::fromStdString(f.path)});
                }
            }
            // Commits of the block that `--follow` leaves out (merges): placed by date
            for (const auto& c : m_lineHistoryCommits)
            {
                if (!touched.contains(c.commit.sha)) continue;
                const auto when = commitDate(c.commit);
                auto pos = std::find_if(items.begin(), items.end(),
                                        [&when](const git::bo::GitCommitLogItem& item) { return commitDate(item) < when; });
                items.insert(pos, c.commit);
                info.emplace(c.commit.sha, toLineInfo(c));
            }
        }

        ++m_generation; // a reload in flight was computed for another list
        m_commitHistoryModel.setWip(false, 0);
        m_commitHistoryModel.setCommits(std::move(items), false);
        m_commitHistoryModel.setInferredBranches(m_lineHistoryBranches);
        m_commitHistoryModel.setLineHistoryInfo(std::move(info));
    }
} // namespace gf::desktop
