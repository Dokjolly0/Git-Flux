#include "core/modules/plugins/bl/ripgrep_json_parser.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"
#include "core/shared/utf8_path.hpp"

#include <set>
#include <string>

namespace gf::plugins::bl
{
    namespace
    {
        using detail::PluginJsonReader;

        [[nodiscard]] std::expected<std::string, bo::PluginError> parseTextFieldObject(PluginJsonReader& reader)
        {
            if (!reader.consume('{')) return PluginJsonReader::fail("Expected JSON object for ripgrep text field.");
            std::string text;
            reader.skipWhitespace();
            if (reader.consume('}')) return text;

            while (true)
            {
                auto key = reader.parseString();
                if (!key) return std::unexpected(key.error());
                if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in ripgrep text object.");

                if (*key == "text")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    text = std::move(*v);
                }
                else
                {
                    if (auto skipped = reader.skipValue(3); !skipped) return std::unexpected(skipped.error());
                }

                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume('}')) break;
                return PluginJsonReader::fail("Expected ',' or '}' in ripgrep text object.");
            }
            return text;
        }

        struct SubmatchSpan
        {
            std::size_t start = 0;
            std::size_t end = 0;
            bool valid = false;
        };

        [[nodiscard]] std::expected<SubmatchSpan, bo::PluginError> parseFirstSubmatch(PluginJsonReader& reader)
        {
            if (!reader.consume('[')) return PluginJsonReader::fail("Expected '[' for ripgrep submatches.");
            SubmatchSpan first;
            reader.skipWhitespace();
            if (reader.consume(']')) return first;

            bool isFirst = true;
            while (true)
            {
                if (isFirst)
                {
                    isFirst = false;
                    if (!reader.consume('{')) return PluginJsonReader::fail("Expected '{' in ripgrep submatch.");
                    reader.skipWhitespace();
                    if (!reader.consume('}'))
                    {
                        while (true)
                        {
                            auto key = reader.parseString();
                            if (!key) return std::unexpected(key.error());
                            if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in submatch.");

                            if (*key == "start")
                            {
                                auto v = reader.parseUint64();
                                if (!v) return std::unexpected(v.error());
                                first.start = static_cast<std::size_t>(*v);
                                first.valid = true;
                            }
                            else if (*key == "end")
                            {
                                auto v = reader.parseUint64();
                                if (!v) return std::unexpected(v.error());
                                first.end = static_cast<std::size_t>(*v);
                            }
                            else
                            {
                                if (auto s = reader.skipValue(4); !s) return std::unexpected(s.error());
                            }
                            reader.skipWhitespace();
                            if (reader.consume(',')) continue;
                            if (reader.consume('}')) break;
                            return PluginJsonReader::fail("Expected ',' or '}' in submatch.");
                        }
                    }
                }
                else
                {
                    if (auto s = reader.skipValue(3); !s) return std::unexpected(s.error());
                }

                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume(']')) break;
                return PluginJsonReader::fail("Expected ',' or ']' in submatches.");
            }
            return first;
        }

        [[nodiscard]] std::string makeRelativeDisplayPath(const std::string& rawPath,
                                                          const std::filesystem::path& repoRoot)
        {
            if (repoRoot.empty()) return rawPath;
            std::error_code ec;
            const auto absPath = core::utf8ToPath(rawPath);
            const auto rel = std::filesystem::relative(absPath, repoRoot, ec);
            if (!ec && !rel.empty())
            {
                const std::string relStr = core::genericPathToUtf8(rel);
                if (!relStr.starts_with(".."))
                {
                    return relStr;
                }
            }
            return rawPath;
        }

        void trimTrailingLineBreak(std::string& line)
        {
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            {
                line.pop_back();
            }
        }
    } // namespace

    std::expected<bo::CodeSearchReport, bo::PluginError>
    RipgrepJsonParser::parse(const std::string_view ndjsonText,
                             const std::filesystem::path& repositoryPath,
                             const std::string_view repositoryName,
                             const std::size_t maxResults)
    {
        bo::CodeSearchReport report;
        report.searchedRepositories = 1;
        const std::string repoPathUtf8 = core::pathToUtf8(repositoryPath);
        std::set<std::string> uniqueFiles;

        std::size_t pos = 0;
        while (pos < ndjsonText.size())
        {
            std::size_t nl = ndjsonText.find('\n', pos);
            if (nl == std::string_view::npos) nl = ndjsonText.size();
            std::string_view line = ndjsonText.substr(pos, nl - pos);
            pos = nl + 1;

            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            {
                line.remove_suffix(1);
            }
            if (line.empty()) continue;

            PluginJsonReader reader(line);
            if (!reader.consume('{'))
            {
                return PluginJsonReader::fail("Ripgrep NDJSON line did not start with '{'.");
            }

            std::string eventType;
            bo::CodeSearchMatch match;
            bool hasData = false;

            reader.skipWhitespace();
            if (!reader.consume('}'))
            {
                while (true)
                {
                    auto key = reader.parseString();
                    if (!key) return std::unexpected(key.error());
                    if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in ripgrep event.");

                    if (*key == "type")
                    {
                        auto v = reader.parseString();
                        if (!v) return std::unexpected(v.error());
                        eventType = std::move(*v);
                    }
                    else if (*key == "data" && eventType == "match")
                    {
                        hasData = true;
                        if (!reader.consume('{')) return PluginJsonReader::fail("Expected '{' for ripgrep match data.");
                        reader.skipWhitespace();
                        if (!reader.consume('}'))
                        {
                            while (true)
                            {
                                auto dk = reader.parseString();
                                if (!dk) return std::unexpected(dk.error());
                                if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in match data.");

                                if (*dk == "path")
                                {
                                    auto p = parseTextFieldObject(reader);
                                    if (!p) return std::unexpected(p.error());
                                    match.filePath = makeRelativeDisplayPath(*p, repositoryPath);
                                }
                                else if (*dk == "lines")
                                {
                                    auto l = parseTextFieldObject(reader);
                                    if (!l) return std::unexpected(l.error());
                                    trimTrailingLineBreak(*l);
                                    match.lineText = std::move(*l);
                                }
                                else if (*dk == "line_number")
                                {
                                    auto n = reader.parseUint64();
                                    if (!n) return std::unexpected(n.error());
                                    match.lineNumber = *n;
                                }
                                else if (*dk == "submatches")
                                {
                                    auto span = parseFirstSubmatch(reader);
                                    if (!span) return std::unexpected(span.error());
                                    if (span->valid)
                                    {
                                        match.matchStart = span->start;
                                        match.matchLength = (span->end >= span->start) ? (span->end - span->start) : 0;
                                        match.column = span->start + 1;
                                    }
                                }
                                else
                                {
                                    if (auto s = reader.skipValue(2); !s) return std::unexpected(s.error());
                                }

                                reader.skipWhitespace();
                                if (reader.consume(',')) continue;
                                if (reader.consume('}')) break;
                                return PluginJsonReader::fail("Expected ',' or '}' in match data.");
                            }
                        }
                    }
                    else
                    {
                        if (auto s = reader.skipValue(1); !s) return std::unexpected(s.error());
                    }

                    reader.skipWhitespace();
                    if (reader.consume(',')) continue;
                    if (reader.consume('}')) break;
                    return PluginJsonReader::fail("Expected ',' or '}' in ripgrep event.");
                }
            }

            if (eventType == "match" && hasData)
            {
                if (maxResults > 0 && report.matches.size() >= maxResults)
                {
                    report.truncated = true;
                    break;
                }
                match.repositoryPath = repoPathUtf8;
                match.repositoryName = std::string(repositoryName);
                uniqueFiles.insert(match.filePath);
                report.matches.push_back(std::move(match));
            }
        }

        report.matchedFiles = uniqueFiles.size();
        return report;
    }
} // namespace gf::plugins::bl
