#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "desktop/services/author_avatar_helper.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

#include "core/modules/git/bl/git_conflict_service.hpp"
#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "core/modules/git/bl/git_rebase_service.hpp"
#include "core/modules/git/bl/git_stash_service.hpp"
#include "core/modules/git/bl/git_working_tree_service.hpp"
#include "core/modules/git/bl/git_staging_service.hpp"
#include "core/modules/git/bl/git_diff_service.hpp"
#include "core/modules/git/bl/git_branch_service.hpp"
#include "core/modules/git/bl/git_history_service.hpp"
#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/session/bl/session_state_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace gf::desktop
{
    WorkspaceSessionViewModel::WorkspaceSessionViewModel(repositories::bl::RepositoryService& repoService,
                                                         workspaces::bl::WorkspaceService& workspaceService,
                                                         gf::git::bl::GitWorkingTreeService& statusService,
                                                         gf::git::bl::GitStagingService& stagingService,
                                                         gf::git::bl::GitDiffService& diffService,
                                                         gf::git::bl::GitBranchService& branchService,
                                                         gf::git::bl::GitHistoryService& historyService,
                                                         gf::git::bl::GitRemoteMergeService& remoteMergeService,
                                                         gf::git::bl::GitStashService& stashService,
                                                         gf::git::bl::GitRebaseService& rebaseService,
                                                         gf::git::bl::GitConflictService& conflictService,
                                                         gf::git::bl::GitRepositoryWatcherService* watcherService,
                                                         QObject* parent)
        : QObject(parent)
          , m_repoService(repoService)
          , m_workspaceService(workspaceService)
          , m_rebaseService(rebaseService)
          , m_watcherService(watcherService)
          , m_workingTree(statusService, stagingService, m_gitExecutor, this)
          , m_commitBox(stagingService, m_gitExecutor, this)
          , m_diffViewer(diffService, this)
          , m_commitDiffViewer(diffService, this)
          , m_branchManager(branchService, historyService, remoteMergeService, &rebaseService, m_gitExecutor, this)
          , m_stashManager(stashService, m_gitExecutor, this)
          , m_conflictResolver(conflictService, m_gitExecutor, this)
    {
        // Multi-digit tab numbers: no second digit in time, the first one alone is the position
        m_tabNumberTimer.setSingleShot(true);
        connect(&m_tabNumberTimer, &QTimer::timeout, this, [this]
        {
            const int position = m_pendingTabDigit - 1;
            m_pendingTabDigit = 0;
            activateTabAtPosition(position);
        });

        // Open tabs are saved for the next startup a moment after they change (closing, switching, opening
        // several tabs at once: one write). Badge updates also emit tabsChanged: identical states are not written.
        m_sessionSaveTimer.setSingleShot(true);
        m_sessionSaveTimer.setInterval(300);
        connect(&m_sessionSaveTimer, &QTimer::timeout, this, &WorkspaceSessionViewModel::flushSessionState);
        connect(&m_dockLayout, &DockLayoutViewModel::layoutEdited, this, [this](const bool inherit)
        {
            if (!m_currentWorkspaceId.isEmpty())
                m_pendingDockLayouts.insert(m_currentWorkspaceId,
                    inherit ? QJsonValue(QJsonValue::Null) : QJsonValue(m_dockLayout.snapshot()));
            m_sessionSaveTimer.start();
        });
        connect(this, &WorkspaceSessionViewModel::tabsChanged, this, &WorkspaceSessionViewModel::scheduleSessionSave);
        connect(this, &WorkspaceSessionViewModel::activeTabChanged,
                this, &WorkspaceSessionViewModel::scheduleSessionSave);

        connect(&m_commitBox, &CommitBoxViewModel::commitSucceeded,
                this, &WorkspaceSessionViewModel::onCommitSucceeded);

        // Working tree reads are asynchronous: everything that depends on the fresh status
        // (WIP row, HEAD moves, rebase state, tab badges) happens when a refresh lands.
        connect(&m_workingTree, &WorkingTreeViewModel::refreshed,
                this, &WorkspaceSessionViewModel::onWorkingTreeRefreshed);

        connect(&m_branchManager, &BranchManagerViewModel::branchSwitched,
                this, [this](const QString&) { refreshActiveTab(); });

        connect(&m_conflictResolver, &ConflictResolverViewModel::resolutionApplied,
                this, [this](const QString&) { refreshActiveTab(); });

        connect(&m_stashManager, &StashManagerViewModel::operationSucceeded,
                this, [this](const QString& op)
                {
                    if (op == QStringLiteral("push") || op == QStringLiteral("pop") || op == QStringLiteral("apply"))
                    {
                        const QString path = activeRepoPath();
                        if (!path.isEmpty())
                        {
                            m_workingTree.refresh(path);
                        }
                    }
                    if (op == QStringLiteral("push") || op == QStringLiteral("pop") ||
                        op == QStringLiteral("drop") || op == QStringLiteral("clear"))
                    {
                        m_branchManager.refresh();
                    }
                });

        if (m_watcherService)
        {
            m_watcherService->setBatchCallback([this](const gf::git::bo::FsDebouncedBatch& batch)
            {
                onFsDebouncedBatch(batch);
            });
        }
    }

    WorkspaceSessionViewModel::~WorkspaceSessionViewModel()
    {
        if (m_sessionSaveTimer.isActive() || !m_pendingDockLayouts.isEmpty()) flushSessionState();
        // The watcher service outlives this view model: unregister (waits for a batch in flight) so its
        // thread never calls into a destroyed object
        if (m_watcherService)
        {
            m_watcherService->setBatchCallback(nullptr);
        }
    }

    void WorkspaceSessionViewModel::setTerminalViewModel(TerminalSessionViewModel* terminalVm)
    {
        if (m_terminalVm == terminalVm)
        {
            return;
        }
        if (m_terminalVm)
        {
            disconnect(m_terminalVm, nullptr, this, nullptr);
        }
        m_terminalVm = terminalVm;
        if (m_terminalVm)
        {
            connect(m_terminalVm, &TerminalSessionViewModel::gitCommandFinished,
                    this, [this](const QString& repoPath, int /*exitCode*/)
                    {
                        if (!repoPath.isEmpty() && repoPath == activeRepoPath())
                        {
                            m_workingTree.refresh(repoPath);
                            m_branchManager.refresh();
                            m_stashManager.refresh();
                            checkRebaseStatus();
                        }
                    });
            if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
            {
                const auto& tab = m_tabs[static_cast<std::size_t>(m_activeTabIndex)];
                m_terminalVm->setActiveRepository(tab.repoId, tab.name, tab.path, tab.branch);
            }
        }
        emit terminalChanged();
    }

    QVariantMap WorkspaceSessionViewModel::buildTabVariantMap(const SessionTabItem& item, const int tabIndex) const
    {
        QVariantMap map;
        map[QStringLiteral("tabIndex")] = tabIndex;
        map[QStringLiteral("repoId")] = item.repoId;
        map[QStringLiteral("name")] = item.name;
        map[QStringLiteral("path")] = item.path;
        map[QStringLiteral("isDirty")] = item.isDirty;
        map[QStringLiteral("branch")] = item.branch;
        map[QStringLiteral("primaryGroupId")] = item.primaryGroupId;
        map[QStringLiteral("primaryGroupName")] = item.primaryGroupName;
        map[QStringLiteral("primaryGroupColor")] = item.primaryGroupColor;

        QVariantList groupsList;
        groupsList.reserve(static_cast<qsizetype>(item.groups.size()));
        QStringList groupIds;
        groupIds.reserve(static_cast<qsizetype>(item.groups.size()));
        for (const auto& g : item.groups)
        {
            QVariantMap gMap;
            gMap[QStringLiteral("id")] = g.id;
            gMap[QStringLiteral("name")] = g.name;
            gMap[QStringLiteral("color")] = g.color;
            groupsList.append(gMap);
            groupIds.append(g.id);
        }
        map[QStringLiteral("groups")] = groupsList;
        map[QStringLiteral("groupIds")] = groupIds;
        return map;
    }

    void WorkspaceSessionViewModel::populateTabGroups(SessionTabItem& item) const
    {
        item.groups.clear();
        item.primaryGroupId.clear();
        item.primaryGroupName.clear();
        item.primaryGroupColor.clear();

        if (!m_groupService || item.repoId.isEmpty())
        {
            return;
        }

        const auto groupsRes = m_groupService->getGroupsForRepository(
            repositories::bo::RepositoryId{item.repoId.toStdString()});
        if (!groupsRes || groupsRes->empty())
        {
            return;
        }

        item.groups.reserve(groupsRes->size());
        for (const auto& g : *groupsRes)
        {
            const auto col = g.resolvedColor();
            item.groups.push_back(TabGroupBadge{
                .id = QString::fromStdString(g.id.value()),
                .name = QString::fromStdString(g.name),
                .color = QString::fromUtf8(col.data(), static_cast<qsizetype>(col.size()))
            });
        }

        auto orderRank = [this](const QString& groupId) -> std::size_t
        {
            const auto it = std::ranges::find(m_preferredGroupOrder, groupId);
            return it != m_preferredGroupOrder.end()
                       ? static_cast<std::size_t>(std::distance(m_preferredGroupOrder.begin(), it))
                       : m_preferredGroupOrder.size();
        };

        std::ranges::stable_sort(item.groups, [&](const TabGroupBadge& a, const TabGroupBadge& b)
        {
            const auto rankA = orderRank(a.id);
            const auto rankB = orderRank(b.id);
            if (rankA != rankB)
            {
                return rankA < rankB;
            }
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });

        item.primaryGroupId = item.groups.front().id;
        item.primaryGroupName = item.groups.front().name;
        item.primaryGroupColor = item.groups.front().color;
    }

    void WorkspaceSessionViewModel::rebuildAllTabGroups()
    {
        for (auto& tab : m_tabs)
        {
            populateTabGroups(tab);
        }
    }

    void WorkspaceSessionViewModel::refreshTabGroups()
    {
        if (m_tabs.empty())
        {
            return;
        }
        rebuildAllTabGroups();

        if (m_sessionKind == QStringLiteral("group") && m_groupService && !m_preferredGroupOrder.empty())
        {
            const auto gRes = m_groupService->getGroup(
                groups::bo::GroupId{m_preferredGroupOrder.front().toStdString()});
            if (gRes && gRes->has_value())
            {
                const auto col = (**gRes).resolvedColor();
                m_currentGroupName = QString::fromStdString((**gRes).name);
                m_currentGroupColor = QString::fromUtf8(col.data(), static_cast<qsizetype>(col.size()));
                emit currentGroupNameChanged();
            }
        }
        else if (m_sessionKind == QStringLiteral("workspace") && !m_currentWorkspaceId.isEmpty())
        {
            const auto wsRes = m_workspaceService.getWorkspace(
                workspaces::bo::WorkspaceId{m_currentWorkspaceId.toStdString()});
            if (wsRes && wsRes->has_value())
            {
                const auto col = (**wsRes).resolvedColor();
                m_currentGroupName = QString::fromStdString((**wsRes).name);
                m_currentGroupColor = QString::fromUtf8(col.data(), static_cast<qsizetype>(col.size()));
                emit currentGroupNameChanged();
            }
        }

        emit tabsChanged();
    }

    QVariantList WorkspaceSessionViewModel::tabs() const
    {
        QVariantList list;
        list.reserve(static_cast<qsizetype>(m_tabs.size()));
        for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i)
        {
            list.append(buildTabVariantMap(m_tabs[static_cast<std::size_t>(i)], i));
        }
        return list;
    }

    void WorkspaceSessionViewModel::appendGroupMembership(QVariantMap& cluster, const QString& groupId) const
    {
        // Group size and the members not open in any tab (whatever cluster shows them), in the group's order
        int memberCount = 0;
        QVariantList missing;
        if (m_groupService && !groupId.isEmpty())
        {
            if (const auto groupRes = m_groupService->getGroup(groups::bo::GroupId{groupId.toStdString()});
                groupRes && groupRes->has_value())
            {
                for (const auto& repoId : (**groupRes).repositoryIds)
                {
                    auto repoRes = m_repoService.getRepository(repoId);
                    if (!repoRes || !repoRes->has_value())
                    {
                        continue; // no longer in the catalog
                    }
                    ++memberCount;
                    const QString id = QString::fromStdString(repoId.value());
                    if (std::ranges::any_of(m_tabs, [&id](const SessionTabItem& t) { return t.repoId == id; }))
                    {
                        continue;
                    }
                    QVariantMap m;
                    m[QStringLiteral("repoId")] = id;
                    m[QStringLiteral("name")] = QString::fromStdString((*repoRes)->displayName);
                    missing.append(m);
                }
            }
        }
        cluster[QStringLiteral("memberCount")] = memberCount;
        cluster[QStringLiteral("openMemberCount")] = memberCount - static_cast<int>(missing.size());
        cluster[QStringLiteral("missingMembers")] = missing;
    }

    QVariantList WorkspaceSessionViewModel::tabClusters() const
    {
        struct ClusterBucket
        {
            QString groupId;
            QString groupName;
            QString groupColor;
            bool isUngrouped = false;
            std::vector<int> tabIndices;
        };

        std::vector<ClusterBucket> buckets;
        std::unordered_map<std::string, std::size_t> keyToBucket;

        for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i)
        {
            const auto& tab = m_tabs[static_cast<std::size_t>(i)];
            const std::string key = tab.primaryGroupId.toStdString();
            if (const auto it = keyToBucket.find(key); it != keyToBucket.end())
            {
                buckets[it->second].tabIndices.push_back(i);
            }
            else
            {
                keyToBucket.emplace(key, buckets.size());
                buckets.push_back(ClusterBucket{
                    .groupId = tab.primaryGroupId,
                    .groupName = tab.primaryGroupName,
                    .groupColor = tab.primaryGroupColor,
                    .isUngrouped = tab.primaryGroupId.isEmpty(),
                    .tabIndices = {i}
                });
            }
        }

        auto clusterRank = [this](const ClusterBucket& b) -> std::size_t
        {
            if (b.isUngrouped)
            {
                return m_preferredGroupOrder.size() + 2;
            }
            const auto it = std::ranges::find(m_preferredGroupOrder, b.groupId);
            if (it != m_preferredGroupOrder.end())
            {
                return static_cast<std::size_t>(std::distance(m_preferredGroupOrder.begin(), it));
            }
            return m_preferredGroupOrder.size() + 1;
        };

        std::ranges::stable_sort(buckets, [&](const ClusterBucket& a, const ClusterBucket& b)
        {
            return clusterRank(a) < clusterRank(b);
        });

        QVariantList result;
        result.reserve(static_cast<qsizetype>(buckets.size()));
        for (const auto& bucket : buckets)
        {
            QVariantMap cMap;
            cMap[QStringLiteral("groupId")] = bucket.groupId;
            cMap[QStringLiteral("groupName")] = bucket.groupName;
            cMap[QStringLiteral("groupColor")] = bucket.groupColor;
            cMap[QStringLiteral("isUngrouped")] = bucket.isUngrouped;

            QVariantList cTabs;
            cTabs.reserve(static_cast<qsizetype>(bucket.tabIndices.size()));
            for (const int idx : bucket.tabIndices)
            {
                cTabs.append(buildTabVariantMap(m_tabs[static_cast<std::size_t>(idx)], idx));
            }
            cMap[QStringLiteral("tabs")] = cTabs;
            appendGroupMembership(cMap, bucket.groupId);
            result.append(cMap);
        }
        return result;
    }

    void WorkspaceSessionViewModel::setActiveTabIndex(int index)
    {
        if (m_tabs.empty())
        {
            m_activeTabIndex = -1;
            m_workingTree.refresh({});
            m_diffViewer.clear();
            m_commitDiffViewer.clear();
            m_branchManager.setRepositoryPath({});
            emit activeTabChanged();
            return;
        }

        int clamped = std::clamp(index, 0, static_cast<int>(m_tabs.size() - 1));
        if (m_activeTabIndex != clamped)
        {
            m_activeTabIndex = clamped;
            refreshActiveTab();
            emit activeTabChanged();
        }
    }

    void WorkspaceSessionViewModel::persistWorkspaceSession()
    {
        if (m_sessionKind != QStringLiteral("workspace") || m_currentWorkspaceId.isEmpty() || m_tabs.empty())
        {
            return;
        }
        // Badge refreshes emit tabsChanged too: write only when the workspace's tabs really changed
        QStringList stateParts{m_currentWorkspaceId, activeRepoId()};
        for (const auto& tab : m_tabs)
        {
            stateParts << tab.repoId;
        }
        const QString state = stateParts.join(QLatin1Char('|'));
        const auto pending = m_pendingDockLayouts.value(m_currentWorkspaceId, QJsonValue(QJsonValue::Undefined));
        if (state == m_lastSavedWorkspaceTabs && pending.isUndefined())
        {
            return;
        }

        const workspaces::bo::WorkspaceId wsId{m_currentWorkspaceId.toStdString()};
        auto sessionRes = m_workspaceService.loadOrCreateSession(wsId);
        if (!sessionRes)
        {
            // The stored session could not be read (busy database...): writing a fresh one would drop its
            // other state; the next save tries again
            return;
        }
        workspaces::bo::WorkspaceSession session = std::move(*sessionRes);

        session.workspaceId = wsId;
        session.openedRepositoryIds.clear();
        session.openedRepositoryIds.reserve(m_tabs.size());
        for (const auto& tab : m_tabs)
        {
            if (!tab.repoId.isEmpty())
            {
                session.openedRepositoryIds.emplace_back(tab.repoId.toStdString());
            }
        }

        const QString currentActiveId = activeRepoId();
        if (!currentActiveId.isEmpty())
        {
            session.activeRepositoryId = repositories::bo::RepositoryId{currentActiveId.toStdString()};
        }
        else
        {
            session.activeRepositoryId.reset();
        }

        // The members the workspace has now: when it is reopened, members added after this point open too
        QJsonObject custom = QJsonDocument::fromJson(QByteArray::fromStdString(session.customStateJson)).object();
        if (const auto membersRes = m_workspaceService.resolveWorkspaceRepositories(wsId); membersRes)
        {
            QJsonArray knownMembers;
            for (const auto& repo : *membersRes)
            {
                knownMembers.append(QString::fromStdString(repo.id.value()));
            }
            custom.insert(QStringLiteral("knownMemberIds"), knownMembers);
        }
        if (pending.isNull()) custom.remove(QStringLiteral("dockLayout"));
        else if (!pending.isUndefined()) custom.insert(QStringLiteral("dockLayout"), pending);
        session.customStateJson = QJsonDocument(custom).toJson(QJsonDocument::Compact).toStdString();

        session.updatedAtUnixEpochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();

        if (m_workspaceService.saveSession(session))
        {
            m_lastSavedWorkspaceTabs = state;
            m_pendingDockLayouts.remove(m_currentWorkspaceId);
        }
    }

    // A previous write can be retried after switching workspaces without changing that workspace's tabs.
    void WorkspaceSessionViewModel::persistPendingDockLayouts()
    {
        for (auto it = m_pendingDockLayouts.begin(); it != m_pendingDockLayouts.end();)
        {
            if (it.key() == m_currentWorkspaceId && !m_tabs.empty())
            {
                ++it; // the regular session write above handles the active workspace
                continue;
            }
            const auto saved = m_workspaceService.loadOrCreateSession(workspaces::bo::WorkspaceId{it.key().toStdString()});
            if (saved)
            {
                auto session = *saved;
                auto custom = QJsonDocument::fromJson(QByteArray::fromStdString(session.customStateJson)).object();
                if (it.value().isNull()) custom.remove(QStringLiteral("dockLayout"));
                else custom.insert(QStringLiteral("dockLayout"), it.value());
                session.customStateJson = QJsonDocument(custom).toJson(QJsonDocument::Compact).toStdString();
                session.updatedAtUnixEpochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                if (m_workspaceService.saveSession(session))
                {
                    it = m_pendingDockLayouts.erase(it);
                    continue;
                }
            }
            ++it;
        }
    }

    QString WorkspaceSessionViewModel::activeRepoId() const
    {
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
        {
            return m_tabs[static_cast<std::size_t>(m_activeTabIndex)].repoId;
        }
        return {};
    }

    QString WorkspaceSessionViewModel::activeRepoName() const
    {
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
        {
            return m_tabs[static_cast<std::size_t>(m_activeTabIndex)].name;
        }
        return {};
    }

    QString WorkspaceSessionViewModel::activeRepoPath() const
    {
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
        {
            return m_tabs[static_cast<std::size_t>(m_activeTabIndex)].path;
        }
        return {};
    }

    void WorkspaceSessionViewModel::addTabInternal(const QString& repoId,
                                                   const QString& name,
                                                   const QString& path)
    {
        QString resolvedName = name;
        QString resolvedPath = path;

        if (resolvedName.isEmpty() && !repoId.isEmpty())
        {
            auto repoRes = m_repoService.getRepository(repositories::bo::RepositoryId{repoId.toStdString()});
            if (repoRes && repoRes->has_value())
            {
                resolvedName = QString::fromStdString((*repoRes)->displayName);
                if (resolvedPath.isEmpty())
                {
                    resolvedPath = pathToQString((*repoRes)->localPath);
                }
            }
        }

        if (resolvedName.isEmpty() && !resolvedPath.isEmpty())
        {
            resolvedName =
                pathToQString(qStringToPath(resolvedPath).filename());
        }

        SessionTabItem newItem{
            .repoId = repoId,
            .name = resolvedName.isEmpty() ? QStringLiteral("Repository") : resolvedName,
            .path = resolvedPath,
            .isDirty = false,
            .branch = {}
        };
        populateTabGroups(newItem);
        m_tabs.push_back(std::move(newItem));
        if (!m_restoringSession) m_tabAddedSinceReveal = true;

        if (m_watcherService && !resolvedPath.isEmpty())
        {
            [[maybe_unused]] auto res = m_watcherService->startWatching(
                qStringToPath(resolvedPath));
        }
    }

    void WorkspaceSessionViewModel::openRepository(const QString& repoId,
                                                   const QString& name,
                                                   const QString& path)
    {
        // Check if repository is already open in an existing tab
        for (std::size_t i = 0; i < m_tabs.size(); ++i)
        {
            if (m_tabs[i].repoId == repoId || (!path.isEmpty() && m_tabs[i].path == path))
            {
                setActiveTabIndex(static_cast<int>(i));
                return;
            }
        }

        addTabInternal(repoId, name, path);
        emit tabsChanged();
        setActiveTabIndex(static_cast<int>(m_tabs.size() - 1));
        revealTerminalForNewTabs();
    }

    void WorkspaceSessionViewModel::revealTerminalForNewTabs()
    {
        if (!std::exchange(m_tabAddedSinceReveal, false)) return;
        if (m_terminalVm && m_settings && m_settings->terminalOpenOnRepositoryOpen())
        {
            m_terminalVm->setIsVisible(true);
        }
    }

    void WorkspaceSessionViewModel::releaseTabResources(const SessionTabItem& tab)
    {
        if (m_watcherService && !tab.path.isEmpty())
        {
            [[maybe_unused]] auto res = m_watcherService->stopWatching(qStringToPath(tab.path));
        }
        if (m_terminalVm)
        {
            m_terminalVm->closeRepositoryTerminals(tab.repoId, tab.path);
        }
    }

    void WorkspaceSessionViewModel::closeTab(int index)
    {
        if (index < 0 || index >= static_cast<int>(m_tabs.size()))
        {
            return;
        }
        rememberClosedTabs({m_tabs[static_cast<std::size_t>(index)].repoId});
        if (m_tabs.size() == 1)
        {
            // Last tab: full session reset (commit diff, stash, conflicts, rebase state, terminals)
            clearAllTabs();
            return;
        }

        releaseTabResources(m_tabs[static_cast<std::size_t>(index)]);
        m_tabs.erase(m_tabs.begin() + index);
        emit tabsChanged();

        if (index < m_activeTabIndex)
        {
            --m_activeTabIndex;
            emit activeTabChanged();
        }
        else if (m_activeTabIndex >= static_cast<int>(m_tabs.size()))
        {
            setActiveTabIndex(static_cast<int>(m_tabs.size() - 1));
        }
        else if (m_activeTabIndex == index)
        {
            refreshActiveTab();
            emit activeTabChanged();
        }
    }

    void WorkspaceSessionViewModel::closeTabsInGroup(const QString& groupId)
    {
        if (groupId.isEmpty())
        {
            return;
        }

        std::vector<int> closing;
        for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i)
        {
            if (m_tabs[static_cast<std::size_t>(i)].primaryGroupId == groupId)
            {
                closing.push_back(i);
            }
        }
        if (closing.empty())
        {
            return;
        }
        QStringList closedIds;
        for (const int i : closing)
        {
            closedIds << m_tabs[static_cast<std::size_t>(i)].repoId;
        }
        rememberClosedTabs(closedIds);
        if (closing.size() == m_tabs.size())
        {
            clearAllTabs();
            return;
        }

        const int oldActive = m_activeTabIndex;
        const bool activeClosed = std::ranges::find(closing, oldActive) != closing.end();
        const QString activeRepoId = (oldActive >= 0 && !activeClosed)
            ? m_tabs[static_cast<std::size_t>(oldActive)].repoId
            : QString();
        // Tabs before the old active one that survive: the closed active tab is replaced by its nearest neighbour
        const auto closedBeforeActive = std::ranges::count_if(closing, [oldActive](int i) { return i < oldActive; });

        for (auto it = closing.rbegin(); it != closing.rend(); ++it)
        {
            releaseTabResources(m_tabs[static_cast<std::size_t>(*it)]);
            m_tabs.erase(m_tabs.begin() + *it);
        }
        emit tabsChanged();

        if (activeClosed)
        {
            const int next = std::clamp(oldActive - static_cast<int>(closedBeforeActive),
                                        0, static_cast<int>(m_tabs.size()) - 1);
            m_activeTabIndex = -1; // force the refresh of the new active repository
            setActiveTabIndex(next);
            return;
        }

        for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i)
        {
            if (m_tabs[static_cast<std::size_t>(i)].repoId == activeRepoId)
            {
                m_activeTabIndex = i;
                break;
            }
        }
        emit activeTabChanged();
    }

    bool WorkspaceSessionViewModel::closeActiveGroupTabs()
    {
        if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size()))
        {
            return false;
        }
        const QString groupId = m_tabs[static_cast<std::size_t>(m_activeTabIndex)].primaryGroupId;
        if (groupId.isEmpty())
        {
            return false;
        }
        closeTabsInGroup(groupId);
        return true;
    }

    void WorkspaceSessionViewModel::closeAllTabs()
    {
        QStringList closedIds;
        for (const auto& tab : m_tabs)
        {
            closedIds << tab.repoId;
        }
        rememberClosedTabs(closedIds);
        clearAllTabs();
    }

    void WorkspaceSessionViewModel::rememberClosedTabs(const QStringList& repoIds)
    {
        QStringList ids;
        for (const auto& id : repoIds)
        {
            if (!id.isEmpty() && !ids.contains(id))
            {
                ids << id;
            }
        }
        if (ids.isEmpty())
        {
            return;
        }
        constexpr std::size_t kMaxClosedEntries = 20;
        m_closedTabs.push_back(std::move(ids));
        if (m_closedTabs.size() > kMaxClosedEntries)
        {
            m_closedTabs.erase(m_closedTabs.begin());
        }
        emit closedTabsChanged();
    }

    bool WorkspaceSessionViewModel::reopenClosedTabs()
    {
        // Skip entries whose repositories are all open again (or no longer registered)
        while (!m_closedTabs.empty())
        {
            const QStringList ids = m_closedTabs.back();
            m_closedTabs.pop_back();
            const auto tabCountBefore = m_tabs.size();
            openRepositories(ids);
            if (m_tabs.size() != tabCountBefore)
            {
                emit closedTabsChanged();
                return true;
            }
        }
        emit closedTabsChanged();
        return false;
    }

    std::vector<int> WorkspaceSessionViewModel::visualTabOrder() const
    {
        std::vector<int> order;
        order.reserve(m_tabs.size());
        for (const auto& cluster : tabClusters())
        {
            for (const auto& tab : cluster.toMap().value(QStringLiteral("tabs")).toList())
            {
                order.push_back(tab.toMap().value(QStringLiteral("tabIndex")).toInt());
            }
        }
        return order;
    }

    void WorkspaceSessionViewModel::activateAdjacentTab(const int step)
    {
        const auto order = visualTabOrder();
        if (order.size() < 2 || step == 0)
        {
            return;
        }
        const auto it = std::ranges::find(order, m_activeTabIndex);
        const int current = it != order.end() ? static_cast<int>(std::distance(order.begin(), it)) : 0;
        const int count = static_cast<int>(order.size());
        const int next = ((current + step) % count + count) % count;
        setActiveTabIndex(order[static_cast<std::size_t>(next)]);
    }

    bool WorkspaceSessionViewModel::activateTabAtPosition(const int position)
    {
        const auto order = visualTabOrder();
        if (order.empty())
        {
            return false;
        }
        const int index = position < 0 ? static_cast<int>(order.size()) - 1 : position;
        if (index >= static_cast<int>(order.size()))
        {
            return false;
        }
        setActiveTabIndex(order[static_cast<std::size_t>(index)]);
        return true;
    }

    void WorkspaceSessionViewModel::setSettingsViewModel(SettingsViewModel* settings)
    {
        if (m_settings == settings) return;
        if (m_settings) disconnect(m_settings, nullptr, this, nullptr);
        m_settings = settings;
        if (m_settings)
        {
            connect(m_settings, &SettingsViewModel::multiDigitTabNumbersChanged, this, [this](bool)
            {
                m_tabNumberTimer.stop();
                m_pendingTabDigit = 0;
                emit tabNumberModeChanged();
            });
            m_diffViewer.setMaxDiffLines(m_settings->diffMaxLines());
            m_commitDiffViewer.setMaxDiffLines(m_settings->diffMaxLines());
            connect(m_settings, &SettingsViewModel::diffMaxLinesChanged, this, [this](int lines)
            {
                m_diffViewer.setMaxDiffLines(lines);
                m_commitDiffViewer.setMaxDiffLines(lines);
            });

            // Diff defaults: applied now and whenever the user changes them in the settings.
            const auto applyDiffDefaults = [this](auto&& apply)
            {
                apply(m_diffViewer);
                apply(m_commitDiffViewer);
            };
            const auto applyContext = [this, applyDiffDefaults]()
            {
                applyDiffDefaults([lines = m_settings->diffDefaultContextLines()](DiffViewModel& vm)
                {
                    vm.setDefaultContextLines(lines);
                });
            };
            const auto applyViewMode = [this, applyDiffDefaults]()
            {
                applyDiffDefaults([mode = m_settings->diffDefaultViewMode()](DiffViewModel& vm)
                {
                    vm.setDefaultViewMode(mode);
                });
            };
            const auto applyWrap = [this, applyDiffDefaults]()
            {
                applyDiffDefaults([code = m_settings->diffWrapCode(), md = m_settings->diffWrapMarkdown()](DiffViewModel& vm)
                {
                    vm.setDefaultWrap(code, md);
                });
            };
            const auto applyMarkdownPreview = [this, applyDiffDefaults]()
            {
                applyDiffDefaults([on = m_settings->diffMarkdownPreview()](DiffViewModel& vm)
                {
                    vm.setDefaultMarkdownRendered(on);
                });
            };
            const auto applySvgPreview = [this, applyDiffDefaults]()
            {
                applyDiffDefaults([on = m_settings->diffSvgPreview()](DiffViewModel& vm)
                {
                    vm.setDefaultRichPreviewRendered(on);
                });
            };
            applyContext();
            applyViewMode();
            applyWrap();
            applyMarkdownPreview();
            applySvgPreview();
            connect(m_settings, &SettingsViewModel::diffDefaultContextLinesChanged, this, applyContext);
            connect(m_settings, &SettingsViewModel::diffDefaultViewModeChanged, this, applyViewMode);
            connect(m_settings, &SettingsViewModel::diffWrapCodeChanged, this, applyWrap);
            connect(m_settings, &SettingsViewModel::diffWrapMarkdownChanged, this, applyWrap);
            connect(m_settings, &SettingsViewModel::diffMarkdownPreviewChanged, this, applyMarkdownPreview);
            connect(m_settings, &SettingsViewModel::diffSvgPreviewChanged, this, applySvgPreview);
            AuthorAvatarHelper::setOnlineAvatarsEnabled(m_settings->onlineAvatarLookup());
            m_branchManager.commitHistory()->setOnlineAvatarLookup(m_settings->onlineAvatarLookup());
            connect(m_settings, &SettingsViewModel::onlineAvatarLookupChanged, this, [this](const bool on)
            {
                AuthorAvatarHelper::setOnlineAvatarsEnabled(on);
                m_branchManager.commitHistory()->setOnlineAvatarLookup(on);
            });
        }
        emit tabNumberModeChanged();
    }

    bool WorkspaceSessionViewModel::multiDigitTabNumbers() const
    {
        return m_settings && m_settings->multiDigitTabNumbers();
    }

    void WorkspaceSessionViewModel::typeTabNumberDigit(const int digit)
    {
        if (digit < 0 || digit > 9)
        {
            return;
        }
        if (!multiDigitTabNumbers())
        {
            if (digit == 9)
            {
                activateTabAtPosition(-1);
            }
            else if (digit > 0)
            {
                activateTabAtPosition(digit - 1);
            }
            return;
        }

        const int tabCount = static_cast<int>(m_tabs.size());
        if (m_pendingTabDigit > 0)
        {
            // Second digit: the two-digit position
            const int number = m_pendingTabDigit * 10 + digit;
            m_tabNumberTimer.stop();
            m_pendingTabDigit = 0;
            if (number <= tabCount)
            {
                activateTabAtPosition(number - 1);
            }
            return;
        }
        if (digit == 0)
        {
            return; // no tab 0
        }
        if (digit * 10 <= tabCount)
        {
            // Could be the first digit of a two-digit number (e.g. 1 with 12 tabs): wait for the second one
            m_pendingTabDigit = digit;
            m_tabNumberTimer.start(m_settings->tabNumberDelayMs());
            return;
        }
        activateTabAtPosition(digit - 1);
    }

    void WorkspaceSessionViewModel::openMissingGroupMembers(const QString& groupId)
    {
        if (!m_groupService || groupId.isEmpty())
        {
            return;
        }
        const auto groupRes = m_groupService->getGroup(groups::bo::GroupId{groupId.toStdString()});
        if (!groupRes || !groupRes->has_value())
        {
            return;
        }
        QStringList missing;
        for (const auto& repoId : (**groupRes).repositoryIds)
        {
            const QString id = QString::fromStdString(repoId.value());
            const bool open = std::ranges::any_of(m_tabs, [&id](const SessionTabItem& t) { return t.repoId == id; });
            if (!open)
            {
                missing << id;
            }
        }
        openRepositories(missing);
    }

    void WorkspaceSessionViewModel::openGroupMember(const QString& repoId)
    {
        if (!repoId.isEmpty())
        {
            openRepositories({repoId});
        }
    }

    void WorkspaceSessionViewModel::clearAllTabs()
    {
        // A tab change still waiting to be saved belongs to the session being replaced (e.g. the workspace
        // left for another one): save it while the session still describes it.
        if (m_sessionSaveTimer.isActive())
        {
            flushSessionState();
        }
        if (m_watcherService)
        {
            for (const auto& tab : m_tabs)
            {
                if (!tab.path.isEmpty())
                {
                    [[maybe_unused]] auto res = m_watcherService->stopWatching(
                        qStringToPath(tab.path));
                }
            }
        }

        m_tabs.clear();
        const bool leftWorkspace = !m_currentWorkspaceId.isEmpty();
        m_currentWorkspaceId.clear();
        if (leftWorkspace) m_dockLayout.setWorkspace({}, {});
        m_preferredGroupOrder.clear();
        m_activeTabIndex = -1;
        if (!m_currentGroupName.isEmpty() || !m_currentGroupColor.isEmpty() || m_sessionKind != QStringLiteral("single"))
        {
            m_currentGroupName.clear();
            m_currentGroupColor.clear();
            m_sessionKind = QStringLiteral("single");
            emit currentGroupNameChanged();
        }
        m_workingTree.refresh({});
        m_diffViewer.clear();
        m_commitDiffViewer.clear();
        m_branchManager.setRepositoryPath({});
        m_stashManager.setRepoPath({});
        m_conflictResolver.setRepoPath({});
        if (m_terminalVm)
        {
            m_terminalVm->closeAllTerminals();
        }
        m_isRebaseInProgress = false;
        emit rebaseStatusChanged();
        emit tabsChanged();
        emit activeTabChanged();
    }
} // namespace gf::desktop
