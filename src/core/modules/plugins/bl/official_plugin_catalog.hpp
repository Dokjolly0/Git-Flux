#pragma once

#include "core/modules/plugins/ports/plugin_catalog_provider.hpp"

#include <vector>

namespace gf::plugins::bl
{
    /// Built-in catalog of officially supported GitFlux plugins with pinned release URLs and SHA-256 checksums.
    class OfficialPluginCatalog final : public ports::IPluginCatalogProvider
    {
    public:
        OfficialPluginCatalog();

        [[nodiscard]] std::vector<bo::PluginDescriptor> listPlugins() const override;
        [[nodiscard]] std::optional<bo::PluginDescriptor> findPlugin(std::string_view pluginId) const override;

    private:
        std::vector<bo::PluginDescriptor> plugins_;
    };
} // namespace gf::plugins::bl
