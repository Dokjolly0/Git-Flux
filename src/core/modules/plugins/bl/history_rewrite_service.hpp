#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/ports/history_rewriter_provider.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Application service for history analysis and rewriting through the enabled HistoryRewriter plugin.
    class HistoryRewriteService
    {
    public:
        HistoryRewriteService(const PluginManagerService& pluginManager,
                              std::vector<const ports::IHistoryRewriterProvider*> providers,
                              std::filesystem::path gitExecutableDirectory = {});

        [[nodiscard]] std::expected<bool, bo::PluginError> isAvailable() const;

        /// Read-only analysis of the whole history (sizes by path, directory, extension and blob).
        [[nodiscard]] std::expected<bo::RepoAnalysisReport, bo::PluginError>
        analyze(const std::filesystem::path& repositoryPath,
                std::stop_token stopToken = {},
                bo::HistoryRewriteProgressCallback onProgress = {}) const;

        [[nodiscard]] static std::string formatAnalysisAsMarkdown(const bo::RepoAnalysisReport& report,
                                                                  std::string_view repositoryDisplayName = {},
                                                                  std::size_t maxRows = 20);

        /// "1.5 MiB", "820 B" (binary units).
        [[nodiscard]] static std::string formatBytes(std::uint64_t bytes);

    protected:
        struct ActiveProvider
        {
            const ports::IHistoryRewriterProvider* provider = nullptr;
            bo::PluginState state;
            bo::PluginLaunchSpec launch;
        };

        [[nodiscard]] std::expected<ActiveProvider, bo::PluginError> requireProvider() const;
        [[nodiscard]] bo::FilterRepoEnvironment environment(std::chrono::seconds timeout) const;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::IHistoryRewriterProvider*> providers_;
        std::filesystem::path gitExecutableDirectory_;
    };
} // namespace gf::plugins::bl
