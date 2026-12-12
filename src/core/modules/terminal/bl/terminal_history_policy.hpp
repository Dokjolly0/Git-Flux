#pragma once

#include <string_view>

namespace gf::terminal::bl
{
    enum class HistoryDecision
    {
        Skip,       ///< Not recorded at all (empty, or starts with a space like bash's HISTCONTROL=ignorespace)
        MemoryOnly, ///< Kept for the session but never written to disk (likely secret, or too long)
        Persist     ///< Recorded and saved
    };

    class TerminalHistoryPolicy
    {
    public:
        /// Decides what to do with a command line exactly as the user typed it (not trimmed).
        [[nodiscard]] static HistoryDecision decide(std::string_view rawLine);

        /// True when the line contains an obvious credential (URL password, provider token, private key).
        [[nodiscard]] static bool containsLikelySecret(std::string_view line);
    };
} // namespace gf::terminal::bl
