#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bo/app_language.hpp"
#include "core/modules/settings/bo/app_settings.hpp"
#include "core/modules/settings/bo/app_theme.hpp"
#include "core/modules/settings/bo/auto_fetch_scope.hpp"
#include "core/modules/settings/bo/multi_select_scope.hpp"
#include "core/modules/settings/bo/setting_key.hpp"

#include <set>
#include <string_view>

using namespace gf::settings::bo;

TEST_CASE("AppLanguage codes round-trip and reject unknown values", "[unit][settings][language]")
{
    for (const auto language : kSupportedLanguages)
    {
        const auto parsed = parseLanguage(toCode(language));
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == language);
    }

    REQUIRE_FALSE(parseLanguage("").has_value());
    REQUIRE_FALSE(parseLanguage("fr").has_value());
    REQUIRE_FALSE(parseLanguage("EN").has_value());
}

TEST_CASE("MultiSelectScope codes round-trip and reject unknown values", "[unit][settings][commits]")
{
    for (const auto mode : {MultiSelectScope::SingleBranch, MultiSelectScope::CrossBranch})
    {
        const auto parsed = parseMultiSelectScope(toCode(mode));
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == mode);
    }

    REQUIRE(toCode(MultiSelectScope::CrossBranch) == "cross_branch");
    REQUIRE_FALSE(parseMultiSelectScope("").has_value());
    REQUIRE_FALSE(parseMultiSelectScope("per_commit").has_value());
}

TEST_CASE("AppTheme codes round-trip and reject unknown values", "[unit][settings][appearance]")
{
    for (const auto theme : {AppTheme::Dark, AppTheme::Light})
    {
        const auto parsed = parseTheme(toCode(theme));
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == theme);
    }
    // Codes must match the desktop ThemeManager preset ids.
    REQUIRE(toCode(AppTheme::Dark) == "dark");
    REQUIRE(toCode(AppTheme::Light) == "light");
    REQUIRE_FALSE(parseTheme("").has_value());
    REQUIRE_FALSE(parseTheme("Dark").has_value());
}

TEST_CASE("AppSettings defaults are sensible", "[unit][settings][defaults]")
{
    const AppSettings settings;

    REQUIRE(settings.language == AppLanguage::English);
    REQUIRE(settings.cloneDefaultParentFolder.empty());
    REQUIRE(settings.showRepositories);
    REQUIRE(settings.showGroups);
    REQUIRE(settings.showWorkspaces);
    REQUIRE(settings.multiSelectScope == MultiSelectScope::SingleBranch);
    REQUIRE_FALSE(settings.showInlineCommitDescription);
    REQUIRE(settings.theme == AppTheme::Dark);
    REQUIRE(settings.autoFetchScope == AutoFetchScope::Off);
    REQUIRE(settings.autoFetchIntervalMinutes == kDefaultAutoFetchIntervalMinutes);
    REQUIRE(settings.hasVisibleHomeColumn());
}

TEST_CASE("AutoFetchScope codes round-trip and interval clamping works", "[unit][settings][autofetch]")
{
    for (const auto scope : {AutoFetchScope::Off, AutoFetchScope::ActiveRepository,
                             AutoFetchScope::OpenTabs, AutoFetchScope::AllManaged})
    {
        const auto parsed = parseAutoFetchScope(toCode(scope));
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == scope);
    }

    REQUIRE(toCode(AutoFetchScope::ActiveRepository) == "active_repository");
    REQUIRE(toCode(AutoFetchScope::OpenTabs) == "open_tabs");
    REQUIRE(toCode(AutoFetchScope::AllManaged) == "all_managed");
    REQUIRE_FALSE(parseAutoFetchScope("").has_value());
    REQUIRE_FALSE(parseAutoFetchScope("hourly").has_value());

    REQUIRE(clampAutoFetchIntervalMinutes(0) == kMinAutoFetchIntervalMinutes);
    REQUIRE(clampAutoFetchIntervalMinutes(-5) == kMinAutoFetchIntervalMinutes);
    REQUIRE(clampAutoFetchIntervalMinutes(12) == 12);
    REQUIRE(clampAutoFetchIntervalMinutes(5000) == kMaxAutoFetchIntervalMinutes);
}

TEST_CASE("AppSettings detects when every Home column is hidden", "[unit][settings][appearance]")
{
    AppSettings settings;
    settings.showRepositories = false;
    settings.showGroups = false;
    REQUIRE(settings.hasVisibleHomeColumn());

    settings.showWorkspaces = false;
    REQUIRE_FALSE(settings.hasVisibleHomeColumn());
}

TEST_CASE("Setting keys are unique and namespaced", "[unit][settings][keys]")
{
    namespace k = gf::settings::bo::keys;
    const std::set<std::string_view> all{
        k::kLanguage, k::kCloneDefaultParentFolder, k::kShowRepositories, k::kShowGroups,
        k::kShowWorkspaces, k::kMultiSelectScope, k::kShowInlineCommitDescription, k::kLegacyImportDone,
        k::kDiffMaxLines, k::kDiffDefaultViewMode, k::kDiffDefaultContextLines, k::kDiffWrapCode,
        k::kDiffWrapMarkdown, k::kDiffMarkdownPreview, k::kDiffSvgPreview, k::kDiffSidebarSide,
        k::kAutoFetchScope, k::kAutoFetchIntervalMinutes};

    REQUIRE(all.size() == 18);
    for (const auto key : all)
    {
        REQUIRE(key.find('.') != std::string_view::npos);
    }
}
