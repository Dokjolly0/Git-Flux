#pragma once

#include <string_view>

namespace gf::settings::bo::keys
{
    // Persistent identifiers of every application setting. Never rename an existing key:
    // the value is the primary key in the `app_settings` table.
    inline constexpr std::string_view kLanguage = "general.language";
    inline constexpr std::string_view kCloneDefaultParentFolder = "general.clone_default_parent_folder";
    inline constexpr std::string_view kRestoreLastSession = "general.restore_last_session";
    inline constexpr std::string_view kAutoFetchScope = "repositories.auto_fetch_scope";
    inline constexpr std::string_view kAutoFetchIntervalMinutes = "repositories.auto_fetch_interval_minutes";
    inline constexpr std::string_view kTheme = "appearance.theme";
    inline constexpr std::string_view kShowRepositories = "appearance.home.show_repositories";
    inline constexpr std::string_view kShowGroups = "appearance.home.show_groups";
    inline constexpr std::string_view kShowWorkspaces = "appearance.home.show_workspaces";
    inline constexpr std::string_view kMultiSelectScope = "commits.multi_select_scope";
    inline constexpr std::string_view kShowInlineCommitDescription = "commits.show_inline_description";
    inline constexpr std::string_view kDiffMaxLines = "diff.max_lines";
    inline constexpr std::string_view kDiffDefaultViewMode = "diff.default_view_mode";
    inline constexpr std::string_view kDiffDefaultContextLines = "diff.default_context_lines";
    inline constexpr std::string_view kDiffWrapCode = "diff.wrap_code";
    inline constexpr std::string_view kDiffWrapMarkdown = "diff.wrap_markdown";
    inline constexpr std::string_view kDiffMarkdownPreview = "diff.markdown_preview";
    inline constexpr std::string_view kDiffSvgPreview = "diff.svg_preview";
    inline constexpr std::string_view kOnlineAvatarLookup = "history.online_avatars";
    // Custom avatar: the stored image file and the e-mail addresses/patterns it stands for (one per line)
    inline constexpr std::string_view kCustomAvatarPath = "history.custom_avatar.path";
    inline constexpr std::string_view kCustomAvatarEmails = "history.custom_avatar.emails";
    inline constexpr std::string_view kDiffSidebarSide = "diff.sidebar_side"; // "left" | "right"
    inline constexpr std::string_view kMultiDigitTabNumbers = "tabs.multi_digit_numbers";
    inline constexpr std::string_view kTabNumberDelayMs = "tabs.number_delay_ms";
    // Integrated terminal (TerminalSettings)
    inline constexpr std::string_view kTerminalStartupMode = "terminal.startup_mode"; // hidden | restore | open
    inline constexpr std::string_view kTerminalOpenOnRepositoryOpen = "terminal.open_on_repository_open";
    inline constexpr std::string_view kTerminalDefaultShell = "terminal.default_shell"; // "" = first detected
    inline constexpr std::string_view kTerminalFontSize = "terminal.font_size";
    inline constexpr std::string_view kTerminalPagerEnabled = "terminal.pager_enabled";
    inline constexpr std::string_view kTerminalPagerThreshold = "terminal.pager_threshold";
    inline constexpr std::string_view kTerminalScrollbackLines = "terminal.scrollback_lines";
    inline constexpr std::string_view kTerminalInlineSuggestions = "terminal.inline_suggestions";
    inline constexpr std::string_view kTerminalSmartEnter = "terminal.smart_enter";
    inline constexpr std::string_view kTerminalHistoryEnabled = "terminal.history_enabled";
    inline constexpr std::string_view kTerminalHistoryMaxEntries = "terminal.history_max_entries";

    // AI assistance (ai::bo::AiPreferences). The global switch is off when missing or invalid; a repository
    // without its own row ("ai.repository_modes.<repository id>") follows the default mode.
    inline constexpr std::string_view kAiEnabled = "ai.enabled";
    inline constexpr std::string_view kAiDefaultRepositoryMode = "ai.default_repository_mode";
    inline constexpr std::string_view kAiRepositoryModePrefix = "ai.repository_modes.";
    // Destination approved for "Send without confirmation" (ai::bl::AiAccessPolicy::destinationKey); none when missing
    inline constexpr std::string_view kAiUnconfirmedDestination = "ai.unconfirmed_destination";
    // The AI provider (ai::bo::AiProviderSettings): kind ("openai_compatible", "openai", "gemini", "anthropic"),
    // base URL and model. The key is CryptoVault output, never plain text,
    // and belongs to the base URL in "ai.provider.key_destination": changing the URL removes it.
    inline constexpr std::string_view kAiProviderKind = "ai.provider.kind";
    inline constexpr std::string_view kAiProviderBaseUrl = "ai.provider.base_url";
    inline constexpr std::string_view kAiProviderModel = "ai.provider.model";
    inline constexpr std::string_view kAiProviderKey = "ai.provider.key";
    inline constexpr std::string_view kAiProviderKeyDestination = "ai.provider.key_destination";
    // Managed local engine (task 7.5c): a custom gf_llm_worker path and the chosen model id
    inline constexpr std::string_view kAiLocalWorkerPath = "ai.local.worker_path";
    inline constexpr std::string_view kAiLocalModel = "ai.local.model";
    inline constexpr std::string_view kAiLocalGpu = "ai.local.gpu";
    inline constexpr std::string_view kAiQuickGenerate = "ai.quick_generate";

    // Keyboard shortcut customizations: one key per customized command, "shortcuts.<command id>" (the ids of
    // the desktop shortcut catalog, which therefore must never be renamed either). Commands left at their
    // default keys have no row.
    inline constexpr std::string_view kShortcutPrefix = "shortcuts.";

    // Plugin settings: "plugins.<plugin id>.<field>" (managed by PluginSettingsCodec / PluginManagerService).
    inline constexpr std::string_view kPluginPrefix = "plugins.";

    // Internal bookkeeping flag (not part of AppSettings).
    inline constexpr std::string_view kLegacyImportDone = "internal.legacy_qsettings_import_done";

    // Application state kept between runs (not part of AppSettings, read and written by SessionStateService):
    // the tabs open at the last exit and the window/panel layout.
    inline constexpr std::string_view kLastSession = "internal.session.last";
    inline constexpr std::string_view kSessionLayout = "internal.session.layout";
} // namespace gf::settings::bo::keys
