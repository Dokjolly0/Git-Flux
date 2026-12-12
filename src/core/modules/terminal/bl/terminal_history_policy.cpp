#include "core/modules/terminal/bl/terminal_history_policy.hpp"

#include "core/modules/terminal/bo/terminal_history_models.hpp"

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

        [[nodiscard]] const std::regex& secretPattern()
        {
            // Compiled once. Kept to patterns that are unambiguous in a command line, to avoid hiding ordinary commands.
            static const std::regex pattern(
                // Password in a URL: scheme://user:password@host
                R"([A-Za-z][A-Za-z0-9+.\-]*://[^\s/@:]+:[^\s/@]+@)"
                // GitHub tokens
                R"(|\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}))"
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
        return std::regex_search(line.begin(), line.end(), secretPattern());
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
