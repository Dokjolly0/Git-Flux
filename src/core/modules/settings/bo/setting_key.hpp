#pragma once

#include <string_view>

namespace gf::settings::bo::keys
{
    // Persistent identifiers of every application setting. Never rename an existing key:
    // the value is the primary key in the `app_settings` table.
    inline constexpr std::string_view kLanguage = "general.language";
    inline constexpr std::string_view kCloneDefaultParentFolder = "general.clone_default_parent_folder";
    inline constexpr std::string_view kTheme = "appearance.theme";
    inline constexpr std::string_view kShowRepositories = "appearance.home.show_repositories";
    inline constexpr std::string_view kShowGroups = "appearance.home.show_groups";
    inline constexpr std::string_view kShowWorkspaces = "appearance.home.show_workspaces";
    inline constexpr std::string_view kMultiSelectScope = "commits.multi_select_scope";
    inline constexpr std::string_view kMultiDigitTabNumbers = "tabs.multi_digit_numbers";
    inline constexpr std::string_view kTabNumberDelayMs = "tabs.number_delay_ms";

    // Internal bookkeeping flag (not part of AppSettings).
    inline constexpr std::string_view kLegacyImportDone = "internal.legacy_qsettings_import_done";
} // namespace gf::settings::bo::keys
