#pragma once

#include "core/modules/plugins/bo/code_search.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::plugins::ports
{
    /// Capability port for fast repository code search plugins (implemented by RipgrepCodeSearchAdapter).
    class ICodeSearchProvider
    {
    public:
        virtual ~ICodeSearchProvider() = default;

        [[nodiscard]] virtual std::string_view pluginId() const noexcept = 0;

        [[nodiscard]] virtual std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const = 0;

        [[nodiscard]] virtual std::expected<bo::CodeSearchReport, bo::PluginError>
        searchRepository(const std::filesystem::path& binaryPath,
                         const bo::CodeSearchTarget& target,
                         const bo::CodeSearchOptions& options,
                         std::stop_token stopToken = {}) const = 0;
    };
} // namespace gf::plugins::ports
