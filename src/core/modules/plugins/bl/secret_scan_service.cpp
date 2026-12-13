#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"

#include <sstream>

namespace gf::plugins::bl
{
    SecretScanService::SecretScanService(const PluginManagerService& pluginManager,
                                         std::vector<const ports::ISecretScannerProvider*> providers)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
    {
    }

    const ports::ISecretScannerProvider* SecretScanService::findProvider(const std::string_view pluginId) const noexcept
    {
        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == pluginId) return provider;
        }
        return nullptr;
    }

    std::expected<bool, bo::PluginError> SecretScanService::isAvailable() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::SecretScanner);
        if (!active) return std::unexpected(active.error());
        if (!active->has_value()) return false;
        return findProvider((*active)->descriptor.id) != nullptr;
    }

    std::expected<bo::SecretScanReport, bo::PluginError>
    SecretScanService::scanRepository(const std::filesystem::path& repositoryPath,
                                      const std::optional<bo::SecretScanOptions>& overrideOptions,
                                      const std::stop_token stopToken,
                                      bo::SecretScanProgressCallback onProgress) const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::SecretScanner);
        if (!active) return std::unexpected(active.error());

        if (!active->has_value())
        {
            auto all = pluginManager_.listPlugins();
            if (all)
            {
                for (const auto& state : *all)
                {
                    if (state.descriptor.capability == bo::PluginCapability::SecretScanner && state.config.enabled
                        && !state.isReady())
                    {
                        return std::unexpected(bo::PluginError{
                            .code = bo::PluginErrorCode::BinaryNotFound,
                            .message = state.lastError.empty()
                                           ? "Secret scanner plugin binary is not available."
                                           : state.lastError
                        });
                    }
                }
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::PluginDisabled,
                .message = "No secret scanner plugin is currently enabled."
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

        const bo::SecretScanOptions options =
            overrideOptions.value_or(PluginSettingsCodec::extractSecretScanOptions(pluginState.config));

        auto report = provider->scanRepository(
            pluginState.resolvedBinaryPath, repositoryPath, options, stopToken, std::move(onProgress));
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

    std::string SecretScanService::formatReportAsMarkdown(const bo::SecretScanReport& report,
                                                          const std::string_view repositoryDisplayName)
    {
        std::ostringstream oss;
        if (!repositoryDisplayName.empty())
        {
            oss << "### Secret Scan Report — " << repositoryDisplayName << "\n\n";
        }
        else
        {
            oss << "### Secret Scan Report\n\n";
        }

        if (report.findings.empty())
        {
            oss << "No secrets detected.\n";
            return oss.str();
        }

        oss << "| Rule | File | Line | Preview | Commit |\n";
        oss << "| :--- | :--- | ---: | :--- | :--- |\n";
        for (const auto& f : report.findings)
        {
            const std::string shortCommit = f.commit.size() > 8 ? f.commit.substr(0, 8) : f.commit;
            oss << "| `" << f.ruleId << "` | `" << f.file << "` | " << f.startLine
                << " | `" << f.secretPreview << "` | "
                << (shortCommit.empty() ? "-" : ("`" + shortCommit + "`")) << " |\n";
        }
        return oss.str();
    }
} // namespace gf::plugins::bl
