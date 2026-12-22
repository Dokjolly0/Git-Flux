#include "desktop/viewmodels/branch_manager_internal.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"

#include "core/modules/git/bl/git_branch_service.hpp"
#include "core/modules/git/bl/git_history_service.hpp"
#include "core/modules/git/bl/git_rebase_service.hpp"
#include "core/modules/git/bl/git_remote_merge_service.hpp"

#include <expected>
#include <optional>
#include <vector>
#include <QCoreApplication>

namespace gf::desktop
{
    /// Result of the git reads behind a refresh, produced on the worker thread and
    /// applied to the Qt models on the GUI thread.
    struct BranchManagerViewModel::RefreshSnapshot
    {
        std::optional<std::vector<git::bo::GitBranch>> branches;
        std::optional<std::vector<git::bo::GitCommitLogItem>> commits;
        std::optional<std::vector<git::bo::GitRemote>> remotes;
        // File history only: branch of each listed commit, inferred on the full graph
        std::optional<std::unordered_map<std::string, InferredBranchInfo>> inferredBranches;
    };

    BranchManagerViewModel::BranchManagerViewModel(git::bl::GitBranchService& branchService,
                                                   git::bl::GitHistoryService& historyService,
                                                   git::bl::GitRemoteMergeService& remoteMergeService,
                                                   git::bl::GitRebaseService* rebaseService,
                                                   QObject* parent)
        : QObject(parent)
          , m_branchService(branchService)
          , m_historyService(historyService)
          , m_remoteMergeService(remoteMergeService)
          , m_rebaseService(rebaseService)
          , m_branchListModel(this)
          , m_commitHistoryModel(this)
          , m_ownedExecutor(std::make_unique<SerialGitExecutor>())
          , m_readExecutor(std::make_unique<SerialGitExecutor>())
    {
        // A single worker thread keeps background git work strictly ordered
        // (e.g. a checkout always completes before the refresh queued after it).
        m_executor = m_ownedExecutor.get();
    }

    BranchManagerViewModel::BranchManagerViewModel(git::bl::GitBranchService& branchService,
                                                   git::bl::GitHistoryService& historyService,
                                                   git::bl::GitRemoteMergeService& remoteMergeService,
                                                   git::bl::GitRebaseService* rebaseService,
                                                   SerialGitExecutor& executor,
                                                   QObject* parent)
        : QObject(parent)
          , m_branchService(branchService)
          , m_historyService(historyService)
          , m_remoteMergeService(remoteMergeService)
          , m_rebaseService(rebaseService)
          , m_branchListModel(this)
          , m_commitHistoryModel(this)
          , m_executor(&executor)
          , m_readExecutor(std::make_unique<SerialGitExecutor>())
    {
    }

    // The owned executor (declared last) is destroyed first and waits for the running tasks;
    // a shared executor is destroyed by its owner before this object. A `git log -L` on a long
    // history is stopped first, so closing the tab never waits for it.
    BranchManagerViewModel::~BranchManagerViewModel()
    {
        m_lineHistoryStop.request_stop(); // no signal from here: only end the git process
        m_lineHistoryRequest.invalidate();
    }

    void BranchManagerViewModel::completeOperation(int operationId, bool success, const QString& message,
                                                   const QString& statusMessage)
    {
        setStatusMessage(statusMessage.isEmpty() ? message : statusMessage);
        emit operationCompleted(success, message);
        emit operationFinished(operationId, success, message);
    }

    void BranchManagerViewModel::beginRemoteOperation(int id, const QString& kind)
    {
        m_remoteOperationId = id;
        if (m_remoteOperation != kind)
        {
            m_remoteOperation = kind;
            emit remoteOperationChanged();
        }
    }

    void BranchManagerViewModel::endRemoteOperation(int id)
    {
        // Operations complete in submission order: only the last one started clears the state.
        if (id == m_remoteOperationId && !m_remoteOperation.isEmpty())
        {
            m_remoteOperation.clear();
            emit remoteOperationChanged();
        }
    }

    void BranchManagerViewModel::setHasConflicts(const bool hasConflicts)
    {
        if (m_hasConflicts != hasConflicts)
        {
            m_hasConflicts = hasConflicts;
            emit conflictsChanged();
        }
        else if (hasConflicts)
        {
            emit conflictsChanged();
        }
    }

    void BranchManagerViewModel::setRepositoryPath(const QString& path)
    {
        if (path.isEmpty())
        {
            ++m_generation;
            m_repoPath.clear();
            m_currentBranch.clear();
            m_headSha.clear();
            m_followHeadPending = false;
            m_remoteUrl.clear();
            m_remotes.clear();
            m_isDetached = false;
            const bool hadFileHistory = !m_fileHistoryPath.isEmpty();
            m_fileHistoryPath.clear();
            const bool hadLineHistory = lineHistoryActive();
            stopLineHistoryWork();
            resetLineHistoryState();
            m_commitHistoryModel.setSearchFilter({});
            m_branchListModel.setBranches({});
            m_commitHistoryModel.setKnownRemotes({});
            refreshAvatarSource();
            m_commitHistoryModel.setCommits({});
            resetMultiSelectionState();
            if (hadFileHistory)
            {
                emit fileHistoryPathChanged();
            }
            if (hadLineHistory)
            {
                emit lineHistoryChanged();
            }
            emit currentBranchChanged();
            emit remoteUrlChanged();
            return;
        }

        const std::filesystem::path newPath = qStringToPath(path);
        if (newPath != m_repoPath)
        {
            // Results still in flight for the previous repository must be discarded.
            ++m_generation;
            m_repoPath = newPath;
            const bool hadFileHistory = !m_fileHistoryPath.isEmpty();
            m_fileHistoryPath.clear();
            const bool hadLineHistory = lineHistoryActive();
            stopLineHistoryWork();
            resetLineHistoryState();
            m_commitHistoryModel.setSearchFilter({});
            m_commitHistoryModel.setCommits({});
            m_commitFilesRequest.invalidate();
            m_multiCommitFilesRequest.invalidate();
            m_fileHistoryRequest.invalidate();
            m_repositoryFilesRequest.invalidate();
            m_fastForwardRequest.invalidate();
            resetMultiSelectionState();
            m_headSha.clear(); // another repository's HEAD is not a "move"
            m_followHeadPending = false;
            if (hadFileHistory)
            {
                emit fileHistoryPathChanged();
            }
            if (hadLineHistory)
            {
                emit lineHistoryChanged();
            }
        }
        refresh();
    }

    void BranchManagerViewModel::refresh()
    {
        // Coalesce: every refresh request issued during the same event-loop iteration
        // (operation result, branchSwitched -> refreshActiveTab, fs-watcher batch, ...)
        // results in a single reload of branches, history and remotes.
        if (m_repoPath.empty() || m_refreshScheduled)
        {
            return;
        }
        m_refreshScheduled = true;
        QMetaObject::invokeMethod(this, [this]()
        {
            m_refreshScheduled = false;
            startBackgroundRefresh();
        }, Qt::QueuedConnection);
    }

    void BranchManagerViewModel::startBackgroundRefresh()
    {
        if (m_repoPath.empty())
        {
            return;
        }
        if (m_refreshRunning)
        {
            // State may have changed after the running reload started: run once more when it ends.
            m_refreshAgain = true;
            return;
        }

        m_refreshRunning = true;
        updateBusy();

        const auto repoPath = m_repoPath;
        const auto fileHistoryPath = m_fileHistoryPath.toStdString();
        const auto generation = m_generation;
        // Line history: the list comes from `git log -L` and stays; only branches are refreshed
        std::optional<std::vector<std::string>> lineHistoryShas;
        if (lineHistoryActive())
        {
            lineHistoryShas = m_commitHistoryModel.commitShas();
        }

        m_executor->run(this,
                        [this, repoPath, fileHistoryPath, lineHistoryShas = std::move(lineHistoryShas)]()
                        {
                            // Worker thread: loadSnapshot only reads through the services.
                            return loadSnapshot(repoPath, fileHistoryPath, lineHistoryShas);
                        },
                        [this, generation](RefreshSnapshot snapshot)
                        {
                            m_refreshRunning = false;
                            if (generation == m_generation)
                            {
                                applySnapshot(snapshot);
                            }
                            if (m_refreshAgain)
                            {
                                m_refreshAgain = false;
                                startBackgroundRefresh();
                            }
                            updateBusy();
                        });
    }

    BranchManagerViewModel::RefreshSnapshot
    BranchManagerViewModel::loadSnapshot(const std::filesystem::path& repoPath,
                                         const std::string& fileHistoryPath,
                                         const std::optional<std::vector<std::string>>& lineHistoryShas) const
    {
        // Runs on the worker thread: only git reads here, no Qt model access.
        RefreshSnapshot snapshot;

        if (auto branchRes = m_branchService.listBranches(repoPath))
        {
            snapshot.branches = std::move(*branchRes);
        }

        // Complete commit history across all branches with date ordering (keeps commits at their creation row)
        git::bo::CommitLogOptions logOpts;
        logOpts.maxCount = 0; // 0 = unlimited (complete history)
        logOpts.revisionRange = std::string("--all");
        logOpts.dateOrder = true;
        if (!fileHistoryPath.empty())
        {
            logOpts.followRenames = true;
            logOpts.pathFilter = fileHistoryPath;
        }
        if (!lineHistoryShas)
        {
            if (auto logRes = m_historyService.getCommitHistory(repoPath, logOpts))
            {
                snapshot.commits = std::move(*logRes);
            }
        }

        if (auto remotesRes = m_remoteMergeService.listRemotes(repoPath))
        {
            snapshot.remotes = std::move(*remotesRes);
        }

        QStringList remoteNames;
        if (snapshot.remotes)
        {
            for (const auto& r : *snapshot.remotes)
            {
                if (!r.name.empty()) remoteNames.append(QString::fromStdString(r.name));
            }
        }
        if (lineHistoryShas)
        {
            if (!lineHistoryShas->empty())
            {
                snapshot.inferredBranches = inferFileHistoryBranches(repoPath, *lineHistoryShas, remoteNames);
            }
        }
        else if (!fileHistoryPath.empty() && snapshot.commits && !snapshot.commits->empty())
        {
            snapshot.inferredBranches = inferFileHistoryBranches(repoPath, *snapshot.commits, remoteNames);
        }

        return snapshot;
    }

    std::unordered_map<std::string, InferredBranchInfo>
    BranchManagerViewModel::inferFileHistoryBranches(const std::filesystem::path& repoPath,
                                                     const std::vector<git::bo::GitCommitLogItem>& filtered,
                                                     const QStringList& knownRemotes) const
    {
        std::vector<std::string> shas;
        shas.reserve(filtered.size());
        for (const auto& c : filtered) shas.push_back(c.sha);
        return inferFileHistoryBranches(repoPath, shas, knownRemotes);
    }

    std::unordered_map<std::string, InferredBranchInfo>
    BranchManagerViewModel::inferFileHistoryBranches(const std::filesystem::path& repoPath,
                                                     const std::vector<std::string>& filteredShas,
                                                     const QStringList& knownRemotes) const
    {
        std::unordered_map<std::string, InferredBranchInfo> result;
        git::bo::CommitLogOptions fullOpts;
        fullOpts.maxCount = 0;
        fullOpts.revisionRange = std::string("--all");
        fullOpts.dateOrder = true;
        auto fullRes = m_historyService.getCommitHistory(repoPath, fullOpts);
        if (!fullRes)
        {
            return result;
        }
        auto all = CommitGraphLayoutEngine::computeInferredBranches(*fullRes, knownRemotes);
        result.reserve(filteredShas.size());
        for (const auto& sha : filteredShas)
        {
            if (auto it = all.find(sha); it != all.end())
            {
                result.emplace(sha, std::move(it->second));
            }
        }
        return result;
    }

    void BranchManagerViewModel::applySnapshot(RefreshSnapshot& snapshot)
    {
        // 1. Branches and current branch / detached state
        if (snapshot.branches)
        {
            m_branchListModel.setBranches(*snapshot.branches);

            QString newCurrent;
            bool detached = false;
            for (const auto& b : *snapshot.branches)
            {
                if (b.isCurrent)
                {
                    newCurrent = QString::fromStdString(b.name);
                    detached = b.isDetached;
                    break;
                }
            }

            if (m_currentBranch != newCurrent || m_isDetached != detached)
            {
                m_currentBranch = newCurrent;
                m_isDetached = detached;
                emit currentBranchChanged();
            }
        }

        // 2. Remotes (applied before commit history so ref decorations know every configured remote prefix)
        if (snapshot.remotes)
        {
            m_remotes = *snapshot.remotes;
            QStringList remoteNames;
            remoteNames.reserve(static_cast<qsizetype>(m_remotes.size()));
            QString url;
            for (const auto& r : *snapshot.remotes)
            {
                if (!r.name.empty())
                {
                    remoteNames.append(QString::fromStdString(r.name));
                }
                if (url.isEmpty() && r.name == "origin")
                {
                    url = QString::fromStdString(r.pushUrl.empty() ? r.fetchUrl : r.pushUrl);
                }
            }
            m_commitHistoryModel.setKnownRemotes(std::move(remoteNames));
            if (url.isEmpty() && !snapshot.remotes->empty())
            {
                const auto& first = snapshot.remotes->front();
                url = QString::fromStdString(first.pushUrl.empty() ? first.fetchUrl : first.pushUrl);
            }
            if (m_remoteUrl != url)
            {
                m_remoteUrl = url;
                emit remoteUrlChanged();
            }
        }

        // The upstream of the current branch decides which server the commit avatars come from
        if (snapshot.branches || snapshot.remotes)
        {
            refreshAvatarSource();
        }

        // 3. Line history: the list stays, its branches follow the repository
        if (lineHistoryActive() && snapshot.inferredBranches)
        {
            m_lineHistoryBranches = std::move(*snapshot.inferredBranches);
            m_commitHistoryModel.setInferredBranches(m_lineHistoryBranches);
        }

        // 4. Commit history
        if (snapshot.commits)
        {
            m_commitHistoryModel.setCommits(std::move(*snapshot.commits), m_fileHistoryPath.isEmpty());
            snapshot.commits.reset();
            if (snapshot.inferredBranches && !m_fileHistoryPath.isEmpty())
            {
                m_commitHistoryModel.setInferredBranches(std::move(*snapshot.inferredBranches));
            }

            if (!m_selectedCommitShas.isEmpty())
            {
                recomputeMultiSelectionState(m_selectedCommitShas.size() > 1);
            }

            // A filtered history (file history mode) may not contain HEAD: keep the last known one
            // (and any pending follow request) until a reload that does.
            const QString newHead = m_commitHistoryModel.headSha();
            if (!newHead.isEmpty())
            {
                const bool moved = !m_headSha.isEmpty() && newHead != m_headSha;
                m_headSha = newHead;
                if (moved || m_followHeadPending)
                {
                    m_followHeadPending = false;
                    emit followHeadRequested(newHead);
                }
            }
        }
    }

    bool BranchManagerViewModel::waitForIdle(int timeoutMs)
    {
        return waitUntilIdle(timeoutMs, [this]()
        {
            return !m_refreshScheduled && !m_refreshRunning && m_pendingOperations <= 0;
        });
    }

    void BranchManagerViewModel::updateBusy()
    {
        const bool busy = m_refreshRunning || m_pendingOperations > 0;
        if (m_isBusy != busy)
        {
            m_isBusy = busy;
            emit busyChanged();
        }
    }

    void BranchManagerViewModel::setStatusMessage(const QString& message)
    {
        if (m_statusMessage != message)
        {
            m_statusMessage = message;
            emit statusMessageChanged();
        }
    }

    bool BranchManagerViewModel::checkoutBranch(const QString& branchName)
    {
        if (m_repoPath.empty() || branchName.isEmpty())
        {
            return false;
        }

        struct Outcome
        {
            QString error;                           // empty on success
            std::optional<RefreshSnapshot> snapshot; // reloaded state after a successful checkout
        };

        auto& branchService = m_branchService;
        const auto repoPath = m_repoPath;
        const auto fileHistoryPath = m_fileHistoryPath.toStdString();
        const auto generation = m_generation;
        const git::bo::CheckoutOptions opts{.branchOrCommit = branchName.toStdString()};

        // Checkout + reload run on the worker thread so the UI never blocks on git.
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Checking out %1...").arg(branchName),
            [this, &branchService, repoPath, fileHistoryPath, opts,
                lineHistoryShas = lineHistoryActive() ? std::optional{m_commitHistoryModel.commitShas()} : std::nullopt]()
            {
                Outcome outcome;
                if (auto res = branchService.checkoutBranch(repoPath, opts); !res)
                {
                    outcome.error = translateCoreMessage(res.error().message);
                }
                else
                {
                    outcome.snapshot = loadSnapshot(repoPath, fileHistoryPath, lineHistoryShas);
                }
                return outcome;
            },
            [this, generation, branchName](int id, bool sameRepo, Outcome outcome)
            {
                if (!outcome.error.isEmpty())
                {
                    completeOperation(id, false, outcome.error);
                    return;
                }
                if (!sameRepo || generation != m_generation)
                {
                    // The tab changed meanwhile: m_currentBranch belongs to the other repository now, and
                    // branchSwitched would act on it
                    completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel",
                                                                            "Switched to branch %1").arg(branchName));
                    return;
                }
                if (outcome.snapshot)
                {
                    m_followHeadPending = true;
                    applySnapshot(*outcome.snapshot);
                }

                // Report what git actually did: a remote name may have been resolved to (or created as)
                // a local branch, while tags and SHAs intentionally leave HEAD detached.
                const QString message = (m_isDetached || m_currentBranch.isEmpty())
                                            ? QCoreApplication::translate("BranchManagerViewModel", "Checkout of %1 completed (HEAD detached)").arg(branchName)
                                            : QCoreApplication::translate("BranchManagerViewModel", "Switched to branch %1").arg(m_currentBranch);
                emit branchSwitched(m_currentBranch.isEmpty() ? branchName : m_currentBranch);
                completeOperation(id, true, message);
            });
        return true;
    }

    bool BranchManagerViewModel::createBranch(const QString& branchName, bool checkoutAfterCreate,
                                              const QString& startPoint)
    {
        if (m_repoPath.empty() || branchName.isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        const git::bo::CreateBranchOptions opts{
            .name = branchName.toStdString(),
            .startPoint = startPoint.isEmpty() ? std::nullopt : std::make_optional(startPoint.toStdString()),
            .checkoutAfterCreate = checkoutAfterCreate
        };

        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Creating branch %1...").arg(branchName),
            [&service, repoPath, opts]() { return service.createBranch(repoPath, opts); },
            [this, branchName, checkoutAfterCreate](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_followHeadPending = m_followHeadPending || checkoutAfterCreate;
                    refresh();
                    if (checkoutAfterCreate)
                    {
                        emit branchSwitched(branchName);
                    }
                }
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Branch %1 created").arg(branchName),
                                  QCoreApplication::translate("BranchManagerViewModel", "Branch %1 created successfully").arg(branchName));
            });
        return true;
    }

    bool BranchManagerViewModel::deleteBranch(const QString& branchName, bool force)
    {
        if (m_repoPath.empty() || branchName.isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Deleting branch %1...").arg(branchName),
            [&service, repoPath, name = branchName.toStdString(), force]() { return service.deleteBranch(repoPath, name, force); },
            [this, branchName](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    refresh();
                }
                completeOperation(id, true, QStringLiteral("Branch %1 eliminato").arg(branchName),
                                  QStringLiteral("Branch %1 eliminato").arg(branchName));
            });
        return true;
    }

    bool BranchManagerViewModel::renameBranch(const QString& oldName, const QString& newName)
    {
        if (m_repoPath.empty() || oldName.isEmpty() || newName.isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Renaming %1 to %2...").arg(oldName, newName),
            [&service, repoPath, from = oldName.toStdString(), to = newName.toStdString()]() { return service.renameBranch(repoPath, from, to); },
            [this, newName](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    refresh();
                }
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Branch renamed to %1").arg(newName),
                                  QCoreApplication::translate("BranchManagerViewModel", "Branch renamed to %1").arg(newName));
            });
        return true;
    }

    void BranchManagerViewModel::handleMergeOutcome(int id,
                                                    bool sameRepo,
                                                    bool ok,
                                                    const QString& errorMessage,
                                                    bool hasConflict,
                                                    const std::vector<std::string>& conflictedFiles,
                                                    const QString& sourceBranch)
    {
        if (!ok)
        {
            completeOperation(id, false, errorMessage);
            return;
        }
        if (hasConflict)
        {
            if (sameRepo)
            {
                setHasConflicts(true);
                refresh();
            }
            completeOperation(id, false, QCoreApplication::translate("BranchManagerViewModel", "Merge conflicts detected"),
                              QCoreApplication::translate("BranchManagerViewModel", "Merge conflicts detected in %1 files")
                              .arg(conflictedFiles.size()));
            return;
        }
        if (sameRepo)
        {
            setHasConflicts(false);
            m_followHeadPending = true; // select HEAD once the reload lands, even if it did not move
            refresh();
        }
        completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Merge completed"),
                          QCoreApplication::translate("BranchManagerViewModel", "Merge of %1 completed successfully").arg(sourceBranch));
    }

    void BranchManagerViewModel::handleRebaseOutcome(int id,
                                                     bool sameRepo,
                                                     bool ok,
                                                     const QString& errorMessage,
                                                     bool hasConflict,
                                                     const QString& okMessage,
                                                     const QString& switchedBranch)
    {
        if (!ok)
        {
            completeOperation(id, false, errorMessage);
            return;
        }
        if (hasConflict)
        {
            if (sameRepo)
            {
                setHasConflicts(true);
                refresh();
            }
            completeOperation(id, false, QCoreApplication::translate("BranchManagerViewModel", "Conflicts detected during the rebase"));
            return;
        }
        if (sameRepo)
        {
            m_followHeadPending = true; // select HEAD once the reload lands, even if it did not move
            refresh();
            emit branchSwitched(switchedBranch.isEmpty() ? m_currentBranch : switchedBranch);
        }
        completeOperation(id, true, okMessage);
    }

    bool BranchManagerViewModel::mergeBranch(const QString& sourceBranch, bool noFf)
    {
        if (m_repoPath.empty() || sourceBranch.isEmpty())
        {
            return false;
        }

        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        const git::bo::MergeOptions opts{
            .sourceBranchOrCommit = sourceBranch.toStdString(),
            .noFastForward = noFf
        };
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Merging %1...").arg(sourceBranch),
            [&service, repoPath, opts]() { return service.mergeBranch(repoPath, opts); },
            [this, sourceBranch](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    handleMergeOutcome(id, sameRepo, false, translateCoreMessage(res.error().message),
                                       false, {}, sourceBranch);
                    return;
                }
                handleMergeOutcome(id, sameRepo, true, {},
                                   res->status == git::bo::MergeStatus::Conflict,
                                   res->conflictedFiles, sourceBranch);
            });
        return true;
    }

    bool BranchManagerViewModel::abortMerge()
    {
        if (m_repoPath.empty())
        {
            return false;
        }

        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Aborting the merge..."),
            [&service, repoPath]() { return service.abortMerge(repoPath); },
            [this](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    setHasConflicts(false);
                    m_followHeadPending = true; // select HEAD once the reload lands, even if it did not move
                    refresh();
                }
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Merge aborted"),
                                  QCoreApplication::translate("BranchManagerViewModel", "Merge aborted successfully"));
            });
        return true;
    }

    void BranchManagerViewModel::setWipStatus(bool hasWip, int changedFilesCount)
    {
        if (!m_fileHistoryPath.isEmpty() || lineHistoryActive())
        {
            m_commitHistoryModel.setWip(false, 0);
        }
        else
        {
            m_commitHistoryModel.setWip(hasWip, changedFilesCount);
        }
    }
} // namespace gf::desktop
