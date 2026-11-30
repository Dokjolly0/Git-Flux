#pragma once

#include "core/modules/settings/bo/app_language.hpp"
#include "core/modules/settings/bo/app_theme.hpp"
#include "core/modules/settings/bo/multi_select_scope.hpp"

#include <string>

namespace gf::settings::bo
{
    struct AppSettings
    {
        // General
        AppLanguage language = kDefaultLanguage;
        std::string cloneDefaultParentFolder{}; // empty = derive from existing repositories

        // Appearance
        AppTheme theme = kDefaultTheme;
        // Home columns visibility
        bool showRepositories = true;
        bool showGroups = true;
        bool showWorkspaces = true;

        // Commits
        MultiSelectScope multiSelectScope = kDefaultMultiSelectScope;

        /// At least one Home column must stay visible.
        [[nodiscard]] constexpr bool hasVisibleHomeColumn() const noexcept
        {
            return showRepositories || showGroups || showWorkspaces;
        }

        auto operator<=>(const AppSettings&) const = default;
    };
} // namespace gf::settings::bo
