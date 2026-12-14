#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/ports/code_stats_provider.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Application service coordinating repository code statistics across enabled CodeStats providers.
    class CodeStatsService
    {
    public:
        CodeStatsService(const PluginManagerService& pluginManager,
                         std::vector<const ports::ICodeStatsProvider*> providers);

        /// Returns true if a CodeStats plugin is currently enabled and its binary is ready.
        [[nodiscard]] std::expected<bool, bo::PluginError> isAvailable() const;

        /// Analyzes `repositoryPath` using the active CodeStats plugin.
        /// If `overrideOptions` is empty, options are loaded from the plugin's persisted configuration:
        /// the global options plus the settings stored for `repositoryPath`.
        [[nodiscard]] std::expected<bo::CodeStatsReport, bo::PluginError>
        analyzeRepository(const std::filesystem::path& repositoryPath,
                          const std::optional<bo::CodeStatsOptions>& overrideOptions = std::nullopt,
                          std::stop_token stopToken = {}) const;

        /// The global options of the code statistics plugin (defaults when it cannot be read).
        [[nodiscard]] bo::CodeStatsOptions loadGlobalOptions() const;

        /// The global options merged with the settings stored for `repositoryPath`.
        [[nodiscard]] bo::CodeStatsOptions loadOptionsFor(const std::filesystem::path& repositoryPath) const;

        /// The settings stored for `repositoryPath` (defaults when none).
        [[nodiscard]] bo::RepositoryCodeStatsSettings
        loadRepositorySettings(const std::filesystem::path& repositoryPath) const;

        /// Stores the settings of `repositoryPath`; default settings remove its entry.
        [[nodiscard]] std::expected<void, bo::PluginError>
        saveRepositorySettings(const std::filesystem::path& repositoryPath,
                               const bo::RepositoryCodeStatsSettings& settings) const;

        /// Exclusion groups offered with one click (build output, dependencies, generated files, lockfiles).
        [[nodiscard]] static const std::vector<bo::CodeStatsExclusionPreset>& builtInExclusionPresets();

        /// Formats a report as a clean Markdown table for clipboard copy/export.
        [[nodiscard]] static std::string formatReportAsMarkdown(const bo::CodeStatsReport& report,
                                                                std::string_view repositoryDisplayName = {});

        /// One row per language plus a Total row (RFC 4180 quoting).
        [[nodiscard]] static std::string formatReportAsCsv(const bo::CodeStatsReport& report);

        /// The totals, the languages, the exclusions and, when `withFiles`, every file of the report.
        [[nodiscard]] static std::string formatReportAsJson(const bo::CodeStatsReport& report,
                                                            std::string_view repositoryDisplayName = {},
                                                            bool withFiles = false);

    private:
        [[nodiscard]] const ports::ICodeStatsProvider* findProvider(std::string_view pluginId) const noexcept;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::ICodeStatsProvider*> providers_;
    };
} // namespace gf::plugins::bl
