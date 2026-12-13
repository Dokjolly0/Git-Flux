#pragma once

#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::plugins::ports
{
    /// Capability port for history analysis and rewriting plugins (implemented by GitFilterRepoAdapter).
    /// Providers only run the tool: safety (preflight, backup, lock, rollback) belongs to HistoryRewriteService.
    class IHistoryRewriterProvider
    {
    public:
        virtual ~IHistoryRewriterProvider() = default;

        [[nodiscard]] virtual std::string_view pluginId() const noexcept = 0;

        [[nodiscard]] virtual std::expected<std::string, bo::PluginError>
        detectVersion(const bo::PluginLaunchSpec& launch,
                      const bo::FilterRepoEnvironment& environment,
                      std::stop_token stopToken = {}) const = 0;

        /// Read-only analysis of the whole history of `repositoryPath`.
        [[nodiscard]] virtual std::expected<bo::RepoAnalysisReport, bo::PluginError>
        analyze(const bo::PluginLaunchSpec& launch,
                const std::filesystem::path& repositoryPath,
                const bo::FilterRepoEnvironment& environment,
                std::stop_token stopToken = {},
                bo::HistoryRewriteProgressCallback onProgress = {}) const = 0;
    };
} // namespace gf::plugins::ports
