#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"
#include "core/modules/plugins/ports/external_process_runner.hpp"
#include "core/modules/plugins/ports/plugin_catalog_provider.hpp"
#include "core/modules/plugins/ports/script_runtime_resolver.hpp"
#include "core/modules/settings/ports/settings_store.hpp"

#include <expected>
#include <optional>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Central domain service for plugin discovery, origin policy enforcement, binary resolution,
    /// and persistent configuration.
    ///
    /// Security policy (v1): only `PluginOrigin::Official` plugins are permitted. Third-party plugins
    /// are rejected with `PluginErrorCode::ThirdPartyPluginsDisabled` until a dedicated trust/sandbox
    /// policy is introduced in a future version.
    class PluginManagerService
    {
    public:
        PluginManagerService(const ports::IPluginCatalogProvider& catalog,
                             settings::ports::ISettingsStore& settingsStore,
                             const ports::IExternalProcessRunner& processRunner,
                             bo::PlatformTarget platformTarget = bo::currentPlatformTarget(),
                             const ports::IScriptRuntimeResolver* runtimeResolver = nullptr) noexcept;

        /// Option holding the user's interpreter for script plugins (`plugins.<id>.opt.interpreter_path`).
        static constexpr std::string_view kInterpreterPathOption = "interpreter_path";

        /// How to launch a ready plugin: directly, or through its interpreter for a script plugin.
        [[nodiscard]] static bo::PluginLaunchSpec launchSpecFor(const bo::PluginState& state);

        [[nodiscard]] bo::PlatformTarget platformTarget() const noexcept { return platformTarget_; }

        /// Lists all allowed (official) plugins with their resolved installation/binary state.
        [[nodiscard]] std::expected<std::vector<bo::PluginState>, bo::PluginError> listPlugins() const;

        /// Resolves a single plugin by id. Returns ThirdPartyPluginsDisabled if the descriptor is not Official.
        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        getPluginState(std::string_view pluginId) const;

        /// Finds the first enabled and ready plugin implementing `capability`.
        [[nodiscard]] std::expected<std::optional<bo::PluginState>, bo::PluginError>
        resolveActiveProvider(bo::PluginCapability capability) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        setEnabled(std::string_view pluginId, bool enabled) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        setBinaryMode(std::string_view pluginId, bo::BinaryResolutionMode mode) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        setCustomBinaryPath(std::string_view pluginId, std::string_view utf8Path) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        recordManagedInstall(std::string_view pluginId,
                             std::string_view version,
                             const std::filesystem::path& binaryPath,
                             bool enableIfDisabled = true) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        clearManagedInstall(std::string_view pluginId) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        setPluginOption(std::string_view pluginId,
                        std::string_view optionName,
                        std::string_view value) const;

    private:
        [[nodiscard]] std::expected<bo::PluginDescriptor, bo::PluginError>
        requireAllowedDescriptor(std::string_view pluginId) const;

        [[nodiscard]] std::expected<bo::PluginState, bo::PluginError>
        buildState(const bo::PluginDescriptor& descriptor) const;

        [[nodiscard]] static bool isExistingRegularFile(const std::filesystem::path& path) noexcept;

        void resolveRuntime(bo::PluginState& state) const;

        const ports::IPluginCatalogProvider& catalog_;
        settings::ports::ISettingsStore& settingsStore_;
        const ports::IExternalProcessRunner& processRunner_;
        bo::PlatformTarget platformTarget_;
        const ports::IScriptRuntimeResolver* runtimeResolver_;
    };
} // namespace gf::plugins::bl
