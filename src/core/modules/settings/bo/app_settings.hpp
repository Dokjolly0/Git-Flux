#pragma once

#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/local_engine.hpp"
#include "core/modules/settings/bo/app_language.hpp"
#include "core/modules/settings/bo/app_theme.hpp"
#include "core/modules/settings/bo/auto_fetch_scope.hpp"
#include "core/modules/settings/bo/diff_view_mode.hpp"
#include "core/modules/settings/bo/multi_select_scope.hpp"
#include "core/modules/settings/bo/terminal_settings.hpp"

#include <map>
#include <string>
#include <vector>

namespace gf::settings::bo
{
    // Wait for the second digit of a tab number (multi-digit mode), in milliseconds
    inline constexpr int kMinTabNumberDelayMs = 200;
    inline constexpr int kMaxTabNumberDelayMs = 1000;
    inline constexpr int kDefaultTabNumberDelayMs = 400;

    // Maximum rendered lines per diff before truncation; 0 means unlimited (always load entire file)
    inline constexpr int kDiffMaxLinesUnlimited = 0;
    inline constexpr int kMinDiffMaxLines = 100;
    inline constexpr int kMaxDiffMaxLines = 1'000'000;
    inline constexpr int kDefaultDiffMaxLines = 5000;

    // Context lines around each change a diff opens with; -1 means the whole file
    inline constexpr int kDiffContextFullFile = -1;
    inline constexpr int kMaxDiffContextLines = 5000;
    inline constexpr int kDefaultDiffContextLines = 10;

    // Periodic background fetch interval, in minutes
    inline constexpr int kMinAutoFetchIntervalMinutes = 1;
    inline constexpr int kMaxAutoFetchIntervalMinutes = 1440;
    inline constexpr int kDefaultAutoFetchIntervalMinutes = 5;

    [[nodiscard]] constexpr int clampTabNumberDelayMs(const int ms) noexcept
    {
        return ms < kMinTabNumberDelayMs ? kMinTabNumberDelayMs : (ms > kMaxTabNumberDelayMs ? kMaxTabNumberDelayMs : ms);
    }

    [[nodiscard]] constexpr int clampAutoFetchIntervalMinutes(const int minutes) noexcept
    {
        return minutes < kMinAutoFetchIntervalMinutes
                   ? kMinAutoFetchIntervalMinutes
                   : (minutes > kMaxAutoFetchIntervalMinutes ? kMaxAutoFetchIntervalMinutes : minutes);
    }

    [[nodiscard]] constexpr int clampDiffMaxLines(const int lines) noexcept
    {
        if (lines <= 0)
        {
            return kDiffMaxLinesUnlimited;
        }
        return lines < kMinDiffMaxLines ? kMinDiffMaxLines : (lines > kMaxDiffMaxLines ? kMaxDiffMaxLines : lines);
    }

    [[nodiscard]] constexpr int clampDiffContextLines(const int lines) noexcept
    {
        if (lines < 0)
        {
            return kDiffContextFullFile;
        }
        return lines > kMaxDiffContextLines ? kMaxDiffContextLines : lines;
    }

    struct AppSettings
    {
        // General
        AppLanguage language = kDefaultLanguage;
        std::string cloneDefaultParentFolder{}; // empty = derive from existing repositories
        bool restoreLastSession = true; // at startup, reopen the tabs open at the last exit
        AutoFetchScope autoFetchScope = kDefaultAutoFetchScope;
        int autoFetchIntervalMinutes = kDefaultAutoFetchIntervalMinutes;

        // Appearance
        AppTheme theme = kDefaultTheme;
        // Home columns visibility
        bool showRepositories = true;
        bool showGroups = true;
        bool showWorkspaces = true;

        // Commits & Diff
        MultiSelectScope multiSelectScope = kDefaultMultiSelectScope;
        bool showInlineCommitDescription = false; // show the commit body inline in the remaining space of the message column
        int diffMaxLines = kDefaultDiffMaxLines;
        // Defaults every diff opens with; the diff toolbar changes them only for the file on screen
        DiffViewMode diffDefaultViewMode = kDefaultDiffViewMode;
        int diffDefaultContextLines = kDefaultDiffContextLines;
        bool diffWrapCode = false;
        bool diffWrapMarkdown = true;
        bool diffMarkdownPreview = false; // Markdown files open in the rendered preview
        bool diffSvgPreview = false;      // SVG files open in the image preview
        // On by default: commit e-mail addresses go to the server of the repository's remote (and the saved
        // profiles' tokens to their own servers) to find author avatars. Off: custom avatar and initials only.
        bool onlineAvatarLookup = true;
        // Custom avatar shown for the commits of these e-mail addresses, local only (works with lookup off).
        // Patterns: '*' matches any text, e.g. "*@company.com"; case-insensitive.
        std::string customAvatarPath{}; // image copied into the app data folder; empty = none
        std::vector<std::string> customAvatarEmails{};
        // Side of the sidebar (commit list + commit files) shown next to an open diff
        bool diffSidebarOnRight = false;

        // Tabs: Ctrl+digits read multi-digit tab numbers (Ctrl+1, Ctrl+2 = tab 12) instead of 1-8 + last
        bool multiDigitTabNumbers = false;
        int tabNumberDelayMs = kDefaultTabNumberDelayMs;

        // Integrated terminal
        TerminalSettings terminal{};

        // AI assistance: global switch and per-repository modes
        ai::bo::AiPreferences ai{};
        // AI provider: endpoint, model and encrypted key
        ai::bo::AiProviderSettings aiProvider{};
        // Managed local engine: custom worker path and chosen model
        ai::bo::LocalEngineSettings aiLocal{};
        bool aiQuickGenerate = true;

        // Keyboard shortcuts: command id -> customized keys, in the desktop catalog's own text format (opaque
        // to the core). Commands at their default keys are absent; an empty value means "no key".
        std::map<std::string, std::string> shortcutOverrides{};

        /// At least one Home column must stay visible.
        [[nodiscard]] constexpr bool hasVisibleHomeColumn() const noexcept
        {
            return showRepositories || showGroups || showWorkspaces;
        }

        auto operator<=>(const AppSettings&) const = default;
    };
} // namespace gf::settings::bo
