#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "core/shared/utf8_path.hpp"

#include "core/modules/git/bl/git_rebase_service.hpp"
#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/session/bl/session_state_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QScopeGuard>

#include <filesystem>
#include <system_error>
#include <optional>
#include <vector>

namespace gf::desktop
{
    void WorkspaceSessionViewModel::openRepositories(const QStringList& repoIds)
    {
        if (repoIds.isEmpty())
        {
            return;
        }

        bool anyAdded = false;
        int firstNewIndex = -1;

        for (const auto& id : repoIds)
        {
            auto repoRes = m_repoService.getRepository(repositories::bo::RepositoryId{id.toStdString()});
            if (!repoRes || !repoRes->has_value())
            {
                continue;
            }

            const QString rId = QString::fromStdString((*repoRes)->id.value());
            const QString rPath = pathToQString((*repoRes)->localPath);
            const QString rName = QString::fromStdString((*repoRes)->displayName);

            bool alreadyOpen = false;
            for (std::size_t i = 0; i < m_tabs.size(); ++i)
            {
                if (m_tabs[i].repoId == rId || (!rPath.isEmpty() && m_tabs[i].path == rPath))
                {
                    alreadyOpen = true;
                    if (firstNewIndex < 0)
                    {
                        firstNewIndex = static_cast<int>(i);
                    }
                    break;
                }
            }

            if (!alreadyOpen)
            {
                if (firstNewIndex < 0)
                {
                    firstNewIndex = static_cast<int>(m_tabs.size());
                }
                addTabInternal(rId, rName, rPath);
                anyAdded = true;
            }
        }

        if (anyAdded)
        {
            emit tabsChanged();
        }

        if (!m_tabs.empty())
        {
            if (m_activeTabIndex < 0)
            {
                setActiveTabIndex(firstNewIndex >= 0 ? firstNewIndex : 0);
            }
            else if (firstNewIndex >= 0 && m_activeTabIndex != firstNewIndex)
            {
                setActiveTabIndex(firstNewIndex);
            }
        }
        revealTerminalForNewTabs();
    }

    void WorkspaceSessionViewModel::openGroup(const QString& groupName,
                                              const QStringList& repoIds,
                                              const QString& groupId)
    {
        clearAllTabs(); // replaces the session: not a close to reopen
        m_sessionKind = QStringLiteral("group");
        m_currentGroupName = groupName;
        m_currentGroupColor.clear();
        m_preferredGroupOrder.clear();

        if (!groupId.isEmpty())
        {
            m_preferredGroupOrder.push_back(groupId);
            if (m_groupService)
            {
                if (const auto gRes = m_groupService->getGroup(groups::bo::GroupId{groupId.toStdString()});
                    gRes && gRes->has_value())
                {
                    const auto col = (**gRes).resolvedColor();
                    m_currentGroupColor = QString::fromUtf8(col.data(), static_cast<qsizetype>(col.size()));
                }
            }
        }
        else if (m_groupService && !groupName.isEmpty())
        {
            if (const auto allRes = m_groupService->getAllGroups(); allRes)
            {
                for (const auto& g : *allRes)
                {
                    if (QString::fromStdString(g.name) == groupName)
                    {
                        m_preferredGroupOrder.push_back(QString::fromStdString(g.id.value()));
                        const auto col = g.resolvedColor();
                        m_currentGroupColor = QString::fromUtf8(col.data(), static_cast<qsizetype>(col.size()));
                        break;
                    }
                }
            }
        }

        emit currentGroupNameChanged();
        openRepositories(repoIds);
    }

    void WorkspaceSessionViewModel::openWorkspace(const QString& workspaceId)
    {
        auto wsOpt = m_workspaceService.getWorkspace(workspaces::bo::WorkspaceId{workspaceId.toStdString()});
        if (!wsOpt || !wsOpt->has_value())
        {
            return;
        }

        clearAllTabs(); // replaces the session: not a close to reopen (saves a pending change of the old one first)

        m_sessionKind = QStringLiteral("workspace");
        m_currentWorkspaceId = workspaceId;
        const auto savedSessionRes = m_workspaceService.loadOrCreateSession((*wsOpt)->id);
        const auto custom = savedSessionRes
            ? QJsonDocument::fromJson(QByteArray::fromStdString(savedSessionRes->customStateJson))
            : QJsonDocument{};
        // A queued layout (not written yet) replaces the stored one; legacy `dockLayout` is read only without it.
        const auto stored = custom.object();
        if (m_pendingLayouts.contains(workspaceId))
            m_layoutCoordinator.setWorkspace(workspaceId, QString::fromStdString((*wsOpt)->name),
                                             m_pendingLayouts.value(workspaceId));
        else
            m_layoutCoordinator.setWorkspace(workspaceId, QString::fromStdString((*wsOpt)->name),
                                             stored.value(QStringLiteral("layout")),
                                             stored.value(QStringLiteral("dockLayout")));
        m_currentGroupName = QString::fromStdString((*wsOpt)->name);
        const auto wsCol = (*wsOpt)->resolvedColor();
        m_currentGroupColor = QString::fromUtf8(wsCol.data(), static_cast<qsizetype>(wsCol.size()));
        m_preferredGroupOrder.clear();
        m_preferredGroupOrder.reserve((*wsOpt)->groupIds.size());
        for (const auto& gId : (*wsOpt)->groupIds)
        {
            m_preferredGroupOrder.push_back(QString::fromStdString(gId.value()));
        }
        emit currentGroupNameChanged();

        QStringList memberIds;
        if (auto reposRes = m_workspaceService.resolveWorkspaceRepositories((*wsOpt)->id); reposRes)
        {
            for (const auto& repo : *reposRes)
            {
                memberIds << QString::fromStdString(repo.id.value());
            }
        }

        for (const auto& id : workspaceTabsToRestore(workspaceId, memberIds))
        {
            addTabInternal(id, {}, {}); // name and path from the catalog
        }
        if (m_tabs.empty())
        {
            return;
        }
        emit tabsChanged();

        int targetIndex = 0;
        if (savedSessionRes && savedSessionRes->activeRepositoryId.has_value())
        {
            const QString savedRepoId = QString::fromStdString(savedSessionRes->activeRepositoryId->value());
            for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i)
            {
                if (m_tabs[static_cast<std::size_t>(i)].repoId == savedRepoId)
                {
                    targetIndex = i;
                    break;
                }
            }
        }
        setActiveTabIndex(targetIndex);
        revealTerminalForNewTabs();
    }

    QStringList WorkspaceSessionViewModel::workspaceTabsToRestore(const QString& workspaceId,
                                                                  const QStringList& memberIds) const
    {
        const auto savedRes = m_workspaceService.loadOrCreateSession(
            workspaces::bo::WorkspaceId{workspaceId.toStdString()});
        if (!savedRes || savedRes->openedRepositoryIds.empty())
        {
            return memberIds; // never left with tabs open: all the members
        }

        // The members it had when the tabs were saved. Without them the session was not saved by this
        // view model (the service's default session, or an older version that opened every member anyway).
        const QJsonObject custom =
            QJsonDocument::fromJson(QByteArray::fromStdString(savedRes->customStateJson)).object();
        if (!custom.contains(QStringLiteral("knownMemberIds")))
        {
            return memberIds;
        }
        QStringList knownMembers;
        for (const auto& v : custom.value(QStringLiteral("knownMemberIds")).toArray())
        {
            knownMembers << v.toString();
        }

        QStringList savedTabs;
        for (const auto& repoId : savedRes->openedRepositoryIds)
        {
            savedTabs << QString::fromStdString(repoId.value());
        }

        // Members in the workspace's order: the ones open when it was left, and the ones added since.
        // A member closed then stays closed (its group menu brings it back).
        QStringList tabs;
        for (const auto& id : memberIds)
        {
            const bool addedSince = !knownMembers.contains(id);
            if ((savedTabs.contains(id) || addedSince) && isRestorableRepository(id))
            {
                tabs << id;
            }
        }
        // Then the repositories opened on top of the members, in their tab order. A member removed from the
        // workspace since (a member then, not now) does not come back.
        for (const auto& id : savedTabs)
        {
            if (!memberIds.contains(id) && !knownMembers.contains(id) && !tabs.contains(id)
                && isRestorableRepository(id))
            {
                tabs << id;
            }
        }
        return tabs.isEmpty() ? memberIds : tabs;
    }

    bool WorkspaceSessionViewModel::isRestorableRepository(const QString& repoId) const
    {
        const auto repoRes = m_repoService.getRepository(repositories::bo::RepositoryId{repoId.toStdString()});
        if (!repoRes || !repoRes->has_value())
        {
            return false;
        }
        std::error_code ec;
        return std::filesystem::is_directory((*repoRes)->localPath, ec);
    }

    void WorkspaceSessionViewModel::activateRepository(const QString& repoId)
    {
        for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i)
        {
            if (m_tabs[static_cast<std::size_t>(i)].repoId == repoId)
            {
                setActiveTabIndex(i);
                return;
            }
        }
    }

    bool WorkspaceSessionViewModel::restoreLastSession()
    {
        if (!m_sessionState || !m_tabs.empty() || (m_settings && !m_settings->restoreLastSession()))
        {
            return false;
        }
        const auto savedRes = m_sessionState->loadLastSession();
        if (!savedRes || savedRes->empty())
        {
            return false;
        }
        const auto& saved = *savedRes;
        // The terminal's startup preference decides whether it is shown, not "open on repository open"
        m_restoringSession = true;
        const auto restoring = qScopeGuard([this] { m_restoringSession = false; });

        QStringList repoIds;
        for (const auto& id : saved.openRepositoryIds)
        {
            const QString qid = QString::fromStdString(id.value());
            if (isRestorableRepository(qid))
            {
                repoIds << qid;
            }
        }
        const QString sourceId = QString::fromStdString(saved.sourceId);

        using session::bo::LastSessionKind;
        bool opened = false;
        if (saved.kind == LastSessionKind::Workspace)
        {
            // The workspace's own memory holds the same tabs (both are saved together)
            if (const auto wsRes = m_workspaceService.getWorkspace(workspaces::bo::WorkspaceId{sourceId.toStdString()});
                wsRes && wsRes->has_value())
            {
                openWorkspace(sourceId);
                opened = true;
            }
        }
        else if (saved.kind == LastSessionKind::Group && m_groupService && !repoIds.isEmpty())
        {
            if (const auto gRes = m_groupService->getGroup(groups::bo::GroupId{sourceId.toStdString()});
                gRes && gRes->has_value())
            {
                openGroup(QString::fromStdString((**gRes).name), repoIds, sourceId);
                opened = true;
            }
        }
        // Single tabs, or a group/workspace deleted since: the tabs come back on their own
        if (!opened)
        {
            openRepositories(repoIds);
        }

        if (saved.activeRepositoryId)
        {
            activateRepository(QString::fromStdString(saved.activeRepositoryId->value()));
        }
        return !m_tabs.empty();
    }

    void WorkspaceSessionViewModel::scheduleSessionSave()
    {
        if (!m_sessionSaveTimer.isActive())
        {
            m_sessionSaveTimer.start();
        }
    }

    void WorkspaceSessionViewModel::flushSessionState()
    {
        m_sessionSaveTimer.stop();
        persistLastSession();
        persistWorkspaceSession();
        persistPendingLayouts();
        const bool globalSaved = m_dockLayout.flushGlobal();
        // Shown until a later write succeeds, also once the layout dialog is closed.
        const QString workspaceError = tr("Could not save the workspace layout.");
        const QString globalError = tr("Could not save the panel layout.");
        if (!m_pendingLayouts.isEmpty()) m_layoutCoordinator.setSaveError(workspaceError);
        else if (!globalSaved) m_layoutCoordinator.setSaveError(globalError);
        else if (m_layoutCoordinator.saveError() == workspaceError || m_layoutCoordinator.saveError() == globalError)
            m_layoutCoordinator.setSaveError({});
    }

    void WorkspaceSessionViewModel::persistLastSession()
    {
        if (!m_sessionState)
        {
            return;
        }

        session::bo::LastSession snapshot;
        if (!m_tabs.empty())
        {
            if (m_sessionKind == QStringLiteral("workspace") && !m_currentWorkspaceId.isEmpty())
            {
                snapshot.kind = session::bo::LastSessionKind::Workspace;
                snapshot.sourceId = m_currentWorkspaceId.toStdString();
            }
            else if (m_sessionKind == QStringLiteral("group") && !m_preferredGroupOrder.empty())
            {
                snapshot.kind = session::bo::LastSessionKind::Group;
                snapshot.sourceId = m_preferredGroupOrder.front().toStdString();
            }
            for (const auto& tab : m_tabs)
            {
                if (!tab.repoId.isEmpty())
                {
                    snapshot.openRepositoryIds.emplace_back(tab.repoId.toStdString());
                }
            }
            if (const QString active = activeRepoId(); !active.isEmpty())
            {
                snapshot.activeRepositoryId = repositories::bo::RepositoryId{active.toStdString()};
            }
        }

        std::string encoded = session::bl::SessionStateService::encode(snapshot);
        if (encoded == m_lastSavedSession)
        {
            return;
        }
        if (m_sessionState->saveLastSession(snapshot))
        {
            m_lastSavedSession = std::move(encoded);
        }
    }

    void WorkspaceSessionViewModel::refreshActiveTab()
    {
        const QString path = activeRepoPath();
        if (path.isEmpty())
        {
            m_workingTree.refresh({});
            m_diffViewer.clear();
            m_commitDiffViewer.clear();
            m_branchManager.setRepositoryPath({});
            m_stashManager.setRepoPath({});
            m_conflictResolver.setRepoPath({});
            m_isRebaseInProgress = false;
            emit rebaseStatusChanged();
            return;
        }

        m_observedHeadOid.clear();
        m_observedBranch.clear();
        m_workingTree.refresh(path);
        m_diffViewer.clear();
        m_commitDiffViewer.clear();
        m_branchManager.setRepositoryPath(path);
        if (m_stashManager.repoPath() == path)
        {
            m_stashManager.refresh();
        }
        else
        {
            m_stashManager.setRepoPath(path);
        }
        m_conflictResolver.setRepoPath(path);
        if (m_terminalVm && m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
        {
            const auto& tab = m_tabs[static_cast<std::size_t>(m_activeTabIndex)];
            m_terminalVm->setActiveRepository(tab.repoId, tab.name, tab.path, tab.branch);
        }
        checkRebaseStatus();
    }

    void WorkspaceSessionViewModel::checkWorkingTreeUpdates()
    {
        const QString path = activeRepoPath();
        if (path.isEmpty())
        {
            return;
        }
        m_workingTree.refresh(path);
    }

    void WorkspaceSessionViewModel::onWorkingTreeRefreshed(const QString& repoPath)
    {
        if (repoPath != activeRepoPath())
        {
            return;
        }

        const bool hasWip = !m_workingTree.isClean();
        const int count = m_workingTree.stagedCount() + m_workingTree.unstagedCount() + m_workingTree.untrackedCount();
        m_branchManager.setWipStatus(hasWip, count);

        const QString head = m_workingTree.headOid();
        const QString branch = m_workingTree.branchName();
        const bool headMoved = (!m_observedHeadOid.isEmpty() && head != m_observedHeadOid) ||
                               (!m_observedBranch.isEmpty() && branch != m_observedBranch);
        m_observedHeadOid = head;
        m_observedBranch = branch;
        if (headMoved)
        {
            m_branchManager.refresh();
        }
        checkRebaseStatus();

        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
        {
            auto& tab = m_tabs[static_cast<std::size_t>(m_activeTabIndex)];
            if (tab.isDirty != hasWip || tab.branch != branch)
            {
                tab.isDirty = hasWip;
                tab.branch = branch;
                emit tabsChanged();
            }
        }
        if (m_terminalVm && !branch.isEmpty())
        {
            m_terminalVm->updateActiveBranch(repoPath, branch);
        }
    }

    void WorkspaceSessionViewModel::checkRebaseStatus()
    {
        const QString path = activeRepoPath();
        if (path.isEmpty())
        {
            if (m_isRebaseInProgress)
            {
                m_isRebaseInProgress = false;
                emit rebaseStatusChanged();
            }
            return;
        }

        auto inProg = m_rebaseService.isRebaseInProgress(qStringToPath(path));
        const bool status = inProg ? *inProg : false;
        if (m_isRebaseInProgress != status)
        {
            m_isRebaseInProgress = status;
            emit rebaseStatusChanged();
        }
    }

    template <typename Work>
    bool WorkspaceSessionViewModel::runRebaseStep(Work work, bool reportOutcome)
    {
        const QString path = activeRepoPath();
        if (path.isEmpty())
        {
            return false;
        }

        ++m_pendingOperations;
        m_gitExecutor.run(this,
                          [work, repoPath = gf::core::utf8ToPath(path.toStdString())]() { return work(repoPath); },
                          [this, path, reportOutcome](auto res)
                          {
                              --m_pendingOperations;
                              if (!res)
                              {
                                  // The repository may have changed anyway (partial rebase, autostash)
                                  if (path == activeRepoPath()) refreshActiveTab();
                                  emit rebaseFailed(translateCoreMessage(res.error().message));
                                  return;
                              }
                              if (path == activeRepoPath())
                              {
                                  refreshActiveTab();
                              }
                              if constexpr (requires { res->status; })
                              {
                                  if (reportOutcome && res->status != gf::git::bo::RebaseStatus::Conflict)
                                  {
                                      emit rebaseSucceeded(QString::fromStdString(res->message));
                                  }
                              }
                          });
        return true;
    }

    bool WorkspaceSessionViewModel::startRebase(const QString& upstream, const QString& onto)
    {
        if (upstream.trimmed().isEmpty())
        {
            return false;
        }

        gf::git::bo::RebaseOptions opts{
            .upstream = upstream.trimmed().toStdString()
        };
        if (!onto.trimmed().isEmpty())
        {
            opts.onto = onto.trimmed().toStdString();
        }

        auto& service = m_rebaseService;
        return runRebaseStep([&service, opts](const std::filesystem::path& repo)
        {
            return service.startRebase(repo, opts);
        }, true);
    }

    bool WorkspaceSessionViewModel::continueRebase()
    {
        auto& service = m_rebaseService;
        return runRebaseStep([&service](const std::filesystem::path& repo) { return service.continueRebase(repo); },
                             true);
    }

    bool WorkspaceSessionViewModel::skipRebase()
    {
        auto& service = m_rebaseService;
        return runRebaseStep([&service](const std::filesystem::path& repo) { return service.skipRebase(repo); },
                             true);
    }

    bool WorkspaceSessionViewModel::abortRebase()
    {
        auto& service = m_rebaseService;
        return runRebaseStep([&service](const std::filesystem::path& repo) { return service.abortRebase(repo); },
                             false);
    }

    bool WorkspaceSessionViewModel::waitForIdle(int timeoutMs)
    {
        return waitUntilIdle(timeoutMs, [this]()
        {
            return m_pendingOperations == 0 && m_workingTree.waitForIdle(0) && m_commitBox.waitForIdle(0)
                && m_branchManager.waitForIdle(0) && m_stashManager.waitForIdle(0)
                && m_conflictResolver.waitForIdle(0);
        });
    }

    bool WorkspaceSessionViewModel::openConflictResolver(const QString& relativePath)
    {
        const QString path = activeRepoPath();
        if (path.isEmpty() || relativePath.isEmpty())
        {
            return false;
        }

        m_conflictResolver.setRepoPath(path);
        return m_conflictResolver.loadFile(relativePath);
    }

    void WorkspaceSessionViewModel::onCommitSucceeded(const QString& /*sha*/, const QString& /*summary*/)
    {
        refreshActiveTab();
    }

    void WorkspaceSessionViewModel::onFsDebouncedBatch(const gf::git::bo::FsDebouncedBatch& batch)
    {
        QMetaObject::invokeMethod(this, [this, batch]()
        {
            if (batch.workingTreeChanged)
            {
                QStringList changedPaths;
                changedPaths.reserve(static_cast<qsizetype>(batch.affectedPaths.size()));
                for (const auto& changed : batch.affectedPaths) changedPaths.append(pathToQString(changed));
                emit repositoryFilesChanged(pathToQString(batch.repositoryPath), changedPaths);
            }

            const QString currentActive = activeRepoPath();
            if (currentActive.isEmpty())
            {
                return;
            }

            if (qStringToPath(currentActive) == batch.repositoryPath)
            {
                if (batch.requiresWorkingTreeRefresh() || batch.requiresBranchRefresh())
                {
                    m_workingTree.refresh(currentActive);
                }
                if (batch.requiresBranchRefresh())
                {
                    m_branchManager.setRepositoryPath(currentActive);
                    m_stashManager.refresh();
                }
            }
        }, Qt::QueuedConnection);
    }
} // namespace gf::desktop
