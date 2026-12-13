#include "infrastructure/persistence/sqlite/migrations/schema_migrator.hpp"
#include "infrastructure/persistence/sqlite/connection/sqlite_statement.hpp"
#include "core/shared/time_utils.hpp"

#include <array>
#include <string_view>

namespace gf::infra::persistence::sqlite
{
    namespace
    {
        constexpr std::string_view kCreateMigrationTableSql = R"(
CREATE TABLE IF NOT EXISTS schema_migrations (
    version INTEGER PRIMARY KEY,
    applied_at_ms INTEGER NOT NULL
);
)";

        constexpr std::string_view kMigrationV1Sql = R"(
-- 1. Repositories
CREATE TABLE IF NOT EXISTS repositories (
    id TEXT PRIMARY KEY,
    display_name TEXT NOT NULL,
    local_path TEXT NOT NULL UNIQUE,
    path_status INTEGER NOT NULL DEFAULT 0,
    registered_at_ms INTEGER NOT NULL,
    last_accessed_at_ms INTEGER NOT NULL
);

-- 2. Groups
CREATE TABLE IF NOT EXISTS groups (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    created_at_ms INTEGER NOT NULL,
    updated_at_ms INTEGER NOT NULL
);

-- 3. Group Repositories (N:N join con ordine)
CREATE TABLE IF NOT EXISTS group_repositories (
    group_id TEXT NOT NULL,
    repository_id TEXT NOT NULL,
    sort_order INTEGER NOT NULL,
    PRIMARY KEY (group_id, repository_id),
    FOREIGN KEY (group_id) REFERENCES groups(id) ON DELETE CASCADE,
    FOREIGN KEY (repository_id) REFERENCES repositories(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_group_repo_sort ON group_repositories(group_id, sort_order);
CREATE INDEX IF NOT EXISTS idx_group_repo_repo ON group_repositories(repository_id);

-- 4. Workspaces
CREATE TABLE IF NOT EXISTS workspaces (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL UNIQUE,
    created_at_ms INTEGER NOT NULL,
    updated_at_ms INTEGER NOT NULL
);

-- 5. Workspace Groups (N:N join con ordine)
CREATE TABLE IF NOT EXISTS workspace_groups (
    workspace_id TEXT NOT NULL,
    group_id TEXT NOT NULL,
    sort_order INTEGER NOT NULL,
    PRIMARY KEY (workspace_id, group_id),
    FOREIGN KEY (workspace_id) REFERENCES workspaces(id) ON DELETE CASCADE,
    FOREIGN KEY (group_id) REFERENCES groups(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_workspace_group_sort ON workspace_groups(workspace_id, sort_order);

-- 6. Workspace Repositories (repo diretti con ordine)
CREATE TABLE IF NOT EXISTS workspace_repositories (
    workspace_id TEXT NOT NULL,
    repository_id TEXT NOT NULL,
    sort_order INTEGER NOT NULL,
    PRIMARY KEY (workspace_id, repository_id),
    FOREIGN KEY (workspace_id) REFERENCES workspaces(id) ON DELETE CASCADE,
    FOREIGN KEY (repository_id) REFERENCES repositories(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_workspace_repo_sort ON workspace_repositories(workspace_id, sort_order);

-- 7. Workspace Sessions (1:1 con Workspace)
CREATE TABLE IF NOT EXISTS workspace_sessions (
    workspace_id TEXT PRIMARY KEY,
    schema_version INTEGER NOT NULL DEFAULT 1,
    opened_repository_ids TEXT NOT NULL,
    active_repository_id TEXT,
    left_sidebar_collapsed INTEGER NOT NULL DEFAULT 0,
    right_sidebar_collapsed INTEGER NOT NULL DEFAULT 0,
    left_sidebar_width REAL NOT NULL DEFAULT 260.0,
    right_sidebar_width REAL NOT NULL DEFAULT 360.0,
    active_view TEXT NOT NULL DEFAULT 'graph',
    custom_state_json TEXT NOT NULL DEFAULT '{}',
    updated_at_ms INTEGER NOT NULL,
    FOREIGN KEY (workspace_id) REFERENCES workspaces(id) ON DELETE CASCADE
);
)";

        constexpr std::string_view kMigrationV2Sql = R"(
-- 8. Git Provider Profiles
CREATE TABLE IF NOT EXISTS git_provider_profiles (
    id TEXT PRIMARY KEY,
    provider_type TEXT NOT NULL,
    display_name TEXT NOT NULL,
    host TEXT NOT NULL,
    username TEXT NOT NULL DEFAULT '',
    encrypted_token TEXT NOT NULL DEFAULT '',
    token_salt TEXT NOT NULL DEFAULT '',
    token_iv TEXT NOT NULL DEFAULT '',
    token_tag TEXT NOT NULL DEFAULT '',
    preferred_protocol TEXT NOT NULL DEFAULT 'ssh',
    custom_api_url TEXT NOT NULL DEFAULT '',
    created_at_ms INTEGER NOT NULL,
    updated_at_ms INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_git_provider_host ON git_provider_profiles(host);
)";

        constexpr std::string_view kMigrationV3Sql = R"(
-- 9. Optional custom accent color on repository groups
ALTER TABLE groups ADD COLUMN color TEXT NOT NULL DEFAULT '';
)";

        constexpr std::string_view kMigrationV4Sql = R"(
-- 10. Optional custom accent color on workspaces
ALTER TABLE workspaces ADD COLUMN color TEXT NOT NULL DEFAULT '';
)";

        constexpr std::string_view kMigrationV5Sql = R"(
-- 11. Application settings (key/value)
CREATE TABLE IF NOT EXISTS app_settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL,
    updated_at_ms INTEGER NOT NULL
);
)";

        constexpr std::string_view kMigrationV6Sql = R"(
-- 12. Terminal command history (one row per distinct command per repository)
CREATE TABLE IF NOT EXISTS terminal_history (
    repository_id TEXT NOT NULL,
    command TEXT NOT NULL,
    working_dir TEXT NOT NULL DEFAULT '',
    last_used_at_ms INTEGER NOT NULL,
    use_count INTEGER NOT NULL DEFAULT 1,
    PRIMARY KEY (repository_id, command),
    FOREIGN KEY (repository_id) REFERENCES repositories(id) ON DELETE CASCADE
);
CREATE INDEX IF NOT EXISTS idx_terminal_history_recent
    ON terminal_history(repository_id, last_used_at_ms DESC);
)";

        struct MigrationStep
        {
            int version;
            std::string_view sql;
        };

        // Ordered by version. Append new migrations here.
        constexpr std::array<MigrationStep, 6> kMigrations{{
            {1, kMigrationV1Sql},
            {2, kMigrationV2Sql},
            {3, kMigrationV3Sql},
            {4, kMigrationV4Sql},
            {5, kMigrationV5Sql},
            {6, kMigrationV6Sql},
        }};

        std::expected<void, SqliteError> applyMigrationStep(SqliteConnection& conn,
                                                            const int version,
                                                            const std::string_view sql)
        {
            auto tx = SqliteTransaction::begin(conn);
            if (!tx)
            {
                return std::unexpected(tx.error());
            }

            if (const auto execRes = conn.execute(sql); !execRes)
            {
                return std::unexpected(execRes.error());
            }

            const auto nowMs = core::currentUnixMs();

            auto recordStmt = SqliteStatement::prepare(
                conn, "INSERT INTO schema_migrations (version, applied_at_ms) VALUES (?, ?);");
            if (!recordStmt)
            {
                return std::unexpected(recordStmt.error());
            }
            if (const auto bindVer = recordStmt->bindInt(1, version); !bindVer)
            {
                return std::unexpected(bindVer.error());
            }
            if (const auto bindTs = recordStmt->bindInt64(2, nowMs); !bindTs)
            {
                return std::unexpected(bindTs.error());
            }
            if (const auto stepRes = recordStmt->step(); !stepRes)
            {
                return std::unexpected(stepRes.error());
            }

            if (const auto commitRes = tx->commit(); !commitRes)
            {
                return std::unexpected(commitRes.error());
            }
            return {};
        }
    } // namespace

    std::expected<int, SqliteError>
    SchemaMigrator::getCurrentVersion(SqliteConnection& conn)
    {
        if (const auto initRes = conn.execute(kCreateMigrationTableSql); !initRes)
        {
            return std::unexpected(initRes.error());
        }

        auto stmtRes = SqliteStatement::prepare(
            conn, "SELECT COALESCE(MAX(version), 0) FROM schema_migrations;");
        if (!stmtRes)
        {
            return std::unexpected(stmtRes.error());
        }

        auto stepRes = stmtRes->step();
        if (!stepRes)
        {
            return std::unexpected(stepRes.error());
        }
        if (*stepRes)
        {
            return stmtRes->getInt(0);
        }
        return 0;
    }

    std::expected<void, SqliteError>
    SchemaMigrator::migrateToLatest(SqliteConnection& conn)
    {
        auto curVer = getCurrentVersion(conn);
        if (!curVer)
        {
            return std::unexpected(curVer.error());
        }

        for (const auto& [version, sql] : kMigrations)
        {
            if (*curVer >= version)
            {
                continue;
            }
            if (const auto res = applyMigrationStep(conn, version, sql); !res)
            {
                return std::unexpected(res.error());
            }
        }

        return {};
    }
} // namespace gf::infra::persistence::sqlite
