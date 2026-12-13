#pragma once

#include "core/modules/plugins/bo/changelog.hpp"
#include "core/modules/plugins/bo/code_search.hpp"
#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"
#include "core/modules/plugins/bo/secret_scan.hpp"
#include "core/modules/settings/ports/settings_store.hpp"

#include <expected>
#include <filesystem>
#include <functional>
#include <map>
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
        /// Settings of each repository (JSON, see encodeRepositoryCodeStatsSettings).
        inline constexpr std::string_view kTokeiRepositorySettings = "repository_settings";

        inline constexpr std::string_view kGitleaksDefaultScope = "default_scope";
        inline constexpr std::string_view kGitleaksRedactSecrets = "redact_secrets";

        inline constexpr std::string_view kGitCliffDefaultScope = "default_scope";
        inline constexpr std::string_view kGitCliffStripHeader = "strip_header";

        inline constexpr std::string_view kRipgrepIncludeHidden = "include_hidden";
        inline constexpr std::string_view kRipgrepDefaultGlobs = "default_globs";
        inline constexpr std::string_view kRipgrepMaxResults = "max_results";

        inline constexpr std::string_view kFilterRepoInterpreterPath = "interpreter_path";
        inline constexpr std::string_view kFilterRepoBackupDirectory = "backup_dir";
        inline constexpr std::string_view kFilterRepoKeepBackups = "keep_backups";
        /// User presets of the History Cleanup (JSON, see encodeCleanupPresets).
        inline constexpr std::string_view kFilterRepoCleanupPresets = "cleanup_presets";
    } // namespace option_keys

    /// Code statistics settings by repository, keyed by normalizeRepositoryKey.
    using RepositoryCodeStatsSettingsMap = std::map<std::string, bo::RepositoryCodeStatsSettings, std::less<>>;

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

        /// The key of a repository in RepositoryCodeStatsSettingsMap: its absolute, normalized UTF-8 path with
        /// '/' separators and no trailing '/' (lowercase on Windows, where paths ignore case).
        [[nodiscard]] static std::string normalizeRepositoryKey(const std::filesystem::path& repositoryPath);
        /// `{"<key>":{"exclude":[...],"ignoreFiles":bool,"vcsIgnore":bool}}`; entries with default settings are left out.
        [[nodiscard]] static std::string encodeRepositoryCodeStatsSettings(const RepositoryCodeStatsSettingsMap& map);
        /// Reads encodeRepositoryCodeStatsSettings' output; unknown keys are skipped, empty text is an empty map.
        [[nodiscard]] static std::expected<RepositoryCodeStatsSettingsMap, bo::PluginError>
        decodeRepositoryCodeStatsSettings(std::string_view json);
        /// The settings of `repositoryPath` stored in `config` (defaults when absent or unreadable).
        [[nodiscard]] static bo::RepositoryCodeStatsSettings
        extractRepositoryCodeStatsSettings(const bo::PluginUserConfig& config,
                                           const std::filesystem::path& repositoryPath);

        [[nodiscard]] static bo::SecretScanOptions extractSecretScanOptions(const bo::PluginUserConfig& config);
        [[nodiscard]] static bo::ChangelogOptions extractChangelogOptions(const bo::PluginUserConfig& config);
        [[nodiscard]] static bo::CodeSearchOptions extractCodeSearchOptions(const bo::PluginUserConfig& config);
        [[nodiscard]] static bo::HistoryRewriteOptions extractHistoryRewriteOptions(const bo::PluginUserConfig& config);
    };
} // namespace gf::plugins::bl
