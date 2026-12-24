#pragma once

#include "core/modules/ai/bo/ai_repository_mode.hpp"
#include "core/modules/layouts/bo/diff_profile.hpp"
#include "core/modules/settings/bo/app_language.hpp"
#include "core/modules/settings/bo/app_settings.hpp"
#include "core/modules/settings/bo/app_theme.hpp"
#include "core/modules/settings/bo/diff_view_mode.hpp"
#include "core/modules/settings/bo/home_column.hpp"
#include "core/modules/settings/bo/multi_select_scope.hpp"
#include "core/modules/settings/ports/settings_store.hpp"

#include <expected>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace gf::settings::bl
{
    struct SettingsServiceError
    {
        enum class Kind
        {
            LastVisibleHomeColumn, // at least one Home column must stay visible
            InvalidShortcutId,     // not a catalog-style id ("tabs.closeAll")
            InvalidRepositoryId,   // empty or with characters other than letters, digits, '.', '_' or '-'
            StorageError
        };

        Kind kind = Kind::StorageError;
        std::string message;
    };

    class SettingsService
    {
    public:
        explicit SettingsService(ports::ISettingsStore& store) noexcept;

        /// Loads every setting; missing or invalid persisted values fall back to the defaults.
        [[nodiscard]] std::expected<bo::AppSettings, SettingsServiceError> loadAll() const;

        [[nodiscard]] std::expected<void, SettingsServiceError> setLanguage(bo::AppLanguage language) const;

        /// True once a language has been stored (explicitly chosen or auto-detected at first run).
        [[nodiscard]] std::expected<bool, SettingsServiceError> isLanguageConfigured() const;

        [[nodiscard]] std::expected<void, SettingsServiceError>
        setCloneDefaultParentFolder(std::string_view folder) const;

        [[nodiscard]] std::expected<void, SettingsServiceError> setRestoreLastSession(bool enabled) const;

        [[nodiscard]] std::expected<void, SettingsServiceError> setAutoFetchScope(bo::AutoFetchScope scope) const;
        /// Clamped to [kMinAutoFetchIntervalMinutes, kMaxAutoFetchIntervalMinutes].
        [[nodiscard]] std::expected<void, SettingsServiceError> setAutoFetchIntervalMinutes(int minutes) const;

        [[nodiscard]] std::expected<void, SettingsServiceError> setTheme(bo::AppTheme theme) const;

        /// Rejects hiding the last visible column (LastVisibleHomeColumn).
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setHomeColumnVisible(bo::HomeColumn column, bool visible) const;

        [[nodiscard]] std::expected<void, SettingsServiceError>
        setMultiSelectScope(bo::MultiSelectScope mode) const;
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setShowInlineCommitDescription(bool enabled) const;

        /// 0 means unlimited (always inspect full file); positive values are clamped to [kMinDiffMaxLines, kMaxDiffMaxLines].
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffMaxLines(int lines) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffDefaultViewMode(bo::DiffViewMode mode) const;
        /// Negative values mean the whole file; others are clamped to [0, kMaxDiffContextLines].
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffDefaultContextLines(int lines) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffWrapCode(bool enabled) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffWrapMarkdown(bool enabled) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffMarkdownPreview(bool enabled) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffSvgPreview(bool enabled) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setOnlineAvatarLookup(bool enabled) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setCustomAvatarPath(std::string_view path) const;
        /// Stored one per line, trimmed, lower-case, without empty lines or duplicates.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setCustomAvatarEmails(const std::vector<std::string>& emails) const;
        /// The normalized form setCustomAvatarEmails stores.
        [[nodiscard]] static std::vector<std::string> normalizeAvatarEmails(const std::vector<std::string>& emails);
        [[nodiscard]] std::expected<void, SettingsServiceError> setDiffSidebarOnRight(bool onRight) const;
        /// Stored form of the fields set in `profile`, with the keys and encoding of the setters above. Nothing is
        /// written: the caller stores them together with other values (ISettingsStore::setMany).
        [[nodiscard]] static std::vector<ports::SettingEntry> diffEntries(const layouts::bo::DiffProfile& profile);

        [[nodiscard]] std::expected<void, SettingsServiceError> setMultiDigitTabNumbers(bool enabled) const;

        /// Every terminal preference at once; numbers are clamped to their limits and only the values that
        /// differ from the stored ones are written.
        [[nodiscard]] std::expected<void, SettingsServiceError> setTerminal(const bo::TerminalSettings& terminal) const;
        /// Clamped to [kMinTabNumberDelayMs, kMaxTabNumberDelayMs].
        [[nodiscard]] std::expected<void, SettingsServiceError> setTabNumberDelayMs(int ms) const;

        /// Keyboard shortcut customizations (AppSettings::shortcutOverrides). The value is stored as given; the
        /// id must be a catalog-style id: letters, digits, '.', '_' or '-' (InvalidShortcutId otherwise).
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setShortcutOverride(std::string_view id, std::string_view value) const;
        /// Back to the default keys; a command without customization is not an error.
        [[nodiscard]] std::expected<void, SettingsServiceError> removeShortcutOverride(std::string_view id) const;
        /// Replaces every customization (import, "reset all" with an empty map). All ids are checked first:
        /// with an invalid id nothing is changed.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        replaceShortcutOverrides(const std::map<std::string, std::string>& overrides) const;

        [[nodiscard]] static bool isValidShortcutId(std::string_view id) noexcept;

        /// AI global switch (AppSettings::ai). Off by default.
        [[nodiscard]] std::expected<void, SettingsServiceError> setAiEnabled(bool enabled) const;
        /// Mode of every repository without an exception.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setAiDefaultRepositoryMode(ai::bo::AiRepositoryMode mode) const;
        /// Exception for one repository (InvalidRepositoryId for an id that is not a stored repository id).
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setAiRepositoryMode(std::string_view repositoryId, ai::bo::AiRepositoryMode mode) const;
        /// Back to the default mode; a repository without exception is not an error.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        removeAiRepositoryMode(std::string_view repositoryId) const;
        /// The destination approved for "Send without confirmation"; empty removes it.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setAiUnconfirmedDestination(std::string_view destination) const;

        /// Stores provider kind, base URL and model as given (validation is EndpointPolicy's, at use). A key saved
        /// for another base URL is removed right after.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setAiProviderEndpoint(std::string_view baseUrl, std::string_view model,
                              ai::bo::ProviderKind kind = ai::bo::ProviderKind::OpenAiCompatible) const;
        /// Stores the encrypted key (CryptoVault output, encoded) for `destination`, the current base URL.
        [[nodiscard]] std::expected<void, SettingsServiceError>
        setAiProviderKey(std::string_view encryptedKey, std::string_view destination) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> removeAiProviderKey() const;

        /// Managed local engine: an empty worker path means the managed worker, an empty model id the
        /// recommended model. Stored as given; the desktop checks the path when it is chosen and at every use.
        [[nodiscard]] std::expected<void, SettingsServiceError> setAiLocalWorkerPath(std::string_view workerPath) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setAiLocalModel(std::string_view modelId) const;
        /// GPU use of the local engine (task 7.9); Auto removes the key.
        [[nodiscard]] std::expected<void, SettingsServiceError> setAiLocalGpu(ai::bo::LocalGpuMode mode) const;
        [[nodiscard]] std::expected<void, SettingsServiceError> setAiQuickGenerate(bool enabled) const;

        /// Internal flag used by the one-shot QSettings import.
        [[nodiscard]] std::expected<bool, SettingsServiceError> isLegacyImportDone() const;
        [[nodiscard]] std::expected<void, SettingsServiceError> markLegacyImportDone() const;

    private:
        [[nodiscard]] std::expected<void, SettingsServiceError>
        put(std::string_view key, std::string_view value) const;

        ports::ISettingsStore& store_;
    };
} // namespace gf::settings::bl
