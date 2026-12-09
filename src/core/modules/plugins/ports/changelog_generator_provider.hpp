#pragma once

#include "core/modules/plugins/bo/changelog.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::plugins::ports
{
    /// Capability port for changelog generation plugins (implemented by GitCliffAdapter).
    class IChangelogGeneratorProvider
    {
    public:
        virtual ~IChangelogGeneratorProvider() = default;

        [[nodiscard]] virtual std::string_view pluginId() const noexcept = 0;

        [[nodiscard]] virtual std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const = 0;

        [[nodiscard]] virtual std::expected<bo::ChangelogReport, bo::PluginError>
        generateChangelog(const std::filesystem::path& binaryPath,
                          const std::filesystem::path& repositoryPath,
                          const bo::ChangelogOptions& options,
                          std::stop_token stopToken = {}) const = 0;
    };
} // namespace gf::plugins::ports
