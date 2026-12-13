#include "core/modules/plugins/bl/tokei_json_parser.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace gf::plugins::bl
{
    namespace
    {
        using detail::PluginJsonReader;

        struct LineCounts
        {
            std::uint64_t code = 0;
            std::uint64_t comments = 0;
            std::uint64_t blanks = 0;

            LineCounts& operator+=(const LineCounts& other) noexcept
            {
                code += other.code;
                comments += other.comments;
                blanks += other.blanks;
                return *this;
            }

            [[nodiscard]] std::uint64_t lines() const noexcept { return code + comments + blanks; }
        };

        /// The `stats` of a report: its own lines and the lines of every blob embedded in it, at any depth.
        struct ReportStats
        {
            LineCounts own;
            LineCounts embedded;
        };

        struct ParsedReport
        {
            std::string name;
            ReportStats stats;
        };

        /// Embedded code by language, accumulated from the `children` of every language.
        struct EmbeddedAccumulator
        {
            LineCounts lines;
            std::uint64_t hostFiles = 0;
        };

        struct ParseState
        {
            std::string_view repositoryRoot;
            bo::CodeStatsReport report;
            std::map<std::string, EmbeddedAccumulator, std::less<>> embedded;
        };

        [[nodiscard]] std::unexpected<bo::PluginError> parseError(std::string message)
        {
            return PluginJsonReader::fail(std::move(message));
        }

        /// Calls `onField(name)` for every member of the object at the cursor; `onField` reads the value.
        template <typename OnField>
        [[nodiscard]] std::expected<void, bo::PluginError>
        forEachMember(PluginJsonReader& reader, const int depth, std::string_view what, OnField&& onField)
        {
            if (depth > detail::kMaxPluginJsonDepth) return parseError("JSON nesting depth exceeded.");
            if (!reader.consume('{')) return parseError("Expected JSON object for " + std::string(what) + ".");
            reader.skipWhitespace();
            if (reader.consume('}')) return {};
            while (true)
            {
                auto field = reader.parseString();
                if (!field) return std::unexpected(field.error());
                if (!reader.consume(':')) return parseError("Expected ':' in " + std::string(what) + ".");
                if (auto read = onField(*field); !read) return read;
                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume('}')) return {};
                return parseError("Expected ',' or '}' in " + std::string(what) + ".");
            }
        }

        /// Calls `onElement()` for every element of the array at the cursor; `onElement` reads it.
        template <typename OnElement>
        [[nodiscard]] std::expected<void, bo::PluginError>
        forEachElement(PluginJsonReader& reader, const int depth, OnElement&& onElement)
        {
            if (depth > detail::kMaxPluginJsonDepth) return parseError("JSON nesting depth exceeded.");
            if (!reader.consume('[')) return parseError("Expected '[' for JSON array.");
            reader.skipWhitespace();
            if (reader.consume(']')) return {};
            while (true)
            {
                if (auto read = onElement(); !read) return read;
                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume(']')) return {};
                return parseError("Expected ',' or ']' in JSON array.");
            }
        }

        [[nodiscard]] std::expected<void, bo::PluginError>
        readCount(PluginJsonReader& reader, std::uint64_t& target)
        {
            auto value = reader.parseUint64();
            if (!value) return std::unexpected(value.error());
            target = *value;
            return {};
        }

        [[nodiscard]] std::expected<ReportStats, bo::PluginError>
        parseStats(PluginJsonReader& reader, const int depth)
        {
            ReportStats stats;
            auto read = forEachMember(reader, depth, "report stats", [&](const std::string_view field)
                -> std::expected<void, bo::PluginError>
            {
                if (field == "code") return readCount(reader, stats.own.code);
                if (field == "comments") return readCount(reader, stats.own.comments);
                if (field == "blanks") return readCount(reader, stats.own.blanks);
                if (field == "blobs")
                {
                    // { "<language>": <stats> }: every nested blob counts as embedded in this file.
                    return forEachMember(reader, depth + 1, "report blobs", [&](std::string_view)
                        -> std::expected<void, bo::PluginError>
                    {
                        auto blob = parseStats(reader, depth + 2);
                        if (!blob) return std::unexpected(blob.error());
                        stats.embedded += blob->own;
                        stats.embedded += blob->embedded;
                        return {};
                    });
                }
                return reader.skipValue(depth + 1);
            });
            if (!read) return std::unexpected(read.error());
            return stats;
        }

        [[nodiscard]] std::expected<ParsedReport, bo::PluginError>
        parseReport(PluginJsonReader& reader, const int depth)
        {
            ParsedReport parsed;
            auto read = forEachMember(reader, depth, "report", [&](const std::string_view field)
                -> std::expected<void, bo::PluginError>
            {
                if (field == "name")
                {
                    auto name = reader.parseString();
                    if (!name) return std::unexpected(name.error());
                    parsed.name = std::move(*name);
                    return {};
                }
                if (field == "stats")
                {
                    auto stats = parseStats(reader, depth + 1);
                    if (!stats) return std::unexpected(stats.error());
                    parsed.stats = *stats;
                    return {};
                }
                return reader.skipValue(depth + 1);
            });
            if (!read) return std::unexpected(read.error());
            return parsed;
        }

        [[nodiscard]] std::expected<bool, bo::PluginError> parseBool(PluginJsonReader& reader)
        {
            reader.skipWhitespace();
            const char c = reader.peek();
            if (c != 't' && c != 'f') return parseError("Expected JSON boolean.");
            if (auto skipped = reader.skipValue(1); !skipped) return std::unexpected(skipped.error());
            return c == 't';
        }

        [[nodiscard]] std::expected<void, bo::PluginError>
        parseLanguage(PluginJsonReader& reader, ParseState& state, std::string languageName)
        {
            bo::LanguageCodeStats stats;
            stats.language = std::move(languageName);
            constexpr int kDepth = 1;

            auto read = forEachMember(reader, kDepth, "language entry", [&](const std::string_view field)
                -> std::expected<void, bo::PluginError>
            {
                if (field == "code") return readCount(reader, stats.code);
                if (field == "comments") return readCount(reader, stats.comments);
                if (field == "blanks") return readCount(reader, stats.blanks);
                if (field == "inaccurate")
                {
                    auto flag = parseBool(reader);
                    if (!flag) return std::unexpected(flag.error());
                    stats.inaccurate = *flag;
                    return {};
                }
                if (field == "reports")
                {
                    return forEachElement(reader, kDepth + 1, [&]() -> std::expected<void, bo::PluginError>
                    {
                        auto parsedReport = parseReport(reader, kDepth + 2);
                        if (!parsedReport) return std::unexpected(parsedReport.error());
                        ++stats.files;
                        auto& files = state.report.files;
                        if (files.size() >= TokeiJsonParser::kMaxFileEntries)
                        {
                            state.report.filesTruncated = true;
                            return {};
                        }
                        files.push_back(bo::FileCodeStats{
                            .path = TokeiJsonParser::relativeReportPath(parsedReport->name, state.repositoryRoot),
                            .language = stats.language,
                            .code = parsedReport->stats.own.code,
                            .comments = parsedReport->stats.own.comments,
                            .blanks = parsedReport->stats.own.blanks,
                            .embeddedCode = parsedReport->stats.embedded.code,
                            .embeddedComments = parsedReport->stats.embedded.comments,
                            .embeddedBlanks = parsedReport->stats.embedded.blanks
                        });
                        return {};
                    });
                }
                if (field == "children")
                {
                    // { "<embedded language>": [<report of a host file>, ...] }
                    return forEachMember(reader, kDepth + 1, "language children",
                                         [&](const std::string_view embeddedLanguage)
                        -> std::expected<void, bo::PluginError>
                    {
                        auto& accumulator = state.embedded[std::string(embeddedLanguage)];
                        return forEachElement(reader, kDepth + 2, [&]() -> std::expected<void, bo::PluginError>
                        {
                            auto parsedReport = parseReport(reader, kDepth + 3);
                            if (!parsedReport) return std::unexpected(parsedReport.error());
                            accumulator.lines += parsedReport->stats.own;
                            accumulator.lines += parsedReport->stats.embedded;
                            ++accumulator.hostFiles;
                            return {};
                        });
                    });
                }
                return reader.skipValue(kDepth + 1);
            });
            if (!read) return read;

            stats.lines = stats.code + stats.comments + stats.blanks;
            if (stats.files > 0 || stats.lines > 0)
            {
                state.report.ownLanguages.push_back(std::move(stats));
            }
            return {};
        }

        [[nodiscard]] std::string toForwardSlashes(const std::string_view text)
        {
            std::string out(text);
            std::ranges::replace(out, '\\', '/');
            return out;
        }

        [[nodiscard]] bool startsWithPath(const std::string_view text, const std::string_view prefix) noexcept
        {
            if (text.size() < prefix.size()) return false;
#ifdef _WIN32
            for (std::size_t i = 0; i < prefix.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(text[i]))
                    != std::tolower(static_cast<unsigned char>(prefix[i])))
                {
                    return false;
                }
            }
            return true;
#else
            return text.starts_with(prefix);
#endif
        }
    } // namespace

    std::string TokeiJsonParser::relativeReportPath(const std::string_view name, const std::string_view repositoryRoot)
    {
        std::string path = toForwardSlashes(name);
        if (!repositoryRoot.empty())
        {
            std::string root = toForwardSlashes(repositoryRoot);
            while (root.size() > 1 && root.back() == '/') root.pop_back();
            if (path.size() > root.size() && startsWithPath(path, root) && path[root.size()] == '/')
            {
                path.erase(0, root.size() + 1);
            }
        }
        while (path.starts_with("./")) path.erase(0, 2);
        return path;
    }

    std::expected<bo::CodeStatsReport, bo::PluginError>
    TokeiJsonParser::parse(const std::string_view jsonText, const std::string_view repositoryRoot)
    {
        PluginJsonReader reader(jsonText);
        ParseState state;
        state.repositoryRoot = repositoryRoot;

        reader.skipWhitespace();
        if (reader.peek() != '{') return parseError("Tokei output did not start with a JSON object.");

        auto read = forEachMember(reader, 0, "top-level Tokei JSON object", [&](const std::string_view languageName)
            -> std::expected<void, bo::PluginError>
        {
            // Tokei emits a top-level "Total" summary object alongside individual languages.
            // Skip it and aggregate totals directly from the language entries to avoid double counting.
            if (languageName == "Total") return reader.skipValue(1);
            return parseLanguage(reader, state, std::string(languageName));
        });
        if (!read) return std::unexpected(read.error());

        reader.skipWhitespace();
        if (!reader.eof()) return parseError("Unexpected trailing characters after Tokei JSON object.");

        for (auto& [language, accumulator] : state.embedded)
        {
            if (accumulator.lines.lines() == 0) continue;
            bo::LanguageCodeStats embedded;
            embedded.language = language;
            embedded.files = accumulator.hostFiles;
            embedded.code = accumulator.lines.code;
            embedded.comments = accumulator.lines.comments;
            embedded.blanks = accumulator.lines.blanks;
            embedded.lines = accumulator.lines.lines();
            embedded.embeddedCode = accumulator.lines.code;
            state.report.embeddedLanguages.push_back(std::move(embedded));
        }

        applyEmbedded(state.report, true);
        return std::move(state.report);
    }

    void TokeiJsonParser::applyEmbedded(bo::CodeStatsReport& report, const bool includeEmbedded)
    {
        report.languages = report.ownLanguages;
        report.embeddedIncluded = includeEmbedded;
        if (includeEmbedded)
        {
            for (const auto& embedded : report.embeddedLanguages)
            {
                auto row = std::ranges::find(report.languages, embedded.language, &bo::LanguageCodeStats::language);
                if (row == report.languages.end())
                {
                    // Only embedded: no file of its own, the host files are counted by their language.
                    bo::LanguageCodeStats onlyEmbedded = embedded;
                    onlyEmbedded.files = 0;
                    report.languages.push_back(std::move(onlyEmbedded));
                    continue;
                }
                row->code += embedded.code;
                row->comments += embedded.comments;
                row->blanks += embedded.blanks;
                row->lines += embedded.lines;
                row->embeddedCode += embedded.code;
            }
        }

        report.totalFiles = 0;
        report.totalCode = 0;
        report.totalComments = 0;
        report.totalBlanks = 0;
        report.totalLines = 0;
        for (const auto& lang : report.languages)
        {
            report.totalFiles += lang.files;
            report.totalCode += lang.code;
            report.totalComments += lang.comments;
            report.totalBlanks += lang.blanks;
            report.totalLines += lang.lines;
        }

        for (auto& lang : report.languages)
        {
            if (report.totalCode > 0)
            {
                lang.codeSharePercent =
                    (static_cast<double>(lang.code) * 100.0) / static_cast<double>(report.totalCode);
            }
            else if (report.totalLines > 0)
            {
                lang.codeSharePercent =
                    (static_cast<double>(lang.lines) * 100.0) / static_cast<double>(report.totalLines);
            }
            else
            {
                lang.codeSharePercent = 0.0;
            }
        }

        sortLanguages(report, bo::CodeStatsSortBy::Code);
    }

    void TokeiJsonParser::sortLanguages(bo::CodeStatsReport& report, const bo::CodeStatsSortBy sortBy)
    {
        std::ranges::sort(report.languages, [sortBy](const bo::LanguageCodeStats& a, const bo::LanguageCodeStats& b)
        {
            switch (sortBy)
            {
            case bo::CodeStatsSortBy::Code:
                if (a.code != b.code) return a.code > b.code;
                if (a.lines != b.lines) return a.lines > b.lines;
                return a.language < b.language;
            case bo::CodeStatsSortBy::Lines:
                if (a.lines != b.lines) return a.lines > b.lines;
                if (a.code != b.code) return a.code > b.code;
                return a.language < b.language;
            case bo::CodeStatsSortBy::Files:
                if (a.files != b.files) return a.files > b.files;
                if (a.code != b.code) return a.code > b.code;
                return a.language < b.language;
            case bo::CodeStatsSortBy::Name:
                return a.language < b.language;
            }
            return a.code > b.code;
        });
    }
} // namespace gf::plugins::bl
