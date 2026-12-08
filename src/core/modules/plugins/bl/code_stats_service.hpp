#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/ports/code_stats_provider.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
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
        /// If `overrideOptions` is empty, options are loaded from the plugin's persisted configuration.
        [[nodiscard]] std::expected<bo::CodeStatsReport, bo::PluginError>
        analyzeRepository(const std::filesystem::path& repositoryPath,
                          const std::optional<bo::CodeStatsOptions>& overrideOptions = std::nullopt,
                          std::stop_token stopToken = {}) const;

        /// Formats a report as a clean Markdown table for clipboard copy/export.
        [[nodiscard]] static std::string formatReportAsMarkdown(const bo::CodeStatsReport& report,
                                                                std::string_view repositoryDisplayName = {});

    private:
        [[nodiscard]] const ports::ICodeStatsProvider* findProvider(std::string_view pluginId) const noexcept;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::ICodeStatsProvider*> providers_;
    };
} // namespace gf::plugins::bl
