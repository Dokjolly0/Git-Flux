#include "core/modules/settings/bl/settings_service.hpp"
#include "core/modules/settings/bo/setting_key.hpp"

#include <charconv>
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
        if (const auto* v = find(values, keys::kTheme))
        {
            settings.theme = bo::parseTheme(*v).value_or(settings.theme);
        }
        if (const auto* v = find(values, keys::kMultiSelectScope))
        {
            settings.multiSelectScope = bo::parseMultiSelectScope(*v).value_or(settings.multiSelectScope);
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
        if (const auto* v = find(values, keys::kDiffSidebarSide))
        {
            if (*v == "left") settings.diffSidebarOnRight = false;
            else if (*v == "right") settings.diffSidebarOnRight = true;
        }
        if (const auto* v = find(values, keys::kTerminalHistoryEnabled))
        {
            settings.terminalHistoryEnabled = parseBool(*v, settings.terminalHistoryEnabled);
        }
        if (const auto* v = find(values, keys::kTerminalHistoryMaxEntries))
        {
            int entries = 0;
            const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), entries);
            if (ec == std::errc{} && end == v->data() + v->size())
            {
                settings.terminalHistoryMaxEntries = bo::clampTerminalHistoryMaxEntries(entries);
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
        for (const auto& [key, value] : values)
        {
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

    std::expected<void, SettingsServiceError> SettingsService::setTerminalHistoryEnabled(const bool enabled) const
    {
        return put(keys::kTerminalHistoryEnabled, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setTerminalHistoryMaxEntries(const int entries) const
    {
        return put(keys::kTerminalHistoryMaxEntries, std::to_string(bo::clampTerminalHistoryMaxEntries(entries)));
    }

    std::expected<void, SettingsServiceError> SettingsService::setOnlineAvatarLookup(const bool enabled) const
    {
        return put(keys::kOnlineAvatarLookup, boolToString(enabled));
    }

    std::expected<void, SettingsServiceError> SettingsService::setDiffSidebarOnRight(const bool onRight) const
    {
        return put(keys::kDiffSidebarSide, onRight ? std::string_view("right") : std::string_view("left"));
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

    std::expected<bool, SettingsServiceError> SettingsService::isLegacyImportDone() const
    {
        const auto value = store_.get(keys::kLegacyImportDone);
        if (!value)
        {
            return std::unexpected(toServiceError(value.error()));
        }
        return value->has_value() && parseBool(**value, false);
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
