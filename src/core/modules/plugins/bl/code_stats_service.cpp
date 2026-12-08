#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"

#include <cstdio>
#include <sstream>

namespace gf::plugins::bl
{
    CodeStatsService::CodeStatsService(const PluginManagerService& pluginManager,
                                       std::vector<const ports::ICodeStatsProvider*> providers)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
    {
    }

    const ports::ICodeStatsProvider* CodeStatsService::findProvider(const std::string_view pluginId) const noexcept
    {
        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == pluginId)
            {
                return provider;
            }
        }
        return nullptr;
    }

    std::expected<bool, bo::PluginError> CodeStatsService::isAvailable() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::CodeStats);
        if (!active) return std::unexpected(active.error());
        if (!active->has_value()) return false;
        return findProvider((*active)->descriptor.id) != nullptr;
    }

    std::expected<bo::CodeStatsReport, bo::PluginError>
    CodeStatsService::analyzeRepository(const std::filesystem::path& repositoryPath,
                                        const std::optional<bo::CodeStatsOptions>& overrideOptions,
                                        const std::stop_token stopToken) const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::CodeStats);
        if (!active) return std::unexpected(active.error());

        if (!active->has_value())
        {
            // Distinguish between "disabled" and "enabled but missing binary" for actionable UI feedback.
            auto all = pluginManager_.listPlugins();
            if (all)
            {
                for (const auto& state : *all)
                {
                    if (state.descriptor.capability == bo::PluginCapability::CodeStats && state.config.enabled
                        && !state.isReady())
                    {
                        return std::unexpected(bo::PluginError{
                            .code = bo::PluginErrorCode::BinaryNotFound,
                            .message = state.lastError.empty()
                                           ? "Code statistics plugin binary is not available."
                                           : state.lastError
                        });
                    }
                }
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::PluginDisabled,
                .message = "No code statistics plugin is currently enabled."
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

        const bo::CodeStatsOptions options =
            overrideOptions.value_or(PluginSettingsCodec::extractCodeStatsOptions(pluginState.config));

        auto report = provider->analyzeRepository(pluginState.resolvedBinaryPath, repositoryPath, options, stopToken);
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

    std::string CodeStatsService::formatReportAsMarkdown(const bo::CodeStatsReport& report,
                                                         const std::string_view repositoryDisplayName)
    {
        std::ostringstream oss;
        if (!repositoryDisplayName.empty())
        {
            oss << "### Code Statistics — " << repositoryDisplayName << "\n\n";
        }
        else
        {
            oss << "### Code Statistics\n\n";
        }

        oss << "| Language | Files | Code | Comments | Blanks | Total | Share |\n";
        oss << "| :--- | ---: | ---: | ---: | ---: | ---: | ---: |\n";

        char pctBuf[32];
        for (const auto& lang : report.languages)
        {
            std::snprintf(pctBuf, sizeof(pctBuf), "%.1f%%", lang.codeSharePercent);
            oss << "| " << lang.language
                << " | " << lang.files
                << " | " << lang.code
                << " | " << lang.comments
                << " | " << lang.blanks
                << " | " << lang.lines
                << " | " << pctBuf << " |\n";
        }

        oss << "| **Total** | **" << report.totalFiles
            << "** | **" << report.totalCode
            << "** | **" << report.totalComments
            << "** | **" << report.totalBlanks
            << "** | **" << report.totalLines
            << "** | **100.0%** |\n";
        return oss.str();
    }
} // namespace gf::plugins::bl
