#include <catch2/catch_test_macros.hpp>

#include "core/modules/groups/bo/group.hpp"
#include "core/modules/settings/bl/settings_service.hpp"
#include "infrastructure/persistence/groups/sqlite_group_store.hpp"
#include "infrastructure/persistence/settings/sqlite_settings_store.hpp"
#include "infrastructure/persistence/sqlite/migrations/schema_migrator.hpp"
#include "support/migrated_in_memory_db.hpp"

using namespace gf::infra::persistence::sqlite;
using gf::infra::persistence::settings::SqliteSettingsStore;
using gf::tests::createMigratedInMemoryDb;

TEST_CASE("SqliteSettingsStore get returns nullopt for a missing key", "[integration][sqlite][settings]")
{
    auto conn = createMigratedInMemoryDb();
    SqliteSettingsStore store(conn);

    const auto res = store.get("general.language");
    REQUIRE(res.has_value());
    REQUIRE_FALSE(res->has_value());
}

TEST_CASE("SqliteSettingsStore set upserts and get reads back", "[integration][sqlite][settings]")
{
    auto conn = createMigratedInMemoryDb();
    SqliteSettingsStore store(conn);

    REQUIRE(store.set("general.language", "it").has_value());
    REQUIRE(store.get("general.language").value().value() == "it");

    REQUIRE(store.set("general.language", "en").has_value());
    REQUIRE(store.get("general.language").value().value() == "en");

    const auto all = store.getAll();
    REQUIRE(all.has_value());
    REQUIRE(all->size() == 1);
}

TEST_CASE("SqliteSettingsStore stores empty and non-ASCII values", "[integration][sqlite][settings]")
{
    auto conn = createMigratedInMemoryDb();
    SqliteSettingsStore store(conn);

    REQUIRE(store.set("general.clone_default_parent_folder", "").has_value());
    REQUIRE(store.get("general.clone_default_parent_folder").value().value().empty());

    REQUIRE(store.set("general.clone_default_parent_folder", "D:/Progetti/perch\xC3\xA9").has_value());
    REQUIRE(store.get("general.clone_default_parent_folder").value().value() == "D:/Progetti/perch\xC3\xA9");
}

TEST_CASE("SqliteSettingsStore getAll is ordered by key and remove reports deletion",
          "[integration][sqlite][settings]")
{
    auto conn = createMigratedInMemoryDb();
    SqliteSettingsStore store(conn);

    REQUIRE(store.set("b.key", "2").has_value());
    REQUIRE(store.set("a.key", "1").has_value());

    const auto all = store.getAll();
    REQUIRE(all.has_value());
    REQUIRE(all->size() == 2);
    REQUIRE((*all)[0].first == "a.key");
    REQUIRE((*all)[1].first == "b.key");

    REQUIRE(store.remove("a.key").value());
    REQUIRE_FALSE(store.remove("a.key").value());
    REQUIRE_FALSE(store.get("a.key").value().has_value());
}

TEST_CASE("SettingsService round-trips through the SQLite store", "[integration][sqlite][settings]")
{
    auto conn = createMigratedInMemoryDb();
    SqliteSettingsStore store(conn);
    const gf::settings::bl::SettingsService service(store);

    namespace bo = gf::settings::bo;
    REQUIRE(service.setLanguage(bo::AppLanguage::Italian).has_value());
    REQUIRE(service.setMultiSelectScope(bo::MultiSelectScope::CrossBranch).has_value());
    REQUIRE(service.setHomeColumnVisible(bo::HomeColumn::Workspaces, false).has_value());

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->language == bo::AppLanguage::Italian);
    REQUIRE(loaded->multiSelectScope == bo::MultiSelectScope::CrossBranch);
    REQUIRE_FALSE(loaded->showWorkspaces);
}

TEST_CASE("Migration V5 creates app_settings and keeps existing data when upgrading from V4",
          "[integration][sqlite][settings][migrator]")
{
    auto conn = createMigratedInMemoryDb();

    gf::infra::persistence::groups::SqliteGroupStore groupStore(conn);
    gf::groups::bo::Group group;
    group.id = gf::groups::bo::GroupId("g1");
    group.name = "Legacy group";
    REQUIRE(groupStore.save(group).has_value());

    // Simulate a database that was last migrated to V4.
    REQUIRE(conn.execute("DROP TABLE terminal_history;").has_value());
    REQUIRE(conn.execute("DROP TABLE app_settings;").has_value());
    REQUIRE(conn.execute("DELETE FROM schema_migrations WHERE version >= 5;").has_value());
    REQUIRE(SchemaMigrator::getCurrentVersion(conn).value() == 4);

    REQUIRE(SchemaMigrator::migrateToLatest(conn).has_value());
    REQUIRE(SchemaMigrator::getCurrentVersion(conn).value() >= 5);

    SqliteSettingsStore store(conn);
    REQUIRE(store.set("general.language", "it").has_value());
    REQUIRE(groupStore.getById(gf::groups::bo::GroupId("g1")).value().has_value());
}

TEST_CASE("SqliteSettingsStore setMany stores every entry or none", "[integration][sqlite][settings]")
{
    auto conn = createMigratedInMemoryDb();
    SqliteSettingsStore store(conn);
    REQUIRE(store.set("a.key", "old").has_value());

    const std::vector<gf::settings::ports::SettingEntry> both{{"a.key", "new"}, {"b.key", "2"}};
    REQUIRE(store.setMany(both).has_value());
    CHECK(store.get("a.key").value().value() == "new");
    CHECK(store.get("b.key").value().value() == "2");

    // The last write fails: the earlier one in the same call is rolled back.
    REQUIRE(conn.execute("CREATE TRIGGER reject_c BEFORE INSERT ON app_settings WHEN NEW.key = 'c.key' "
                         "BEGIN SELECT RAISE(ABORT, 'rejected'); END;").has_value());
    const std::vector<gf::settings::ports::SettingEntry> failing{{"a.key", "lost"}, {"c.key", "3"}};
    REQUIRE_FALSE(store.setMany(failing).has_value());
    CHECK(store.get("a.key").value().value() == "new");
    CHECK_FALSE(store.get("c.key").value().has_value());
    REQUIRE(store.set("d.key", "after").has_value()); // the connection is usable again
}
