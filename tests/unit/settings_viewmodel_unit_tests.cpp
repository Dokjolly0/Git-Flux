#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bl/settings_service.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "support/fake_settings_store.hpp"

#include <QSignalSpy>
#include <QVariantMap>

using gf::desktop::SettingsViewModel;
using gf::settings::bl::SettingsService;
using gf::tests::FakeSettingsStore;

TEST_CASE("SettingsViewModel exposes defaults and the supported languages", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    CHECK(vm.language() == QStringLiteral("en"));
    CHECK(vm.cloneDefaultParentFolder().isEmpty());
    CHECK(vm.showRepositories());
    CHECK(vm.showGroups());
    CHECK(vm.showWorkspaces());
    CHECK(vm.multiSelectViewMode() == QStringLiteral("total"));
    CHECK(vm.lastError().isEmpty());

    const auto languages = vm.availableLanguages();
    REQUIRE(languages.size() == 2);
    CHECK(languages[0].toMap().value(QStringLiteral("code")).toString() == QStringLiteral("en"));
    CHECK(languages[1].toMap().value(QStringLiteral("code")).toString() == QStringLiteral("it"));
    CHECK(languages[1].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Italiano"));
}

TEST_CASE("SettingsViewModel loads persisted values", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    store.data["general.language"] = "it";
    store.data["commits.multi_select_view_mode"] = "by_commit";
    store.data["appearance.home.show_groups"] = "false";
    const SettingsService service(store);

    SettingsViewModel vm(service);
    CHECK(vm.language() == QStringLiteral("it"));
    CHECK(vm.multiSelectViewMode() == QStringLiteral("by_commit"));
    CHECK_FALSE(vm.showGroups());
}

TEST_CASE("SettingsViewModel persists changes and emits signals", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    QSignalSpy languageSpy(&vm, &SettingsViewModel::languageChanged);
    QSignalSpy folderSpy(&vm, &SettingsViewModel::cloneDefaultParentFolderChanged);
    QSignalSpy modeSpy(&vm, &SettingsViewModel::multiSelectViewModeChanged);
    QSignalSpy groupsSpy(&vm, &SettingsViewModel::showGroupsChanged);

    vm.setLanguage(QStringLiteral("it"));
    vm.setCloneDefaultParentFolder(QStringLiteral("  D:/Projects  "));
    vm.setMultiSelectViewMode(QStringLiteral("by_commit"));
    vm.setShowGroups(false);

    CHECK(languageSpy.count() == 1);
    CHECK(languageSpy.first().first().toString() == QStringLiteral("it"));
    CHECK(folderSpy.count() == 1);
    CHECK(vm.cloneDefaultParentFolder() == QStringLiteral("D:/Projects"));
    CHECK(modeSpy.count() == 1);
    CHECK(groupsSpy.count() == 1);

    CHECK(store.data.at("general.language") == "it");
    CHECK(store.data.at("general.clone_default_parent_folder") == "D:/Projects");
    CHECK(store.data.at("commits.multi_select_view_mode") == "by_commit");
    CHECK(store.data.at("appearance.home.show_groups") == "false");
}

TEST_CASE("SettingsViewModel does not emit when the value is unchanged or invalid", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    QSignalSpy languageSpy(&vm, &SettingsViewModel::languageChanged);
    QSignalSpy modeSpy(&vm, &SettingsViewModel::multiSelectViewModeChanged);

    vm.setLanguage(QStringLiteral("en")); // already English
    vm.setLanguage(QStringLiteral("xx")); // unsupported
    vm.setMultiSelectViewMode(QStringLiteral("bogus"));

    CHECK(languageSpy.isEmpty());
    CHECK(modeSpy.isEmpty());
    CHECK(vm.language() == QStringLiteral("en"));
    CHECK(store.data.empty());
}

TEST_CASE("SettingsViewModel rejects hiding the last Home column and resyncs", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    vm.setShowRepositories(false);
    vm.setShowGroups(false);

    QSignalSpy errorSpy(&vm, &SettingsViewModel::lastErrorChanged);
    QSignalSpy workspacesSpy(&vm, &SettingsViewModel::showWorkspacesChanged);

    vm.setShowWorkspaces(false);

    CHECK(vm.showWorkspaces());
    CHECK_FALSE(vm.lastError().isEmpty());
    CHECK(errorSpy.count() == 1);
    CHECK(workspacesSpy.count() == 1); // resync emission with the unchanged value
    CHECK(workspacesSpy.first().first().toBool());

    // A later successful change clears the error.
    vm.setShowRepositories(true);
    CHECK(vm.lastError().isEmpty());
}

TEST_CASE("SettingsViewModel keeps the previous value on storage failure", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    store.failing = true;
    QSignalSpy languageSpy(&vm, &SettingsViewModel::languageChanged);

    vm.setLanguage(QStringLiteral("it"));

    CHECK(vm.language() == QStringLiteral("en"));
    CHECK(languageSpy.isEmpty());
    CHECK(vm.lastError() == QStringLiteral("boom"));
}
