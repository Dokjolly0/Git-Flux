#include "core/modules/settings/bl/settings_service.hpp"
#include "core/modules/settings/bo/setting_key.hpp"

#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace gf::settings::bl
{
    namespace
    {
        namespace keys = bo::keys;

        constexpr std::string_view kTrue = "true";
        constexpr std::string_view kFalse = "false";

        [[nodiscard]] constexpr std::string_view boolToString(const bool value) noexcept
        {
            return value ? kTrue : kFalse;
        }

        [[nodiscard]] bool parseBool(const std::string_view value, const bool fallback) noexcept
        {
            if (value == kTrue) return true;
            if (value == kFalse) return false;
            return fallback;
        }

        [[nodiscard]] SettingsServiceError toServiceError(const ports::SettingsStoreError& err)
        {
            return SettingsServiceError{
                .kind = SettingsServiceError::Kind::StorageError,
                .message = err.message
            };
        }

        [[nodiscard]] constexpr std::string_view keyForColumn(const bo::HomeColumn column) noexcept
        {
            switch (column)
            {
            case bo::HomeColumn::Repositories: return keys::kShowRepositories;
            case bo::HomeColumn::Groups: return keys::kShowGroups;
            case bo::HomeColumn::Workspaces: return keys::kShowWorkspaces;
            }
            return keys::kShowRepositories;
        }

        [[nodiscard]] bool& columnFlag(bo::AppSettings& settings, const bo::HomeColumn column) noexcept
        {
            switch (column)
            {
            case bo::HomeColumn::Repositories: return settings.showRepositories;
            case bo::HomeColumn::Groups: return settings.showGroups;
            case bo::HomeColumn::Workspaces: return settings.showWorkspaces;
            }
            return settings.showRepositories;
        }

        [[nodiscard]] std::optional<int> parseInt(const std::string_view value) noexcept
        {
            int out = 0;
            const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), out);
            if (ec != std::errc{} || end != value.data() + value.size())
            {
                return std::nullopt;
            }
            return out;
        }

        /// One "terminal." key: how it is read into and written from TerminalSettings.
        struct TerminalField
        {
            std::string_view key;
            void (*read)(bo::TerminalSettings&, std::string_view);
            std::string (*write)(const bo::TerminalSettings&);
        };

        template <bool bo::TerminalSettings::* Member>
        [[nodiscard]] constexpr TerminalField boolField(const std::string_view key) noexcept
        {
            return {key,
                    [](bo::TerminalSettings& s, const std::string_view v) { s.*Member = parseBool(v, s.*Member); },
                    [](const bo::TerminalSettings& s) { return std::string(boolToString(s.*Member)); }};
        }

        template <int bo::TerminalSettings::* Member, int (*Clamp)(int) noexcept>
        [[nodiscard]] constexpr TerminalField intField(const std::string_view key) noexcept
        {
            return {key,
                    [](bo::TerminalSettings& s, const std::string_view v)
                    {
                        if (const auto n = parseInt(v)) s.*Member = Clamp(*n);
                    },
                    [](const bo::TerminalSettings& s) { return std::to_string(Clamp(s.*Member)); }};
        }

        using TS = bo::TerminalSettings;
        const std::array kTerminalFields{
            TerminalField{keys::kTerminalStartupMode,
                          [](TS& s, const std::string_view v)
                          {
                              s.startupMode = bo::parseTerminalStartupMode(v).value_or(s.startupMode);
                          },
                          [](const TS& s) { return std::string(bo::toCode(s.startupMode)); }},
            boolField<&TS::openOnRepositoryOpen>(keys::kTerminalOpenOnRepositoryOpen),
            TerminalField{keys::kTerminalDefaultShell,
                          [](TS& s, const std::string_view v) { s.defaultShell = std::string(v); },
                          [](const TS& s) { return s.defaultShell; }},
            intField<&TS::fontSize, bo::clampTerminalFontSize>(keys::kTerminalFontSize),
            boolField<&TS::pagerEnabled>(keys::kTerminalPagerEnabled),
            intField<&TS::pagerThreshold, bo::clampTerminalPagerThreshold>(keys::kTerminalPagerThreshold),
            intField<&TS::scrollbackLines, bo::clampTerminalScrollbackLines>(keys::kTerminalScrollbackLines),
            boolField<&TS::inlineSuggestions>(keys::kTerminalInlineSuggestions),
            boolField<&TS::smartEnter>(keys::kTerminalSmartEnter),
            boolField<&TS::historyEnabled>(keys::kTerminalHistoryEnabled),
            intField<&TS::historyMaxEntries, bo::clampTerminalHistoryMaxEntries>(keys::kTerminalHistoryMaxEntries),
        };

        using ValueMap = std::unordered_map<std::string, std::string>;

        [[nodiscard]] const std::string* find(const ValueMap& values, const std::string_view key)
        {
            const auto it = values.find(std::string(key));
            return it == values.end() ? nullptr : &it->second;
        }
    } // namespace

    SettingsService::SettingsService(ports::ISettingsStore& store) noexcept
        : store_(store)
    {
    }

    std::expected<bo::AppSettings, SettingsServiceError> SettingsService::loadAll() const
    {
        const auto entries = store_.getAll();
        if (!entries)
        {
            return std::unexpected(toServiceError(entries.error()));
        }

        ValueMap values;
        for (const auto& [key, value] : *entries)
        {
            values.emplace(key, value);
        }

        bo::AppSettings settings;

        if (const auto* v = find(values, keys::kLanguage))
        {
            settings.language = bo::parseLanguage(*v).value_or(settings.language);
        }
        if (const auto* v = find(values, keys::kCloneDefaultParentFolder))
        {
            settings.cloneDefaultParentFolder = *v;
        }
        if (const auto* v = find(values, keys::kRestoreLastSession))
        {
            settings.restoreLastSession = parseBool(*v, settings.restoreLastSession);
        }
        if (const auto* v = find(values, keys::kAutoFetchScope))
        {
            settings.autoFetchScope = bo::parseAutoFetchScope(*v).value_or(settings.autoFetchScope);
        }
        if (const auto* v = find(values, keys::kAutoFetchIntervalMinutes))
        {
            if (const auto minutes = parseInt(*v))
            {
                settings.autoFetchIntervalMinutes = bo::clampAutoFetchIntervalMinutes(*minutes);
            }
        }
        if (const auto* v = find(values, keys::kTheme))
        {
            settings.theme = bo::parseTheme(*v).value_or(settings.theme);
        }
        if (const auto* v = find(values, keys::kMultiSelectScope))
        {
            settings.multiSelectScope = bo::parseMultiSelectScope(*v).value_or(settings.multiSelectScope);
        }
        if (const auto* v = find(values, keys::kShowInlineCommitDescription))
        {
            settings.showInlineCommitDescription = parseBool(*v, settings.showInlineCommitDescription);
        }
        if (const auto* v = find(values, keys::kDiffMaxLines))
        {
            int lines = 0;
            const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), lines);
            if (ec == std::errc{} && end == v->data() + v->size())
            {
                settings.diffMaxLines = bo::clampDiffMaxLines(lines);
            }
        }
        if (const auto* v = find(values, keys::kDiffDefaultViewMode))
        {
            settings.diffDefaultViewMode = bo::parseDiffViewMode(*v).value_or(settings.diffDefaultViewMode);
        }
        if (const auto* v = find(values, keys::kDiffDefaultContextLines))
        {
            int lines = 0;
            const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), lines);
            if (ec == std::errc{} && end == v->data() + v->size())
            {
                settings.diffDefaultContextLines = bo::clampDiffContextLines(lines);
            }
        }
        if (const auto* v = find(values, keys::kDiffWrapCode))
        {
            settings.diffWrapCode = parseBool(*v, settings.diffWrapCode);
        }
        if (const auto* v = find(values, keys::kDiffWrapMarkdown))
        {
            settings.diffWrapMarkdown = parseBool(*v, settings.diffWrapMarkdown);
        }
        if (const auto* v = find(values, keys::kDiffMarkdownPreview))
        {
            settings.diffMarkdownPreview = parseBool(*v, settings.diffMarkdownPreview);
        }
        if (const auto* v = find(values, keys::kDiffSvgPreview))
        {
            settings.diffSvgPreview = parseBool(*v, settings.diffSvgPreview);
        }
        if (const auto* v = find(values, keys::kOnlineAvatarLookup))
        {
            settings.onlineAvatarLookup = parseBool(*v, settings.onlineAvatarLookup);
        }
        if (const auto* v = find(values, keys::kCustomAvatarPath))
        {
            settings.customAvatarPath = *v;
        }
        if (const auto* v = find(values, keys::kCustomAvatarEmails))
        {
            std::vector<std::string> lines;
            std::string_view rest = *v;
            while (!rest.empty())
            {
                const auto nl = rest.find('\n');
                lines.emplace_back(rest.substr(0, nl));
                if (nl == std::string_view::npos) break;
                rest.remove_prefix(nl + 1);
            }
            settings.customAvatarEmails = normalizeAvatarEmails(lines);
        }
        if (const auto* v = find(values, keys::kDiffSidebarSide))
        {
            if (*v == "left") settings.diffSidebarOnRight = false;
            else if (*v == "right") settings.diffSidebarOnRight = true;
        }
        for (const auto& field : kTerminalFields)
        {
            if (const auto* v = find(values, field.key))
            {
                field.read(settings.terminal, *v);
            }
        }
        if (const auto* v = find(values, keys::kMultiDigitTabNumbers))
        {
            settings.multiDigitTabNumbers = parseBool(*v, settings.multiDigitTabNumbers);
        }
        if (const auto* v = find(values, keys::kTabNumberDelayMs))
        {
            int ms = 0;
            const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), ms);
            if (ec == std::errc{} && end == v->data() + v->size())
            {
                settings.tabNumberDelayMs = bo::clampTabNumberDelayMs(ms);
            }
        }
        if (const auto* v = find(values, keys::kAiEnabled))
        {
            settings.ai.enabled = parseBool(*v, settings.ai.enabled);
        }
        if (const auto* v = find(values, keys::kAiDefaultRepositoryMode))
        {
            settings.ai.defaultRepositoryMode =
                ai::bo::parseRepositoryMode(*v).value_or(settings.ai.defaultRepositoryMode);
        }
        if (const auto* v = find(values, keys::kAiUnconfirmedDestination)) settings.ai.unconfirmedDestination = *v;
        if (const auto* v = find(values, keys::kAiProviderKind)) settings.aiProvider.kind = ai::bo::providerKindFromId(*v);
        if (const auto* v = find(values, keys::kAiProviderBaseUrl)) settings.aiProvider.baseUrl = *v;
        if (const auto* v = find(values, keys::kAiProviderModel)) settings.aiProvider.model = *v;
        if (const auto* v = find(values, keys::kAiProviderKey)) settings.aiProvider.encryptedKey = *v;
        if (const auto* v = find(values, keys::kAiProviderKeyDestination)) settings.aiProvider.keyDestination = *v;
        if (const auto* v = find(values, keys::kAiLocalWorkerPath)) settings.aiLocal.workerPath = *v;
        if (const auto* v = find(values, keys::kAiLocalModel)) settings.aiLocal.modelId = *v;
        if (const auto* v = find(values, keys::kAiLocalGpu))
        {
            // An unknown value (a later version's) reads as the default
            if (*v == "off") settings.aiLocal.gpu = ai::bo::LocalGpuMode::Off;
            else if (*v == "on") settings.aiLocal.gpu = ai::bo::LocalGpuMode::On;
        }
        if (const auto* v = find(values, keys::kAiQuickGenerate))
        {
            settings.aiQuickGenerate = parseBool(*v, settings.aiQuickGenerate);
        }
        for (const auto& [key, value] : values)
        {
            if (key.starts_with(keys::kAiRepositoryModePrefix))
            {
                const std::string_view id = std::string_view(key).substr(keys::kAiRepositoryModePrefix.size());
                const auto mode = ai::bo::parseRepositoryMode(value);
                if (isValidShortcutId(id) && mode)
                {
                    settings.ai.repositoryModes.emplace(std::string(id), *mode);
                }
            }
            if (key.starts_with(keys::kShortcutPrefix))
            {
                const std::string_view id = std::string_view(key).substr(keys::kShortcutPrefix.size());
                if (isValidShortcutId(id))
                {
                    settings.shortcutOverrides.emplace(std::string(id), value);
                }
            }
        }
        for (const auto column : {bo::HomeColumn::Repositories, bo::HomeColumn::Groups, bo::HomeColumn::Workspaces})
        {
            if (const auto* v = find(values, keyForColumn(column)))
            {
                auto& flag = columnFlag(settings, column);
                flag = parseBool(*v, flag);
            }
        }

        // Repair a corrupted state where every column ended up hidden.
        if (!settings.hasVisibleHomeColumn())
        {
            settings.showRepositories = true;
            settings.showGroups = true;
            settings.showWorkspaces = true;
        }
        return settings;
    }

    std::expected<void, SettingsServiceError> SettingsService::setLanguage(const bo::AppLanguage language) const
    {
        return put(keys::kLanguage, bo::toCode(language));
    }

    std::expected<bool, SettingsServiceError> SettingsService::isLanguageConfigured() const
    {
        const auto value = store_.get(keys::kLanguage);
        if (!value)
        {
            return std::unexpected(toServiceError(value.error()));
        }
        return value->has_value() && bo::parseLanguage(**value).has_value();
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setCloneDefaultParentFolder(const std::string_view folder) const
    {
        return put(keys::kCloneDefaultParentFolder, folder);
    }

    std::expected<void, SettingsServiceError> SettingsService::setRestoreLastSession(const bool enabled) const
    {
        return put(keys::kRestoreLastSession, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setAutoFetchScope(const bo::AutoFetchScope scope) const
    {
        return put(keys::kAutoFetchScope, bo::toCode(scope));
    }

    std::expected<void, SettingsServiceError> SettingsService::setAutoFetchIntervalMinutes(const int minutes) const
    {
        return put(keys::kAutoFetchIntervalMinutes, std::to_string(bo::clampAutoFetchIntervalMinutes(minutes)));
    }

    std::expected<void, SettingsServiceError> SettingsService::setTheme(const bo::AppTheme theme) const
    {
        return put(keys::kTheme, bo::toCode(theme));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setHomeColumnVisible(const bo::HomeColumn column, const bool visible) const
    {
        if (!visible)
        {
            const auto current = loadAll();
            if (!current)
            {
                return std::unexpected(current.error());
            }
            auto next = *current;
            columnFlag(next, column) = false;
            if (!next.hasVisibleHomeColumn())
            {
                return std::unexpected(SettingsServiceError{
                    .kind = SettingsServiceError::Kind::LastVisibleHomeColumn,
                    .message = "At least one Home column must remain visible"
                });
            }
        }
        return put(keyForColumn(column), boolToString(visible));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setMultiSelectScope(const bo::MultiSelectScope mode) const
    {
        return put(keys::kMultiSelectScope, bo::toCode(mode));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setShowInlineCommitDescription(const bool enabled) const
    {
        return put(keys::kShowInlineCommitDescription, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffMaxLines(const int lines) const
    {
        return put(keys::kDiffMaxLines, std::to_string(bo::clampDiffMaxLines(lines)));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffDefaultViewMode(const bo::DiffViewMode mode) const
    {
        return put(keys::kDiffDefaultViewMode, bo::toCode(mode));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffDefaultContextLines(const int lines) const
    {
        return put(keys::kDiffDefaultContextLines, std::to_string(bo::clampDiffContextLines(lines)));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffWrapCode(const bool enabled) const
    {
        return put(keys::kDiffWrapCode, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffWrapMarkdown(const bool enabled) const
    {
        return put(keys::kDiffWrapMarkdown, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffMarkdownPreview(const bool enabled) const
    {
        return put(keys::kDiffMarkdownPreview, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffSvgPreview(const bool enabled) const
    {
        return put(keys::kDiffSvgPreview, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setTerminal(const bo::TerminalSettings& terminal) const
    {
        const auto current = loadAll();
        const bo::TerminalSettings next = terminal.normalized();
        for (const auto& field : kTerminalFields)
        {
            // Only the values that change are written (one row each)
            const std::string value = field.write(next);
            if (current && field.write(current->terminal) == value)
            {
                continue;
            }
            if (const auto res = put(field.key, value); !res)
            {
                return res;
            }
        }
        return {};
    }

    std::expected<void, SettingsServiceError> SettingsService::setOnlineAvatarLookup(const bool enabled) const
    {
        return put(keys::kOnlineAvatarLookup, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setCustomAvatarPath(const std::string_view path) const
    {
        return put(keys::kCustomAvatarPath, path);
    }

    std::vector<std::string> SettingsService::normalizeAvatarEmails(const std::vector<std::string>& emails)
    {
        std::vector<std::string> result;
        for (const auto& raw : emails)
        {
            std::string_view view = raw;
            while (!view.empty() && std::isspace(static_cast<unsigned char>(view.front()))) view.remove_prefix(1);
            while (!view.empty() && std::isspace(static_cast<unsigned char>(view.back()))) view.remove_suffix(1);
            if (view.empty()) continue;
            std::string email = core::toLowerAscii(view);
            if (std::ranges::find(result, email) == result.end())
            {
                result.push_back(std::move(email));
            }
        }
        return result;
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setCustomAvatarEmails(const std::vector<std::string>& emails) const
    {
        std::string joined;
        for (const auto& email : normalizeAvatarEmails(emails))
        {
            if (!joined.empty()) joined += '\n';
            joined += email;
        }
        return put(keys::kCustomAvatarEmails, joined);
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffSidebarOnRight(const bool onRight) const
    {
        return put(keys::kDiffSidebarSide, onRight ? std::string_view("right") : std::string_view("left"));
    }

    std::vector<ports::SettingEntry> SettingsService::diffEntries(const layouts::bo::DiffProfile& profile)
    {
        std::vector<ports::SettingEntry> result;
        const auto add = [&](const std::string_view key, const std::string_view value)
        {
            result.emplace_back(std::string(key), std::string(value));
        };
        if (profile.mode) add(keys::kDiffDefaultViewMode, bo::toCode(*profile.mode));
        if (profile.contextLines)
            add(keys::kDiffDefaultContextLines, std::to_string(bo::clampDiffContextLines(*profile.contextLines)));
        if (profile.wrapCode) add(keys::kDiffWrapCode, boolToString(*profile.wrapCode));
        if (profile.wrapMarkdown) add(keys::kDiffWrapMarkdown, boolToString(*profile.wrapMarkdown));
        if (profile.markdownPreview) add(keys::kDiffMarkdownPreview, boolToString(*profile.markdownPreview));
        if (profile.svgPreview) add(keys::kDiffSvgPreview, boolToString(*profile.svgPreview));
        if (profile.sidebarOnRight) add(keys::kDiffSidebarSide, *profile.sidebarOnRight ? "right" : "left");
        return result;
    }

    std::expected<void, SettingsServiceError> SettingsService::setMultiDigitTabNumbers(const bool enabled) const
    {
        return put(keys::kMultiDigitTabNumbers, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setTabNumberDelayMs(const int ms) const
    {
        return put(keys::kTabNumberDelayMs, std::to_string(bo::clampTabNumberDelayMs(ms)));
    }

    bool SettingsService::isValidShortcutId(const std::string_view id) noexcept
    {
        constexpr std::size_t kMaxIdLength = 128;
        if (id.empty() || id.size() > kMaxIdLength)
        {
            return false;
        }
        for (const char c : id)
        {
            const bool valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.'
                || c == '_' || c == '-';
            if (!valid)
            {
                return false;
            }
        }
        return true;
    }

    namespace
    {
        [[nodiscard]] SettingsServiceError invalidShortcutId(const std::string_view id)
        {
            return SettingsServiceError{
                .kind = SettingsServiceError::Kind::InvalidShortcutId,
                .message = "Invalid shortcut id: " + std::string(id)
            };
        }

        [[nodiscard]] std::string shortcutKey(const std::string_view id)
        {
            return std::string(keys::kShortcutPrefix) + std::string(id);
        }
    } // namespace

    std::expected<void, SettingsServiceError>
    SettingsService::setShortcutOverride(const std::string_view id, const std::string_view value) const
    {
        if (!isValidShortcutId(id))
        {
            return std::unexpected(invalidShortcutId(id));
        }
        return put(shortcutKey(id), value);
    }

    std::expected<void, SettingsServiceError> SettingsService::removeShortcutOverride(const std::string_view id) const
    {
        if (!isValidShortcutId(id))
        {
            return std::unexpected(invalidShortcutId(id));
        }
        if (const auto res = store_.remove(shortcutKey(id)); !res)
        {
            return std::unexpected(toServiceError(res.error()));
        }
        return {};
    }

    std::expected<void, SettingsServiceError>
    SettingsService::replaceShortcutOverrides(const std::map<std::string, std::string>& overrides) const
    {
        for (const auto& [id, value] : overrides)
        {
            if (!isValidShortcutId(id))
            {
                return std::unexpected(invalidShortcutId(id));
            }
        }
        const auto entries = store_.getAll();
        if (!entries)
        {
            return std::unexpected(toServiceError(entries.error()));
        }
        for (const auto& [key, value] : *entries)
        {
            if (key.starts_with(keys::kShortcutPrefix)
                && !overrides.contains(key.substr(keys::kShortcutPrefix.size())))
            {
                if (const auto res = store_.remove(key); !res)
                {
                    return std::unexpected(toServiceError(res.error()));
                }
            }
        }
        for (const auto& [id, value] : overrides)
        {
            if (const auto res = put(shortcutKey(id), value); !res)
            {
                return res;
            }
        }
        return {};
    }

    namespace
    {
        [[nodiscard]] SettingsServiceError invalidRepositoryId(const std::string_view id)
        {
            return SettingsServiceError{
                .kind = SettingsServiceError::Kind::InvalidRepositoryId,
                .message = "Invalid repository id: " + std::string(id)
            };
        }

        [[nodiscard]] std::string aiRepositoryModeKey(const std::string_view id)
        {
            return std::string(keys::kAiRepositoryModePrefix) + std::string(id);
        }
    } // namespace

    std::expected<void, SettingsServiceError> SettingsService::setAiEnabled(const bool enabled) const
    {
        return put(keys::kAiEnabled, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setAiDefaultRepositoryMode(const ai::bo::AiRepositoryMode mode) const
    {
        return put(keys::kAiDefaultRepositoryMode, ai::bo::toCode(mode));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setAiRepositoryMode(const std::string_view repositoryId, const ai::bo::AiRepositoryMode mode) const
    {
        // Repository ids ("repo_<hex>_<hex>") use the same characters as the shortcut ids
        if (!isValidShortcutId(repositoryId))
        {
            return std::unexpected(invalidRepositoryId(repositoryId));
        }
        return put(aiRepositoryModeKey(repositoryId), ai::bo::toCode(mode));
    }

    std::expected<void, SettingsServiceError>
    SettingsService::removeAiRepositoryMode(const std::string_view repositoryId) const
    {
        if (!isValidShortcutId(repositoryId))
        {
            return std::unexpected(invalidRepositoryId(repositoryId));
        }
        if (const auto res = store_.remove(aiRepositoryModeKey(repositoryId)); !res)
        {
            return std::unexpected(toServiceError(res.error()));
        }
        return {};
    }

    std::expected<bool, SettingsServiceError> SettingsService::isLegacyImportDone() const
    {
        const auto value = store_.get(keys::kLegacyImportDone);
        if (!value)
        {
            return std::unexpected(toServiceError(value.error()));
        }
        return value->has_value() && parseBool(**value, false);
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setAiProviderEndpoint(const std::string_view baseUrl, const std::string_view model,
                                           const ai::bo::ProviderKind kind) const
    {
        const auto destination = store_.get(keys::kAiProviderKeyDestination);
        if (!destination) return std::unexpected(toServiceError(destination.error()));
        const std::array<ports::SettingEntry, 3> entries{
            ports::SettingEntry{std::string(keys::kAiProviderKind), std::string(ai::bo::providerKindId(kind))},
            ports::SettingEntry{std::string(keys::kAiProviderBaseUrl), std::string(baseUrl)},
            ports::SettingEntry{std::string(keys::kAiProviderModel), std::string(model)}};
        if (const auto res = store_.setMany(entries); !res) return std::unexpected(toServiceError(res.error()));
        // The key belongs to the URL it was entered for: never hand it to another one
        if (destination->has_value() && **destination != baseUrl) return removeAiProviderKey();
        return {};
    }

    std::expected<void, SettingsServiceError>
    SettingsService::setAiProviderKey(const std::string_view encryptedKey, const std::string_view destination) const
    {
        const std::array<ports::SettingEntry, 2> entries{
            ports::SettingEntry{std::string(keys::kAiProviderKey), std::string(encryptedKey)},
            ports::SettingEntry{std::string(keys::kAiProviderKeyDestination), std::string(destination)}};
        if (const auto res = store_.setMany(entries); !res) return std::unexpected(toServiceError(res.error()));
        return {};
    }

    std::expected<void, SettingsServiceError> SettingsService::removeAiProviderKey() const
    {
        for (const auto key : {keys::kAiProviderKey, keys::kAiProviderKeyDestination})
        {
            if (const auto res = store_.remove(key); !res) return std::unexpected(toServiceError(res.error()));
        }
        return {};
    }

    std::expected<void, SettingsServiceError> SettingsService::setAiLocalWorkerPath(const std::string_view workerPath) const
    {
        if (workerPath.empty())
        {
            if (const auto res = store_.remove(keys::kAiLocalWorkerPath); !res) return std::unexpected(toServiceError(res.error()));
            return {};
        }
        return put(keys::kAiLocalWorkerPath, workerPath);
    }

    std::expected<void, SettingsServiceError> SettingsService::setAiUnconfirmedDestination(const std::string_view destination) const
    {
        if (destination.empty())
        {
            if (const auto res = store_.remove(keys::kAiUnconfirmedDestination); !res)
            {
                return std::unexpected(toServiceError(res.error()));
            }
            return {};
        }
        return put(keys::kAiUnconfirmedDestination, destination);
    }

    std::expected<void, SettingsServiceError> SettingsService::setAiLocalModel(const std::string_view modelId) const
    {
        if (modelId.empty())
        {
            if (const auto res = store_.remove(keys::kAiLocalModel); !res) return std::unexpected(toServiceError(res.error()));
            return {};
        }
        return put(keys::kAiLocalModel, modelId);
    }

    std::expected<void, SettingsServiceError> SettingsService::setAiLocalGpu(const ai::bo::LocalGpuMode mode) const
    {
        if (mode == ai::bo::LocalGpuMode::Auto)
        {
            if (const auto res = store_.remove(keys::kAiLocalGpu); !res) return std::unexpected(toServiceError(res.error()));
            return {};
        }
        return put(keys::kAiLocalGpu, ai::bo::gpuModeId(mode));
    }

    std::expected<void, SettingsServiceError> SettingsService::setAiQuickGenerate(const bool enabled) const
    {
        return put(keys::kAiQuickGenerate, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::markLegacyImportDone() const
    {
        return put(keys::kLegacyImportDone, kTrue);
    }

    std::expected<void, SettingsServiceError>
    SettingsService::put(const std::string_view key, const std::string_view value) const
    {
        if (const auto res = store_.set(key, value); !res)
        {
            return std::unexpected(toServiceError(res.error()));
        }
        return {};
    }
} // namespace gf::settings::bl
