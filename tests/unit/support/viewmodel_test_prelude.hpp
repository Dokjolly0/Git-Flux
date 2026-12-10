#pragma once

// Common includes, namespaces and fixtures shared by the ViewModel unit tests.

#include <catch2/catch_test_macros.hpp>
#include "desktop/viewmodels/repository_list_model.hpp"
#include "desktop/viewmodels/group_list_model.hpp"
#include "desktop/viewmodels/workspace_list_model.hpp"
#include "desktop/viewmodels/home_hub_viewmodel.hpp"
#include "desktop/viewmodels/quick_open_viewmodel.hpp"
#include "desktop/viewmodels/diff_line_list_model.hpp"
#include "desktop/services/serial_git_executor.hpp"
#include "desktop/viewmodels/working_tree_viewmodel.hpp"
#include "desktop/viewmodels/commit_box_viewmodel.hpp"
#include "desktop/viewmodels/diff_viewmodel.hpp"
#include "desktop/viewmodels/branch_list_model.hpp"
#include "desktop/viewmodels/commit_history_list_model.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/stash_list_model.hpp"
#include "desktop/viewmodels/stash_manager_viewmodel.hpp"
#include "desktop/viewmodels/conflict_hunk_list_model.hpp"
#include "desktop/viewmodels/conflict_resolver_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "desktop/viewmodels/batch_operations_viewmodel.hpp"
#include "desktop/bootstrap/app_bootstrap.hpp"
#include "qt_test_app.hpp"
#include "core/modules/git/ports/repository_git_ops.hpp"
#include "core/modules/git/ports/fs_watcher_port.hpp"
#include "core/modules/git/bl/git_working_tree_service.hpp"
#include "core/modules/git/bl/git_staging_service.hpp"
#include "core/modules/git/bl/git_diff_service.hpp"
#include "core/modules/git/bl/git_branch_service.hpp"
#include "core/modules/git/bl/git_history_service.hpp"
#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/git/bl/git_stash_service.hpp"
#include "core/modules/git/bl/git_rebase_service.hpp"
#include "core/modules/git/bl/git_conflict_service.hpp"
#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "core/modules/git/bl/multi_repo_batch_coordinator.hpp"
#include "core/modules/tasks/bl/background_task_runner.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <QThread>
#include <utility>
#include <set>
#include <thread>
#include "infrastructure/persistence/sqlite/connection/sqlite_connection.hpp"
#include "infrastructure/persistence/sqlite/migrations/schema_migrator.hpp"
#include "infrastructure/persistence/repositories/sqlite_repository_store.hpp"
#include "infrastructure/persistence/groups/sqlite_group_store.hpp"
#include "infrastructure/persistence/workspaces/sqlite_workspace_store.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QElapsedTimer>
#include <QTest>
#include <filesystem>
#include <memory>
#include "desktop/viewmodels/remote_repo_list_model.hpp"
#include "desktop/viewmodels/git_profiles_viewmodel.hpp"
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>
#include <fstream>
#include "desktop/services/diff_file_inspector.hpp"
#include "desktop/services/diff_image_provider.hpp"
#include <QBuffer>
#include <QImage>

using namespace gf::desktop;
using namespace gf::infra::persistence::sqlite;
using namespace gf::infra::persistence::repositories;
using namespace gf::infra::persistence::groups;
using namespace gf::infra::persistence::workspaces;
using namespace gf::repositories::bo;
using namespace gf::repositories::bl;
using namespace gf::groups::bo;
using namespace gf::groups::bl;
using namespace gf::workspaces::bo;
using namespace gf::workspaces::bl;

using gf::tests::ensureQtApp;

struct TestContext
{
    std::filesystem::path tempDir;
    std::filesystem::path repoAPath;
    std::filesystem::path repoBPath;
    std::filesystem::path repoCPath;

    SqliteConnection connection;
    std::unique_ptr<SqliteRepositoryStore> repoStore;
    std::unique_ptr<SqliteGroupStore> groupStore;
    std::unique_ptr<SqliteWorkspaceStore> workspaceStore;

    std::unique_ptr<RepositoryService> repoService;
    std::unique_ptr<GroupService> groupService;
    std::unique_ptr<WorkspaceService> workspaceService;

    TestContext()
    {
        ensureQtApp();

        auto connResult = SqliteConnection::openInMemory();
        REQUIRE(connResult.has_value());
        connection = std::move(*connResult);

        auto migResult = SchemaMigrator::migrateToLatest(connection);
        REQUIRE(migResult.has_value());

        repoStore = std::make_unique<SqliteRepositoryStore>(connection);
        groupStore = std::make_unique<SqliteGroupStore>(connection);
        workspaceStore = std::make_unique<SqliteWorkspaceStore>(connection);

        repoService = std::make_unique<RepositoryService>(*repoStore);
        groupService = std::make_unique<GroupService>(*groupStore, *repoStore);
        workspaceService = std::make_unique<WorkspaceService>(*workspaceStore, *groupStore, *repoStore);

        tempDir = std::filesystem::temp_directory_path() / "gf_vm_test_env";
        std::filesystem::remove_all(tempDir);
        std::filesystem::create_directories(tempDir);
        {
            std::error_code ec;
            if (const auto canonical = std::filesystem::weakly_canonical(tempDir, ec); !ec)
            {
                tempDir = canonical;
            }
        }

        repoAPath = tempDir / "repo_alpha";
        repoBPath = tempDir / "repo_beta";
        repoCPath = tempDir / "repo_gamma";

        std::filesystem::create_directories(repoAPath / ".git");
        std::filesystem::create_directories(repoBPath / ".git");
        std::filesystem::create_directories(repoCPath / ".git");
    }

    ~TestContext()
    {
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
    }
};
