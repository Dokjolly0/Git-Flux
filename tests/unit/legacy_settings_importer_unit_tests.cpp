#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bl/settings_service.hpp"
#include "desktop/services/legacy_settings_importer.hpp"
#include "support/fake_settings_store.hpp"

#include <QSettings>
#include <QTemporaryDir>

using gf::desktop::LegacySettingsImporter;
using gf::settings::bl::SettingsService;
using gf::tests::FakeSettingsStore;

namespace
{
    struct LegacyFixture
    {
        QTemporaryDir dir;
        QSettings legacy{dir.filePath(QStringLiteral("legacy.ini")), QSettings::IniFormat};
    };
} // namespace

TEST_CASE("LegacySettingsImporter copies legacy values into the store and removes them",
          "[unit][settings][importer]")
{
    LegacyFixture fx;
    REQUIRE(fx.dir.isValid());
    fx.legacy.setValue(QStringLiteral("home/showRepositories"), true);
    fx.legacy.setValue(QStringLiteral("home/showGroups"), false);
    fx.legacy.setValue(QStringLiteral("home/showWorkspaces"), true);
    fx.legacy.setValue(QStringLiteral("clone/lastDestinationParentFolder"), QStringLiteral("D:/Projects"));

    FakeSettingsStore store;
    const SettingsService service(store);

    const auto res = LegacySettingsImporter::run(fx.legacy, service);
    REQUIRE(res.has_value());
    CHECK_FALSE(res->alreadyDone);
    CHECK(res->importedCount == 4);

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->showRepositories);
    CHECK_FALSE(loaded->showGroups);
    CHECK(loaded->showWorkspaces);
    CHECK(loaded->cloneDefaultParentFolder == "D:/Projects");

    CHECK_FALSE(fx.legacy.contains(QStringLiteral("home/showGroups")));
    CHECK_FALSE(fx.legacy.contains(QStringLiteral("clone/lastDestinationParentFolder")));
    CHECK(service.isLegacyImportDone().value());
}

TEST_CASE("LegacySettingsImporter runs only once", "[unit][settings][importer]")
{
    LegacyFixture fx;
    REQUIRE(fx.dir.isValid());
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(LegacySettingsImporter::run(fx.legacy, service).has_value());

    // Values added after the first run must not be imported again.
    fx.legacy.setValue(QStringLiteral("home/showGroups"), false);
    const auto second = LegacySettingsImporter::run(fx.legacy, service);
    REQUIRE(second.has_value());
    CHECK(second->alreadyDone);
    CHECK(second->importedCount == 0);
    CHECK(service.loadAll()->showGroups);
}

TEST_CASE("LegacySettingsImporter keeps defaults when no legacy values exist", "[unit][settings][importer]")
{
    LegacyFixture fx;
    REQUIRE(fx.dir.isValid());
    FakeSettingsStore store;
    const SettingsService service(store);

    const auto res = LegacySettingsImporter::run(fx.legacy, service);
    REQUIRE(res.has_value());
    CHECK(res->importedCount == 0);
    CHECK(service.loadAll().value() == gf::settings::bo::AppSettings{});
    CHECK(service.isLegacyImportDone().value());
}

TEST_CASE("LegacySettingsImporter ignores a corrupted all-hidden legacy state", "[unit][settings][importer]")
{
    LegacyFixture fx;
    REQUIRE(fx.dir.isValid());
    fx.legacy.setValue(QStringLiteral("home/showRepositories"), false);
    fx.legacy.setValue(QStringLiteral("home/showGroups"), false);
    fx.legacy.setValue(QStringLiteral("home/showWorkspaces"), false);

    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(LegacySettingsImporter::run(fx.legacy, service).has_value());
    CHECK(service.loadAll()->hasVisibleHomeColumn());
}

TEST_CASE("LegacySettingsImporter retries after a storage failure", "[unit][settings][importer]")
{
    LegacyFixture fx;
    REQUIRE(fx.dir.isValid());
    fx.legacy.setValue(QStringLiteral("clone/lastDestinationParentFolder"), QStringLiteral("D:/Projects"));

    FakeSettingsStore store;
    const SettingsService service(store);

    store.failing = true;
    CHECK_FALSE(LegacySettingsImporter::run(fx.legacy, service).has_value());
    CHECK(fx.legacy.contains(QStringLiteral("clone/lastDestinationParentFolder")));

    store.failing = false;
    const auto retry = LegacySettingsImporter::run(fx.legacy, service);
    REQUIRE(retry.has_value());
    CHECK(service.loadAll()->cloneDefaultParentFolder == "D:/Projects");
}
