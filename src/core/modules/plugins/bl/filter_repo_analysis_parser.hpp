#pragma once

#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Reads the report directory written by `git filter-repo --analyze --report-dir <dir>`.
    /// The files are untrusted text: every file is size-capped, lines that do not match the expected
    /// format are skipped, path names are made valid UTF-8 and each list keeps at most `maxEntries` rows.
    class FilterRepoAnalysisParser
    {
    public:
        static constexpr std::size_t kDefaultMaxEntries = 500;
        static constexpr std::uintmax_t kMaxReportFileBytes = 64ULL * 1024ULL * 1024ULL;

        [[nodiscard]] static std::expected<bo::RepoAnalysisReport, bo::PluginError>
        parseReportDirectory(const std::filesystem::path& reportDir, std::size_t maxEntries = kDefaultMaxEntries);

        /// The "Overall Statistics" block of the README file.
        static void parseReadme(std::string_view text, bo::RepoAnalysisReport& report);

        /// `path-*-sizes.txt`, `directories-*-sizes.txt`, `extensions-*-sizes.txt`.
        [[nodiscard]] static std::vector<bo::AnalysisSizeEntry>
        parseSizeTable(std::string_view text, std::size_t maxEntries, bool* truncated = nullptr);

        /// `blob-shas-and-paths.txt`.
        [[nodiscard]] static std::vector<bo::AnalysisBlobEntry>
        parseBlobTable(std::string_view text, std::size_t maxEntries, bool* truncated = nullptr);

        [[nodiscard]] static std::optional<bo::AnalysisSizeEntry> parseSizeLine(std::string_view line);
        [[nodiscard]] static std::optional<bo::AnalysisBlobEntry> parseBlobLine(std::string_view line);

        /// Replaces invalid UTF-8 sequences and control characters with U+FFFD.
        [[nodiscard]] static std::string toDisplayUtf8(std::string_view bytes);
    };
} // namespace gf::plugins::bl
