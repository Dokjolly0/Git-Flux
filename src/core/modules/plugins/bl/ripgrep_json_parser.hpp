#pragma once

#include "core/modules/plugins/bo/code_search.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string_view>

namespace gf::plugins::bl
{
    /// Zero-dependency C++23 NDJSON parser for `rg --json` output.
    class RipgrepJsonParser
    {
    public:
        [[nodiscard]] static std::expected<bo::CodeSearchReport, bo::PluginError>
        parse(std::string_view ndjsonText,
              const std::filesystem::path& repositoryPath,
              std::string_view repositoryName,
              std::size_t maxResults = 500);
    };
} // namespace gf::plugins::bl
