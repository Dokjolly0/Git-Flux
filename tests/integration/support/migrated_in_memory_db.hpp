#pragma once

#include <catch2/catch_test_macros.hpp>

#include "infrastructure/persistence/sqlite/connection/sqlite_connection.hpp"
#include "infrastructure/persistence/sqlite/migrations/schema_migrator.hpp"

#include <utility>

namespace gf::tests
{
    /// Opens an in-memory SQLite database migrated to the latest schema version.
    inline gf::infra::persistence::sqlite::SqliteConnection createMigratedInMemoryDb()
    {
        using namespace gf::infra::persistence::sqlite;
        auto connRes = SqliteConnection::openInMemory();
        REQUIRE(connRes.has_value());
        const auto migRes = SchemaMigrator::migrateToLatest(*connRes);
        REQUIRE(migRes.has_value());
        return std::move(*connRes);
    }
} // namespace gf::tests
