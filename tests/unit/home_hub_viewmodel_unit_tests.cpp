#include "support/viewmodel_test_prelude.hpp"
#include "desktop/services/qt_path.hpp"

TEST_CASE (
"HomeHubViewModel orchestrates catalog operations and search filtering"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService);

    CHECK(vm.repositoriesCount() == 0);
    CHECK(vm.groupsCount() == 0);
    CHECK(vm.workspacesCount() == 0);

    // 1. Add Repository
    QSignalSpy repoSpy(&vm, &HomeHubViewModel::repositoriesChanged);
    bool added = vm.addRepository(QString::fromStdString(ctx.repoAPath.string()), "Alpha Repository");
    REQUIRE(added);
    CHECK(vm.repositoriesCount() == 1);
    CHECK(repoSpy.count() >= 1);

    const auto reposResult = ctx.repoService->getAllRepositories();
    REQUIRE(reposResult.has_value());
    REQUIRE(reposResult->size() == 1);
    const QString repoId = QString::fromStdString((*reposResult)[0].id.value());

    // 2. Open Repository Signal
    QSignalSpy openRepoSpy(&vm, &HomeHubViewModel::repositoryOpened);
    vm.openRepository(repoId);
    REQUIRE(openRepoSpy.count() == 1);
    CHECK(openRepoSpy.takeFirst().at(0).toString() == repoId);

    // 3. Create Group
    QSignalSpy grpSpy(&vm, &HomeHubViewModel::groupsChanged);
    bool grpCreated = vm.createGroup("Alpha Services", {repoId});
    REQUIRE(grpCreated);
    CHECK(vm.groupsCount() == 1);
    CHECK(grpSpy.count() >= 1);

    const auto groupsResult = ctx.groupService->getAllGroups();
    REQUIRE(groupsResult.has_value());
    REQUIRE(groupsResult->size() == 1);
    const QString groupId = QString::fromStdString((*groupsResult)[0].id.value());

    // Duplicate Group Name Error
    QSignalSpy errorSpy(&vm, &HomeHubViewModel::errorOccurred);
    bool duplicateGrp = vm.createGroup("Alpha Services");
    CHECK_FALSE(duplicateGrp);
    CHECK(errorSpy.count() == 1);

    // 4. Create Workspace
    QSignalSpy wsSpy(&vm, &HomeHubViewModel::workspacesChanged);
    bool wsCreated = vm.createWorkspace("Daily Work", {groupId}, {});
    REQUIRE(wsCreated);
    CHECK(vm.workspacesCount() == 1);
    CHECK(wsSpy.count() >= 1);

    // 5. Search Filtering
    vm.setSearchFilter("NonExistentQuery");
    CHECK(vm.repositoriesCount() == 0);
    CHECK(vm.groupsCount() == 0);
    CHECK(vm.workspacesCount() == 0);

    vm.setSearchFilter("Alpha");
    CHECK(vm.repositoriesCount() == 1);
    CHECK(vm.groupsCount() == 1);
    CHECK(vm.workspacesCount() == 0);

    vm.setSearchFilter("");
    CHECK(vm.repositoriesCount() == 1);
    CHECK(vm.groupsCount() == 1);
    CHECK(vm.workspacesCount() == 1);

    // 6. Delete Cascade Operations
    const auto workspacesResult = ctx.workspaceService->getAllWorkspaces();
    REQUIRE(workspacesResult.has_value());
    REQUIRE(workspacesResult->size() == 1);
    CHECK(vm.removeWorkspace(QString::fromStdString((*workspacesResult)[0].id.value())));
    CHECK(vm.workspacesCount() == 0);

    CHECK(vm.removeGroup(groupId));
    CHECK(vm.groupsCount() == 0);

    CHECK(vm.removeRepository(repoId));
    CHECK(vm.repositoriesCount() == 0);
}

TEST_CASE (
"HomeHubViewModel handles explorer paths, .git suffix, and comprehensive error feedback"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService);

    // 1. Adding with .git suffix resolves correctly and clears error
    QSignalSpy addedSpy(&vm, &HomeHubViewModel::repositoryAdded);
    const QString dotGitPath = QString::fromStdString((ctx.repoAPath / ".git").string());
    bool ok1 = vm.addRepository(dotGitPath);
    REQUIRE(ok1);
    CHECK(vm.repositoriesCount() == 1);
    CHECK(vm.lastError().isEmpty());
    CHECK(vm.statusMessage().contains("repo_alpha"));
    CHECK(addedSpy.count() == 1);

    // 2. Adding with file:// URL prefix (as produced by FolderDialog) resolves correctly
    const QString fileUrlPath = "file://" + QString::fromStdString(ctx.repoBPath.string()) + "/.git/";
    bool ok2 = vm.addRepository(fileUrlPath);
    REQUIRE(ok2);
    CHECK(vm.repositoriesCount() == 2);
    CHECK(vm.lastError().isEmpty());
    CHECK(vm.statusMessage().contains("repo_beta"));

    // 3. Adding an empty path produces error feedback
    QSignalSpy errorSpy(&vm, &HomeHubViewModel::errorOccurred);
    bool errEmpty = vm.addRepository("");
    CHECK_FALSE(errEmpty);
    CHECK(errorSpy.count() == 1);
    CHECK(!vm.lastError().isEmpty());

    // 4. Adding a non-existent path produces error feedback
    bool errGhost = vm.addRepository("/non_existent_folder_xyz/nowhere");
    CHECK_FALSE(errGhost);
    CHECK(errorSpy.count() == 2);
    CHECK(vm.lastError().contains("Path not found"));

    // 5. Adding a regular folder without .git produces clear feedback
    const auto regularFolder = ctx.tempDir / "not_a_repo";
    std::filesystem::create_directories(regularFolder);
    bool errNotGit = vm.addRepository(QString::fromStdString(regularFolder.string()));
    CHECK_FALSE(errNotGit);
    CHECK(errorSpy.count() == 3);
    CHECK(vm.lastError().contains("does not contain a valid Git repository"));

    // 6. Adding already registered repository produces duplicate feedback
    bool errDup = vm.addRepository(QString::fromStdString(ctx.repoAPath.string()));
    CHECK_FALSE(errDup);
    CHECK(errorSpy.count() == 4);
    CHECK(vm.lastError().contains("already registered"));

    // 7. Clear feedback resets feedback properties
    vm.clearFeedback();
    CHECK(vm.lastError().isEmpty());
    CHECK(vm.statusMessage().isEmpty());

    // 8. Extract repository name from URL helper
    CHECK(vm.extractRepoNameFromUrl("https://github.com/torvalds/linux.git") == "linux");
    CHECK(vm.extractRepoNameFromUrl("git@github.com:dokjolly/GitFlux.git") == "GitFlux");
    CHECK(vm.extractRepoNameFromUrl("https://gitlab.com/org/sub/cool-service") == "cool-service");
    CHECK(vm.extractRepoNameFromUrl("") == "repository");
}

TEST_CASE (
"HomeHubViewModel interactive operations: renaming, group repo association, and group opening"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService);

    // 1. Add two repositories
    REQUIRE(vm.addRepository(QString::fromStdString(ctx.repoAPath.string()), "Project Alpha"));
    REQUIRE(vm.addRepository(QString::fromStdString(ctx.repoBPath.string()), "Project Beta"));

    const auto repos = ctx.repoService->getAllRepositories();
    REQUIRE(repos.has_value());
    REQUIRE(repos->size() == 2);
    const QString repoAId = QString::fromStdString((*repos)[0].id.value());
    const QString repoBId = QString::fromStdString((*repos)[1].id.value());

    // 2. Rename repository
    bool renamed = vm.renameRepository(repoAId, "Alpha Engine");
    CHECK(renamed);
    auto repoAUpdated = ctx.repoService->getRepository((*repos)[0].id);
    REQUIRE(repoAUpdated.has_value());
    CHECK((*repoAUpdated)->displayName == "Alpha Engine");

    // 3. Create Group with Project Alpha
    bool grpCreated = vm.createGroup("Backend Team", {repoAId});
    REQUIRE(grpCreated);
    const auto groups = ctx.groupService->getAllGroups();
    REQUIRE(groups.has_value());
    REQUIRE(groups->size() == 1);
    const QString grpId = QString::fromStdString((*groups)[0].id.value());

    // 4. Rename Group
    bool grpRenamed = vm.renameGroup(grpId, "Core Backend");
    CHECK(grpRenamed);
    auto grpUpdated = ctx.groupService->getGroup((*groups)[0].id);
    REQUIRE(grpUpdated.has_value());
    CHECK((*grpUpdated)->name == "Core Backend");

    // 5. Add second repository to group
    bool addedToGrp = vm.addRepositoryToGroup(grpId, repoBId);
    CHECK(addedToGrp);
    auto grpWithTwo = ctx.groupService->getGroup((*groups)[0].id);
    REQUIRE(grpWithTwo.has_value());
    CHECK((*grpWithTwo)->repositoryIds.size() == 2);

    // Verify GroupListModel reflects the updated repositories and names
    CHECK(vm.groupsCount() == 1);
    QModelIndex grpIdx = vm.groupModel()->index(0, 0);
    QVariant repoNamesVar = vm.groupModel()->data(grpIdx, GroupListModel::RepositoryNamesRole);
    QStringList repoNamesList = repoNamesVar.toStringList();
    CHECK(repoNamesList.size() == 2);

    // 6. Open Group emits groupOpened with all repo IDs
    QSignalSpy openGrpSpy(&vm, &HomeHubViewModel::groupOpened);
    vm.openGroup(grpId);
    REQUIRE(openGrpSpy.count() == 1);
    QList<QVariant> args = openGrpSpy.takeFirst();
    CHECK(args.at(0).toString() == grpId);
    CHECK(args.at(1).toString() == "Core Backend");
    QStringList openedRepoIds = args.at(2).toStringList();
    CHECK(openedRepoIds.size() == 2);
    CHECK(openedRepoIds.contains(repoAId));
    CHECK(openedRepoIds.contains(repoBId));

    // 7. Remove repository from group
    bool removedFromGrp = vm.removeRepositoryFromGroup(grpId, repoAId);
    CHECK(removedFromGrp);
    auto grpWithOne = ctx.groupService->getGroup((*groups)[0].id);
    REQUIRE(grpWithOne.has_value());
    CHECK((*grpWithOne)->repositoryIds.size() == 1);
    CHECK((*grpWithOne)->repositoryIds[0].value() == repoBId.toStdString());

    // 8. Copy to clipboard via shared ClipboardBridge
    ClipboardBridge clipboardBridge;
    const bool hasClipboard = (qGuiApp != nullptr && QGuiApplication::clipboard() != nullptr);
    CHECK(clipboardBridge.copy("/test/path") == hasClipboard);
    if (hasClipboard)
    {
        CHECK(QGuiApplication::clipboard()->text() == "/test/path");
    }
}

TEST_CASE (
"HomeHubViewModel: resetCloneState Resets All Progress and Cache"
,
"[desktop][viewmodels][clone_reset]"
)
 {
    TestContext ctx;

    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService, nullptr);
    CHECK_FALSE(vm.isCloning());
    CHECK(vm.cloneProgressPercent() == 0);
    CHECK(vm.cloneStatusMessage().isEmpty());

    // Trigger clone with invalid URL to populate error and status
    vm.cloneRepositoryAsync("", "/tmp", "test");
    CHECK(vm.lastError().length() > 0);
    CHECK(vm.statusMessage().length() > 0);

    // Reset clone state
    vm.resetCloneState();
    CHECK_FALSE(vm.isCloning());
    CHECK(vm.cloneProgressPercent() == 0);
    CHECK(vm.cloneStatusMessage().isEmpty());
    CHECK(vm.lastError().isEmpty());
}

TEST_CASE (
"HomeHubViewModel: lastCloneDestinationPath persistence and signals"
,
"[desktop][viewmodels][clone_dest]"
)
 {
    TestContext ctx;

    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService, nullptr);
    QSignalSpy destSpy(&vm, &HomeHubViewModel::lastCloneDestinationPathChanged);

    const QString testPathA = QStringLiteral("/projects/test_dest_A_") + QString::number(QDateTime::currentMSecsSinceEpoch());
    const QString testPathB = QStringLiteral("/projects/test_dest_B_") + QString::number(QDateTime::currentMSecsSinceEpoch());

    vm.setLastCloneDestinationPath(testPathA);
    CHECK(vm.lastCloneDestinationPath() == testPathA);
    REQUIRE(destSpy.count() == 1);
    CHECK(destSpy.takeFirst().at(0).toString() == testPathA);

    // Setting same path again should not re-emit
    vm.setLastCloneDestinationPath(testPathA);
    CHECK(destSpy.count() == 0);

    // Setting new path emits signal
    vm.setLastCloneDestinationPath(testPathB);
    CHECK(vm.lastCloneDestinationPath() == testPathB);
    REQUIRE(destSpy.count() == 1);
    CHECK(destSpy.takeFirst().at(0).toString() == testPathB);

    // Setting empty/whitespace path should be ignored
    vm.setLastCloneDestinationPath(QStringLiteral("   "));
    CHECK(vm.lastCloneDestinationPath() == testPathB);
    CHECK(destSpy.count() == 0);
}

TEST_CASE (
"HomeHubViewModel: section visibility customization and persistence rules"
,
"[desktop][viewmodels][sections]"
)
 {
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService, nullptr);

    // Reset to all 3 sections visible
    vm.setShowRepositories(true);
    vm.setShowGroups(true);
    vm.setShowWorkspaces(true);
    CHECK(vm.showRepositories());
    CHECK(vm.showGroups());
    CHECK(vm.showWorkspaces());

    QSignalSpy repoSpy(&vm, &HomeHubViewModel::showRepositoriesChanged);
    QSignalSpy grpSpy(&vm, &HomeHubViewModel::showGroupsChanged);
    QSignalSpy wsSpy(&vm, &HomeHubViewModel::showWorkspacesChanged);

    // Turn off groups and workspaces
    vm.setShowGroups(false);
    CHECK_FALSE(vm.showGroups());
    CHECK(grpSpy.count() == 1);

    vm.setShowWorkspaces(false);
    CHECK_FALSE(vm.showWorkspaces());
    CHECK(wsSpy.count() == 1);

    // Repositories is now the ONLY visible section. Attempting to turn it off should be prevented!
    vm.setShowRepositories(false);
    CHECK(vm.showRepositories());
    CHECK(repoSpy.count() == 0);

    // Toggle back on
    vm.toggleShowGroups();
    CHECK(vm.showGroups());
    CHECK(grpSpy.count() == 2);
}

TEST_CASE (
"HomeHubViewModel: workspace repo composition and available repos filtering"
,
"[desktop][viewmodels][workspace_composition]"
)
 {
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService, nullptr);

    // Create 2 repositories
    REQUIRE(vm.addRepository(QString::fromStdString(ctx.repoAPath.string()), QStringLiteral("Repo 1")));
    REQUIRE(vm.addRepository(QString::fromStdString(ctx.repoBPath.string()), QStringLiteral("Repo 2")));
    REQUIRE(vm.repositoriesCount() == 2);

    auto allRepos = ctx.repoService->getAllRepositories();
    REQUIRE(allRepos.has_value());
    const QString r1Id = QString::fromStdString(allRepos->at(0).id.value());
    const QString r2Id = QString::fromStdString(allRepos->at(1).id.value());

    // Create Group
    REQUIRE(vm.createGroup(QStringLiteral("Dev Group")));
    auto allGroups = ctx.groupService->getAllGroups();
    REQUIRE(allGroups.has_value());
    const QString gId = QString::fromStdString(allGroups->at(0).id.value());

    // Initially both repos are available for group
    auto availForGrp = vm.getAvailableRepositoriesForGroup(gId);
    CHECK(availForGrp.size() == 2);

    // Add r1 to group
    REQUIRE(vm.addRepositoryToGroup(gId, r1Id));
    CHECK(vm.isRepositoryInGroup(gId, r1Id));
    CHECK_FALSE(vm.isRepositoryInGroup(gId, r2Id));

    // Now only r2 is available for group (r1 is excluded)
    availForGrp = vm.getAvailableRepositoriesForGroup(gId);
    REQUIRE(availForGrp.size() == 1);
    CHECK(availForGrp.at(0).toMap()[QStringLiteral("id")].toString() == r2Id);

    // Check available groups for repo: r1 has 0 available groups, r2 has 1 available group
    CHECK(vm.getAvailableGroupsForRepository(r1Id).size() == 0);
    CHECK(vm.getAvailableGroupsForRepository(r2Id).size() == 1);

    // Create Workspace
    REQUIRE(vm.createWorkspace(QStringLiteral("Main Workspace")));
    auto allWs = ctx.workspaceService->getAllWorkspaces();
    REQUIRE(allWs.has_value());
    const QString wsId = QString::fromStdString(allWs->at(0).id.value());

    // Initially both repos are available for workspace
    auto availForWs = vm.getAvailableRepositoriesForWorkspace(wsId);
    CHECK(availForWs.size() == 2);

    // Add r2 to workspace
    REQUIRE(vm.addRepositoryToWorkspace(wsId, r2Id));
    CHECK(vm.isRepositoryInWorkspace(wsId, r2Id));
    CHECK_FALSE(vm.isRepositoryInWorkspace(wsId, r1Id));

    // Now only r1 is available for workspace (r2 is excluded)
    availForWs = vm.getAvailableRepositoriesForWorkspace(wsId);
    REQUIRE(availForWs.size() == 1);
    CHECK(availForWs.at(0).toMap()[QStringLiteral("id")].toString() == r1Id);

    // Remove r2 from workspace
    REQUIRE(vm.removeRepositoryFromWorkspace(wsId, r2Id));
    CHECK_FALSE(vm.isRepositoryInWorkspace(wsId, r2Id));
    availForWs = vm.getAvailableRepositoriesForWorkspace(wsId);
    CHECK(availForWs.size() == 2);

    // Group-Workspace association tests
    auto availGroupsForWs = vm.getAvailableGroupsForWorkspace(wsId);
    REQUIRE(availGroupsForWs.size() == 1);
    CHECK(availGroupsForWs.at(0).toMap()[QStringLiteral("id")].toString() == gId);

    REQUIRE(vm.addGroupToWorkspace(wsId, gId));
    CHECK(vm.isGroupInWorkspace(wsId, gId));

    availGroupsForWs = vm.getAvailableGroupsForWorkspace(wsId);
    CHECK(availGroupsForWs.empty());

    // Verify workspace model exposes the added group
    QModelIndex wsIdx = vm.workspaceModel()->index(0, 0);
    QStringList grpIds = vm.workspaceModel()->data(wsIdx, WorkspaceListModel::GroupIdsRole).toStringList();
    QStringList grpNames = vm.workspaceModel()->data(wsIdx, WorkspaceListModel::GroupNamesRole).toStringList();
    CHECK(grpIds.contains(gId));
    CHECK(grpNames.contains(QStringLiteral("Dev Group")));

    REQUIRE(vm.removeGroupFromWorkspace(wsId, gId));
    CHECK_FALSE(vm.isGroupInWorkspace(wsId, gId));

    availGroupsForWs = vm.getAvailableGroupsForWorkspace(wsId);
    CHECK(availGroupsForWs.size() == 1);
}


TEST_CASE("HomeHubViewModel: clone destination folders keep drive roots and must be absolute", "[desktop][viewmodels][clone_dest]")
{
    // A bare drive is its root: on Windows "F:" alone is the current folder of drive F, and "F:" / "repo"
    // used to clone into the app's working directory
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("F:")) == QStringLiteral("F:/"));
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("  f:/ ")) == QStringLiteral("f:/"));
#ifdef _WIN32
    // Backslashes are separators, and a file URL holds a drive path, only on Windows: elsewhere '\' is a valid
    // file name character and file:///F:/x is the absolute path /F:/x
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("F:\\")) == QStringLiteral("F:/"));
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("F:\\Projects\\")) == QStringLiteral("F:/Projects"));
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("file:///F:/Projects/")) == QStringLiteral("F:/Projects"));
#endif
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("/home/alex/src/")) == QStringLiteral("/home/alex/src"));
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("/")) == QStringLiteral("/"));
    CHECK(HomeHubViewModel::normalizeCloneParentPath(QStringLiteral("   ")).isEmpty());

    // The remembered folder is normalized too (e.g. a bare "F:" saved by an older version)
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService, nullptr);
    vm.setLastCloneDestinationPath(QStringLiteral("F:"));
    CHECK(vm.lastCloneDestinationPath() == QStringLiteral("F:/"));

    // A relative destination is refused before cloning anything
    ensureQtApp();
    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    auto& hub = bootstrap.homeHubViewModel();
    hub.cloneRepositoryAsync(QStringLiteral("https://example.invalid/team/repo.git"), QStringLiteral("repos"),
                             QStringLiteral("repo"));
    CHECK_FALSE(hub.isCloning());
    CHECK(hub.lastError().contains(QStringLiteral("full path")));
    CHECK_FALSE(std::filesystem::exists(std::filesystem::current_path() / "repos"));
}

TEST_CASE("HomeHubViewModel keeps non-ASCII repository paths and names", "[desktop][mvvm][utf8]")
{
    TestContext ctx;
    HomeHubViewModel vm(*ctx.repoService, *ctx.groupService, *ctx.workspaceService);

    // A folder name outside the Windows ANSI code page ("progetto è 文档")
    const QString folderName = QStringLiteral("progetto è 文档");
    const auto repoPath = ctx.tempDir / gf::desktop::qStringToPath(folderName);
    std::filesystem::create_directories(repoPath / ".git");

    REQUIRE(vm.addRepository(gf::desktop::pathToQString(repoPath)));
    const auto repos = ctx.repoService->getAllRepositories();
    REQUIRE(repos.has_value());
    const auto it = std::ranges::find_if(*repos, [&](const auto& r) { return r.localPath == repoPath; });
    REQUIRE(it != repos->end());
    CHECK(QString::fromStdString(it->displayName) == folderName); // name from the folder, as UTF-8
    CHECK(gf::desktop::pathToQString(it->localPath).endsWith(folderName));
}

TEST_CASE("A clone in progress is single and stopped when the app closes", "[desktop][mvvm][clone][lifetime]")
{
    ensureQtApp();
    const auto parent = std::filesystem::temp_directory_path() / "gf_clone_lifetime";
    std::error_code cleanupEc;
    std::filesystem::remove_all(parent, cleanupEc); // best effort: Windows may still hold a handle
    std::filesystem::create_directories(parent);

    QElapsedTimer closing;
    {
        gf::desktop::AppBootstrap bootstrap(":memory:");
        bootstrap.initialize();
        auto& hub = bootstrap.homeHubViewModel();
        QSignalSpy started(&hub, &HomeHubViewModel::isCloningChanged);
        // Non-routable address: the connection hangs until git's own timeout
        const QString url = QStringLiteral("https://10.255.255.1/team/repo.git");
        hub.cloneRepositoryAsync(url, gf::desktop::pathToQString(parent), QStringLiteral("one"));
        REQUIRE(hub.isCloning());
        hub.cloneRepositoryAsync(url, gf::desktop::pathToQString(parent), QStringLiteral("two")); // ignored
        hub.resetCloneState(); // closing the dialog must not reset a running clone
        CHECK(hub.isCloning());
        CHECK(started.count() == 1);
        closing.start(); // the bootstrap (and the hub) are destroyed while git is connecting
    }
    // The destructor killed git and joined the thread instead of leaving it running on a dead object
    CHECK(closing.elapsed() < 10000);
    // ...including the helpers git started (git-remote-https): nothing keeps the folder open afterwards
    std::error_code endEc;
    QElapsedTimer released;
    released.start();
    do
    {
        endEc.clear();
        std::filesystem::remove_all(parent, endEc);
    } while (endEc && released.elapsed() < 3000 && (QTest::qWait(50), true));
    CHECK_FALSE(endEc);
}
