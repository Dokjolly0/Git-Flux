#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::plugins::ports
{
    enum class PluginInstallStage
    {
        Downloading,
        VerifyingChecksum,
        Extracting,
        Finalizing
    };

    struct PluginInstallProgress
    {
        PluginInstallStage stage = PluginInstallStage::Downloading;
        std::uint64_t bytesReceived = 0;
        std::uint64_t bytesTotal = 0;
    };

    struct PluginInstallResult
    {
        std::string version;
        std::filesystem::path installedBinaryPath;
    };

    using PluginInstallProgressCallback = std::function<void(const PluginInstallProgress&)>;

    /// Acquires and removes managed plugin binaries.
    /// In v1 implemented by PluginPrebuiltInstaller (HTTPS allowlist + SHA-256 verification);
    /// future source-build or WASM installers can implement this same port.
    class IPluginInstaller
    {
    public:
        virtual ~IPluginInstaller() = default;

        [[nodiscard]] virtual std::expected<PluginInstallResult, bo::PluginError>
        installPrebuilt(const bo::PluginDescriptor& descriptor,
                        const bo::PluginReleaseAsset& asset,
                        PluginInstallProgressCallback onProgress = {},
                        std::stop_token stopToken = {}) = 0;

        [[nodiscard]] virtual std::expected<void, bo::PluginError>
        uninstallManaged(std::string_view pluginId) = 0;
    };
} // namespace gf::plugins::ports
