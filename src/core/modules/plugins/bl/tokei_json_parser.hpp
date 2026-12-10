#pragma once

#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <string_view>

namespace gf::plugins::bl
{
    /// Zero-dependency, streaming-style C++23 JSON parser for `tokei --output json`.
    /// Counts `reports` array entries on the fly without materializing a DOM for every file,
    /// keeping memory usage tiny even on large monorepos.
    class TokeiJsonParser
    {
    public:
        [[nodiscard]] static std::expected<bo::CodeStatsReport, bo::PluginError>
        parse(std::string_view jsonText);

        /// Sorts `report.languages` according to `sortBy` with deterministic secondary tie-breaking.
        static void sortLanguages(bo::CodeStatsReport& report, bo::CodeStatsSortBy sortBy);
    };
} // namespace gf::plugins::bl
