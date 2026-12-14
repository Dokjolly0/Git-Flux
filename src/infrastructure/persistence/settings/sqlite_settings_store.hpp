#pragma once

#include "core/modules/settings/ports/settings_store.hpp"
#include "infrastructure/persistence/sqlite/connection/sqlite_connection.hpp"

namespace gf::infra::persistence::settings
{
    class SqliteSettingsStore final : public gf::settings::ports::ISettingsStore
    {
    public:
        explicit SqliteSettingsStore(sqlite::SqliteConnection& conn) noexcept;
        ~SqliteSettingsStore() override = default;

        [[nodiscard]] std::expected<std::optional<std::string>, gf::settings::ports::SettingsStoreError>
        get(std::string_view key) override;

        [[nodiscard]] std::expected<void, gf::settings::ports::SettingsStoreError>
        set(std::string_view key, std::string_view value) override;

        [[nodiscard]] std::expected<void, gf::settings::ports::SettingsStoreError>
        setMany(std::span<const gf::settings::ports::SettingEntry> entries) override;

        [[nodiscard]] std::expected<std::vector<gf::settings::ports::SettingEntry>,
                                    gf::settings::ports::SettingsStoreError>
        getAll() override;

        [[nodiscard]] std::expected<bool, gf::settings::ports::SettingsStoreError>
        remove(std::string_view key) override;

    private:
        [[nodiscard]] std::expected<void, gf::settings::ports::SettingsStoreError>
        upsert(std::string_view key, std::string_view value);

        sqlite::SqliteConnection& conn_;
    };
} // namespace gf::infra::persistence::settings
