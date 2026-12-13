#pragma once

#include "core/modules/plugins/bo/code_stats.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace gf::plugins::bl
{
    /// Zero-dependency C++23 parser for `tokei --output json`, without a DOM.
    /// Reads each language, its files (`reports`) and the code embedded in files of another language
    /// (`children`, `blobs`). The `Total` entry is skipped: totals are summed from the languages.
    class TokeiJsonParser
    {
    public:
        /// Files kept in `CodeStatsReport::files`; past it the list is cut and `filesTruncated` is set.
        static constexpr std::size_t kMaxFileEntries = 200'000;

        /// `repositoryRoot`, when given, is removed from the front of the file names Tokei prints
        /// (Tokei prints them as given on its command line), so `files` holds repository-relative paths.
        /// The result counts the embedded code (`applyEmbedded(report, true)`), like Tokei's own summary.
        [[nodiscard]] static std::expected<bo::CodeStatsReport, bo::PluginError>
        parse(std::string_view jsonText, std::string_view repositoryRoot = {});

        /// Rebuilds `report.languages` and the totals from `ownLanguages`, adding `embeddedLanguages` to
        /// the rows of the embedded languages when `includeEmbedded`, and sorts the rows by code.
        static void applyEmbedded(bo::CodeStatsReport& report, bool includeEmbedded);

        /// Sorts `report.languages` according to `sortBy` with deterministic secondary tie-breaking.
        static void sortLanguages(bo::CodeStatsReport& report, bo::CodeStatsSortBy sortBy);

        /// `name` relative to `repositoryRoot`, '/' separated, without a leading "./".
        [[nodiscard]] static std::string relativeReportPath(std::string_view name, std::string_view repositoryRoot);
    };
} // namespace gf::plugins::bl
