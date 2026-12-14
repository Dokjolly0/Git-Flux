#include "infrastructure/persistence/settings/sqlite_settings_store.hpp"
#include "core/shared/time_utils.hpp"
#include "infrastructure/persistence/sqlite/connection/sqlite_statement.hpp"
#include "infrastructure/persistence/sqlite/sqlite_store_helpers.hpp"

namespace gf::infra::persistence::settings
{
    using gf::settings::ports::SettingEntry;
    using gf::settings::ports::SettingsStoreError;

    SqliteSettingsStore::SqliteSettingsStore(sqlite::SqliteConnection& conn) noexcept
        : conn_(conn)
    {
    }

    std::expected<std::optional<std::string>, SettingsStoreError>
    SqliteSettingsStore::get(const std::string_view key)
    {
        auto stmtRes = sqlite::SqliteStatement::prepare(conn_, "SELECT value FROM app_settings WHERE key = ?;");
        if (!stmtRes)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(stmtRes.error()));
        }
        if (const auto bindRes = stmtRes->bindText(1, key); !bindRes)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(bindRes.error()));
        }

        const auto stepRes = stmtRes->step();
        if (!stepRes)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(stepRes.error()));
        }
        if (!*stepRes)
        {
            return std::optional<std::string>{};
        }
        return std::optional<std::string>{stmtRes->getText(0)};
    }

    std::expected<void, SettingsStoreError>
    SqliteSettingsStore::set(const std::string_view key, const std::string_view value)
    {
        return upsert(key, value);
    }

    std::expected<void, SettingsStoreError>
    SqliteSettingsStore::setMany(const std::span<const SettingEntry> entries)
    {
        auto tx = sqlite::SqliteTransaction::begin(conn_);
        if (!tx)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(tx.error()));
        }
        for (const auto& [key, value] : entries)
        {
            if (auto res = upsert(key, value); !res)
            {
                return res; // the transaction rolls back when it goes out of scope
            }
        }
        if (const auto res = tx->commit(); !res)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(res.error()));
        }
        return {};
    }

    std::expected<void, SettingsStoreError>
    SqliteSettingsStore::upsert(const std::string_view key, const std::string_view value)
    {
        constexpr std::string_view kSql = R"(
INSERT INTO app_settings (key, value, updated_at_ms) VALUES (?, ?, ?)
ON CONFLICT(key) DO UPDATE SET value = excluded.value, updated_at_ms = excluded.updated_at_ms;
)";

        auto stmtRes = sqlite::SqliteStatement::prepare(conn_, kSql);
        if (!stmtRes)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(stmtRes.error()));
        }
        if (const auto r = stmtRes->bindText(1, key); !r)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(r.error()));
        }
        if (const auto r = stmtRes->bindText(2, value); !r)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(r.error()));
        }
        if (const auto r = stmtRes->bindInt64(3, core::currentUnixMs()); !r)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(r.error()));
        }
        if (const auto r = stmtRes->step(); !r)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(r.error()));
        }
        return {};
    }

    std::expected<std::vector<SettingEntry>, SettingsStoreError>
    SqliteSettingsStore::getAll()
    {
        auto stmtRes = sqlite::SqliteStatement::prepare(conn_, "SELECT key, value FROM app_settings ORDER BY key ASC;");
        if (!stmtRes)
        {
            return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(stmtRes.error()));
        }

        std::vector<SettingEntry> entries;
        while (true)
        {
            const auto stepRes = stmtRes->step();
            if (!stepRes)
            {
                return std::unexpected(sqlite::makeStorageError<SettingsStoreError>(stepRes.error()));
            }
            if (!*stepRes)
            {
                break;
            }
            entries.emplace_back(stmtRes->getText(0), stmtRes->getText(1));
        }
        return entries;
    }

    std::expected<bool, SettingsStoreError>
    SqliteSettingsStore::remove(const std::string_view key)
    {
        return sqlite::deleteRowById<SettingsStoreError>(
            conn_, "DELETE FROM app_settings WHERE key = ?;", key, sqlite::makeStorageError<SettingsStoreError>);
    }
} // namespace gf::infra::persistence::settings
