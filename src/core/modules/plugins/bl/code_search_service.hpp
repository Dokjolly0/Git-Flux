#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/code_search.hpp"
#include "core/modules/plugins/ports/code_search_provider.hpp"

#include <expected>
#include <stop_token>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Application service coordinating single-repo and multi-repo code search across enabled CodeSearch providers.
    class CodeSearchService
    {
    public:
        CodeSearchService(const PluginManagerService& pluginManager,
                          std::vector<const ports::ICodeSearchProvider*> providers);

        [[nodiscard]] std::expected<bool, bo::PluginError> isAvailable() const;

        [[nodiscard]] std::expected<bo::CodeSearchReport, bo::PluginError>
        searchRepositories(const std::vector<bo::CodeSearchTarget>& targets,
                           const bo::CodeSearchOptions& options,
                           std::stop_token stopToken = {}) const;

    private:
        [[nodiscard]] const ports::ICodeSearchProvider* findProvider(std::string_view pluginId) const noexcept;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::ICodeSearchProvider*> providers_;
    };
} // namespace gf::plugins::bl
