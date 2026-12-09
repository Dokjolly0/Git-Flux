#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/changelog.hpp"
#include "core/modules/plugins/ports/changelog_generator_provider.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Application service coordinating changelog generation and safe writing into a repository.
    class ChangelogService
    {
    public:
        ChangelogService(const PluginManagerService& pluginManager,
                         std::vector<const ports::IChangelogGeneratorProvider*> providers);

        [[nodiscard]] std::expected<bool, bo::PluginError> isAvailable() const;

        [[nodiscard]] std::expected<bo::ChangelogReport, bo::PluginError>
        generateChangelog(const std::filesystem::path& repositoryPath,
                          const std::optional<bo::ChangelogOptions>& overrideOptions = std::nullopt,
                          std::stop_token stopToken = {}) const;

        /// Writes `markdown` safely to `relativeFileName` (default `"CHANGELOG.md"`) inside `repositoryPath`,
        /// refusing traversal paths and symlinks/junctions (`RepoSymlinkPolicy::RejectAll`).
        [[nodiscard]] static std::expected<std::filesystem::path, bo::PluginError>
        writeToRepositoryFile(const std::filesystem::path& repositoryPath,
                              std::string_view relativeFileName,
                              std::string_view markdown);

    private:
        [[nodiscard]] const ports::IChangelogGeneratorProvider* findProvider(std::string_view pluginId) const noexcept;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::IChangelogGeneratorProvider*> providers_;
    };
} // namespace gf::plugins::bl
