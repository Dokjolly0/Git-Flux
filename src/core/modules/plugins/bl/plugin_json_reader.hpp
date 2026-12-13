#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

namespace gf::plugins::bl::detail
{
    inline constexpr int kMaxPluginJsonDepth = 64;

    inline void appendUtf8CodePoint(std::string& out, const std::uint32_t cp)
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

    /// Appends `text` as a JSON string literal (quotes included), escaping quotes, backslashes and controls.
    inline void appendJsonString(std::string& out, const std::string_view text)
    {
        out.push_back('"');
        for (const char c : text)
        {
            switch (c)
            {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (static_cast<unsigned char>(c) < 0x20u)
                {
                    char buffer[8];
                    std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out.append(buffer);
                }
                else
                {
                    out.push_back(c);
                }
            }
        }
        out.push_back('"');
    }

    /// Minimal, zero-dependency, depth-limited JSON reader for plugin stdout parsers.
    class PluginJsonReader
    {
    public:
        explicit PluginJsonReader(const std::string_view input) noexcept
            : input_(input)
        {
        }

        void skipWhitespace() noexcept
        {
            while (pos_ < input_.size())
            {
                const char c = input_[pos_];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
                else break;
            }
        }

        [[nodiscard]] bool eof() const noexcept { return pos_ >= input_.size(); }
        [[nodiscard]] char peek() const noexcept { return pos_ < input_.size() ? input_[pos_] : '\0'; }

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
            if (eof() || input_[pos_] != '"') return fail("Expected JSON string.");
            ++pos_;

            std::string result;
            while (pos_ < input_.size())
            {
                const char c = input_[pos_++];
                if (c == '"') return result;
                if (static_cast<unsigned char>(c) < 0x20u) return fail("Unescaped control character in JSON string.");
                if (c != '\\')
                {
                    result.push_back(c);
                    continue;
                }
                if (pos_ >= input_.size()) return fail("Unterminated escape sequence in JSON string.");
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
                            if (*lo < 0xDC00u || *lo > 0xDFFFu) return fail("Invalid UTF-16 low surrogate.");
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (*lo - 0xDC00u));
                        }
                        else
                        {
                            return fail("Missing UTF-16 low surrogate.");
                        }
                    }
                    else if (cp >= 0xDC00u && cp <= 0xDFFFu)
                    {
                        return fail("Unexpected UTF-16 low surrogate.");
                    }
                    appendUtf8CodePoint(result, cp);
                    break;
                }
                default: return fail("Invalid escape character in JSON string.");
                }
            }
            return fail("Unterminated JSON string.");
        }

        [[nodiscard]] std::expected<std::uint64_t, bo::PluginError> parseUint64()
        {
            skipWhitespace();
            if (eof()) return fail("Expected JSON integer.");
            const std::size_t start = pos_;
            if (input_[pos_] == '-') return fail("Expected non-negative JSON integer.");
            while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_])) != 0) ++pos_;
            if (pos_ == start) return fail("Invalid JSON integer.");
            std::uint64_t value = 0;
            const auto [ptr, ec] = std::from_chars(input_.data() + start, input_.data() + pos_, value);
            if (ec != std::errc{} || ptr != input_.data() + pos_) return fail("JSON integer out of range.");
            return value;
        }

        [[nodiscard]] std::expected<double, bo::PluginError> parseNumber()
        {
            skipWhitespace();
            const std::size_t start = pos_;
            if (auto s = skipNumber(); !s) return std::unexpected(s.error());
            const std::string token(input_.data() + start, pos_ - start);
            // Parse with the C ("classic") locale so JSON '.' decimal separators work regardless of LC_NUMERIC.
            std::istringstream iss(token);
            iss.imbue(std::locale::classic());
            double val = 0.0;
            iss >> val;
            if (iss.fail() || !iss.eof()) return fail("Invalid JSON floating-point number.");
            return val;
        }

        [[nodiscard]] std::expected<void, bo::PluginError> skipValue(const int depth)
        {
            if (depth > kMaxPluginJsonDepth) return fail("JSON nesting depth exceeded.");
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
                ++pos_;
                skipWhitespace();
                if (consume(']')) return {};
                while (true)
                {
                    if (auto v = skipValue(depth + 1); !v) return v;
                    skipWhitespace();
                    if (consume(',')) continue;
                    if (consume(']')) return {};
                    return fail("Expected ',' or ']' in JSON array.");
                }
            }
            if (c == 't') return consumeLiteral("true");
            if (c == 'f') return consumeLiteral("false");
            if (c == 'n') return consumeLiteral("null");
            if (c == '-' || std::isdigit(static_cast<unsigned char>(c)) != 0) return skipNumber();
            return fail("Unexpected token in JSON input.");
        }

        [[nodiscard]] static std::unexpected<bo::PluginError> fail(std::string message)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ParseError,
                .message = std::move(message)
            });
        }

    private:
        [[nodiscard]] std::expected<std::uint16_t, bo::PluginError> parseHex4()
        {
            if (pos_ + 4 > input_.size()) return fail("Incomplete \\uXXXX escape.");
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
            if (input_.substr(pos_, lit.size()) != lit) return fail("Invalid JSON literal.");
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
            if (input_[pos_] == '0') ++pos_;
            else while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_])) != 0) ++pos_;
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
} // namespace gf::plugins::bl::detail
