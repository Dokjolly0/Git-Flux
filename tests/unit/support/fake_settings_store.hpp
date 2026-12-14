#pragma once

#include "core/modules/settings/ports/settings_store.hpp"

#include <expected>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gf::tests
{
    /// In-memory ISettingsStore for unit tests; `failing` makes every call return a StorageError.
    class FakeSettingsStore final : public gf::settings::ports::ISettingsStore
    {
    public:
        using Err = gf::settings::ports::SettingsStoreError;

        std::map<std::string, std::string, std::less<>> data;
        bool failing = false;
        std::string failKey; // setMany fails (and stores nothing) when it contains this key

        std::expected<std::optional<std::string>, Err> get(const std::string_view key) override
        {
            if (failing) return std::unexpected(Err{.message = "boom"});
            const auto it = data.find(key);
            if (it == data.end()) return std::optional<std::string>{};
            return std::optional<std::string>{it->second};
        }

        std::expected<void, Err> set(const std::string_view key, const std::string_view value) override
        {
            if (failing) return std::unexpected(Err{.message = "boom"});
            data[std::string(key)] = std::string(value);
            return {};
        }

        std::expected<void, Err> setMany(const std::span<const gf::settings::ports::SettingEntry> entries) override
        {
            if (failing) return std::unexpected(Err{.message = "boom"});
            for (const auto& entry : entries)
                if (!failKey.empty() && entry.first == failKey) return std::unexpected(Err{.message = "boom"});
            for (const auto& [key, value] : entries) data[key] = value;
            return {};
        }

        std::expected<std::vector<gf::settings::ports::SettingEntry>, Err> getAll() override
        {
            if (failing) return std::unexpected(Err{.message = "boom"});
            return std::vector<gf::settings::ports::SettingEntry>(data.begin(), data.end());
        }

        std::expected<bool, Err> remove(const std::string_view key) override
        {
            if (failing) return std::unexpected(Err{.message = "boom"});
            const auto it = data.find(key);
            if (it == data.end()) return false;
            data.erase(it);
            return true;
        }
    };
} // namespace gf::tests
