#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bl/settings_service.hpp"
#include "support/fake_settings_store.hpp"

#include <map>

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
    REQUIRE(service.setShowInlineCommitDescription(true));
    REQUIRE(service.setHomeColumnVisible(HomeColumn::Groups, false));
    REQUIRE(service.setTheme(AppTheme::Light));
    REQUIRE(service.setMultiDigitTabNumbers(true));
    REQUIRE(service.setTabNumberDelayMs(600));
    REQUIRE(service.setRestoreLastSession(false));

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE_FALSE(loaded->restoreLastSession);
    REQUIRE(loaded->language == AppLanguage::Italian);
    REQUIRE(loaded->cloneDefaultParentFolder == "D:/Projects");
    REQUIRE(loaded->multiSelectScope == MultiSelectScope::CrossBranch);
    REQUIRE(loaded->showInlineCommitDescription);
    REQUIRE(store.data.at("commits.show_inline_description") == "true");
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

TEST_CASE("SettingsService persists the diff defaults", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setDiffDefaultViewMode(DiffViewMode::Hunk));
    REQUIRE(service.setDiffDefaultContextLines(42));
    REQUIRE(service.setDiffWrapCode(true));
    REQUIRE(service.setDiffWrapMarkdown(false));
    REQUIRE(service.setDiffMarkdownPreview(true));
    REQUIRE(service.setDiffSvgPreview(true));
    REQUIRE(service.setDiffSidebarOnRight(true));
    CHECK(service.loadAll()->onlineAvatarLookup); // on until the user turns it off
    REQUIRE(service.setOnlineAvatarLookup(false));
    CHECK_FALSE(service.loadAll()->onlineAvatarLookup);
    REQUIRE(service.setOnlineAvatarLookup(true));

    auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->diffDefaultViewMode == DiffViewMode::Hunk);
    CHECK(loaded->diffDefaultContextLines == 42);
    CHECK(loaded->diffWrapCode);
    CHECK_FALSE(loaded->diffWrapMarkdown);
    CHECK(loaded->diffMarkdownPreview);
    CHECK(loaded->diffSvgPreview);
    CHECK(loaded->diffSidebarOnRight);
    CHECK(loaded->onlineAvatarLookup);
    CHECK(store.data.at("history.online_avatars") == "true");
    CHECK(store.data.at("diff.sidebar_side") == "right");
    CHECK(store.data.at("diff.default_view_mode") == "hunk");

    // Negative = whole file, too large = clamped
    REQUIRE(service.setDiffDefaultContextLines(-7));
    CHECK(service.loadAll()->diffDefaultContextLines == kDiffContextFullFile);
    REQUIRE(service.setDiffDefaultContextLines(999999));
    CHECK(service.loadAll()->diffDefaultContextLines == kMaxDiffContextLines);

    // Invalid persisted values fall back to the defaults
    store.data["diff.default_view_mode"] = "blame";
    store.data["diff.default_context_lines"] = "many";
    store.data["diff.sidebar_side"] = "top";
    loaded = service.loadAll();
    CHECK(loaded->diffDefaultViewMode == kDefaultDiffViewMode);
    CHECK(loaded->diffDefaultContextLines == kDefaultDiffContextLines);
    CHECK_FALSE(loaded->diffSidebarOnRight);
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

TEST_CASE("SettingsService stores keyboard shortcut customizations per command", "[unit][settings][service][shortcuts]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setShortcutOverride("tabs.closeAll", R"(["Ctrl+Shift+Q"])"));
    REQUIRE(service.setShortcutOverride("terminal.clear", ""));
    REQUIRE(store.data.at("shortcuts.tabs.closeAll") == R"(["Ctrl+Shift+Q"])");

    auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->shortcutOverrides.size() == 2);
    REQUIRE(loaded->shortcutOverrides.at("tabs.closeAll") == R"(["Ctrl+Shift+Q"])");
    REQUIRE(loaded->shortcutOverrides.at("terminal.clear").empty());

    REQUIRE(service.removeShortcutOverride("terminal.clear"));
    REQUIRE(service.removeShortcutOverride("never.customized")); // not an error
    loaded = service.loadAll();
    REQUIRE(loaded->shortcutOverrides.size() == 1);

    // Invalid ids are rejected and never written
    const auto bad = service.setShortcutOverride("tabs close", "x");
    REQUIRE_FALSE(bad.has_value());
    REQUIRE(bad.error().kind == SettingsServiceError::Kind::InvalidShortcutId);
    REQUIRE_FALSE(service.setShortcutOverride("", "x").has_value());
    REQUIRE_FALSE(store.data.contains("shortcuts.tabs close"));
}

TEST_CASE("SettingsService replaces every shortcut customization at once", "[unit][settings][service][shortcuts]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    REQUIRE(service.setShortcutOverride("tabs.closeAll", "a"));
    REQUIRE(service.setShortcutOverride("tabs.next", "b"));
    REQUIRE(service.setLanguage(AppLanguage::Italian));

    REQUIRE(service.replaceShortcutOverrides({{"tabs.next", "c"}, {"app.refresh", "d"}}));
    auto loaded = service.loadAll();
    REQUIRE(loaded->shortcutOverrides == std::map<std::string, std::string>{{"app.refresh", "d"}, {"tabs.next", "c"}});
    REQUIRE(loaded->language == AppLanguage::Italian); // other settings untouched

    // An invalid id aborts before anything is changed
    REQUIRE_FALSE(service.replaceShortcutOverrides({{"ok.id", "x"}, {"bad id", "y"}}).has_value());
    REQUIRE(service.loadAll()->shortcutOverrides.size() == 2);

    REQUIRE(service.replaceShortcutOverrides({}));
    REQUIRE(service.loadAll()->shortcutOverrides.empty());

    // Persisted rows with an invalid id are ignored
    store.data["shortcuts.bad id"] = "z";
    REQUIRE(service.loadAll()->shortcutOverrides.empty());
}

TEST_CASE("SettingsService persists and clamps diffMaxLines including unlimited", "[unit][settings][service][diff]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.loadAll()->diffMaxLines == kDefaultDiffMaxLines);

    REQUIRE(service.setDiffMaxLines(12000));
    REQUIRE(store.data.at("diff.max_lines") == "12000");
    REQUIRE(service.loadAll()->diffMaxLines == 12000);

    // 0 and negative values mean unlimited (full file)
    REQUIRE(service.setDiffMaxLines(0));
    REQUIRE(service.loadAll()->diffMaxLines == kDiffMaxLinesUnlimited);
    REQUIRE(service.setDiffMaxLines(-5));
    REQUIRE(service.loadAll()->diffMaxLines == kDiffMaxLinesUnlimited);

    // Positive values are clamped to [kMinDiffMaxLines, kMaxDiffMaxLines]
    REQUIRE(service.setDiffMaxLines(10));
    REQUIRE(service.loadAll()->diffMaxLines == kMinDiffMaxLines);
    REQUIRE(service.setDiffMaxLines(5'000'000));
    REQUIRE(service.loadAll()->diffMaxLines == kMaxDiffMaxLines);

    // Out-of-range stored values are clamped on load
    store.data["diff.max_lines"] = "42";
    REQUIRE(service.loadAll()->diffMaxLines == kMinDiffMaxLines);
}

TEST_CASE("SettingsService persists every terminal preference", "[unit][settings][service][terminal]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    TerminalSettings terminal;
    terminal.startupMode = TerminalStartupMode::Restore;
    terminal.openOnRepositoryOpen = true;
    terminal.defaultShell = "zsh";
    terminal.fontSize = 15;
    terminal.pagerEnabled = false;
    terminal.pagerThreshold = 60;
    terminal.scrollbackLines = 20'000;
    terminal.inlineSuggestions = false;
    terminal.smartEnter = false;
    terminal.historyEnabled = false;
    terminal.historyMaxEntries = 0;
    REQUIRE(service.setTerminal(terminal));

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->terminal == terminal);
    CHECK(store.data.at("terminal.startup_mode") == "restore");
    CHECK(store.data.at("terminal.default_shell") == "zsh");
    CHECK(store.data.at("terminal.font_size") == "15");
    CHECK(store.data.at("terminal.pager_enabled") == "false");
    CHECK(store.data.at("terminal.history_max_entries") == "0");
}

TEST_CASE("SettingsService writes only the terminal preferences that change", "[unit][settings][service][terminal]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    TerminalSettings terminal;
    terminal.fontSize = 14;
    REQUIRE(service.setTerminal(terminal));
    // Defaults are not written: the store only holds what differs from them
    CHECK(store.data.size() == 1);
    CHECK(store.data.at("terminal.font_size") == "14");

    terminal.smartEnter = false;
    REQUIRE(service.setTerminal(terminal));
    CHECK(store.data.size() == 2);
    CHECK(store.data.at("terminal.smart_enter") == "false");
}

TEST_CASE("SettingsService clamps terminal preferences and ignores invalid ones", "[unit][settings][service][terminal]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    TerminalSettings outOfRange;
    outOfRange.fontSize = 3;
    outOfRange.pagerThreshold = 1'000'000;
    outOfRange.scrollbackLines = 10;
    outOfRange.historyMaxEntries = 7;
    REQUIRE(service.setTerminal(outOfRange));
    auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->terminal.fontSize == kMinTerminalFontSize);
    CHECK(loaded->terminal.pagerThreshold == kMaxTerminalPagerThreshold);
    CHECK(loaded->terminal.scrollbackLines == kMinTerminalScrollbackLines);
    CHECK(loaded->terminal.historyMaxEntries == kMinTerminalHistoryMaxEntries);

    FakeSettingsStore junkStore;
    junkStore.data["terminal.startup_mode"] = "sometimes";
    junkStore.data["terminal.font_size"] = "big";
    junkStore.data["terminal.pager_enabled"] = "maybe";
    junkStore.data["terminal.scrollback_lines"] = "-5";
    const SettingsService junkService(junkStore);
    loaded = junkService.loadAll();
    REQUIRE(loaded.has_value());
    TerminalSettings expected;
    expected.scrollbackLines = kMinTerminalScrollbackLines; // a number, clamped
    CHECK(loaded->terminal == expected);
}

TEST_CASE("SettingsService encodes diff profiles like its setters and stores them atomically",
          "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);
    const gf::layouts::bo::DiffProfile profile{.mode = DiffViewMode::Hunk, .contextLines = -1, .svgPreview = true,
                                               .sidebarOnRight = true};
    const auto entries = SettingsService::diffEntries(profile);
    REQUIRE(entries.size() == 4);
    REQUIRE(store.setMany(entries));
    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->diffDefaultViewMode == DiffViewMode::Hunk);
    CHECK(loaded->diffDefaultContextLines == kDiffContextFullFile);
    CHECK(loaded->diffSvgPreview);
    CHECK(loaded->diffSidebarOnRight);
    CHECK_FALSE(loaded->diffWrapCode);
    CHECK(SettingsService::diffEntries({}).empty());

    store.failKey = "diff.svg_preview";
    REQUIRE_FALSE(store.setMany(SettingsService::diffEntries({.mode = DiffViewMode::Inline, .svgPreview = false})));
    CHECK(service.loadAll()->diffDefaultViewMode == DiffViewMode::Hunk);
}

TEST_CASE("SettingsService keeps AI off unless explicitly enabled", "[unit][settings][service][ai]")
{
    for (const char* stored : {"", "1", "yes", "TRUE", "on"})
    {
        FakeSettingsStore store;
        store.data["ai.enabled"] = stored;
        const SettingsService service(store);
        const auto loaded = service.loadAll();
        REQUIRE(loaded.has_value());
        INFO("stored value: " << stored);
        CHECK_FALSE(loaded->ai.enabled);
    }

    FakeSettingsStore store;
    const SettingsService service(store);
    REQUIRE(service.setAiEnabled(true));
    CHECK(store.data.at("ai.enabled") == "true");
    CHECK(service.loadAll()->ai.enabled);
    REQUIRE(service.setAiEnabled(false));
    CHECK(store.data.at("ai.enabled") == "false");
    CHECK_FALSE(service.loadAll()->ai.enabled);
}

TEST_CASE("SettingsService persists the AI default mode and the repository exceptions", "[unit][settings][service][ai]")
{
    using gf::ai::bo::AiRepositoryMode;
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setAiDefaultRepositoryMode(AiRepositoryMode::LocalOnly));
    REQUIRE(service.setAiRepositoryMode("repo_18c4_00ab", AiRepositoryMode::Disabled));
    REQUIRE(service.setAiRepositoryMode("repo_18c5_00cd", AiRepositoryMode::SendWithConfirmation));
    CHECK(store.data.at("ai.default_repository_mode") == "local_only");
    CHECK(store.data.at("ai.repository_modes.repo_18c4_00ab") == "disabled");

    auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->ai.defaultRepositoryMode == AiRepositoryMode::LocalOnly);
    CHECK(loaded->ai.repositoryModes == std::map<std::string, AiRepositoryMode>{
                                            {"repo_18c4_00ab", AiRepositoryMode::Disabled},
                                            {"repo_18c5_00cd", AiRepositoryMode::SendWithConfirmation}});

    REQUIRE(service.removeAiRepositoryMode("repo_18c4_00ab"));
    REQUIRE(service.removeAiRepositoryMode("repo_never_set"));
    CHECK_FALSE(store.data.contains("ai.repository_modes.repo_18c4_00ab"));
    loaded = service.loadAll();
    CHECK(loaded->ai.repositoryModes.size() == 1);

    REQUIRE(service.setAiRepositoryMode("repo_18c5_00cd", AiRepositoryMode::SendWithoutConfirmation));
    REQUIRE(service.setAiUnconfirmedDestination("openai\nhttps://api.openai.com/v1\ngpt-x"));
    CHECK(store.data.at("ai.repository_modes.repo_18c5_00cd") == "send_without_confirmation");
    loaded = service.loadAll();
    CHECK(loaded->ai.repositoryModes.at("repo_18c5_00cd") == AiRepositoryMode::SendWithoutConfirmation);
    CHECK(loaded->ai.unconfirmedDestination == "openai\nhttps://api.openai.com/v1\ngpt-x");
    REQUIRE(service.setAiUnconfirmedDestination(""));
    CHECK_FALSE(store.data.contains("ai.unconfirmed_destination"));
    CHECK(service.loadAll()->ai.unconfirmedDestination.empty());

    for (const auto bad : {"", "repo with space", "../repo", "repo/x"})
    {
        const auto res = service.setAiRepositoryMode(bad, AiRepositoryMode::Disabled);
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().kind == SettingsServiceError::Kind::InvalidRepositoryId);
        CHECK(service.removeAiRepositoryMode(bad).error().kind == SettingsServiceError::Kind::InvalidRepositoryId);
    }
}

TEST_CASE("SettingsService ignores invalid stored AI modes", "[unit][settings][service][ai]")
{
    FakeSettingsStore store;
    store.data["ai.default_repository_mode"] = "cloud";
    store.data["ai.repository_modes.repo_a"] = "everything";
    store.data["ai.repository_modes."] = "disabled";
    store.data["ai.repository_modes.bad id"] = "disabled";
    store.data["ai.repository_modes.repo_b"] = "local_only";
    const SettingsService service(store);

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->ai.defaultRepositoryMode == gf::ai::bo::kDefaultRepositoryMode);
    CHECK(loaded->ai.repositoryModes
          == std::map<std::string, gf::ai::bo::AiRepositoryMode>{{"repo_b", gf::ai::bo::AiRepositoryMode::LocalOnly}});
}

TEST_CASE("SettingsService persists the custom avatar", "[unit][settings][service]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setCustomAvatarPath("/data/avatars/custom-1.png"));
    REQUIRE(service.setCustomAvatarEmails({" Me@Example.com ", "", "*@company.com", "me@example.com"}));

    const auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->customAvatarPath == "/data/avatars/custom-1.png");
    CHECK(loaded->customAvatarEmails == std::vector<std::string>{"me@example.com", "*@company.com"});

    REQUIRE(service.setCustomAvatarEmails({}));
    CHECK(service.loadAll()->customAvatarEmails.empty());
}

TEST_CASE("SettingsService persists, clamps and validates auto-fetch settings", "[unit][settings][service][autofetch]")
{
    FakeSettingsStore store;
    const SettingsService service(store);

    REQUIRE(service.setAutoFetchScope(AutoFetchScope::ActiveRepository));
    REQUIRE(service.setAutoFetchIntervalMinutes(12));

    auto loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->autoFetchScope == AutoFetchScope::ActiveRepository);
    CHECK(loaded->autoFetchIntervalMinutes == 12);
    CHECK(store.data.at("repositories.auto_fetch_scope") == "active_repository");
    CHECK(store.data.at("repositories.auto_fetch_interval_minutes") == "12");

    // Clamping on write
    REQUIRE(service.setAutoFetchIntervalMinutes(0));
    CHECK(service.loadAll()->autoFetchIntervalMinutes == kMinAutoFetchIntervalMinutes);
    REQUIRE(service.setAutoFetchIntervalMinutes(99999));
    CHECK(service.loadAll()->autoFetchIntervalMinutes == kMaxAutoFetchIntervalMinutes);

    // Invalid persisted values fall back to defaults
    store.data["repositories.auto_fetch_scope"] = "everywhere";
    store.data["repositories.auto_fetch_interval_minutes"] = "never";
    loaded = service.loadAll();
    REQUIRE(loaded.has_value());
    CHECK(loaded->autoFetchScope == kDefaultAutoFetchScope);
    CHECK(loaded->autoFetchIntervalMinutes == kDefaultAutoFetchIntervalMinutes);
}
