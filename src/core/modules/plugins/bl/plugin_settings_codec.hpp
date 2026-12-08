#pragma once

#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"
#include "core/modules/settings/ports/settings_store.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    namespace option_keys
    {
        inline constexpr std::string_view kTokeiExcludePatterns = "exclude_patterns";
        inline constexpr std::string_view kTokeiIncludeHidden = "include_hidden";
        inline constexpr std::string_view kTokeiSortBy = "sort_by";
    } // namespace option_keys

    /// Encodes and decodes per-plugin configuration in `app_settings` under `plugins.<pluginId>.*`.
    class PluginSettingsCodec
    {
    public:
        [[nodiscard]] static std::string makeKey(std::string_view pluginId, std::string_view field);
        [[nodiscard]] static std::string makeOptionKey(std::string_view pluginId, std::string_view optionName);

        [[nodiscard]] static bool isValidIdentifier(std::string_view id) noexcept;

        [[nodiscard]] static std::expected<bo::PluginUserConfig, bo::PluginError>
        loadConfig(settings::ports::ISettingsStore& store,
                   std::string_view pluginId,
                   bo::BinaryResolutionMode defaultBinaryMode);

        [[nodiscard]] static std::expected<void, bo::PluginError>
        saveEnabled(settings::ports::ISettingsStore& store, std::string_view pluginId, bool enabled);

        [[nodiscard]] static std::expected<void, bo::PluginError>
        saveBinaryMode(settings::ports::ISettingsStore& store,
                       std::string_view pluginId,
                       bo::BinaryResolutionMode mode);

        [[nodiscard]] static std::expected<void, bo::PluginError>
        saveCustomBinaryPath(settings::ports::ISettingsStore& store,
                             std::string_view pluginId,
                             std::string_view utf8Path);

        [[nodiscard]] static std::expected<void, bo::PluginError>
        saveManagedInstall(settings::ports::ISettingsStore& store,
                           std::string_view pluginId,
                           std::string_view version,
                           std::string_view utf8BinaryPath);

        [[nodiscard]] static std::expected<void, bo::PluginError>
        clearManagedInstall(settings::ports::ISettingsStore& store, std::string_view pluginId);

        [[nodiscard]] static std::expected<void, bo::PluginError>
        saveOption(settings::ports::ISettingsStore& store,
                   std::string_view pluginId,
                   std::string_view optionName,
                   std::string_view value);

        [[nodiscard]] static std::vector<std::string> parseExcludePatterns(std::string_view rawList);
        [[nodiscard]] static std::string formatExcludePatterns(const std::vector<std::string>& patterns);
        [[nodiscard]] static bo::CodeStatsOptions extractCodeStatsOptions(const bo::PluginUserConfig& config);
    };
} // namespace gf::plugins::bl
