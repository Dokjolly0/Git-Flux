#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bo/app_language.hpp"
#include "core/modules/settings/bo/app_settings.hpp"
#include "core/modules/settings/bo/multi_select_view_mode.hpp"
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

TEST_CASE("MultiSelectViewMode codes round-trip and reject unknown values", "[unit][settings][commits]")
{
    for (const auto mode : {MultiSelectViewMode::Total, MultiSelectViewMode::ByCommit})
    {
        const auto parsed = parseMultiSelectViewMode(toCode(mode));
        REQUIRE(parsed.has_value());
        REQUIRE(*parsed == mode);
    }

    REQUIRE(toCode(MultiSelectViewMode::ByCommit) == "by_commit");
    REQUIRE_FALSE(parseMultiSelectViewMode("").has_value());
    REQUIRE_FALSE(parseMultiSelectViewMode("per_commit").has_value());
}

TEST_CASE("AppSettings defaults are sensible", "[unit][settings][defaults]")
{
    const AppSettings settings;

    REQUIRE(settings.language == AppLanguage::English);
    REQUIRE(settings.cloneDefaultParentFolder.empty());
    REQUIRE(settings.showRepositories);
    REQUIRE(settings.showGroups);
    REQUIRE(settings.showWorkspaces);
    REQUIRE(settings.multiSelectViewMode == MultiSelectViewMode::Total);
    REQUIRE(settings.hasVisibleHomeColumn());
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
        k::kShowWorkspaces, k::kMultiSelectViewMode, k::kLegacyImportDone};

    REQUIRE(all.size() == 7);
    for (const auto key : all)
    {
        REQUIRE(key.find('.') != std::string_view::npos);
    }
}
