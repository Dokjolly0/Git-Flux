#pragma once

#include "core/modules/plugins/ports/code_stats_provider.hpp"
#include "core/modules/plugins/ports/external_process_runner.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Adapter invoking the `tokei` CLI (`tokei --output json [--hidden] [--no-ignore | --no-ignore-vcs]
    /// [--exclude <pattern>...] -- .`)
    /// inside the repository through IExternalProcessRunner.
    class TokeiCodeStatsAdapter final : public ports::ICodeStatsProvider
    {
    public:
        explicit TokeiCodeStatsAdapter(ports::IExternalProcessRunner& processRunner) noexcept;

        [[nodiscard]] std::string_view pluginId() const noexcept override { return bo::kTokeiPluginId; }

        [[nodiscard]] std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const override;

        [[nodiscard]] std::expected<bo::CodeStatsReport, bo::PluginError>
        analyzeRepository(const std::filesystem::path& binaryPath,
                          const std::filesystem::path& repositoryPath,
                          const bo::CodeStatsOptions& options,
                          std::stop_token stopToken = {}) const override;

        /// Exposed for unit testing of CLI argument construction and injection safety.
        [[nodiscard]] static std::expected<std::vector<std::string>, bo::PluginError>
        buildArguments(const std::filesystem::path& repositoryPath, const bo::CodeStatsOptions& options);

        /// Global then repository patterns, trimmed, without empty entries or duplicates.
        /// Fails when a pattern holds a control character.
        [[nodiscard]] static std::expected<std::vector<std::string>, bo::PluginError>
        mergedExcludePatterns(const bo::CodeStatsOptions& options);

        /// Parses `tokei --version` stdout (e.g. "tokei 12.1.2 compiled with serialization support: json").
        [[nodiscard]] static std::string parseVersionOutput(std::string_view stdOut);

    private:
        ports::IExternalProcessRunner& processRunner_;
    };
} // namespace gf::plugins::bl
