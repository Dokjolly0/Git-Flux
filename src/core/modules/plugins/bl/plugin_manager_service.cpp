#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <system_error>

namespace gf::plugins::bl
{
    PluginManagerService::PluginManagerService(const ports::IPluginCatalogProvider& catalog,
                                               settings::ports::ISettingsStore& settingsStore,
                                               const ports::IExternalProcessRunner& processRunner,
                                               const bo::PlatformTarget platformTarget) noexcept
        : catalog_(catalog)
        , settingsStore_(settingsStore)
        , processRunner_(processRunner)
        , platformTarget_(platformTarget)
    {
    }

    bool PluginManagerService::isExistingRegularFile(const std::filesystem::path& path) noexcept
    {
        if (path.empty() || !path.is_absolute())
        {
            return false;
        }
        std::error_code ec;
        const auto st = std::filesystem::status(path, ec);
        return !ec && std::filesystem::is_regular_file(st);
    }

    std::expected<bo::PluginDescriptor, bo::PluginError>
    PluginManagerService::requireAllowedDescriptor(const std::string_view pluginId) const
    {
        auto desc = catalog_.findPlugin(pluginId);
        if (!desc)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::NotFound,
                .message = "Plugin not found: " + std::string(pluginId)
            });
        }
        if (desc->origin != bo::PluginOrigin::Official)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ThirdPartyPluginsDisabled,
                .message = "Third-party plugins are not enabled in this version of GitFlux."
            });
        }
        return *desc;
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::buildState(const bo::PluginDescriptor& descriptor) const
    {
        const bool hasPrebuilt = descriptor.findAssetFor(platformTarget_).has_value();
        const bo::BinaryResolutionMode defaultMode =
            hasPrebuilt ? bo::BinaryResolutionMode::Managed : bo::BinaryResolutionMode::SystemPath;

        auto configRes = PluginSettingsCodec::loadConfig(settingsStore_, descriptor.id, defaultMode);
        if (!configRes)
        {
            return std::unexpected(configRes.error());
        }

        bo::PluginState state;
        state.descriptor = descriptor;
        state.config = std::move(*configRes);
        state.hasPrebuiltForCurrentPlatform = hasPrebuilt;

        if (!descriptor.executableBaseName.empty())
        {
            if (auto found = processRunner_.findExecutableInPath(descriptor.executableBaseName))
            {
                state.detectedSystemPath = std::move(*found);
            }
        }

        switch (state.config.binaryMode)
        {
        case bo::BinaryResolutionMode::Managed:
        {
            if (!state.config.managedBinaryPath.empty())
            {
                const auto managedPath = core::utf8ToPath(state.config.managedBinaryPath);
                if (isExistingRegularFile(managedPath))
                {
                    state.resolvedBinaryPath = managedPath;
                    state.detectedVersion = state.config.managedVersion;
                    state.status = bo::PluginInstallStatus::InstalledManaged;
                }
                else
                {
                    state.status = bo::PluginInstallStatus::MissingBinary;
                    state.lastError = "Managed plugin binary is missing on disk. Reinstall the plugin.";
                }
            }
            else
            {
                state.status = bo::PluginInstallStatus::NotInstalled;
            }
            break;
        }
        case bo::BinaryResolutionMode::SystemPath:
        {
            if (!state.detectedSystemPath.empty() && isExistingRegularFile(state.detectedSystemPath))
            {
                state.resolvedBinaryPath = state.detectedSystemPath;
                state.status = bo::PluginInstallStatus::DetectedInSystem;
            }
            else
            {
                state.status = bo::PluginInstallStatus::MissingBinary;
                state.lastError = "Executable '" + descriptor.executableBaseName + "' was not found in system PATH.";
            }
            break;
        }
        case bo::BinaryResolutionMode::CustomPath:
        {
            const std::string_view trimmed = core::trim(state.config.customBinaryPath);
            if (trimmed.empty())
            {
                state.status = bo::PluginInstallStatus::MissingBinary;
                state.lastError = "No custom executable path is configured.";
            }
            else
            {
                const auto customPath = core::utf8ToPath(trimmed);
                if (isExistingRegularFile(customPath))
                {
                    state.resolvedBinaryPath = customPath;
                    state.status = bo::PluginInstallStatus::CustomConfigured;
                }
                else
                {
                    state.status = bo::PluginInstallStatus::MissingBinary;
                    state.lastError = "Configured custom executable path does not exist or is not a regular file.";
                }
            }
            break;
        }
        }

        return state;
    }

    std::expected<std::vector<bo::PluginState>, bo::PluginError> PluginManagerService::listPlugins() const
    {
        std::vector<bo::PluginState> states;
        const auto all = catalog_.listPlugins();
        states.reserve(all.size());

        for (const auto& descriptor : all)
        {
            // v1 policy gate: expose only official plugins.
            if (descriptor.origin != bo::PluginOrigin::Official)
            {
                continue;
            }
            auto state = buildState(descriptor);
            if (!state)
            {
                return std::unexpected(state.error());
            }
            states.push_back(std::move(*state));
        }
        return states;
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::getPluginState(const std::string_view pluginId) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());
        return buildState(*desc);
    }

    std::expected<std::optional<bo::PluginState>, bo::PluginError>
    PluginManagerService::resolveActiveProvider(const bo::PluginCapability capability) const
    {
        auto all = listPlugins();
        if (!all) return std::unexpected(all.error());

        for (auto& state : *all)
        {
            if (state.descriptor.capability == capability && state.config.enabled && state.isReady())
            {
                return std::optional<bo::PluginState>{std::move(state)};
            }
        }
        return std::optional<bo::PluginState>{};
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::setEnabled(const std::string_view pluginId, const bool enabled) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());

        if (auto saved = PluginSettingsCodec::saveEnabled(settingsStore_, desc->id, enabled); !saved)
        {
            return std::unexpected(saved.error());
        }
        return buildState(*desc);
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::setBinaryMode(const std::string_view pluginId, const bo::BinaryResolutionMode mode) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());

        if (auto saved = PluginSettingsCodec::saveBinaryMode(settingsStore_, desc->id, mode); !saved)
        {
            return std::unexpected(saved.error());
        }
        return buildState(*desc);
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::setCustomBinaryPath(const std::string_view pluginId, const std::string_view utf8Path) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());

        const std::string_view trimmed = core::trim(utf8Path);
        if (!trimmed.empty())
        {
            if (trimmed.find('\0') != std::string_view::npos)
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::InvalidCustomPath,
                    .message = "Custom executable path contains invalid characters."
                });
            }
            const auto candidate = core::utf8ToPath(trimmed);
            if (!candidate.is_absolute())
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::InvalidCustomPath,
                    .message = "Custom executable path must be an absolute path."
                });
            }
        }

        if (auto saved = PluginSettingsCodec::saveCustomBinaryPath(settingsStore_, desc->id, trimmed); !saved)
        {
            return std::unexpected(saved.error());
        }
        return buildState(*desc);
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::recordManagedInstall(const std::string_view pluginId,
                                               const std::string_view version,
                                               const std::filesystem::path& binaryPath,
                                               const bool enableIfDisabled) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());

        if (!isExistingRegularFile(binaryPath))
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::BinaryNotFound,
                .message = "Installed plugin binary does not exist as a regular file."
            });
        }

        if (auto saved = PluginSettingsCodec::saveManagedInstall(
                settingsStore_, desc->id, version, core::pathToUtf8(binaryPath));
            !saved)
        {
            return std::unexpected(saved.error());
        }
        if (auto modeRes = PluginSettingsCodec::saveBinaryMode(settingsStore_, desc->id, bo::BinaryResolutionMode::Managed);
            !modeRes)
        {
            return std::unexpected(modeRes.error());
        }
        if (enableIfDisabled)
        {
            if (auto enRes = PluginSettingsCodec::saveEnabled(settingsStore_, desc->id, true); !enRes)
            {
                return std::unexpected(enRes.error());
            }
        }
        return buildState(*desc);
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::clearManagedInstall(const std::string_view pluginId) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());

        if (auto cleared = PluginSettingsCodec::clearManagedInstall(settingsStore_, desc->id); !cleared)
        {
            return std::unexpected(cleared.error());
        }

        auto state = buildState(*desc);
        if (!state) return state;

        // If the plugin was in Managed mode and has no binary left, disable it so the toolbar stays clean.
        if (state->config.binaryMode == bo::BinaryResolutionMode::Managed && state->config.enabled)
        {
            if (auto disabled = PluginSettingsCodec::saveEnabled(settingsStore_, desc->id, false); !disabled)
            {
                return std::unexpected(disabled.error());
            }
            return buildState(*desc);
        }
        return state;
    }

    std::expected<bo::PluginState, bo::PluginError>
    PluginManagerService::setPluginOption(const std::string_view pluginId,
                                          const std::string_view optionName,
                                          const std::string_view value) const
    {
        auto desc = requireAllowedDescriptor(pluginId);
        if (!desc) return std::unexpected(desc.error());

        if (auto saved = PluginSettingsCodec::saveOption(settingsStore_, desc->id, optionName, value); !saved)
        {
            return std::unexpected(saved.error());
        }
        return buildState(*desc);
    }
} // namespace gf::plugins::bl
