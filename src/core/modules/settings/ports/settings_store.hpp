#pragma once

#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::settings::ports
{
    struct SettingsStoreError
    {
        enum class Kind
        {
            StorageError
        };

        Kind kind = Kind::StorageError;
        std::string message;
    };

    using SettingEntry = std::pair<std::string, std::string>;

    /// Raw key/value persistence. Typing and validation live in SettingsService.
    class ISettingsStore
    {
    public:
        virtual ~ISettingsStore() = default;

        [[nodiscard]] virtual std::expected<std::optional<std::string>, SettingsStoreError>
        get(std::string_view key) = 0;

        /// Insert or update.
        [[nodiscard]] virtual std::expected<void, SettingsStoreError>
        set(std::string_view key, std::string_view value) = 0;

        [[nodiscard]] virtual std::expected<std::vector<SettingEntry>, SettingsStoreError>
        getAll() = 0;

        /// Insert or update every entry in one transaction: either all of them are stored or none.
        [[nodiscard]] virtual std::expected<void, SettingsStoreError>
        setMany(std::span<const SettingEntry> entries) = 0;

        /// Returns true when a value was removed.
        [[nodiscard]] virtual std::expected<bool, SettingsStoreError>
        remove(std::string_view key) = 0;
    };
} // namespace gf::settings::ports
