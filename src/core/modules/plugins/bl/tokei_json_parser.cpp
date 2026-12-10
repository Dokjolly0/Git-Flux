#include "core/modules/plugins/bl/tokei_json_parser.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr int kMaxJsonDepth = 64;

        void appendUtf8CodePoint(std::string& out, const std::uint32_t cp)
        {
            if (cp <= 0x7Fu)
            {
                out.push_back(static_cast<char>(cp));
            }
            else if (cp <= 0x7FFu)
            {
                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else if (cp <= 0xFFFFu)
            {
                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else if (cp <= 0x10FFFFu)
            {
                out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
        }

        class JsonReader
        {
        public:
            explicit JsonReader(const std::string_view input) noexcept
                : input_(input)
            {
            }

            void skipWhitespace() noexcept
            {
                while (pos_ < input_.size())
                {
                    const char c = input_[pos_];
                    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                    {
                        ++pos_;
                    }
                    else
                    {
                        break;
                    }
                }
            }

            [[nodiscard]] bool eof() const noexcept { return pos_ >= input_.size(); }

            [[nodiscard]] char peek() const noexcept
            {
                return pos_ < input_.size() ? input_[pos_] : '\0';
            }

            bool consume(const char expected) noexcept
            {
                skipWhitespace();
                if (pos_ < input_.size() && input_[pos_] == expected)
                {
                    ++pos_;
                    return true;
                }
                return false;
            }

            [[nodiscard]] std::expected<std::string, bo::PluginError> parseString()
            {
                skipWhitespace();
                if (eof() || input_[pos_] != '"')
                {
                    return fail("Expected JSON string.");
                }
                ++pos_;

                std::string result;
                while (pos_ < input_.size())
                {
                    const char c = input_[pos_++];
                    if (c == '"')
                    {
                        return result;
                    }
                    if (static_cast<unsigned char>(c) < 0x20u)
                    {
                        return fail("Unescaped control character in JSON string.");
                    }
                    if (c != '\\')
                    {
                        result.push_back(c);
                        continue;
                    }
                    if (pos_ >= input_.size())
                    {
                        return fail("Unterminated escape sequence in JSON string.");
                    }
                    const char esc = input_[pos_++];
                    switch (esc)
                    {
                    case '"': result.push_back('"'); break;
                    case '\\': result.push_back('\\'); break;
                    case '/': result.push_back('/'); break;
                    case 'b': result.push_back('\b'); break;
                    case 'f': result.push_back('\f'); break;
                    case 'n': result.push_back('\n'); break;
                    case 'r': result.push_back('\r'); break;
                    case 't': result.push_back('\t'); break;
                    case 'u':
                    {
                        auto hi = parseHex4();
                        if (!hi) return std::unexpected(hi.error());
                        std::uint32_t cp = *hi;
                        if (cp >= 0xD800u && cp <= 0xDBFFu)
                        {
                            if (pos_ + 2 <= input_.size() && input_[pos_] == '\\' && input_[pos_ + 1] == 'u')
                            {
                                pos_ += 2;
                                auto lo = parseHex4();
                                if (!lo) return std::unexpected(lo.error());
                                if (*lo < 0xDC00u || *lo > 0xDFFFu)
                                {
                                    return fail("Invalid UTF-16 low surrogate in JSON string.");
                                }
                                cp = 0x10000u + (((cp - 0xD800u) << 10) | (*lo - 0xDC00u));
                            }
                            else
                            {
                                return fail("Missing UTF-16 low surrogate in JSON string.");
                            }
                        }
                        else if (cp >= 0xDC00u && cp <= 0xDFFFu)
                        {
                            return fail("Unexpected UTF-16 low surrogate in JSON string.");
                        }
                        appendUtf8CodePoint(result, cp);
                        break;
                    }
                    default:
                        return fail("Invalid escape character in JSON string.");
                    }
                }
                return fail("Unterminated JSON string.");
            }

            [[nodiscard]] std::expected<std::uint64_t, bo::PluginError> parseUint64()
            {
                skipWhitespace();
                if (eof()) return fail("Expected JSON integer.");
                const std::size_t start = pos_;
                if (input_[pos_] == '-')
                {
                    return fail("Expected non-negative JSON integer.");
                }
                while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_])) != 0)
                {
                    ++pos_;
                }
                if (pos_ == start)
                {
                    return fail("Invalid JSON integer.");
                }
                std::uint64_t value = 0;
                const auto [ptr, ec] = std::from_chars(input_.data() + start, input_.data() + pos_, value);
                if (ec != std::errc{} || ptr != input_.data() + pos_)
                {
                    return fail("JSON integer out of range.");
                }
                return value;
            }

            [[nodiscard]] std::expected<std::uint64_t, bo::PluginError> countArrayElements(const int depth)
            {
                if (depth > kMaxJsonDepth) return fail("JSON nesting depth exceeded.");
                if (!consume('[')) return fail("Expected '[' for JSON array.");
                skipWhitespace();
                if (consume(']')) return 0ULL;

                std::uint64_t count = 0;
                while (true)
                {
                    if (auto skipped = skipValue(depth + 1); !skipped)
                    {
                        return std::unexpected(skipped.error());
                    }
                    ++count;
                    skipWhitespace();
                    if (consume(',')) continue;
                    if (consume(']')) return count;
                    return fail("Expected ',' or ']' in JSON array.");
                }
            }

            [[nodiscard]] std::expected<void, bo::PluginError> skipValue(const int depth)
            {
                if (depth > kMaxJsonDepth) return fail("JSON nesting depth exceeded.");
                skipWhitespace();
                if (eof()) return fail("Unexpected end of JSON input.");

                const char c = peek();
                if (c == '"')
                {
                    auto s = parseString();
                    if (!s) return std::unexpected(s.error());
                    return {};
                }
                if (c == '{')
                {
                    ++pos_;
                    skipWhitespace();
                    if (consume('}')) return {};
                    while (true)
                    {
                        auto key = parseString();
                        if (!key) return std::unexpected(key.error());
                        if (!consume(':')) return fail("Expected ':' in JSON object.");
                        if (auto v = skipValue(depth + 1); !v) return v;
                        skipWhitespace();
                        if (consume(',')) continue;
                        if (consume('}')) return {};
                        return fail("Expected ',' or '}' in JSON object.");
                    }
                }
                if (c == '[')
                {
                    auto n = countArrayElements(depth);
                    if (!n) return std::unexpected(n.error());
                    return {};
                }
                if (c == 't')
                {
                    return consumeLiteral("true");
                }
                if (c == 'f')
                {
                    return consumeLiteral("false");
                }
                if (c == 'n')
                {
                    return consumeLiteral("null");
                }
                if (c == '-' || std::isdigit(static_cast<unsigned char>(c)) != 0)
                {
                    return skipNumber();
                }
                return fail("Unexpected token in JSON input.");
            }

        private:
            [[nodiscard]] static std::unexpected<bo::PluginError> fail(std::string message)
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::ParseError,
                    .message = std::move(message)
                });
            }

            [[nodiscard]] std::expected<std::uint16_t, bo::PluginError> parseHex4()
            {
                if (pos_ + 4 > input_.size())
                {
                    return fail("Incomplete \\uXXXX escape in JSON string.");
                }
                std::uint16_t value = 0;
                for (int i = 0; i < 4; ++i)
                {
                    const char ch = input_[pos_++];
                    value = static_cast<std::uint16_t>(value << 4);
                    if (ch >= '0' && ch <= '9') value |= static_cast<std::uint16_t>(ch - '0');
                    else if (ch >= 'a' && ch <= 'f') value |= static_cast<std::uint16_t>(10 + ch - 'a');
                    else if (ch >= 'A' && ch <= 'F') value |= static_cast<std::uint16_t>(10 + ch - 'A');
                    else return fail("Invalid hex digit in \\uXXXX escape.");
                }
                return value;
            }

            [[nodiscard]] std::expected<void, bo::PluginError> consumeLiteral(const std::string_view lit)
            {
                if (input_.substr(pos_, lit.size()) != lit)
                {
                    return fail("Invalid JSON literal.");
                }
                pos_ += lit.size();
                return {};
            }

            [[nodiscard]] std::expected<void, bo::PluginError> skipNumber()
            {
                if (pos_ < input_.size() && input_[pos_] == '-') ++pos_;
                if (pos_ >= input_.size() || std::isdigit(static_cast<unsigned char>(input_[pos_])) == 0)
                {
                    return fail("Invalid JSON number.");
                }
                if (input_[pos_] == '0')
                {
                    ++pos_;
                }
                else
                {
                    while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_])) != 0) ++pos_;
                }
                if (pos_ < input_.size() && input_[pos_] == '.')
                {
                    ++pos_;
                    if (pos_ >= input_.size() || std::isdigit(static_cast<unsigned char>(input_[pos_])) == 0)
                    {
                        return fail("Invalid fractional part in JSON number.");
                    }
                    while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_])) != 0) ++pos_;
                }
                if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E'))
                {
                    ++pos_;
                    if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) ++pos_;
                    if (pos_ >= input_.size() || std::isdigit(static_cast<unsigned char>(input_[pos_])) == 0)
                    {
                        return fail("Invalid exponent in JSON number.");
                    }
                    while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_])) != 0) ++pos_;
                }
                return {};
            }

            std::string_view input_;
            std::size_t pos_ = 0;
        };

        [[nodiscard]] std::expected<bo::LanguageCodeStats, bo::PluginError>
        parseLanguageObject(JsonReader& reader, std::string languageName)
        {
            if (!reader.consume('{'))
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::ParseError,
                    .message = "Expected JSON object for language entry."
                });
            }

            bo::LanguageCodeStats stats;
            stats.language = std::move(languageName);

            reader.skipWhitespace();
            if (reader.consume('}'))
            {
                return stats;
            }

            while (true)
            {
                auto field = reader.parseString();
                if (!field) return std::unexpected(field.error());
                if (!reader.consume(':'))
                {
                    return std::unexpected(bo::PluginError{
                        .code = bo::PluginErrorCode::ParseError,
                        .message = "Expected ':' after language field name."
                    });
                }

                if (*field == "code")
                {
                    auto v = reader.parseUint64();
                    if (!v) return std::unexpected(v.error());
                    stats.code = *v;
                }
                else if (*field == "comments")
                {
                    auto v = reader.parseUint64();
                    if (!v) return std::unexpected(v.error());
                    stats.comments = *v;
                }
                else if (*field == "blanks")
                {
                    auto v = reader.parseUint64();
                    if (!v) return std::unexpected(v.error());
                    stats.blanks = *v;
                }
                else if (*field == "reports")
                {
                    auto count = reader.countArrayElements(1);
                    if (!count) return std::unexpected(count.error());
                    stats.files = *count;
                }
                else
                {
                    if (auto skipped = reader.skipValue(1); !skipped)
                    {
                        return std::unexpected(skipped.error());
                    }
                }

                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume('}')) break;
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::ParseError,
                    .message = "Expected ',' or '}' in language JSON object."
                });
            }

            stats.lines = stats.code + stats.comments + stats.blanks;
            return stats;
        }
    } // namespace

    std::expected<bo::CodeStatsReport, bo::PluginError>
    TokeiJsonParser::parse(const std::string_view jsonText)
    {
        JsonReader reader(jsonText);
        if (!reader.consume('{'))
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ParseError,
                .message = "Tokei output did not start with a JSON object."
            });
        }

        bo::CodeStatsReport report;
        reader.skipWhitespace();
        if (!reader.consume('}'))
        {
            while (true)
            {
                auto langName = reader.parseString();
                if (!langName) return std::unexpected(langName.error());
                if (!reader.consume(':'))
                {
                    return std::unexpected(bo::PluginError{
                        .code = bo::PluginErrorCode::ParseError,
                        .message = "Expected ':' after top-level language key."
                    });
                }

                if (*langName == "Total")
                {
                    // Tokei emits a top-level "Total" summary object alongside individual languages.
                    // Skip it and aggregate totals directly from the language entries to avoid double counting.
                    if (auto skipped = reader.skipValue(1); !skipped)
                    {
                        return std::unexpected(skipped.error());
                    }
                }
                else
                {
                    auto langStats = parseLanguageObject(reader, std::move(*langName));
                    if (!langStats) return std::unexpected(langStats.error());

                    if (langStats->files > 0 || langStats->lines > 0)
                    {
                        report.totalFiles += langStats->files;
                        report.totalCode += langStats->code;
                        report.totalComments += langStats->comments;
                        report.totalBlanks += langStats->blanks;
                        report.totalLines += langStats->lines;
                        report.languages.push_back(std::move(*langStats));
                    }
                }

                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume('}')) break;
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::ParseError,
                    .message = "Expected ',' or '}' in top-level Tokei JSON object."
                });
            }
        }

        reader.skipWhitespace();
        if (!reader.eof())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ParseError,
                .message = "Unexpected trailing characters after Tokei JSON object."
            });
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
        return report;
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
