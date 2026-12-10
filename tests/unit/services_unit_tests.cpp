#include <catch2/catch_test_macros.hpp>

#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "infrastructure/persistence/groups/sqlite_group_store.hpp"
#include "infrastructure/persistence/repositories/sqlite_repository_store.hpp"
#include "infrastructure/persistence/sqlite/connection/sqlite_connection.hpp"
#include "infrastructure/persistence/sqlite/migrations/schema_migrator.hpp"
#include "infrastructure/persistence/workspaces/sqlite_workspace_store.hpp"

#include <filesystem>
#include <fstream>
#include <optional>

using namespace gf::infra::persistence::sqlite;
using namespace gf::infra::persistence::repositories;
using namespace gf::infra::persistence::groups;
using namespace gf::infra::persistence::workspaces;

using gf::groups::bl::GroupService;
using gf::groups::bl::GroupServiceError;
using gf::groups::bo::GroupId;
using gf::repositories::bl::RepositoryService;
using gf::repositories::bl::RepositoryServiceError;
using gf::repositories::bo::RepositoryId;
using gf::repositories::bo::RepositoryPathStatus;
using gf::workspaces::bl::WorkspaceService;
using gf::workspaces::bl::WorkspaceServiceError;
using gf::workspaces::bo::WorkspaceId;

namespace
{
    struct ScopedSandbox
    {
        std::filesystem::path dir;

        explicit ScopedSandbox(const std::string_view name)
        {
            dir = std::filesystem::temp_directory_path() / name;
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
            std::filesystem::create_directories(dir, ec);
        }

        ~ScopedSandbox()
        {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    };

    SqliteConnection createMemoryDb()
    {
        auto connRes = SqliteConnection::openInMemory();
        REQUIRE(connRes.has_value());
        REQUIRE(SchemaMigrator::migrateToLatest(*connRes).has_value());
        return std::move(*connRes);
    }

    void makeFakeGitRepo(const std::filesystem::path& path)
    {
        std::error_code ec;
        std::filesystem::create_directories(path / ".git", ec);
        std::ofstream f(path / ".git/config");
        f << "[core]\n";
    }
} // namespace

TEST_CASE (
"RepositoryService gestisce validazione, registrazione e riconnessione path"
,
"[unit][services][repository]"
)
 {
    auto conn = createMemoryDb();
    SqliteRepositoryStore store(conn);
    RepositoryService service(store);

    ScopedSandbox sandbox("gf_test_repo_service");
    const auto validRepoPath = sandbox.dir / "my_project";
    makeFakeGitRepo(validRepoPath);

    const auto notGitPath = sandbox.dir / "regular_folder";
    std::filesystem::create_directories(notGitPath);

    // 1. Empty path -> InvalidPath
    auto emptyRes = service.registerRepository({.localPath = {}, .displayName = std::nullopt});
    REQUIRE_FALSE(emptyRes.has_value());
    REQUIRE(emptyRes.error().kind == RepositoryServiceError::Kind::InvalidPath);

    // 2. Non-existent path -> PathNotFound
    auto nonExistentRes = service.registerRepository({.localPath = sandbox.dir / "ghost_folder", .displayName = std::nullopt});
    REQUIRE_FALSE(nonExistentRes.has_value());
    REQUIRE(nonExistentRes.error().kind == RepositoryServiceError::Kind::PathNotFound);

    // 3. Folder without .git -> NotAGitRepository
    auto notGitRes = service.registerRepository({.localPath = notGitPath, .displayName = std::nullopt});
    REQUIRE_FALSE(notGitRes.has_value());
    REQUIRE(notGitRes.error().kind == RepositoryServiceError::Kind::NotAGitRepository);

    // 4. Register valid repository (without explicit display name: computed from folder name)
    auto regRes = service.registerRepository({.localPath = validRepoPath, .displayName = std::nullopt});
    REQUIRE(regRes.has_value());
    REQUIRE(regRes->displayName == "my_project");
    REQUIRE(regRes->pathStatus == RepositoryPathStatus::Valid);
    REQUIRE(regRes->registeredAtUnixEpochMs > 0);

    const auto repoId = regRes->id;

    // 5. Attempt to re-register the same path -> AlreadyRegistered
    auto dupRes = service.registerRepository({.localPath = validRepoPath, .displayName = std::nullopt});
    REQUIRE_FALSE(dupRes.has_value());
    REQUIRE(dupRes.error().kind == RepositoryServiceError::Kind::AlreadyRegistered);

    // 6. Verify status with existing path
    auto statusCheck = service.checkRepositoryStatus(repoId);
    REQUIRE(statusCheck.has_value());
    REQUIRE(statusCheck->pathStatus == RepositoryPathStatus::Valid);

    // 7. Simulate directory move (Missing Repo)
    const auto movedRepoPath = sandbox.dir / "project_renamed";
    std::filesystem::rename(validRepoPath, movedRepoPath);

    auto statusMissing = service.checkRepositoryStatus(repoId);
    REQUIRE(statusMissing.has_value());
    REQUIRE(statusMissing->pathStatus == RepositoryPathStatus::Missing);

    // 8. Reconnect path (retaining the SAME RepositoryId!)
    auto reconnectRes = service.reconnectRepositoryPath(repoId, movedRepoPath);
    REQUIRE(reconnectRes.has_value());
    REQUIRE(reconnectRes->id == repoId);
    REQUIRE(reconnectRes->pathStatus == RepositoryPathStatus::Valid);
    REQUIRE(reconnectRes->localPath == std::filesystem::weakly_canonical(movedRepoPath));

    // 9. Unregister repository
    REQUIRE(service.unregisterRepository(repoId).value_or(false));
    REQUIRE(service.getAllRepositories()->empty());
}

TEST_CASE (
"RepositoryService resolves .git suffix and handles folder or .git selection seamlessly"
,
"[unit][services][repository]"
)
 {
    auto conn = createMemoryDb();
    SqliteRepositoryStore store(conn);
    RepositoryService service(store);

    ScopedSandbox sandbox("gf_test_repo_service_dotgit");
    const auto projectPath = sandbox.dir / "AwesomeApp";
    makeFakeGitRepo(projectPath);

    // 1. isGitRepositoryDir works with project root, .git folder, and trailing slash
    CHECK(RepositoryService::isGitRepositoryDir(projectPath));
    CHECK(RepositoryService::isGitRepositoryDir(projectPath / ".git"));
    CHECK(RepositoryService::isGitRepositoryDir(projectPath / ".git/"));

    // 2. Register repository pointing directly to .git
    auto dotGitRes = service.registerRepository({
        .localPath = projectPath / ".git",
        .displayName = std::nullopt
    });
    REQUIRE(dotGitRes.has_value());
    // localPath must be stripped of .git!
    CHECK(dotGitRes->localPath == std::filesystem::weakly_canonical(projectPath));
    // displayName must be derived from parent folder ("AwesomeApp"), NOT ".git"!
    CHECK(dotGitRes->displayName == "AwesomeApp");

    // 3. Attempting to register via normal path is recognized as duplicate
    auto dupNormalRes = service.registerRepository({
        .localPath = projectPath,
        .displayName = std::nullopt
    });
    REQUIRE_FALSE(dupNormalRes.has_value());
    CHECK(dupNormalRes.error().kind == RepositoryServiceError::Kind::AlreadyRegistered);

    // 4. Attempting to register again via .git is also recognized as duplicate
    auto dupDotGitRes = service.registerRepository({
        .localPath = projectPath / ".git",
        .displayName = std::nullopt
    });
    REQUIRE_FALSE(dupDotGitRes.has_value());
    CHECK(dupDotGitRes.error().kind == RepositoryServiceError::Kind::AlreadyRegistered);

    // 5. Reconnection pointing to .git also works and normalizes path
    const auto movedPath = sandbox.dir / "AwesomeAppRelocated";
    std::filesystem::rename(projectPath, movedPath);

    auto reconnectRes = service.reconnectRepositoryPath(dotGitRes->id, movedPath / ".git");
    REQUIRE(reconnectRes.has_value());
    CHECK(reconnectRes->localPath == std::filesystem::weakly_canonical(movedPath));
    CHECK(reconnectRes->pathStatus == RepositoryPathStatus::Valid);
}

TEST_CASE (
"GroupService gestisce membership e deduplicazione deterministica per Quick Open"
,
"[unit][services][group]"
)
 {
    auto conn = createMemoryDb();
    SqliteRepositoryStore repoStore(conn);
    SqliteGroupStore groupStore(conn);
    RepositoryService repoService(repoStore);
    GroupService groupService(groupStore, repoStore);

    ScopedSandbox sandbox("gf_test_group_service");
    auto p1 = sandbox.dir / "repo_a";
    auto p2 = sandbox.dir / "repo_b";
    auto p3 = sandbox.dir / "repo_c";
    makeFakeGitRepo(p1);
    makeFakeGitRepo(p2);
    makeFakeGitRepo(p3);

    auto r1 = repoService.registerRepository({.localPath = p1, .displayName = "Repo A"}).value();
    auto r2 = repoService.registerRepository({.localPath = p2, .displayName = "Repo B"}).value();
    auto r3 = repoService.registerRepository({.localPath = p3, .displayName = "Repo C"}).value();

    // 1. Empty name validation
    auto emptyRes = groupService.createGroup("");
    REQUIRE_FALSE(emptyRes.has_value());
    REQUIRE(emptyRes.error().kind == GroupServiceError::Kind::InvalidName);

    // 2. Create groups with shared repository (r2 is in both g1 and g2)
    auto g1 = groupService.createGroup("Cliente Alpha", {r1.id, r2.id});
    REQUIRE(g1.has_value());
    REQUIRE(g1->repositoryIds.size() == 2);

    auto g2 = groupService.createGroup("Frontend Guild", {r2.id, r3.id});
    REQUIRE(g2.has_value());
    REQUIRE(g2->repositoryIds.size() == 2);

    // 3. Duplicate name rejection
    auto dupNameRes = groupService.createGroup("Cliente Alpha");
    REQUIRE_FALSE(dupNameRes.has_value());
    REQUIRE(dupNameRes.error().kind == GroupServiceError::Kind::DuplicateName);

    // 4. Multi-group Quick Open context resolution with deduplication!
    auto quickOpenCtx = groupService.resolveQuickOpenContext({g1->id, g2->id});
    REQUIRE(quickOpenCtx.has_value());
    REQUIRE(quickOpenCtx->selectedGroupIds.size() == 2);
    REQUIRE(quickOpenCtx->totalRepositoryReferences == 4);

    // Unique repositories must be 3 (r2 appears only once, matching Page 03 wireframe)
    REQUIRE(quickOpenCtx->repositories.size() == 3);
    REQUIRE(quickOpenCtx->repositories[0].id == r1.id);
    REQUIRE(quickOpenCtx->repositories[1].id == r2.id);
    REQUIRE(quickOpenCtx->repositories[2].id == r3.id);
    REQUIRE(quickOpenCtx->repositorySourceGroupIds[1].size() == 2); // r2 comes from both groups

    // 5. Groups mixed with individual repositories: r3 is already covered by g2, r1 is an extra pick
    auto mixedCtx = groupService.resolveQuickOpenContext({g2->id}, {r3.id, r1.id});
    REQUIRE(mixedCtx.has_value());
    REQUIRE(mixedCtx->totalRepositoryReferences == 4);
    REQUIRE(mixedCtx->repositories.size() == 3);
    REQUIRE(mixedCtx->repositories[0].id == r2.id);
    REQUIRE(mixedCtx->repositories[1].id == r3.id);
    REQUIRE(mixedCtx->repositories[2].id == r1.id);
    REQUIRE_FALSE(mixedCtx->repositoryExplicitlySelected[0]);
    REQUIRE(mixedCtx->repositoryExplicitlySelected[1]);
    REQUIRE(mixedCtx->repositoryExplicitlySelected[2]);
    REQUIRE(mixedCtx->repositorySourceGroupIds[1] == std::vector{g2->id});
    REQUIRE(mixedCtx->repositorySourceGroupIds[2].empty());

    // 6. Individual repositories only, unknown ids are skipped
    auto reposOnlyCtx = groupService.resolveQuickOpenContext({}, {r3.id, RepositoryId{"missing-repo"}});
    REQUIRE(reposOnlyCtx.has_value());
    REQUIRE(reposOnlyCtx->repositories.size() == 1);
    REQUIRE(reposOnlyCtx->repositories[0].id == r3.id);
}

TEST_CASE (
"WorkspaceService gestisce composizione gruppi/repo, deduplicazione e sessioni"
,
"[unit][services][workspace]"
)
 {
    auto conn = createMemoryDb();
    SqliteRepositoryStore repoStore(conn);
    SqliteGroupStore groupStore(conn);
    SqliteWorkspaceStore wsStore(conn);

    RepositoryService repoService(repoStore);
    GroupService groupService(groupStore, repoStore);
    WorkspaceService wsService(wsStore, groupStore, repoStore);

    ScopedSandbox sandbox("gf_test_ws_service");
    auto p1 = sandbox.dir / "repo_1";
    auto p2 = sandbox.dir / "repo_2";
    auto p3 = sandbox.dir / "repo_3";
    makeFakeGitRepo(p1);
    makeFakeGitRepo(p2);
    makeFakeGitRepo(p3);

    auto r1 = repoService.registerRepository({.localPath = p1, .displayName = "Repo 1"}).value();
    auto r2 = repoService.registerRepository({.localPath = p2, .displayName = "Repo 2"}).value();
    auto r3 = repoService.registerRepository({.localPath = p3, .displayName = "Repo 3"}).value();

    auto grp = groupService.createGroup("Backend Group", {r1.id, r2.id}).value();

    // 1. Create Workspace with 1 group (r1, r2) and 1 overlapping direct repo (r2) + 1 new (r3)
    auto wsRes = wsService.createWorkspace("Lavoro Alpha", {grp.id}, {r2.id, r3.id});
    REQUIRE(wsRes.has_value());
    REQUIRE(wsRes->name == "Lavoro Alpha");

    const auto wsId = wsRes->id;

    // 2. Resolve effective repositories (Deduplicated: r1, r2 from group + r3 direct)
    auto effectiveRepos = wsService.resolveWorkspaceRepositories(wsId);
    REQUIRE(effectiveRepos.has_value());
    REQUIRE(effectiveRepos->size() == 3);
    REQUIRE((*effectiveRepos)[0].id == r1.id);
    REQUIRE((*effectiveRepos)[1].id == r2.id);
    REQUIRE((*effectiveRepos)[2].id == r3.id);

    // 3. Verify initial session automatically created
    auto session = wsService.loadOrCreateSession(wsId);
    REQUIRE(session.has_value());
    REQUIRE(session->workspaceId == wsId);
    REQUIRE(session->activeRepositoryId == r1.id);
    REQUIRE(session->openedRepositoryIds.size() == 1);
    REQUIRE(session->openedRepositoryIds[0] == r1.id);

    // 4. Modify and save session
    session->openedRepositoryIds.push_back(r3.id);
    session->activeRepositoryId = r3.id;
    session->layout.activeView = "changes";
    session->layout.leftSidebarCollapsed = true;
    REQUIRE(wsService.saveSession(*session).has_value());

    auto reloadedSession = wsService.loadOrCreateSession(wsId);
    REQUIRE(reloadedSession.has_value());
    REQUIRE(reloadedSession->openedRepositoryIds.size() == 2);
    REQUIRE(reloadedSession->activeRepositoryId == r3.id);
    REQUIRE(reloadedSession->layout.leftSidebarCollapsed);
    REQUIRE(reloadedSession->layout.activeView == "changes");

    // 5. Delete workspace
    REQUIRE(wsService.deleteWorkspace(wsId).value_or(false));
    REQUIRE(wsService.getAllWorkspaces()->empty());
}

TEST_CASE (
"GroupService validates, persists, and resolves custom and fallback group colors"
,
"[unit][services][groups][color]"
)
 {
    auto conn = createMemoryDb();
    SqliteRepositoryStore repoStore(conn);
    SqliteGroupStore groupStore(conn);
    GroupService groupService(groupStore, repoStore);

    // Custom valid hex color on creation
    auto gColored = groupService.createGroup("POS", {}, "#34D399");
    REQUIRE(gColored.has_value());
    REQUIRE(gColored->color == "#34D399");
    REQUIRE(gColored->resolvedColor() == "#34D399");

    // Empty color uses deterministic palette fallback
    auto gAuto = groupService.createGroup("Backend");
    REQUIRE(gAuto.has_value());
    REQUIRE(gAuto->color.empty());
    const auto fallbackColor = gAuto->resolvedColor();
    REQUIRE(fallbackColor.size() == 7);
    REQUIRE(fallbackColor[0] == '#');
    REQUIRE(gAuto->resolvedColor() == fallbackColor);

    // Invalid hex color rejected on create and update
    auto badCreate = groupService.createGroup("Bad", {}, "not-a-color");
    REQUIRE_FALSE(badCreate.has_value());
    REQUIRE(badCreate.error().kind == GroupServiceError::Kind::InvalidColor);

    auto badUpdate = groupService.updateGroupColor(gAuto->id, "#12345");
    REQUIRE_FALSE(badUpdate.has_value());
    REQUIRE(badUpdate.error().kind == GroupServiceError::Kind::InvalidColor);

    // Valid update persists across reload
    auto updated = groupService.updateGroupColor(gAuto->id, "#FB7185");
    REQUIRE(updated.has_value());
    REQUIRE(updated->color == "#FB7185");

    auto reloaded = groupService.getGroup(gAuto->id);
    REQUIRE(reloaded.has_value());
    REQUIRE(reloaded->has_value());
    REQUIRE((*reloaded)->color == "#FB7185");
    REQUIRE((*reloaded)->resolvedColor() == "#FB7185");
}

TEST_CASE(
    "WorkspaceService validates, renames, and persists custom and fallback workspace colors",
    "[unit][services][workspaces][color]"
)
{
    auto conn = createMemoryDb();
    SqliteRepositoryStore repoStore(conn);
    SqliteGroupStore groupStore(conn);
    SqliteWorkspaceStore wsStore(conn);
    WorkspaceService wsService(wsStore, groupStore, repoStore);

    // Custom valid hex color on creation
    auto wsColored = wsService.createWorkspace("Platform", {}, {}, "#34D399");
    REQUIRE(wsColored.has_value());
    REQUIRE(wsColored->color == "#34D399");
    REQUIRE(wsColored->resolvedColor() == "#34D399");

    // Empty color uses deterministic palette fallback
    auto wsAuto = wsService.createWorkspace("Mobile");
    REQUIRE(wsAuto.has_value());
    REQUIRE(wsAuto->color.empty());
    const auto fallbackColor = wsAuto->resolvedColor();
    REQUIRE(fallbackColor.size() == 7);
    REQUIRE(fallbackColor[0] == '#');

    // Invalid hex color rejected on create and update
    auto badCreate = wsService.createWorkspace("Bad", {}, {}, "not-a-color");
    REQUIRE_FALSE(badCreate.has_value());
    REQUIRE(badCreate.error().kind == WorkspaceServiceError::Kind::InvalidColor);

    auto badUpdate = wsService.updateWorkspaceColor(wsAuto->id, "#12345");
    REQUIRE_FALSE(badUpdate.has_value());
    REQUIRE(badUpdate.error().kind == WorkspaceServiceError::Kind::InvalidColor);

    // Valid color update persists across reload
    auto updatedColor = wsService.updateWorkspaceColor(wsAuto->id, "#A78BFA");
    REQUIRE(updatedColor.has_value());
    REQUIRE(updatedColor->color == "#A78BFA");

    // Rename succeeds, rejects empty or duplicate names, and persists
    auto badEmptyRename = wsService.renameWorkspace(wsAuto->id, "");
    REQUIRE_FALSE(badEmptyRename.has_value());
    REQUIRE(badEmptyRename.error().kind == WorkspaceServiceError::Kind::InvalidName);

    auto badDupRename = wsService.renameWorkspace(wsAuto->id, "Platform");
    REQUIRE_FALSE(badDupRename.has_value());
    REQUIRE(badDupRename.error().kind == WorkspaceServiceError::Kind::DuplicateName);

    auto renamed = wsService.renameWorkspace(wsAuto->id, "Mobile Suite");
    REQUIRE(renamed.has_value());
    REQUIRE(renamed->name == "Mobile Suite");

    auto reloaded = wsService.getWorkspace(wsAuto->id);
    REQUIRE(reloaded.has_value());
    REQUIRE(reloaded->has_value());
    REQUIRE((*reloaded)->name == "Mobile Suite");
    REQUIRE((*reloaded)->color == "#A78BFA");
    REQUIRE((*reloaded)->resolvedColor() == "#A78BFA");
}

namespace
{
    /// Real store whose reads can be made to fail like a busy or broken database.
    class FlakyWorkspaceStore final : public gf::workspaces::ports::IWorkspaceStore
    {
    public:
        explicit FlakyWorkspaceStore(gf::workspaces::ports::IWorkspaceStore& inner) : m_inner(inner) {}
        bool failReads = false;
        int sessionSaves = 0;

        std::expected<void, gf::workspaces::ports::WorkspaceStoreError> save(const gf::workspaces::bo::Workspace& w) override
        {
            return m_inner.save(w);
        }
        std::expected<std::optional<gf::workspaces::bo::Workspace>, gf::workspaces::ports::WorkspaceStoreError>
        getById(const gf::workspaces::bo::WorkspaceId& id) override
        {
            if (failReads) return std::unexpected(gf::workspaces::ports::WorkspaceStoreError{.message = "database is locked"});
            return m_inner.getById(id);
        }
        std::expected<std::vector<gf::workspaces::bo::Workspace>, gf::workspaces::ports::WorkspaceStoreError> getAll() override
        {
            return m_inner.getAll();
        }
        std::expected<bool, gf::workspaces::ports::WorkspaceStoreError> remove(const gf::workspaces::bo::WorkspaceId& id) override
        {
            return m_inner.remove(id);
        }
        std::expected<void, gf::workspaces::ports::WorkspaceStoreError>
        saveSession(const gf::workspaces::bo::WorkspaceSession& s) override
        {
            ++sessionSaves;
            return m_inner.saveSession(s);
        }
        std::expected<std::optional<gf::workspaces::bo::WorkspaceSession>, gf::workspaces::ports::WorkspaceStoreError>
        getSession(const gf::workspaces::bo::WorkspaceId& id) override
        {
            if (failReads) return std::unexpected(gf::workspaces::ports::WorkspaceStoreError{.message = "database is locked"});
            return m_inner.getSession(id);
        }

    private:
        gf::workspaces::ports::IWorkspaceStore& m_inner;
    };
} // namespace

TEST_CASE("WorkspaceService reports store failures instead of 'not found' or a default session",
          "[unit][services][workspace]")
{
    auto conn = createMemoryDb();
    SqliteRepositoryStore repoStore(conn);
    SqliteGroupStore groupStore(conn);
    SqliteWorkspaceStore realStore(conn);
    FlakyWorkspaceStore wsStore(realStore);
    WorkspaceService wsService(wsStore, groupStore, repoStore);

    auto ws = wsService.createWorkspace("Daily");
    REQUIRE(ws.has_value());
    gf::workspaces::bo::WorkspaceSession session{.workspaceId = ws->id, .customStateJson = R"({"keep":true})"};
    REQUIRE(wsService.saveSession(session).has_value());
    const int savesBefore = wsStore.sessionSaves;

    wsStore.failReads = true;
    auto loaded = wsService.loadOrCreateSession(ws->id);
    REQUIRE_FALSE(loaded.has_value());
    CHECK(loaded.error().kind == gf::workspaces::bl::WorkspaceServiceError::Kind::StorageError);
    CHECK(wsStore.sessionSaves == savesBefore); // the saved session was not overwritten

    auto renamed = wsService.renameWorkspace(ws->id, "Other");
    REQUIRE_FALSE(renamed.has_value());
    CHECK(renamed.error().kind == gf::workspaces::bl::WorkspaceServiceError::Kind::StorageError);
    CHECK(renamed.error().message == "database is locked");

    wsStore.failReads = false;
    auto again = wsService.loadOrCreateSession(ws->id);
    REQUIRE(again.has_value());
    CHECK(again->customStateJson == R"({"keep":true})");
}

namespace
{
    class FlakyRepositoryStore final : public gf::repositories::ports::IRepositoryStore
    {
    public:
        explicit FlakyRepositoryStore(gf::repositories::ports::IRepositoryStore& inner) : m_inner(inner) {}
        bool failGetById = false;

        std::expected<void, gf::repositories::ports::RepositoryStoreError> save(
            const gf::repositories::bo::Repository& r) override
        {
            return m_inner.save(r);
        }
        std::expected<std::optional<gf::repositories::bo::Repository>, gf::repositories::ports::RepositoryStoreError>
        getById(const gf::repositories::bo::RepositoryId& id) override
        {
            if (failGetById)
            {
                return std::unexpected(gf::repositories::ports::RepositoryStoreError{
                    .kind = gf::repositories::ports::RepositoryStoreError::Kind::StorageError,
                    .message = "repo store busy"
                });
            }
            return m_inner.getById(id);
        }
        std::expected<std::optional<gf::repositories::bo::Repository>, gf::repositories::ports::RepositoryStoreError>
        getByPath(const std::filesystem::path& p) override
        {
            return m_inner.getByPath(p);
        }
        std::expected<std::vector<gf::repositories::bo::Repository>, gf::repositories::ports::RepositoryStoreError>
        getAll() override
        {
            return m_inner.getAll();
        }
        std::expected<bool, gf::repositories::ports::RepositoryStoreError>
        remove(const gf::repositories::bo::RepositoryId& id) override
        {
            return m_inner.remove(id);
        }
        std::expected<void, gf::repositories::ports::RepositoryStoreError>
        updatePath(const gf::repositories::bo::RepositoryId& id, const std::filesystem::path& newPath) override
        {
            return m_inner.updatePath(id, newPath);
        }

    private:
        gf::repositories::ports::IRepositoryStore& m_inner;
    };
} // namespace

TEST_CASE("WorkspaceService and GroupService propagate repoStore_.getById storage failures",
          "[unit][services][workspace][group]")
{
    auto conn = createMemoryDb();
    SqliteRepositoryStore realRepoStore(conn);
    FlakyRepositoryStore repoStore(realRepoStore);
    SqliteGroupStore groupStore(conn);
    SqliteWorkspaceStore realWsStore(conn);
    FlakyWorkspaceStore wsStore(realWsStore);

    gf::repositories::bo::Repository r1{
        .id = gf::repositories::bo::RepositoryId("repo-flaky-1"),
        .displayName = "Repo1",
        .localPath = std::filesystem::temp_directory_path() / "flaky_r1"
    };
    REQUIRE(realRepoStore.save(r1).has_value());

    GroupService groupService(groupStore, repoStore);
    WorkspaceService wsService(wsStore, groupStore, repoStore);

    auto grp = groupService.createGroup("Backend", {r1.id});
    REQUIRE(grp.has_value());
    auto ws = wsService.createWorkspace("Work", {grp->id}, {r1.id});
    REQUIRE(ws.has_value());

    // Simulate repoStore_.getById failing after setup
    repoStore.failGetById = true;

    auto wsRepos = wsService.resolveWorkspaceRepositories(ws->id);
    REQUIRE_FALSE(wsRepos.has_value());
    CHECK(wsRepos.error().kind == gf::workspaces::bl::WorkspaceServiceError::Kind::StorageError);
    CHECK(wsRepos.error().message == "repo store busy");

    auto qo = groupService.resolveQuickOpenContext({grp->id}, {r1.id});
    REQUIRE_FALSE(qo.has_value());
    CHECK(qo.error().kind == gf::groups::bl::GroupServiceError::Kind::StorageError);
    CHECK(qo.error().message == "repo store busy");

    // createDefaultSession (reached via loadOrCreateSession when no session exists) must propagate the error
    // instead of saving an empty default session
    auto wsNoSession = wsService.createWorkspace("Fresh");
    REQUIRE(wsNoSession.has_value());
    repoStore.failGetById = false;
    REQUIRE(wsService.updateWorkspaceComposition(wsNoSession->id, {}, {r1.id}).has_value());
    // Delete the initial session directly so loadOrCreateSession invokes createDefaultSession
    REQUIRE(conn.execute("DELETE FROM workspace_sessions WHERE workspace_id = '" + wsNoSession->id.value() + "'").has_value());
    const int savesBefore = wsStore.sessionSaves;
    repoStore.failGetById = true;
    auto defaultSessionRes = wsService.loadOrCreateSession(wsNoSession->id);
    REQUIRE_FALSE(defaultSessionRes.has_value());
    CHECK(defaultSessionRes.error().kind == gf::workspaces::bl::WorkspaceServiceError::Kind::StorageError);
    CHECK(wsStore.sessionSaves == savesBefore);
}
