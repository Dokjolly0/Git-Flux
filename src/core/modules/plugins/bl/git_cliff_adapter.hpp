#pragma once

#include "core/modules/plugins/ports/changelog_generator_provider.hpp"
#include "core/modules/plugins/ports/external_process_runner.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Adapter invoking `git-cliff` to generate Markdown changelogs from repository commit history.
    class GitCliffAdapter final : public ports::IChangelogGeneratorProvider
    {
    public:
        explicit GitCliffAdapter(ports::IExternalProcessRunner& processRunner) noexcept;

        [[nodiscard]] std::string_view pluginId() const noexcept override { return bo::kGitCliffPluginId; }

        [[nodiscard]] std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const override;

        [[nodiscard]] std::expected<bo::ChangelogReport, bo::PluginError>
        generateChangelog(const std::filesystem::path& binaryPath,
                          const std::filesystem::path& repositoryPath,
                          const bo::ChangelogOptions& options,
                          std::stop_token stopToken = {}) const override;

        [[nodiscard]] static std::expected<std::vector<std::string>, bo::PluginError>
        buildArguments(const std::filesystem::path& repositoryPath, const bo::ChangelogOptions& options);

        [[nodiscard]] static std::string parseVersionOutput(std::string_view stdOut);

    private:
        ports::IExternalProcessRunner& processRunner_;
    };
} // namespace gf::plugins::bl
