#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bl/settings_service.hpp"
#include "support/fake_settings_store.hpp"

using namespace gf::settings::bo;
using gf::settings::bl::SettingsService;
using gf::settings::bl::SettingsServiceError;
using gf::tests::FakeSettingsStore;

TEST_CASE("SettingsService loads defaults from an empty store", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE(*loaded == AppSettings{});
}

TEST_CASE("SettingsService persists and reloads typed values", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setLanguage(AppLanguage::Italian));
    REQUIRE(service.setCloneDefaultParentFolder("D:/Projects"));
    REQUIRE(service.setMultiSelectScope(MultiSelectScope::CrossBranch));
    REQUIRE(service.setHomeColumnVisible(HomeColumn::Groups, false));
    REQUIRE(service.setTheme(AppTheme::Light));
    REQUIRE(service.setMultiDigitTabNumbers(true));
    REQUIRE(service.setTabNumberDelayMs(600));

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->language == AppLanguage::Italian);
    REQUIRE(loaded->cloneDefaultParentFolder == "D:/Projects");
    REQUIRE(loaded->multiSelectScope == MultiSelectScope::CrossBranch);
    REQUIRE(loaded->showRepositories);
    REQUIRE_FALSE(loaded->showGroups);
    REQUIRE(loaded->showWorkspaces);
    REQUIRE(loaded->theme == AppTheme::Light);
    REQUIRE(loaded->multiDigitTabNumbers);
    REQUIRE(loaded->tabNumberDelayMs == 600);
    REQUIRE(store.data.at("tabs.number_delay_ms") == "600");
    REQUIRE(store.data.at("general.language") == "it");
    REQUIRE(store.data.at("appearance.theme") == "light");
}

TEST_CASE("SettingsService ignores invalid persisted values", "[unit][settings][service]")
{
    FakeSettingsStore store;
    store.data["general.language"] = "klingon";
    store.data["commits.multi_select_scope"] = "nope";
    store.data["appearance.home.show_groups"] = "maybe";
    store.data["appearance.theme"] = "neon";
    store.data["tabs.multi_digit_numbers"] = "sometimes";
    store.data["tabs.number_delay_ms"] = "soon";
    const SettingsService service(store);

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE(*loaded == AppSettings{});
}

TEST_CASE("SettingsService refuses to hide the last visible Home column", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setHomeColumnVisible(HomeColumn::Repositories, false));
    REQUIRE(service.setHomeColumnVisible(HomeColumn::Groups, false));

    const auto res = service.setHomeColumnVisible(HomeColumn::Workspaces, false);
    REQUIRE_FALSE(res.has_value());
    REQUIRE(res.error().kind == SettingsServiceError::Kind::LastVisibleHomeColumn);
    REQUIRE(service.loadAll()->showWorkspaces);

    // Showing a column again is always allowed.
    REQUIRE(service.setHomeColumnVisible(HomeColumn::Repositories, true));
}

TEST_CASE("SettingsService repairs a state with every column hidden", "[unit][settings][service]")
{
    FakeSettingsStore store;
    store.data["appearance.home.show_repositories"] = "false";
    store.data["appearance.home.show_groups"] = "false";
    store.data["appearance.home.show_workspaces"] = "false";
    const SettingsService service(store);

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->hasVisibleHomeColumn());
}

TEST_CASE("SettingsService reports whether a language was ever stored", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.isLanguageConfigured().value() == false);

    store.data["general.language"] = "klingon"; // invalid value does not count
    REQUIRE(service.isLanguageConfigured().value() == false);

    REQUIRE(service.setLanguage(AppLanguage::English));
    REQUIRE(service.isLanguageConfigured().value() == true);

    store.failing = true;
    REQUIRE_FALSE(service.isLanguageConfigured().has_value());
}

TEST_CASE("SettingsService tracks the legacy import flag", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.isLegacyImportDone().value() == false);
    REQUIRE(service.markLegacyImportDone());
    REQUIRE(service.isLegacyImportDone().value() == true);
}

TEST_CASE("SettingsService maps storage failures", "[unit][settings][service]")
{
    FakeSettingsStore store;
    store.failing = true;
    const SettingsService service(store);

    const auto loaded = service.loadAll();
    REQUIRE_FALSE(loaded.has_value());
    REQUIRE(loaded.error().kind == SettingsServiceError::Kind::StorageError);
    REQUIRE(loaded.error().message == "boom");
    REQUIRE_FALSE(service.setLanguage(AppLanguage::Italian).has_value());
}

TEST_CASE("SettingsService keeps the tab number delay within its range", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setTabNumberDelayMs(5));
    REQUIRE(service.loadAll()->tabNumberDelayMs == kMinTabNumberDelayMs);
    REQUIRE(service.setTabNumberDelayMs(60000));
    REQUIRE(service.loadAll()->tabNumberDelayMs == kMaxTabNumberDelayMs);

    // An out-of-range value written by hand is clamped on load
    store.data["tabs.number_delay_ms"] = "50";
    REQUIRE(service.loadAll()->tabNumberDelayMs == kMinTabNumberDelayMs);
}
