#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace gf::plugins::ports
{
    /// Provides available plugin descriptors.
    /// In v1 backed by OfficialPluginCatalog; future releases can compose additional providers
    /// (e.g. manifest files) behind this interface without modifying PluginManagerService.
    class IPluginCatalogProvider
    {
    public:
        virtual ~IPluginCatalogProvider() = default;

        [[nodiscard]] virtual std::vector<bo::PluginDescriptor> listPlugins() const = 0;
        [[nodiscard]] virtual std::optional<bo::PluginDescriptor> findPlugin(std::string_view pluginId) const = 0;
    };
} // namespace gf::plugins::ports
