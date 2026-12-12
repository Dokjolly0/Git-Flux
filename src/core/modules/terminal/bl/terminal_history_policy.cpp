#include "core/modules/terminal/bl/terminal_history_policy.hpp"

#include "core/modules/terminal/bo/terminal_history_models.hpp"

#include <cctype>
#include <regex>
#include <string>

namespace gf::terminal::bl
{
    namespace
    {
        [[nodiscard]] bool isBlank(const std::string_view text) noexcept
        {
            for (const char c : text)
            {
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
            }
            return true;
        }

        [[nodiscard]] bool isSchemeChar(const char c) noexcept
        {
            return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '+' || c == '.' || c == '-';
        }

        [[nodiscard]] bool isUrlCredentialChar(const char c) noexcept
        {
            return c != '/' && c != '@' && std::isspace(static_cast<unsigned char>(c)) == 0;
        }

        // A password in a URL: scheme://user:password@host. Scanned by hand: as a regex it is quadratic in the
        // line length, and MSVC's std::regex gives up on a few KB with error_complexity.
        [[nodiscard]] bool containsUrlPassword(const std::string_view line) noexcept
        {
            for (std::size_t sep = line.find("://"); sep != std::string_view::npos; sep = line.find("://", sep + 3))
            {
                // The scheme: letters, digits, + . - right before "://", starting with a letter
                std::size_t schemeStart = sep;
                while (schemeStart > 0 && isSchemeChar(line[schemeStart - 1])) --schemeStart;
                while (schemeStart < sep && std::isalpha(static_cast<unsigned char>(line[schemeStart])) == 0)
                {
                    ++schemeStart;
                }
                if (schemeStart == sep) continue;

                std::size_t i = sep + 3;
                const std::size_t userStart = i;
                while (i < line.size() && isUrlCredentialChar(line[i]) && line[i] != ':') ++i;
                if (i == userStart || i >= line.size() || line[i] != ':') continue;
                const std::size_t passwordStart = ++i;
                while (i < line.size() && isUrlCredentialChar(line[i])) ++i;
                if (i > passwordStart && i < line.size() && line[i] == '@') return true;
            }
            return false;
        }

        [[nodiscard]] const std::regex& tokenPattern()
        {
            // Compiled once. Every alternative starts with a fixed prefix, so a search stays linear in the line length.
            // Kept to patterns that are unambiguous in a command line, to avoid hiding ordinary commands.
            static const std::regex pattern(
                // GitHub tokens
                R"(\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}))"
                // GitLab personal access token
                R"(|\bglpat-[A-Za-z0-9_\-]{20,})"
                // AWS access key id
                R"(|\bAKIA[0-9A-Z]{16}\b)"
                // Slack tokens
                R"(|\bxox[abprs]-[A-Za-z0-9\-]{10,})"
                // OpenAI-style / Anthropic-style API keys
                R"(|\bsk-[A-Za-z0-9_\-]{20,})"
                // PEM private keys
                R"(|-----BEGIN [A-Z ]*PRIVATE KEY-----)",
                std::regex::ECMAScript | std::regex::optimize);
            return pattern;
        }
    } // namespace

    bool TerminalHistoryPolicy::containsLikelySecret(const std::string_view line)
    {
        if (containsUrlPassword(line)) return true;
        try
        {
            return std::regex_search(line.begin(), line.end(), tokenPattern());
        }
        catch (const std::regex_error&)
        {
            // A line the regex engine cannot scan is not worth the risk: keep it in memory only
            return true;
        }
    }

    HistoryDecision TerminalHistoryPolicy::decide(const std::string_view rawLine)
    {
        if (isBlank(rawLine)) return HistoryDecision::Skip;
        if (rawLine.front() == ' ' || rawLine.front() == '\t') return HistoryDecision::Skip;
        if (rawLine.size() > bo::kMaxPersistedCommandBytes) return HistoryDecision::MemoryOnly;
        if (containsLikelySecret(rawLine)) return HistoryDecision::MemoryOnly;
        return HistoryDecision::Persist;
    }
} // namespace gf::terminal::bl
