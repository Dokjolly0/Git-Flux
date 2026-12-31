#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bl/settings_service.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "support/fake_settings_store.hpp"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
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
    CHECK(vm.multiSelectScope() == QStringLiteral("single_branch"));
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
    store.data["commits.multi_select_scope"] = "cross_branch";
    store.data["appearance.home.show_groups"] = "false";
    const SettingsService service(store);

    SettingsViewModel vm(service);
    CHECK(vm.language() == QStringLiteral("it"));
    CHECK(vm.multiSelectScope() == QStringLiteral("cross_branch"));
    CHECK_FALSE(vm.showGroups());
}

TEST_CASE("SettingsViewModel persists changes and emits signals", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    QSignalSpy languageSpy(&vm, &SettingsViewModel::languageChanged);
    QSignalSpy folderSpy(&vm, &SettingsViewModel::cloneDefaultParentFolderChanged);
    QSignalSpy modeSpy(&vm, &SettingsViewModel::multiSelectScopeChanged);
    QSignalSpy groupsSpy(&vm, &SettingsViewModel::showGroupsChanged);

    vm.setLanguage(QStringLiteral("it"));
    vm.setCloneDefaultParentFolder(QStringLiteral("  D:/Projects  "));
    vm.setMultiSelectScope(QStringLiteral("cross_branch"));
    vm.setShowGroups(false);

    CHECK(languageSpy.count() == 1);
    CHECK(languageSpy.first().first().toString() == QStringLiteral("it"));
    CHECK(folderSpy.count() == 1);
    CHECK(vm.cloneDefaultParentFolder() == QStringLiteral("D:/Projects"));
    CHECK(modeSpy.count() == 1);
    CHECK(groupsSpy.count() == 1);

    CHECK(store.data.at("general.language") == "it");
    CHECK(store.data.at("general.clone_default_parent_folder") == "D:/Projects");
    CHECK(store.data.at("commits.multi_select_scope") == "cross_branch");
    CHECK(store.data.at("appearance.home.show_groups") == "false");
}

TEST_CASE("SettingsViewModel does not emit when the value is unchanged or invalid", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    QSignalSpy languageSpy(&vm, &SettingsViewModel::languageChanged);
    QSignalSpy modeSpy(&vm, &SettingsViewModel::multiSelectScopeChanged);

    vm.setLanguage(QStringLiteral("en")); // already English
    vm.setLanguage(QStringLiteral("xx")); // unsupported
    vm.setMultiSelectScope(QStringLiteral("bogus"));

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

TEST_CASE("SettingsViewModel persists the color theme", "[unit][settings][viewmodel][appearance]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);
    CHECK(vm.theme() == QStringLiteral("dark"));

    QSignalSpy themeSpy(&vm, &SettingsViewModel::themeChanged);
    vm.setTheme(QStringLiteral("light"));
    CHECK(vm.theme() == QStringLiteral("light"));
    REQUIRE(themeSpy.count() == 1);
    CHECK(themeSpy.takeFirst().at(0).toString() == QStringLiteral("light"));
    CHECK(store.data.at("appearance.theme") == "light");

    // Unchanged or unknown ids are ignored.
    vm.setTheme(QStringLiteral("light"));
    vm.setTheme(QStringLiteral("neon"));
    CHECK(themeSpy.count() == 0);
    CHECK(vm.theme() == QStringLiteral("light"));

    // A new instance reads the persisted value.
    SettingsViewModel reloaded(service);
    CHECK(reloaded.theme() == QStringLiteral("light"));
}

TEST_CASE("SettingsViewModel persists and clamps diffMaxLines", "[unit][settings][viewmodel][diff]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);
    CHECK(vm.diffMaxLines() == gf::settings::bo::kDefaultDiffMaxLines);

    QSignalSpy limitSpy(&vm, &SettingsViewModel::diffMaxLinesChanged);
    vm.setDiffMaxLines(0); // unlimited
    CHECK(vm.diffMaxLines() == 0);
    REQUIRE(limitSpy.count() == 1);
    CHECK(limitSpy.takeFirst().at(0).toInt() == 0);
    CHECK(store.data.at("diff.max_lines") == "0");

    vm.setDiffMaxLines(25); // clamped to 100
    CHECK(vm.diffMaxLines() == gf::settings::bo::kMinDiffMaxLines);
    REQUIRE(limitSpy.count() == 1);
    CHECK(limitSpy.takeFirst().at(0).toInt() == gf::settings::bo::kMinDiffMaxLines);

    SettingsViewModel reloaded(service);
    CHECK(reloaded.diffMaxLines() == gf::settings::bo::kMinDiffMaxLines);
}

TEST_CASE("SettingsViewModel turns AI on and off and keeps it off on storage failure", "[unit][settings][viewmodel][ai]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);
    QSignalSpy enabledSpy(&vm, &SettingsViewModel::aiEnabledChanged);

    CHECK_FALSE(vm.aiEnabled());
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_a")).isEmpty());

    vm.setAiEnabled(true);
    CHECK(vm.aiEnabled());
    CHECK(store.data.at("ai.enabled") == "true");
    CHECK(enabledSpy.count() == 1);
    vm.setAiEnabled(true);
    CHECK(enabledSpy.count() == 1);
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_a")) == QStringLiteral("send_with_confirmation"));

    vm.setAiEnabled(false);
    CHECK_FALSE(vm.aiEnabled());
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_a")).isEmpty());

    store.failing = true;
    enabledSpy.clear();
    vm.setAiEnabled(true);
    CHECK_FALSE(vm.aiEnabled());
    CHECK_FALSE(vm.lastError().isEmpty());
    REQUIRE(enabledSpy.count() == 1); // resyncs the checkbox to the stored value
    CHECK_FALSE(enabledSpy.at(0).at(0).toBool());
}

TEST_CASE("Quick AI generation is enabled by default and its preference is persisted", "[unit][settings][viewmodel][ai]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);
    CHECK(vm.aiQuickGenerate());

    QSignalSpy changed(&vm, &SettingsViewModel::aiQuickGenerateChanged);
    vm.setAiQuickGenerate(false);
    CHECK_FALSE(vm.aiQuickGenerate());
    CHECK(changed.count() == 1);
    CHECK(store.data.at("ai.quick_generate") == "false");
    SettingsViewModel reloaded(service);
    CHECK_FALSE(reloaded.aiQuickGenerate());

    store.failing = true;
    vm.setAiQuickGenerate(true);
    CHECK_FALSE(vm.aiQuickGenerate());
    CHECK(changed.count() == 2);
    store.failing = false;
    vm.setAiQuickGenerate(true);
    CHECK(service.loadAll()->aiQuickGenerate);
}

TEST_CASE("SettingsViewModel edits the AI default mode and repository exceptions", "[unit][settings][viewmodel][ai]")
{
    FakeSettingsStore store;
    store.data["ai.enabled"] = "true";
    const SettingsService service(store);
    SettingsViewModel vm(service);
    QSignalSpy spy(&vm, &SettingsViewModel::aiPreferencesChanged);

    CHECK(vm.aiDefaultRepositoryMode() == QStringLiteral("send_with_confirmation"));
    CHECK(vm.aiRepositoryModes().isEmpty());

    vm.setAiDefaultRepositoryMode(QStringLiteral("local_only"));
    CHECK(vm.aiDefaultRepositoryMode() == QStringLiteral("local_only"));
    vm.setAiDefaultRepositoryMode(QStringLiteral("cloud"));
    CHECK(vm.aiDefaultRepositoryMode() == QStringLiteral("local_only"));
    CHECK(spy.count() == 1);

    CHECK(vm.setAiRepositoryMode(QStringLiteral("repo_a"), QStringLiteral("disabled")));
    CHECK(vm.setAiRepositoryMode(QStringLiteral("repo_b"), QStringLiteral("send_with_confirmation")));
    CHECK_FALSE(vm.setAiRepositoryMode(QStringLiteral("repo_c"), QStringLiteral("cloud")));
    CHECK_FALSE(vm.setAiRepositoryMode(QStringLiteral("bad id"), QStringLiteral("disabled")));
    CHECK(spy.count() == 3);
    CHECK(vm.aiRepositoryModes()
          == QVariantMap{{QStringLiteral("repo_a"), QStringLiteral("disabled")},
                         {QStringLiteral("repo_b"), QStringLiteral("send_with_confirmation")}});
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_a")) == QStringLiteral("disabled"));
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_b")) == QStringLiteral("send_with_confirmation"));
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_other")) == QStringLiteral("local_only"));

    CHECK(vm.setAiRepositoryMode(QStringLiteral("repo_a"), QString()));
    CHECK_FALSE(store.data.contains("ai.repository_modes.repo_a"));
    CHECK(vm.aiEffectiveMode(QStringLiteral("repo_a")) == QStringLiteral("local_only"));
    CHECK(vm.setAiRepositoryMode(QStringLiteral("repo_a"), QString())); // already at the default
    CHECK(spy.count() == 4);

    const SettingsViewModel reloaded(service);
    CHECK(reloaded.aiDefaultRepositoryMode() == QStringLiteral("local_only"));
    CHECK(reloaded.aiRepositoryModes() == vm.aiRepositoryModes());
}

TEST_CASE("SettingsViewModel stores the custom avatar image and its e-mail addresses", "[unit][settings][viewmodel]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    vm.setAvatarStorageDir(dir.filePath(QStringLiteral("avatars")));
    QSignalSpy spy(&vm, &SettingsViewModel::customAvatarChanged);

    CHECK(vm.customAvatarUrl().isEmpty());

    // Not an image: refused, nothing stored
    const QString notImage = dir.filePath(QStringLiteral("notes.txt"));
    {
        QFile f(notImage);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write("hello");
    }
    CHECK_FALSE(vm.setCustomAvatarImage(notImage));
    CHECK_FALSE(vm.lastError().isEmpty());
    CHECK(vm.customAvatarUrl().isEmpty());

    // A wide image: cropped to a centered square of 128 px, copied into the storage folder
    QImage wide(200, 100, QImage::Format_RGB32);
    wide.fill(Qt::red);
    const QString source = dir.filePath(QStringLiteral("me.png"));
    REQUIRE(wide.save(source));
    REQUIRE(vm.setCustomAvatarImage(source));
    const QString first = QUrl(vm.customAvatarUrl()).toLocalFile();
    CHECK(QFileInfo(first).absolutePath() == QFileInfo(dir.filePath(QStringLiteral("avatars/x"))).absolutePath());
    CHECK(QImage(first).size() == QSize(128, 128));
    CHECK(service.loadAll()->customAvatarPath == first.toStdString());

    // A new image replaces the previous copy
    QTest::qWait(2); // distinct file name
    REQUIRE(vm.setCustomAvatarImage(source));
    const QString second = QUrl(vm.customAvatarUrl()).toLocalFile();
    CHECK(second != first);
    CHECK_FALSE(QFileInfo::exists(first));

    vm.setCustomAvatarEmails({QStringLiteral(" Me@Example.com"), QStringLiteral("*@company.com"),
                              QStringLiteral("me@example.com")});
    CHECK(vm.customAvatarEmails() == QStringList{QStringLiteral("me@example.com"), QStringLiteral("*@company.com")});

    vm.clearCustomAvatarImage();
    CHECK(vm.customAvatarUrl().isEmpty());
    CHECK_FALSE(QFileInfo::exists(second));
    CHECK(service.loadAll()->customAvatarPath.empty());
    CHECK(spy.count() == 4);
}

TEST_CASE("SettingsViewModel manages auto-fetch scope and custom interval", "[unit][settings][viewmodel][autofetch]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    CHECK(vm.autoFetchScope() == QStringLiteral("off"));
    CHECK(vm.autoFetchIntervalMinutes() == gf::settings::bo::kDefaultAutoFetchIntervalMinutes);

    QSignalSpy scopeSpy(&vm, &SettingsViewModel::autoFetchScopeChanged);
    QSignalSpy intervalSpy(&vm, &SettingsViewModel::autoFetchIntervalMinutesChanged);

    // Unknown scope is ignored
    vm.setAutoFetchScope(QStringLiteral("invalid"));
    CHECK(scopeSpy.isEmpty());
    CHECK(vm.autoFetchScope() == QStringLiteral("off"));

    vm.setAutoFetchScope(QStringLiteral("active_repository"));
    CHECK(scopeSpy.count() == 1);
    CHECK(vm.autoFetchScope() == QStringLiteral("active_repository"));
    CHECK(store.data.at("repositories.auto_fetch_scope") == "active_repository");

    vm.setAutoFetchIntervalMinutes(7);
    CHECK(intervalSpy.count() == 1);
    CHECK(vm.autoFetchIntervalMinutes() == 7);
    CHECK(store.data.at("repositories.auto_fetch_interval_minutes") == "7");

    // Out-of-range values are clamped
    vm.setAutoFetchIntervalMinutes(0);
    CHECK(vm.autoFetchIntervalMinutes() == 1);
    vm.setAutoFetchIntervalMinutes(5000);
    CHECK(vm.autoFetchIntervalMinutes() == 1440);
    CHECK(intervalSpy.count() == 3);
}

TEST_CASE("SettingsViewModel persists showInlineCommitDescription", "[unit][settings][viewmodel][commits]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    SettingsViewModel vm(service);

    CHECK_FALSE(vm.showInlineCommitDescription());
    QSignalSpy spy(&vm, &SettingsViewModel::showInlineCommitDescriptionChanged);

    vm.setShowInlineCommitDescription(true);
    CHECK(vm.showInlineCommitDescription());
    CHECK(spy.count() == 1);
    CHECK(spy.first().first().toBool());
    CHECK(store.data.at("commits.show_inline_description") == "true");

    // Unchanged value does not re-emit
    vm.setShowInlineCommitDescription(true);
    CHECK(spy.count() == 1);

    vm.setShowInlineCommitDescription(false);
    CHECK_FALSE(vm.showInlineCommitDescription());
    CHECK(spy.count() == 2);
    CHECK(store.data.at("commits.show_inline_description") == "false");
}
