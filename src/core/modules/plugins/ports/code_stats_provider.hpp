#pragma once

#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::plugins::ports
{
    /// Capability port for repository code statistics plugins (implemented by TokeiCodeStatsAdapter;
    /// future plugins such as scc or cloc can implement this interface transparently).
    class ICodeStatsProvider
    {
    public:
        virtual ~ICodeStatsProvider() = default;

        [[nodiscard]] virtual std::string_view pluginId() const noexcept = 0;

        [[nodiscard]] virtual std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const = 0;

        [[nodiscard]] virtual std::expected<bo::CodeStatsReport, bo::PluginError>
        analyzeRepository(const std::filesystem::path& binaryPath,
                          const std::filesystem::path& repositoryPath,
                          const bo::CodeStatsOptions& options,
                          std::stop_token stopToken = {}) const = 0;
    };
} // namespace gf::plugins::ports
