#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/secret_scan.hpp"
#include "core/modules/plugins/ports/secret_scanner_provider.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Application service coordinating secret scans across enabled SecretScanner providers.
    class SecretScanService
    {
    public:
        SecretScanService(const PluginManagerService& pluginManager,
                          std::vector<const ports::ISecretScannerProvider*> providers);

        [[nodiscard]] std::expected<bool, bo::PluginError> isAvailable() const;

        [[nodiscard]] std::expected<bo::SecretScanReport, bo::PluginError>
        scanRepository(const std::filesystem::path& repositoryPath,
                       const std::optional<bo::SecretScanOptions>& overrideOptions = std::nullopt,
                       std::stop_token stopToken = {},
                       bo::SecretScanProgressCallback onProgress = {}) const;

        [[nodiscard]] static std::string formatReportAsMarkdown(const bo::SecretScanReport& report,
                                                                std::string_view repositoryDisplayName = {});

    private:
        [[nodiscard]] const ports::ISecretScannerProvider* findProvider(std::string_view pluginId) const noexcept;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::ISecretScannerProvider*> providers_;
    };
} // namespace gf::plugins::bl
