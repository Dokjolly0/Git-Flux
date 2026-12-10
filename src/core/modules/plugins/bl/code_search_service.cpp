#include "core/modules/plugins/bl/code_search_service.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"

#include <chrono>
#include <set>
#include <utility>

namespace gf::plugins::bl
{
    CodeSearchService::CodeSearchService(const PluginManagerService& pluginManager,
                                         std::vector<const ports::ICodeSearchProvider*> providers)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
    {
    }

    const ports::ICodeSearchProvider* CodeSearchService::findProvider(const std::string_view pluginId) const noexcept
    {
        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == pluginId) return provider;
        }
        return nullptr;
    }

    std::expected<bool, bo::PluginError> CodeSearchService::isAvailable() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::CodeSearch);
        if (!active) return std::unexpected(active.error());
        if (!active->has_value()) return false;
        return findProvider((*active)->descriptor.id) != nullptr;
    }

    std::expected<bo::CodeSearchReport, bo::PluginError>
    CodeSearchService::searchRepositories(const std::vector<bo::CodeSearchTarget>& targets,
                                          const bo::CodeSearchOptions& options,
                                          const std::stop_token stopToken) const
    {
        if (targets.empty())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "At least one repository target is required for code search."
            });
        }

        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::CodeSearch);
        if (!active) return std::unexpected(active.error());

        if (!active->has_value())
        {
            auto all = pluginManager_.listPlugins();
            if (all)
            {
                for (const auto& state : *all)
                {
                    if (state.descriptor.capability == bo::PluginCapability::CodeSearch && state.config.enabled
                        && !state.isReady())
                    {
                        return std::unexpected(bo::PluginError{
                            .code = bo::PluginErrorCode::BinaryNotFound,
                            .message = state.lastError.empty()
                                           ? "Code search plugin binary is not available."
                                           : state.lastError
                        });
                    }
                }
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::PluginDisabled,
                .message = "No code search plugin is currently enabled."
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

        const auto defaults = PluginSettingsCodec::extractCodeSearchOptions(pluginState.config);
        bo::CodeSearchOptions effective = options;
        if (effective.globFilters.empty() && !defaults.globFilters.empty())
        {
            effective.globFilters = defaults.globFilters;
        }
        if (effective.maxResults == 0)
        {
            effective.maxResults = defaults.maxResults;
        }

        const auto t0 = std::chrono::steady_clock::now();
        bo::CodeSearchReport aggregated;
        aggregated.query = effective.query;
        aggregated.providerPluginId = pluginState.descriptor.id;
        aggregated.providerVersion = pluginState.detectedVersion;

        std::set<std::pair<std::string, std::string>> uniqueRepoFiles;
        for (const auto& target : targets)
        {
            if (stopToken.stop_requested())
            {
                return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, "Search cancelled."});
            }

            const std::size_t remaining =
                (effective.maxResults > aggregated.matches.size()) ? (effective.maxResults - aggregated.matches.size())
                                                                   : 0;
            if (remaining == 0)
            {
                aggregated.truncated = true;
                break;
            }

            bo::CodeSearchOptions perRepoOpts = effective;
            perRepoOpts.maxResults = remaining;

            auto partial = provider->searchRepository(pluginState.resolvedBinaryPath, target, perRepoOpts, stopToken);
            if (!partial) return std::unexpected(partial.error());

            ++aggregated.searchedRepositories;
            if (partial->truncated)
            {
                aggregated.truncated = true;
            }
            for (auto& m : partial->matches)
            {
                uniqueRepoFiles.emplace(m.repositoryPath, m.filePath);
                aggregated.matches.push_back(std::move(m));
            }
        }

        aggregated.matchedFiles = uniqueRepoFiles.size();
        aggregated.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - t0)
                                   .count();

        if (aggregated.providerVersion.empty() && !stopToken.stop_requested())
        {
            if (auto detected = provider->detectVersion(pluginState.resolvedBinaryPath, stopToken))
            {
                aggregated.providerVersion = std::move(*detected);
            }
        }
        return aggregated;
    }
} // namespace gf::plugins::bl
