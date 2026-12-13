#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"
#include "desktop/services/qt_path.hpp"


class MockFsWatcherPort final : public gf::git::ports::IFsWatcherPort
{
public:
    std::set<std::filesystem::path> watchedPaths;
    gf::git::ports::FsRawEventCallback eventCb;

    std::expected<void, gf::git::ports::FsWatcherError> watchRepository(const std::filesystem::path& repoPath) override
    {
        watchedPaths.insert(repoPath);
        return {};
    }

    std::expected<void, gf::git::ports::FsWatcherError>
    unwatchRepository(const std::filesystem::path& repoPath) override
    {
        watchedPaths.erase(repoPath);
        return {};
    }

    bool isWatching(const std::filesystem::path& repoPath) const override
    {
        return watchedPaths.contains(repoPath);
    }

    void setEventCallback(gf::git::ports::FsRawEventCallback cb) override
    {
        eventCb = std::move(cb);
    }
};


TEST_CASE (
"WorkspaceSessionViewModel multi-tab orchestration"
,
"[viewmodel][session][tabs]"
)
 {
    ensureQtApp();

    TestContext ctx;
    auto r1Res = ctx.repoService->registerRepository({
        .localPath = ctx.repoAPath,
        .displayName = "Repo 1"
    });
    REQUIRE(r1Res.has_value());

    auto r2Res = ctx.repoService->registerRepository({
        .localPath = ctx.repoBPath,
        .displayName = "Repo 2"
    });
    REQUIRE(r2Res.has_value());

    MockFullGitOps mockOps;
    gf::git::bl::GitWorkingTreeService statusService(mockOps);
    gf::git::bl::GitStagingService stagingService(mockOps);
    gf::git::bl::GitDiffService diffService(mockOps);
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    gf::git::bl::GitStashService stashService(mockOps);
    gf::git::bl::GitRebaseService rebaseService(mockOps);
    gf::git::bl::GitConflictService conflictService(mockOps);

    WorkspaceSessionViewModel sessionVm(
        *ctx.repoService,
        *ctx.workspaceService,
        statusService,
        stagingService,
        diffService,
        branchService,
        historyService,
        remoteMergeService,
        stashService,
        rebaseService,
        conflictService
    );

    CHECK_FALSE(sessionVm.hasOpenTabs());
    CHECK(sessionVm.activeTabIndex() == -1);

    QSignalSpy tabsSpy(&sessionVm, &WorkspaceSessionViewModel::tabsChanged);
    QSignalSpy activeSpy(&sessionVm, &WorkspaceSessionViewModel::activeTabChanged);

    // Open Repo 1
    sessionVm.openRepository(QString::fromStdString(r1Res->id.value()), "Repo 1", QString::fromStdString(ctx.repoAPath.string()));
    CHECK(sessionVm.hasOpenTabs());
    CHECK(sessionVm.tabs().size() == 1);
    CHECK(sessionVm.activeTabIndex() == 0);
    CHECK(sessionVm.activeRepoName().toStdString() == "Repo 1");
    CHECK(sessionVm.activeRepoPath().toStdString() == ctx.repoAPath.string());

    // Open Repo 2
    sessionVm.openRepository(QString::fromStdString(r2Res->id.value()), "Repo 2", QString::fromStdString(ctx.repoBPath.string()));
    CHECK(sessionVm.tabs().size() == 2);
    CHECK(sessionVm.activeTabIndex() == 1);
    CHECK(sessionVm.activeRepoName().toStdString() == "Repo 2");

    // Re-opening Repo 1 switches to existing tab
    sessionVm.openRepository(QString::fromStdString(r1Res->id.value()), "Repo 1", QString::fromStdString(ctx.repoAPath.string()));
    CHECK(sessionVm.tabs().size() == 2);
    CHECK(sessionVm.activeTabIndex() == 0);

    // Close active tab
    sessionVm.closeTab(0);
    CHECK(sessionVm.tabs().size() == 1);
    CHECK(sessionVm.activeTabIndex() == 0);
    CHECK(sessionVm.activeRepoName().toStdString() == "Repo 2");

    // Close last tab
    sessionVm.closeTab(0);
    CHECK_FALSE(sessionVm.hasOpenTabs());
    CHECK(sessionVm.activeTabIndex() == -1);

    // Test openGroup orchestration: opens all repos in group, sets currentGroupName
    QSignalSpy groupNameSpy(&sessionVm, &WorkspaceSessionViewModel::currentGroupNameChanged);
    sessionVm.openGroup("Core Microservices", {
        QString::fromStdString(r1Res->id.value()),
        QString::fromStdString(r2Res->id.value())
    });

    CHECK(sessionVm.currentGroupName() == "Core Microservices");
    CHECK(groupNameSpy.count() >= 1);
    CHECK(sessionVm.tabs().size() == 2);
    CHECK(sessionVm.hasOpenTabs());

    // Closing all tabs clears group name
    sessionVm.closeAllTabs();
    CHECK_FALSE(sessionVm.hasOpenTabs());
    CHECK(sessionVm.currentGroupName().isEmpty());

    // Test openWorkspace orchestration: closes previous tabs, sets workspace name, batch opens repos, activates tab 0
    auto wsRes = ctx.workspaceService->createWorkspace("Production Team", {}, {r1Res->id, r2Res->id});
    REQUIRE(wsRes.has_value());

    sessionVm.openWorkspace(QString::fromStdString(wsRes->id.value()));
    CHECK(sessionVm.currentGroupName() == "Production Team");
    CHECK(sessionVm.tabs().size() == 2);
    CHECK(sessionVm.hasOpenTabs());
    CHECK(sessionVm.activeTabIndex() == 0);
    CHECK(sessionVm.activeRepoName().toStdString() == "Repo 1");

    sessionVm.closeAllTabs();
    CHECK_FALSE(sessionVm.hasOpenTabs());
}

TEST_CASE (
"WorkspaceSessionViewModel Rebase operations and state tracking"
,
"[viewmodel][session][rebase]"
)
 {
    ensureQtApp();

    TestContext ctx;
    auto r1Res = ctx.repoService->registerRepository({
        .localPath = ctx.repoAPath,
        .displayName = "Repo Rebase"
    });
    REQUIRE(r1Res.has_value());

    MockFullGitOps mockOps;
    gf::git::bl::GitWorkingTreeService statusService(mockOps);
    gf::git::bl::GitStagingService stagingService(mockOps);
    gf::git::bl::GitDiffService diffService(mockOps);
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    gf::git::bl::GitStashService stashService(mockOps);
    gf::git::bl::GitRebaseService rebaseService(mockOps);
    gf::git::bl::GitConflictService conflictService(mockOps);

    WorkspaceSessionViewModel sessionVm(
        *ctx.repoService,
        *ctx.workspaceService,
        statusService,
        stagingService,
        diffService,
        branchService,
        historyService,
        remoteMergeService,
        stashService,
        rebaseService,
        conflictService
    );

    sessionVm.openRepository(QString::fromStdString(r1Res->id.value()), "Repo Rebase", QString::fromStdString(ctx.repoAPath.string()));
    CHECK(sessionVm.hasOpenTabs());

    CHECK_FALSE(sessionVm.isRebaseInProgress());

    // Start rebase
    QSignalSpy rebaseSucceededSpy(&sessionVm, &WorkspaceSessionViewModel::rebaseSucceeded);
    bool rebaseStarted = sessionVm.startRebase("main");
    CHECK(rebaseStarted);
    REQUIRE(sessionVm.waitForIdle());
    CHECK(mockOps.startRebaseCalled);
    CHECK(rebaseSucceededSpy.count() == 1);

    // Continue rebase
    bool cont = sessionVm.continueRebase();
    CHECK(cont);
    REQUIRE(sessionVm.waitForIdle());
    CHECK(mockOps.continueRebaseCalled);

    // Skip rebase
    bool skipped = sessionVm.skipRebase();
    CHECK(skipped);
    REQUIRE(sessionVm.waitForIdle());
    CHECK(mockOps.skipRebaseCalled);

    // Abort rebase
    bool aborted = sessionVm.abortRebase();
    CHECK(aborted);
    REQUIRE(sessionVm.waitForIdle());
    CHECK(mockOps.abortRebaseCalled);

    // A failing step is reported (it used to be swallowed)
    mockOps.rebaseError = gf::git::ports::GitOpsError{
        .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed, .exitCode = 128,
        .message = "fatal: invalid upstream 'nope'", .command = "git rebase"};
    QSignalSpy rebaseFailedSpy(&sessionVm, &WorkspaceSessionViewModel::rebaseFailed);
    const auto succeededBefore = rebaseSucceededSpy.count();
    CHECK(sessionVm.startRebase("nope"));
    REQUIRE(sessionVm.waitForIdle());
    REQUIRE(rebaseFailedSpy.count() == 1);
    CHECK(rebaseFailedSpy.at(0).at(0).toString().contains(QStringLiteral("invalid upstream")));
    CHECK(rebaseSucceededSpy.count() == succeededBefore);

    // Sub-viewmodels accessors
    CHECK(sessionVm.stashManager() != nullptr);
    CHECK(sessionVm.conflictResolver() != nullptr);
    CHECK(sessionVm.workingTree() != nullptr);
}

TEST_CASE (
"WorkspaceSessionViewModel - Watcher Integration & Auto-Refresh"
,
"[desktop][viewmodels][watcher]"
)
 {
    TestContext ctx;
    auto r1Res = ctx.repoService->registerRepository({
        .localPath = ctx.repoAPath,
        .displayName = "Repo Auto-Refresh"
    });
    REQUIRE(r1Res.has_value());

    MockFullGitOps mockOps;
    gf::git::bl::GitWorkingTreeService statusService(mockOps);
    gf::git::bl::GitStagingService stagingService(mockOps);
    gf::git::bl::GitDiffService diffService(mockOps);
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    gf::git::bl::GitStashService stashService(mockOps);
    gf::git::bl::GitRebaseService rebaseService(mockOps);
    gf::git::bl::GitConflictService conflictService(mockOps);

    MockFsWatcherPort watcherPort;
    gf::git::bl::GitRepositoryWatcherService watcherService(watcherPort);

    WorkspaceSessionViewModel sessionVm(
        *ctx.repoService,
        *ctx.workspaceService,
        statusService,
        stagingService,
        diffService,
        branchService,
        historyService,
        remoteMergeService,
        stashService,
        rebaseService,
        conflictService,
        &watcherService
    );

    // Opening repository starts watching
    sessionVm.openRepository(QString::fromStdString(r1Res->id.value()), "Repo Auto-Refresh", QString::fromStdString(ctx.repoAPath.string()));
    CHECK(sessionVm.hasOpenTabs());
    CHECK(watcherPort.isWatching(ctx.repoAPath));

    QSignalSpy filesChangedSpy(&sessionVm, &WorkspaceSessionViewModel::repositoryFilesChanged);

    // Simulate an event arriving from file system
    gf::git::bo::FsRawEvent event{
        .repositoryPath = ctx.repoAPath,
        .changedPath = ctx.repoAPath / ".git" / "HEAD",
        .changeType = gf::git::bo::FsChangeType::Modified
    };
    watcherService.onRawEvent(event);
    watcherService.flushAll();

    // Process queued Qt events (QMetaObject::invokeMethod), then the asynchronous status read
    QCoreApplication::processEvents();
    REQUIRE(sessionVm.workingTree()->waitForIdle());

    CHECK(mockOps.getStatusCalled);
    // Only .git changed: the working tree files did not.
    CHECK(filesChangedSpy.count() == 0);

    // A working tree file changes: the repository and the file are reported.
    watcherService.onRawEvent(gf::git::bo::FsRawEvent{
        .repositoryPath = ctx.repoAPath,
        .changedPath = ctx.repoAPath / "src" / "main.cpp",
        .changeType = gf::git::bo::FsChangeType::Modified
    });
    watcherService.flushAll();
    QCoreApplication::processEvents();
    REQUIRE(sessionVm.workingTree()->waitForIdle());
    REQUIRE(filesChangedSpy.count() == 1);
    CHECK(filesChangedSpy.at(0).at(0).toString() == pathToQString(ctx.repoAPath));
    CHECK(filesChangedSpy.at(0).at(1).toStringList() == QStringList{pathToQString(ctx.repoAPath / "src" / "main.cpp")});

    // Test checkWorkingTreeUpdates
    mockOps.getStatusCalled = false;
    sessionVm.checkWorkingTreeUpdates();
    REQUIRE(sessionVm.workingTree()->waitForIdle());
    CHECK(mockOps.getStatusCalled);

    // Closing repository tab stops watching
    sessionVm.closeTab(0);
    CHECK_FALSE(watcherPort.isWatching(ctx.repoAPath));
}

TEST_CASE("WorkspaceSessionViewModel clusters tabs by group and exposes multi-group badges", "[viewmodel][tabs][groups]")
{
    ensureQtApp();

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-tab-groups-vm-test";
    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
    const auto repoApiDir = baseDir / "api";
    const auto repoSharedDir = baseDir / "shared-core";
    const auto repoPosDir = baseDir / "pos-ui";
    const auto repoSoloDir = baseDir / "solo-tools";
    for (const auto& dir : {repoApiDir, repoSharedDir, repoPosDir, repoSoloDir})
    {
        std::filesystem::create_directories(dir / ".git");
    }

    auto& repoService = bootstrap.repositoryService();
    auto& groupService = bootstrap.groupService();
    auto& wsService = bootstrap.workspaceService();
    auto& homeVm = bootstrap.homeHubViewModel();
    auto& sessionVm = bootstrap.workspaceSessionViewModel();

    const auto rApi = repoService.registerRepository({.localPath = repoApiDir, .displayName = "api"}).value();
    const auto rShared = repoService.registerRepository({.localPath = repoSharedDir, .displayName = "shared-core"}).value();
    const auto rPos = repoService.registerRepository({.localPath = repoPosDir, .displayName = "pos-ui"}).value();
    const auto rSolo = repoService.registerRepository({.localPath = repoSoloDir, .displayName = "solo-tools"}).value();

    REQUIRE(homeVm.createGroup(QStringLiteral("Backend"),
                               {QString::fromStdString(rApi.id.value()), QString::fromStdString(rShared.id.value())},
                               QStringLiteral("#38BDF8")));
    REQUIRE(homeVm.createGroup(QStringLiteral("POS"),
                               {QString::fromStdString(rShared.id.value()), QString::fromStdString(rPos.id.value())},
                               QStringLiteral("#34D399")));

    const auto allGroups = groupService.getAllGroups().value();
    REQUIRE(allGroups.size() == 2);
    const auto grpBackend = allGroups[0].name == "Backend" ? allGroups[0] : allGroups[1];
    const auto grpPos = allGroups[0].name == "POS" ? allGroups[0] : allGroups[1];

    // GroupListModel exposes custom groupColor role
    const auto* groupModel = homeVm.groupModel();
    REQUIRE(groupModel->rowCount() == 2);
    const auto backendItem = groupModel->findById(QString::fromStdString(grpBackend.id.value()));
    REQUIRE(backendItem.has_value());
    CHECK(backendItem->color == QStringLiteral("#38BDF8"));

    // Create workspace with Backend, POS, and direct ungrouped repo solo-tools
    const auto ws = wsService.createWorkspace("Workstation",
                                              {grpBackend.id, grpPos.id},
                                              {rSolo.id}).value();

    // WorkspaceListModel exposes groupColors matching each group's resolved color
    // and per-repository group colors/names for repos inside the workspace
    homeVm.refreshAll();
    const auto wsItem = homeVm.workspaceModel()->findById(QString::fromStdString(ws.id.value()));
    REQUIRE(wsItem.has_value());
    REQUIRE(wsItem->groupColors.size() == 2);
    CHECK(wsItem->groupColors[0] == QStringLiteral("#38BDF8"));
    CHECK(wsItem->groupColors[1] == QStringLiteral("#34D399"));
    REQUIRE(wsItem->repositoryNames == QStringList({QStringLiteral("api"),
                                                    QStringLiteral("shared-core"),
                                                    QStringLiteral("pos-ui"),
                                                    QStringLiteral("solo-tools")}));
    REQUIRE(wsItem->repositoryGroupColors.size() == 4);
    CHECK(wsItem->repositoryGroupColors[0].toStringList() == QStringList({QStringLiteral("#38BDF8")}));
    CHECK(wsItem->repositoryGroupColors[1].toStringList() == QStringList({QStringLiteral("#38BDF8"), QStringLiteral("#34D399")}));
    CHECK(wsItem->repositoryGroupColors[2].toStringList() == QStringList({QStringLiteral("#34D399")}));
    CHECK(wsItem->repositoryGroupColors[3].toStringList().isEmpty());
    REQUIRE(wsItem->repositoryGroupNames.size() == 4);
    CHECK(wsItem->repositoryGroupNames[0].toStringList() == QStringList({QStringLiteral("Backend")}));
    CHECK(wsItem->repositoryGroupNames[1].toStringList() == QStringList({QStringLiteral("Backend"), QStringLiteral("POS")}));
    CHECK(wsItem->repositoryGroupNames[2].toStringList() == QStringList({QStringLiteral("POS")}));
    CHECK(wsItem->repositoryGroupNames[3].toStringList().isEmpty());

    const QModelIndex wsIdx = homeVm.workspaceModel()->index(0, 0);
    CHECK(homeVm.workspaceModel()->data(wsIdx, WorkspaceListModel::RepositoryGroupColorsRole).toList().size() == 4);
    CHECK(homeVm.workspaceModel()->data(wsIdx, WorkspaceListModel::RepositoryGroupNamesRole).toList().size() == 4);

    sessionVm.openWorkspace(QString::fromStdString(ws.id.value()));
    CHECK(sessionVm.sessionKind() == QStringLiteral("workspace"));
    CHECK(sessionVm.tabs().size() == 4);

    // Clusters: [Backend (api, shared-core)], [POS (pos-ui)], [Ungrouped (solo-tools)]
    const auto clusters = sessionVm.tabClusters();
    REQUIRE(clusters.size() == 3);

    const auto c0 = clusters[0].toMap();
    CHECK(c0.value("groupName").toString() == QStringLiteral("Backend"));
    CHECK(c0.value("groupColor").toString() == QStringLiteral("#38BDF8"));
    CHECK_FALSE(c0.value("isUngrouped").toBool());
    const auto c0Tabs = c0.value("tabs").toList();
    REQUIRE(c0Tabs.size() == 2);
    CHECK(c0Tabs[0].toMap().value("name").toString() == QStringLiteral("api"));

    // Shared repo sits in first opened group (Backend) and exposes BOTH groups for stacked dots + hover highlight
    const auto sharedTab = c0Tabs[1].toMap();
    CHECK(sharedTab.value("name").toString() == QStringLiteral("shared-core"));
    CHECK(sharedTab.value("primaryGroupName").toString() == QStringLiteral("Backend"));
    const auto sharedGroups = sharedTab.value("groups").toList();
    REQUIRE(sharedGroups.size() == 2);
    CHECK(sharedGroups[0].toMap().value("name").toString() == QStringLiteral("Backend"));
    CHECK(sharedGroups[0].toMap().value("color").toString() == QStringLiteral("#38BDF8"));
    CHECK(sharedGroups[1].toMap().value("name").toString() == QStringLiteral("POS"));
    CHECK(sharedGroups[1].toMap().value("color").toString() == QStringLiteral("#34D399"));

    const auto c1 = clusters[1].toMap();
    CHECK(c1.value("groupName").toString() == QStringLiteral("POS"));
    CHECK(c1.value("groupColor").toString() == QStringLiteral("#34D399"));
    REQUIRE(c1.value("tabs").toList().size() == 1);
    CHECK(c1.value("tabs").toList()[0].toMap().value("name").toString() == QStringLiteral("pos-ui"));

    const auto c2 = clusters[2].toMap();
    CHECK(c2.value("isUngrouped").toBool());
    REQUIRE(c2.value("tabs").toList().size() == 1);
    CHECK(c2.value("tabs").toList()[0].toMap().value("name").toString() == QStringLiteral("solo-tools"));

    // Updating a group color via HomeHubViewModel refreshes open tabs and workspace repo colors automatically
    REQUIRE(homeVm.updateGroupColor(QString::fromStdString(grpPos.id.value()), QStringLiteral("#FB7185")));
    const auto updatedWsItem = homeVm.workspaceModel()->findById(QString::fromStdString(ws.id.value()));
    REQUIRE(updatedWsItem.has_value());
    REQUIRE(updatedWsItem->repositoryGroupColors.size() == 4);
    CHECK(updatedWsItem->repositoryGroupColors[1].toStringList() == QStringList({QStringLiteral("#38BDF8"), QStringLiteral("#FB7185")}));
    CHECK(updatedWsItem->repositoryGroupColors[2].toStringList() == QStringList({QStringLiteral("#FB7185")}));
    const auto updatedClusters = sessionVm.tabClusters();
    REQUIRE(updatedClusters.size() == 3);
    CHECK(updatedClusters[1].toMap().value("groupColor").toString() == QStringLiteral("#FB7185"));
    const auto updatedSharedGroups = updatedClusters[0].toMap().value("tabs").toList()[1].toMap().value("groups").toList();
    REQUIRE(updatedSharedGroups.size() == 2);
    CHECK(updatedSharedGroups[1].toMap().value("color").toString() == QStringLiteral("#FB7185"));

    // Switching active tab inside workspace persists across close + reopen (and across other sessions)
    CHECK(sessionVm.activeTabIndex() == 0);
    sessionVm.setActiveTabIndex(2);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("pos-ui"));
    sessionVm.closeAllTabs();

    // Opening a single repository must not overwrite the workspace's last active repository
    sessionVm.openRepository(QString::fromStdString(rApi.id.value()),
                             QString::fromStdString(rApi.displayName),
                             QString::fromStdString(rApi.localPath.string()));
    CHECK(sessionVm.activeRepoName() == QStringLiteral("api"));

    sessionVm.openWorkspace(QString::fromStdString(ws.id.value()));
    CHECK(sessionVm.tabs().size() == 4);
    CHECK(sessionVm.activeTabIndex() == 2);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("pos-ui"));

    // Switching to the direct repo, closing an earlier tab, closing all, and reopening restores solo-tools.
    // The workspace comes back as it was left: the closed tab (api) stays closed.
    sessionVm.setActiveTabIndex(3);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));
    sessionVm.closeTab(0);
    CHECK(sessionVm.tabs().size() == 3);
    CHECK(sessionVm.activeTabIndex() == 2);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));
    sessionVm.closeAllTabs();

    sessionVm.openWorkspace(QString::fromStdString(ws.id.value()));
    CHECK(sessionVm.tabs().size() == 3);
    CHECK(sessionVm.activeTabIndex() == 2);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));

    // Brought back from its group menu, it is part of the workspace's tabs again, in the workspace's order
    sessionVm.openMissingGroupMembers(QString::fromStdString(grpBackend.id.value()));
    CHECK(sessionVm.tabs().size() == 4);
    sessionVm.setActiveTabIndex(2); // solo-tools (api was appended)
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));
    sessionVm.closeAllTabs();

    sessionVm.openWorkspace(QString::fromStdString(ws.id.value()));
    CHECK(sessionVm.tabs().size() == 4);
    CHECK(sessionVm.activeTabIndex() == 3);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));

    // Renaming and updating workspace color via HomeHubViewModel refreshes WorkspaceListModel and active session badge
    REQUIRE(homeVm.renameWorkspace(QString::fromStdString(ws.id.value()), QStringLiteral("Main Workstation")));
    REQUIRE(homeVm.updateWorkspaceColor(QString::fromStdString(ws.id.value()), QStringLiteral("#FBBF24")));
    const auto renamedWsItem = homeVm.workspaceModel()->findById(QString::fromStdString(ws.id.value()));
    REQUIRE(renamedWsItem.has_value());
    CHECK(renamedWsItem->name == QStringLiteral("Main Workstation"));
    CHECK(renamedWsItem->color == QStringLiteral("#FBBF24"));
    const QModelIndex renamedWsIdx = homeVm.workspaceModel()->index(0, 0);
    CHECK(homeVm.workspaceModel()->data(renamedWsIdx, WorkspaceListModel::ColorRole).toString() == QStringLiteral("#FBBF24"));
    CHECK(sessionVm.currentGroupName() == QStringLiteral("Main Workstation"));
    CHECK(sessionVm.currentGroupColor() == QStringLiteral("#FBBF24"));

    // Closing the active group: no-op on an ungrouped tab
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));
    CHECK_FALSE(sessionVm.closeActiveGroupTabs());
    CHECK(sessionVm.tabs().size() == 4);

    // Closing the Backend cluster (api + shared-core) while shared-core is active moves to the nearest survivor
    sessionVm.setActiveTabIndex(1);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("shared-core"));
    CHECK(sessionVm.closeActiveGroupTabs());
    REQUIRE(sessionVm.tabs().size() == 2);
    CHECK(sessionVm.activeTabIndex() == 0);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("pos-ui"));
    CHECK(sessionVm.tabClusters().size() == 2);

    // Closing a group that does not hold the active tab keeps the active repository
    sessionVm.setActiveTabIndex(1);
    sessionVm.closeTabsInGroup(QString::fromStdString(grpPos.id.value()));
    REQUIRE(sessionVm.tabs().size() == 1);
    CHECK(sessionVm.activeTabIndex() == 0);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo-tools"));

    // Closing the last tab resets the whole session
    sessionVm.closeTab(0);
    CHECK_FALSE(sessionVm.hasOpenTabs());
    CHECK(sessionVm.activeTabIndex() == -1);
    CHECK(sessionVm.sessionKind() == QStringLiteral("single"));
    CHECK(sessionVm.currentGroupName().isEmpty());

    sessionVm.closeAllTabs();
    std::filesystem::remove_all(baseDir, ec);
}


TEST_CASE("WorkspaceSessionViewModel restores missing group members and reopens closed tabs", "[viewmodel][tabs][groups]")
{
    ensureQtApp();

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-tab-restore-vm-test";
    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
    for (const char* name : {"alpha", "beta", "gamma", "solo"})
    {
        std::filesystem::create_directories(baseDir / name / ".git");
    }

    auto& repoService = bootstrap.repositoryService();
    auto& groupService = bootstrap.groupService();
    auto& homeVm = bootstrap.homeHubViewModel();
    auto& sessionVm = bootstrap.workspaceSessionViewModel();

    const auto rAlpha = repoService.registerRepository({.localPath = baseDir / "alpha", .displayName = "alpha"}).value();
    const auto rBeta = repoService.registerRepository({.localPath = baseDir / "beta", .displayName = "beta"}).value();
    const auto rGamma = repoService.registerRepository({.localPath = baseDir / "gamma", .displayName = "gamma"}).value();
    const auto rSolo = repoService.registerRepository({.localPath = baseDir / "solo", .displayName = "solo"}).value();
    const auto id = [](const auto& repo) { return QString::fromStdString(repo.id.value()); };

    REQUIRE(homeVm.createGroup(QStringLiteral("Team"), {id(rAlpha), id(rBeta), id(rGamma)}, QStringLiteral("#F87171")));
    const auto groups = groupService.getAllGroups().value();
    REQUIRE(groups.size() == 1);
    const QString teamId = QString::fromStdString(groups[0].id.value());

    const auto teamCluster = [&]() -> QVariantMap
    {
        for (const auto& c : sessionVm.tabClusters())
        {
            if (c.toMap().value("groupId").toString() == teamId) return c.toMap();
        }
        return {};
    };
    const auto missingNames = [](const QVariantMap& cluster)
    {
        QStringList names;
        for (const auto& m : cluster.value("missingMembers").toList()) names << m.toMap().value("name").toString();
        return names;
    };

    // One member opened alone: its group cluster knows the size and the missing members, in the group's order
    sessionVm.openRepository(id(rBeta), QStringLiteral("beta"), QString::fromStdString(rBeta.localPath.string()));
    auto cluster = teamCluster();
    REQUIRE_FALSE(cluster.isEmpty());
    CHECK(cluster.value("memberCount").toInt() == 3);
    CHECK(cluster.value("openMemberCount").toInt() == 1);
    CHECK(missingNames(cluster) == QStringList({QStringLiteral("alpha"), QStringLiteral("gamma")}));

    // Open just one missing member...
    sessionVm.openGroupMember(id(rGamma));
    CHECK(sessionVm.tabs().size() == 2);
    CHECK(missingNames(teamCluster()) == QStringList({QStringLiteral("alpha")}));

    // ...or all of them, as extra tabs (the open ones stay)
    sessionVm.openRepository(id(rSolo), QStringLiteral("solo"), QString::fromStdString(rSolo.localPath.string()));
    sessionVm.openMissingGroupMembers(teamId);
    CHECK(sessionVm.tabs().size() == 4);
    CHECK(teamCluster().value("openMemberCount").toInt() == 3);
    CHECK(missingNames(teamCluster()).isEmpty());

    const auto openNames = [&]()
    {
        QStringList names;
        for (const auto& t : sessionVm.tabs()) names << t.toMap().value("name").toString();
        names.sort();
        return names;
    };

    // Reopen: a single closed tab...
    CHECK_FALSE(sessionVm.canReopenClosedTabs());
    sessionVm.closeTab(0); // beta
    CHECK(sessionVm.canReopenClosedTabs());
    CHECK_FALSE(openNames().contains(QStringLiteral("beta")));
    REQUIRE(sessionVm.reopenClosedTabs());
    CHECK(openNames().contains(QStringLiteral("beta")));
    CHECK(sessionVm.activeRepoName() == QStringLiteral("beta"));

    // ...a whole group closed at once comes back at once...
    sessionVm.closeTabsInGroup(teamId);
    CHECK(openNames() == QStringList{QStringLiteral("solo")});
    REQUIRE(sessionVm.reopenClosedTabs());
    CHECK(openNames().size() == 4);

    // ...and "close all" too, even from an empty session (back from the Home)
    sessionVm.closeAllTabs();
    CHECK_FALSE(sessionVm.hasOpenTabs());
    REQUIRE(sessionVm.reopenClosedTabs());
    CHECK(openNames().size() == 4);

    // Several closes go back in time, newest first
    sessionVm.closeTab(0);
    sessionVm.closeTab(0);
    REQUIRE(sessionVm.reopenClosedTabs());
    REQUIRE(sessionVm.reopenClosedTabs());
    CHECK(openNames().size() == 4);
    CHECK_FALSE(sessionVm.canReopenClosedTabs());
    CHECK_FALSE(sessionVm.reopenClosedTabs());

    // Opening a group from the Home replaces the session: that is not a close to reopen
    sessionVm.openGroup(QStringLiteral("Team"), {id(rAlpha), id(rBeta), id(rGamma)}, teamId);
    CHECK(openNames().size() == 3);
    CHECK_FALSE(sessionVm.canReopenClosedTabs());

    sessionVm.closeAllTabs();
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE("WorkspaceSessionViewModel navigates tabs in the tab bar's order", "[viewmodel][tabs]")
{
    ensureQtApp();

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-tab-nav-vm-test";
    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
    for (const char* name : {"alpha", "beta", "solo"})
    {
        std::filesystem::create_directories(baseDir / name / ".git");
    }
    auto& repoService = bootstrap.repositoryService();
    auto& sessionVm = bootstrap.workspaceSessionViewModel();
    const auto rAlpha = repoService.registerRepository({.localPath = baseDir / "alpha", .displayName = "alpha"}).value();
    const auto rBeta = repoService.registerRepository({.localPath = baseDir / "beta", .displayName = "beta"}).value();
    const auto rSolo = repoService.registerRepository({.localPath = baseDir / "solo", .displayName = "solo"}).value();
    const auto id = [](const auto& repo) { return QString::fromStdString(repo.id.value()); };
    REQUIRE(bootstrap.homeHubViewModel().createGroup(QStringLiteral("Team"), {id(rAlpha), id(rBeta)}, QStringLiteral("#38BDF8")));

    // Opened solo, alpha, beta; shown as [Team: alpha, beta] [solo]: navigation follows what is shown
    sessionVm.openRepository(id(rSolo), {}, {});
    sessionVm.openRepositories({id(rAlpha), id(rBeta)});
    sessionVm.activateTabAtPosition(-1);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo"));

    sessionVm.activateAdjacentTab(1); // wraps from the last to the first
    CHECK(sessionVm.activeRepoName() == QStringLiteral("alpha"));
    sessionVm.activateAdjacentTab(1);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("beta"));
    sessionVm.activateAdjacentTab(-1);
    CHECK(sessionVm.activeRepoName() == QStringLiteral("alpha"));
    sessionVm.activateAdjacentTab(-1); // wraps from the first to the last
    CHECK(sessionVm.activeRepoName() == QStringLiteral("solo"));

    CHECK(sessionVm.activateTabAtPosition(1));
    CHECK(sessionVm.activeRepoName() == QStringLiteral("beta"));
    CHECK(sessionVm.activateTabAtPosition(0));
    CHECK(sessionVm.activeRepoName() == QStringLiteral("alpha"));
    CHECK_FALSE(sessionVm.activateTabAtPosition(5)); // no 6th tab: nothing changes
    CHECK(sessionVm.activeRepoName() == QStringLiteral("alpha"));

    sessionVm.closeAllTabs();
    std::filesystem::remove_all(baseDir, ec);
}

TEST_CASE("WorkspaceSessionViewModel reads Ctrl+digit tab numbers in both modes", "[viewmodel][tabs]")
{
    ensureQtApp();

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();

    const auto baseDir = std::filesystem::temp_directory_path() / "gf-tab-number-vm-test";
    std::error_code ec;
    std::filesystem::remove_all(baseDir, ec);
    auto& repoService = bootstrap.repositoryService();
    auto& sessionVm = bootstrap.workspaceSessionViewModel();
    auto& settingsVm = bootstrap.settingsViewModel();
    QStringList ids;
    for (int i = 1; i <= 12; ++i)
    {
        const std::string name = "repo" + std::string(i < 10 ? "0" : "") + std::to_string(i);
        std::filesystem::create_directories(baseDir / name / ".git");
        ids << QString::fromStdString(
            repoService.registerRepository({.localPath = baseDir / name, .displayName = name}).value().id.value());
    }
    sessionVm.openRepositories(ids);
    REQUIRE(sessionVm.tabs().size() == 12);
    const auto active = [&] { return sessionVm.activeRepoName(); };

    // Default mode: 1-8 by position, 9 = last, 0 = nothing
    REQUIRE_FALSE(sessionVm.multiDigitTabNumbers());
    sessionVm.typeTabNumberDigit(3);
    CHECK(active() == QStringLiteral("repo03"));
    sessionVm.typeTabNumberDigit(9);
    CHECK(active() == QStringLiteral("repo12"));
    sessionVm.typeTabNumberDigit(0);
    CHECK(active() == QStringLiteral("repo12"));

    // Multi-digit mode, 12 tabs
    settingsVm.setMultiDigitTabNumbers(true);
    settingsVm.setTabNumberDelayMs(200);
    REQUIRE(sessionVm.multiDigitTabNumbers());

    // 3 cannot start a valid number (30 > 12): immediate
    sessionVm.typeTabNumberDigit(3);
    CHECK(active() == QStringLiteral("repo03"));
    // 9 is the ninth tab now, not the last one
    sessionVm.typeTabNumberDigit(9);
    CHECK(active() == QStringLiteral("repo09"));

    // 1 can start 10-12: it waits; 1 then 2 is tab 12
    sessionVm.typeTabNumberDigit(1);
    CHECK(active() == QStringLiteral("repo09"));
    sessionVm.typeTabNumberDigit(2);
    CHECK(active() == QStringLiteral("repo12"));

    // 1 then 0 is tab 10
    sessionVm.typeTabNumberDigit(1);
    sessionVm.typeTabNumberDigit(0);
    CHECK(active() == QStringLiteral("repo10"));

    // 1 alone, after the wait, is tab 1
    sessionVm.typeTabNumberDigit(1);
    CHECK(active() == QStringLiteral("repo10"));
    REQUIRE(QTest::qWaitFor([&] { return active() == QStringLiteral("repo01"); }, 1000));

    // A number beyond the open tabs changes nothing
    sessionVm.typeTabNumberDigit(1);
    sessionVm.typeTabNumberDigit(9); // tab 19 of 12
    CHECK(active() == QStringLiteral("repo01"));
    QTest::qWait(300);
    CHECK(active() == QStringLiteral("repo01"));

    // Turning the mode off drops a pending digit
    sessionVm.typeTabNumberDigit(1);
    settingsVm.setMultiDigitTabNumbers(false);
    QTest::qWait(300);
    CHECK(active() == QStringLiteral("repo01"));

    sessionVm.closeAllTabs();
    std::filesystem::remove_all(baseDir, ec);
}
