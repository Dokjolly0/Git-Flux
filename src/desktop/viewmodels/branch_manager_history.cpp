#include "desktop/viewmodels/branch_manager_internal.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/i18n/core_message_translator.hpp"

#include "core/modules/git/bl/git_branch_service.hpp"
#include "core/modules/git/bl/git_history_service.hpp"
#include "core/modules/git/bl/git_rebase_service.hpp"
#include "core/modules/git/bl/git_remote_merge_service.hpp"

#include <expected>
#include <optional>
#include <string>
#include <QCoreApplication>

namespace gf::desktop
{
    bool BranchManagerViewModel::checkoutCommit(const QString& commitSha)
    {
        return checkoutBranch(commitSha);
    }

    bool BranchManagerViewModel::resetCommit(const QString& commitSha, const QString& mode)
    {
        if (m_repoPath.empty() || commitSha.isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Resetting to commit %1 (%2)...").arg(commitSha.left(7), mode),
            [&service, repoPath, sha = commitSha.toStdString(), resetMode = mode.toStdString()]()
            {
                return service.resetCommit(repoPath, sha, resetMode);
            },
            [this, commitSha, mode](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_followHeadPending = true;
                    refresh();
                    emit branchSwitched(m_currentBranch);
                }
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Reset to commit %1 completed successfully").arg(commitSha.left(7)),
                                  QCoreApplication::translate("BranchManagerViewModel", "Reset to commit %1 (%2) completed").arg(commitSha.left(7), mode));
            });
        return true;
    }

    bool BranchManagerViewModel::revertCommit(const QString& commitSha)
    {
        if (m_repoPath.empty() || commitSha.isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Reverting commit %1...").arg(commitSha.left(7)),
            [&service, repoPath, sha = commitSha.toStdString()]() { return service.revertCommit(repoPath, sha); },
            [this, commitSha](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_followHeadPending = true;
                    refresh();
                    emit branchSwitched(m_currentBranch);
                }
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Revert of commit %1 completed successfully").arg(commitSha.left(7)),
                                  QCoreApplication::translate("BranchManagerViewModel", "Revert of commit %1 completed").arg(commitSha.left(7)));
            });
        return true;
    }

    bool BranchManagerViewModel::rewordCommit(const QString& commitSha, const QString& newMessage)
    {
        if (m_repoPath.empty() || commitSha.isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Editing the message of commit %1...").arg(commitSha.left(7)),
            [&service, repoPath, sha = commitSha.toStdString(), message = newMessage.toStdString()]()
            {
                return service.rewordCommit(repoPath, sha, message);
            },
            [this, commitSha](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                const QString newSha = QString::fromStdString(*res);
                if (sameRepo)
                {
                    refresh();
                    emit branchSwitched(m_currentBranch);
                    emit commitReworded(commitSha, newSha);
                }
                completeOperation(id, true,
                                  QCoreApplication::translate("BranchManagerViewModel", "Message of commit %1 updated successfully").arg(commitSha.left(7)),
                                  QCoreApplication::translate("BranchManagerViewModel", "Commit message updated (%1 → %2)")
                                  .arg(commitSha.left(7), newSha.left(7)));
            });
        return true;
    }

    bool BranchManagerViewModel::cherryPickCommit(const QString& commitSha)
    {
        if (m_repoPath.empty() || commitSha.isEmpty())
        {
            return false;
        }

        if (!m_rebaseService)
        {
            emit operationCompleted(false, QCoreApplication::translate("BranchManagerViewModel", "Cherry-pick/rebase service not available"));
            return false;
        }

        auto* service = m_rebaseService;
        const auto repoPath = m_repoPath;
        const git::bo::CherryPickOptions opts{.commitSha = commitSha.toStdString()};
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Cherry-picking commit %1...").arg(commitSha.left(7)),
            [service, repoPath, opts]() { return service->cherryPick(repoPath, opts); },
            [this, commitSha](int id, bool sameRepo, auto res)
            {
                if (!res || !res->success)
                {
                    completeOperation(id, false, res ? QString::fromStdString(res->message)
                                                     : translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_followHeadPending = true;
                    refresh();
                    emit branchSwitched(m_currentBranch);
                }
                completeOperation(id, true,
                                  QCoreApplication::translate("BranchManagerViewModel", "Cherry-pick of commit %1 completed successfully").arg(commitSha.left(7)));
            });
        return true;
    }

    bool BranchManagerViewModel::createTag(const QString& tagName, const QString& targetCommit, const QString& message)
    {
        if (m_repoPath.empty() || tagName.trimmed().isEmpty())
        {
            return false;
        }

        git::bo::CreateTagOptions opts;
        opts.name = tagName.trimmed().toStdString();
        if (!targetCommit.trimmed().isEmpty()) opts.targetCommit = targetCommit.trimmed().toStdString();
        if (!message.trimmed().isEmpty()) opts.message = message.trimmed().toStdString();

        auto& service = m_historyService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Creating tag %1...").arg(tagName),
            [&service, repoPath, opts]() { return service.createTag(repoPath, opts); },
            [this, tagName](int id, bool sameRepo, auto res)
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
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Tag %1 created successfully").arg(tagName));
            });
        return true;
    }

    bool BranchManagerViewModel::deleteTag(const QString& tagName)
    {
        if (m_repoPath.empty() || tagName.trimmed().isEmpty())
        {
            return false;
        }

        auto& service = m_historyService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Deleting tag %1...").arg(tagName),
            [&service, repoPath, tag = tagName.trimmed().toStdString()]() { return service.deleteTag(repoPath, tag); },
            [this, tagName](int id, bool sameRepo, auto res)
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
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Tag %1 deleted successfully").arg(tagName),
                                  QStringLiteral("Tag %1 eliminato").arg(tagName));
            });
        return true;
    }

    bool BranchManagerViewModel::createWorktree(const QString& targetPath, const QString& commitOrBranch)
    {
        if (m_repoPath.empty() || targetPath.trimmed().isEmpty())
        {
            return false;
        }

        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Creating the worktree in %1...").arg(targetPath),
            [&service, repoPath, path = qStringToPath(targetPath), ref = commitOrBranch.trimmed().toStdString()]()
            {
                return service.createWorktree(repoPath, path, ref);
            },
            [this, targetPath](int id, bool, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                completeOperation(id, true, QCoreApplication::translate("BranchManagerViewModel", "Worktree created successfully in %1").arg(targetPath));
            });
        return true;
    }

    bool BranchManagerViewModel::rebaseOnto(const QString& targetBranch)
    {
        if (m_repoPath.empty() || targetBranch.isEmpty())
        {
            return false;
        }

        if (!m_rebaseService)
        {
            emit operationCompleted(false, QCoreApplication::translate("BranchManagerViewModel", "Rebase service not available"));
            return false;
        }

        git::bo::RebaseOptions opts{
            .upstream = targetBranch.toStdString(),
            .autostash = true
        };
        if (!m_currentBranch.isEmpty())
        {
            opts.branch = m_currentBranch.toStdString();
        }

        auto* service = m_rebaseService;
        const auto repoPath = m_repoPath;
        const QString okMessage = QCoreApplication::translate("BranchManagerViewModel", "Rebase onto %1 completed successfully").arg(targetBranch);
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Rebasing onto %1...").arg(targetBranch),
            [service, repoPath, opts]() { return service->startRebase(repoPath, opts); },
            [this, okMessage](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    handleRebaseOutcome(id, sameRepo, false, translateCoreMessage(res.error().message),
                                        false, okMessage, {});
                    return;
                }
                handleRebaseOutcome(id, sameRepo, true, {},
                                    res->status == git::bo::RebaseStatus::Conflict,
                                    okMessage, {});
            });
        return true;
    }

    bool BranchManagerViewModel::rebaseBranch(const QString& sourceBranch, const QString& targetBranch)
    {
        if (m_repoPath.empty() || sourceBranch.isEmpty() || targetBranch.isEmpty())
        {
            return false;
        }

        if (!m_rebaseService)
        {
            emit operationCompleted(false, QCoreApplication::translate("BranchManagerViewModel", "Rebase service not available"));
            return false;
        }

        const git::bo::RebaseOptions opts{
            .upstream = targetBranch.toStdString(),
            .branch = sourceBranch.toStdString(),
            .autostash = true
        };

        auto* service = m_rebaseService;
        const auto repoPath = m_repoPath;
        const QString switchedTo = sourceBranch;
        const QString okMessage =
            QCoreApplication::translate("BranchManagerViewModel", "Rebase of %1 onto %2 completed successfully").arg(sourceBranch, targetBranch);
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Rebasing %1 onto %2...").arg(sourceBranch, targetBranch),
            [service, repoPath, opts]() { return service->startRebase(repoPath, opts); },
            [this, switchedTo, okMessage](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    handleRebaseOutcome(id, sameRepo, false, translateCoreMessage(res.error().message),
                                        false, okMessage, switchedTo);
                    return;
                }
                handleRebaseOutcome(id, sameRepo, true, {},
                                    res->status == git::bo::RebaseStatus::Conflict,
                                    okMessage, switchedTo);
            });
        return true;
    }

    bool BranchManagerViewModel::mergeBranchInto(const QString& sourceBranch, const QString& targetBranch, const bool noFf)
    {
        if (m_repoPath.empty() || sourceBranch.isEmpty() || targetBranch.isEmpty())
        {
            return false;
        }

        const QString effectiveTarget = detail::localBranchName(targetBranch);
        if (m_currentBranch == effectiveTarget)
        {
            return mergeBranch(sourceBranch, noFf);
        }

        using MergeOutcome = std::expected<git::bo::MergeResult, git::ports::GitOpsError>;
        auto& branchService = m_branchService;
        auto& mergeService = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        const git::bo::CheckoutOptions checkout{.branchOrCommit = effectiveTarget.toStdString()};
        const git::bo::MergeOptions opts{
            .sourceBranchOrCommit = sourceBranch.toStdString(),
            .noFastForward = noFf
        };
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Checking out %1 and merging %2...").arg(effectiveTarget, sourceBranch),
            [&branchService, &mergeService, repoPath, checkout, opts]() -> MergeOutcome
            {
                if (auto res = branchService.checkoutBranch(repoPath, checkout); !res)
                {
                    return std::unexpected(res.error());
                }
                return mergeService.mergeBranch(repoPath, opts);
            },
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

    void BranchManagerViewModel::requestFastForwardCheck(const QString& targetBranch, const QString& sourceBranch)
    {
        const auto id = m_fastForwardRequest.next();
        if (m_repoPath.empty() || targetBranch.isEmpty() || sourceBranch.isEmpty())
        {
            QMetaObject::invokeMethod(this, [this, id, targetBranch, sourceBranch]()
            {
                if (m_fastForwardRequest.isCurrent(id))
                {
                    emit fastForwardCheckReady(targetBranch, sourceBranch, false);
                }
            }, Qt::QueuedConnection);
            return;
        }

        auto& service = m_branchService;
        m_readExecutor->run(this,
                            [&service, isCurrent = m_fastForwardRequest.guard(id), repoPath = m_repoPath,
                                target = detail::localBranchName(targetBranch).toStdString(),
                                source = sourceBranch.toStdString()]() -> std::optional<bool>
                            {
                                if (!isCurrent())
                                {
                                    return std::nullopt;
                                }
                                auto res = service.canFastForwardBranch(repoPath, target, source);
                                return res && *res;
                            },
                            [this, id, targetBranch, sourceBranch](std::optional<bool> possible)
                            {
                                if (m_fastForwardRequest.isCurrent(id) && possible)
                                {
                                    emit fastForwardCheckReady(targetBranch, sourceBranch, *possible);
                                }
                            });
    }

    bool BranchManagerViewModel::fastForwardBranch(const QString& targetBranch, const QString& sourceBranch)
    {
        if (m_repoPath.empty() || targetBranch.isEmpty() || sourceBranch.isEmpty())
        {
            return false;
        }

        const QString target = detail::localBranchName(targetBranch);
        auto& service = m_branchService;
        const auto repoPath = m_repoPath;
        runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Fast-forwarding '%1' to '%2'...").arg(target, sourceBranch),
            [&service, repoPath, t = target.toStdString(), src = sourceBranch.toStdString()]()
            {
                return service.fastForwardBranch(repoPath, t, src);
            },
            [this, target, sourceBranch](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    const bool isCurrent = m_currentBranch == target;
                    if (isCurrent)
                    {
                        m_followHeadPending = true;
                    }
                    refresh();
                    if (isCurrent)
                    {
                        emit branchSwitched(m_currentBranch);
                    }
                }
                completeOperation(id, true,
                                  QCoreApplication::translate("BranchManagerViewModel", "Fast-forward of '%1' to '%2' completed successfully")
                                  .arg(target, sourceBranch),
                                  QCoreApplication::translate("BranchManagerViewModel", "'%1' updated to '%2' (fast-forward)").arg(target, sourceBranch));
            });
        return true;
    }

    bool BranchManagerViewModel::loadFileHistory(const QString& filePath)
    {
        if (m_repoPath.empty() || filePath.trimmed().isEmpty())
        {
            clearFileHistory();
            return false;
        }

        QString cleanPath = filePath.trimmed();
        cleanPath.replace(QLatin1Char('\\'), QLatin1Char('/'));

        git::bo::CommitLogOptions logOpts;
        logOpts.maxCount = 0;
        logOpts.revisionRange = std::string("--all");
        logOpts.followRenames = true;
        logOpts.pathFilter = cleanPath.toStdString();
        logOpts.dateOrder = true;

        // Exclusive with the line history: a running `git log -L` is useless now
        stopLineHistoryWork();
        const auto id = m_fileHistoryRequest.next();
        ++m_pendingOperations;
        updateBusy();
        auto& service = m_historyService;
        const auto repoPath = m_repoPath;
        using LogResult = decltype(service.getCommitHistory(repoPath, logOpts));
        struct Fetched
        {
            LogResult log;
            std::unordered_map<std::string, InferredBranchInfo> branches;
        };
        m_readExecutor->run(this,
                            [this, &service, isCurrent = m_fileHistoryRequest.guard(id), repoPath, logOpts,
                                remotes = m_commitHistoryModel.knownRemotes()]()
                            {
                                if (!isCurrent())
                                {
                                    return std::optional<Fetched>{};
                                }
                                Fetched fetched{.log = service.getCommitHistory(repoPath, logOpts), .branches = {}};
                                if (fetched.log && !fetched.log->empty() && isCurrent())
                                {
                                    fetched.branches = inferFileHistoryBranches(repoPath, *fetched.log, remotes);
                                }
                                return std::optional<Fetched>{std::move(fetched)};
                            },
                            [this, id, repoPath, cleanPath](auto fetched)
                            {
                                --m_pendingOperations;
                                if (fetched && m_fileHistoryRequest.isCurrent(id) && repoPath == m_repoPath)
                                {
                                    auto& logRes = fetched->log;
                                    if (logRes)
                                    {
                                        ++m_generation;
                                        const bool hadLineHistory = lineHistoryActive();
                                        resetLineHistoryState();
                                        m_fileHistoryPath = cleanPath;
                                        m_commitHistoryModel.setWip(false, 0);
                                        m_commitHistoryModel.setCommits(std::move(*logRes), false);
                                        m_commitHistoryModel.setInferredBranches(std::move(fetched->branches));
                                        if (hadLineHistory) emit lineHistoryChanged();
                                        emit fileHistoryPathChanged();
                                    }
                                    else
                                    {
                                        setStatusMessage(translateCoreMessage(logRes.error().message));
                                    }
                                }
                                updateBusy();
                            });
        return true;
    }

    void BranchManagerViewModel::clearFileHistory()
    {
        m_fileHistoryRequest.invalidate();
        if (m_fileHistoryPath.isEmpty())
        {
            return;
        }
        ++m_generation;
        m_fileHistoryPath.clear();
        emit fileHistoryPathChanged();
        refresh();
    }

    void BranchManagerViewModel::requestRepositoryFiles()
    {
        if (m_repoPath.empty())
        {
            emit repositoryFilesLoaded({});
            return;
        }

        const auto id = m_repositoryFilesRequest.next();
        auto& service = m_historyService;
        m_readExecutor->run(this,
                            [&service, repoPath = m_repoPath]()
                            {
                                QStringList list;
                                if (auto res = service.listTrackedFiles(repoPath))
                                {
                                    list.reserve(static_cast<qsizetype>(res->size()));
                                    for (const auto& f : *res)
                                    {
                                        list.append(QString::fromStdString(f));
                                    }
                                }
                                return list;
                            },
                            [this, id](QStringList files)
                            {
                                if (m_repositoryFilesRequest.isCurrent(id))
                                {
                                    emit repositoryFilesLoaded(files);
                                }
                            });
    }
} // namespace gf::desktop
