#pragma once

#include "core/modules/plugins/ports/code_search_provider.hpp"
#include "core/modules/plugins/ports/external_process_runner.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Adapter invoking `rg --json ... -- <query> <repoPath>` through IExternalProcessRunner.
    class RipgrepCodeSearchAdapter final : public ports::ICodeSearchProvider
    {
    public:
        explicit RipgrepCodeSearchAdapter(ports::IExternalProcessRunner& processRunner) noexcept;

        [[nodiscard]] std::string_view pluginId() const noexcept override { return bo::kRipgrepPluginId; }

        [[nodiscard]] std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const override;

        [[nodiscard]] std::expected<bo::CodeSearchReport, bo::PluginError>
        searchRepository(const std::filesystem::path& binaryPath,
                         const bo::CodeSearchTarget& target,
                         const bo::CodeSearchOptions& options,
                         std::stop_token stopToken = {}) const override;

        [[nodiscard]] static std::expected<std::vector<std::string>, bo::PluginError>
        buildArguments(const std::filesystem::path& repositoryPath, const bo::CodeSearchOptions& options);

        [[nodiscard]] static std::string parseVersionOutput(std::string_view stdOut);

    private:
        ports::IExternalProcessRunner& processRunner_;
    };
} // namespace gf::plugins::bl
