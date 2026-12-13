#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"
#include "core/modules/plugins/bo/secret_scan.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::plugins::ports
{
    /// Capability port for secret/credential scanner plugins (implemented by GitleaksSecretScannerAdapter).
    class ISecretScannerProvider
    {
    public:
        virtual ~ISecretScannerProvider() = default;

        [[nodiscard]] virtual std::string_view pluginId() const noexcept = 0;

        [[nodiscard]] virtual std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const = 0;

        [[nodiscard]] virtual std::expected<bo::SecretScanReport, bo::PluginError>
        scanRepository(const std::filesystem::path& binaryPath,
                       const std::filesystem::path& repositoryPath,
                       const bo::SecretScanOptions& options,
                       std::stop_token stopToken = {},
                       bo::SecretScanProgressCallback onProgress = {}) const = 0;
    };
} // namespace gf::plugins::ports
