#pragma once

#include "core/modules/plugins/ports/external_process_runner.hpp"
#include "core/modules/plugins/ports/history_rewriter_provider.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::plugins::bl
{
    /// Adapter invoking `git-filter-repo` (v2.47+), a Python 3 script run through its interpreter.
    /// Never passes `--*-callback` options (they execute arbitrary Python code) nor anything that reads stdin.
    class GitFilterRepoAdapter final : public ports::IHistoryRewriterProvider
    {
    public:
        explicit GitFilterRepoAdapter(ports::IExternalProcessRunner& processRunner) noexcept;

        [[nodiscard]] std::string_view pluginId() const noexcept override { return bo::kGitFilterRepoPluginId; }

        [[nodiscard]] std::expected<std::string, bo::PluginError>
        detectVersion(const bo::PluginLaunchSpec& launch,
                      const bo::FilterRepoEnvironment& environment,
                      std::stop_token stopToken = {}) const override;

        [[nodiscard]] std::expected<bo::RepoAnalysisReport, bo::PluginError>
        analyze(const bo::PluginLaunchSpec& launch,
                const std::filesystem::path& repositoryPath,
                const bo::FilterRepoEnvironment& environment,
                std::stop_token stopToken = {},
                bo::HistoryRewriteProgressCallback onProgress = {}) const override;

        [[nodiscard]] std::expected<bo::RewriteRunResult, bo::PluginError>
        rewrite(const bo::PluginLaunchSpec& launch,
                const std::filesystem::path& repositoryPath,
                const bo::RewritePlan& plan,
                const bo::FilterRepoEnvironment& environment,
                std::stop_token stopToken = {},
                bo::HistoryRewriteProgressCallback onProgress = {}) const override;

        [[nodiscard]] static std::vector<std::string> buildAnalyzeArguments(const std::filesystem::path& reportDir);

        /// Counts from `.git/filter-repo/commit-map` and `ref-map` ("old new [ref]" with a header line).
        [[nodiscard]] static bo::RewriteRunResult parseRunMetadata(std::string_view commitMap, std::string_view refMap);

        /// Child environment: git's directory first in PATH, untranslated (parsable) messages, UTF-8 I/O,
        /// no terminal prompts.
        [[nodiscard]] static std::vector<std::pair<std::string, std::string>>
        buildEnvironment(const bo::FilterRepoEnvironment& environment);

        /// Last carriage-return segment of a progress line, without ANSI sequences or control characters.
        [[nodiscard]] static std::string sanitizeProgressLine(std::string_view rawLine);

    private:
        [[nodiscard]] ports::ExternalProcessRequest
        makeRequest(const bo::PluginLaunchSpec& launch,
                    std::vector<std::string> arguments,
                    const std::filesystem::path& workingDirectory,
                    const bo::FilterRepoEnvironment& environment,
                    const bo::HistoryRewriteProgressCallback& onProgress) const;

        ports::IExternalProcessRunner& processRunner_;
    };
} // namespace gf::plugins::bl
