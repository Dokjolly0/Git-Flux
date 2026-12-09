#include "core/modules/plugins/bl/changelog_service.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/shared/repo_path_safety.hpp"

#include <fstream>

namespace gf::plugins::bl
{
    ChangelogService::ChangelogService(const PluginManagerService& pluginManager,
                                       std::vector<const ports::IChangelogGeneratorProvider*> providers)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
    {
    }

    const ports::IChangelogGeneratorProvider*
    ChangelogService::findProvider(const std::string_view pluginId) const noexcept
    {
        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == pluginId) return provider;
        }
        return nullptr;
    }

    std::expected<bool, bo::PluginError> ChangelogService::isAvailable() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::ChangelogGenerator);
        if (!active) return std::unexpected(active.error());
        if (!active->has_value()) return false;
        return findProvider((*active)->descriptor.id) != nullptr;
    }

    std::expected<bo::ChangelogReport, bo::PluginError>
    ChangelogService::generateChangelog(const std::filesystem::path& repositoryPath,
                                        const std::optional<bo::ChangelogOptions>& overrideOptions,
                                        const std::stop_token stopToken) const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::ChangelogGenerator);
        if (!active) return std::unexpected(active.error());

        if (!active->has_value())
        {
            auto all = pluginManager_.listPlugins();
            if (all)
            {
                for (const auto& state : *all)
                {
                    if (state.descriptor.capability == bo::PluginCapability::ChangelogGenerator && state.config.enabled
                        && !state.isReady())
                    {
                        return std::unexpected(bo::PluginError{
                            .code = bo::PluginErrorCode::BinaryNotFound,
                            .message = state.lastError.empty()
                                           ? "Changelog generator plugin binary is not available."
                                           : state.lastError
                        });
                    }
                }
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::PluginDisabled,
                .message = "No changelog generator plugin is currently enabled."
            });
        }

        const bo::PluginState& pluginState = **active;
        const auto* provider = findProvider(pluginState.descriptor.id);
        if (provider == nullptr)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::NotFound,
                .message = "No provider adapter registered for plugin: " + pluginState.descriptor.id
            });
        }

        const bo::ChangelogOptions options =
            overrideOptions.value_or(PluginSettingsCodec::extractChangelogOptions(pluginState.config));

        auto report = provider->generateChangelog(pluginState.resolvedBinaryPath, repositoryPath, options, stopToken);
        if (!report) return report;

        if (!pluginState.detectedVersion.empty())
        {
            report->providerVersion = pluginState.detectedVersion;
        }
        else if (!stopToken.stop_requested())
        {
            if (auto detected = provider->detectVersion(pluginState.resolvedBinaryPath, stopToken))
            {
                report->providerVersion = std::move(*detected);
            }
        }
        return report;
    }

    std::expected<std::filesystem::path, bo::PluginError>
    ChangelogService::writeToRepositoryFile(const std::filesystem::path& repositoryPath,
                                            const std::string_view relativeFileName,
                                            const std::string_view markdown)
    {
        const auto safeTarget = core::resolvePathInsideRepo(
            repositoryPath, relativeFileName, core::RepoSymlinkPolicy::RejectAll);
        if (!safeTarget)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Refused unsafe changelog output path outside repository or through symlink."
            });
        }

        std::ofstream ofs(*safeTarget, std::ios::binary | std::ios::trunc);
        if (!ofs)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = "Unable to open changelog destination file for writing."
            });
        }
        ofs.write(markdown.data(), static_cast<std::streamsize>(markdown.size()));
        if (!ofs.good())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = "Failed while writing changelog content to disk."
            });
        }
        return *safeTarget;
    }
} // namespace gf::plugins::bl
