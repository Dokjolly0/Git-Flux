#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace gf::settings::bo
{
    /// Whether the terminal dock is shown when the application starts.
    enum class TerminalStartupMode
    {
        Hidden,  // always start with the terminal closed
        Restore, // as it was at the last exit (open or closed, maximized or not)
        Open     // always start with the terminal open
    };

    inline constexpr TerminalStartupMode kDefaultTerminalStartupMode = TerminalStartupMode::Hidden;

    /// Persisted value; also the identifier used by the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const TerminalStartupMode mode) noexcept
    {
        switch (mode)
        {
        case TerminalStartupMode::Hidden: return "hidden";
        case TerminalStartupMode::Restore: return "restore";
        case TerminalStartupMode::Open: return "open";
        }
        return "hidden";
    }

    [[nodiscard]] constexpr std::optional<TerminalStartupMode>
    parseTerminalStartupMode(const std::string_view code) noexcept
    {
        if (code == "hidden") return TerminalStartupMode::Hidden;
        if (code == "restore") return TerminalStartupMode::Restore;
        if (code == "open") return TerminalStartupMode::Open;
        return std::nullopt;
    }

    // Font size of the terminal output and prompt, in pixels
    inline constexpr int kMinTerminalFontSize = 9;
    inline constexpr int kMaxTerminalFontSize = 20;
    inline constexpr int kDefaultTerminalFontSize = 12;

    // Output lines past which a pageable command (git log, git diff...) opens in the built-in pager
    inline constexpr int kMinTerminalPagerThreshold = 5;
    inline constexpr int kMaxTerminalPagerThreshold = 1000;
    inline constexpr int kDefaultTerminalPagerThreshold = 28;

    // Output lines kept per terminal tab; the oldest are dropped past it
    inline constexpr int kMinTerminalScrollbackLines = 500;
    inline constexpr int kMaxTerminalScrollbackLines = 100'000;
    inline constexpr int kDefaultTerminalScrollbackLines = 5000;

    // Distinct commands saved per repository by the terminal history; 0 means unlimited
    inline constexpr int kTerminalHistoryUnlimited = 0;
    inline constexpr int kMinTerminalHistoryMaxEntries = 100;
    inline constexpr int kMaxTerminalHistoryMaxEntries = 1'000'000;
    inline constexpr int kDefaultTerminalHistoryMaxEntries = 10'000;

    [[nodiscard]] constexpr int clampToRange(const int value, const int min, const int max) noexcept
    {
        return value < min ? min : (value > max ? max : value);
    }

    [[nodiscard]] constexpr int clampTerminalFontSize(const int size) noexcept
    {
        return clampToRange(size, kMinTerminalFontSize, kMaxTerminalFontSize);
    }

    [[nodiscard]] constexpr int clampTerminalPagerThreshold(const int lines) noexcept
    {
        return clampToRange(lines, kMinTerminalPagerThreshold, kMaxTerminalPagerThreshold);
    }

    [[nodiscard]] constexpr int clampTerminalScrollbackLines(const int lines) noexcept
    {
        return clampToRange(lines, kMinTerminalScrollbackLines, kMaxTerminalScrollbackLines);
    }

    [[nodiscard]] constexpr int clampTerminalHistoryMaxEntries(const int entries) noexcept
    {
        if (entries <= 0)
        {
            return kTerminalHistoryUnlimited;
        }
        return clampToRange(entries, kMinTerminalHistoryMaxEntries, kMaxTerminalHistoryMaxEntries);
    }

    /// Preferences of the integrated terminal, stored under the "terminal." keys.
    struct TerminalSettings
    {
        // Opening
        TerminalStartupMode startupMode = kDefaultTerminalStartupMode;
        bool openOnRepositoryOpen = false; // show the terminal when the user opens a repository in a new tab

        // Shell used by new terminal tabs: an id of the detected shells; empty = the first one detected
        std::string defaultShell{};

        // Appearance
        int fontSize = kDefaultTerminalFontSize;

        // Behaviour
        bool pagerEnabled = true;
        int pagerThreshold = kDefaultTerminalPagerThreshold;
        int scrollbackLines = kDefaultTerminalScrollbackLines;
        bool inlineSuggestions = true; // ghost text completing the input from the history
        bool smartEnter = true;        // Enter starts a new line while the shell would wait for more input

        // History: commands run in each repository's terminal are saved and restored at the next start
        bool historyEnabled = true;
        int historyMaxEntries = kDefaultTerminalHistoryMaxEntries;

        /// The same settings with every number inside its limits.
        [[nodiscard]] TerminalSettings normalized() const
        {
            TerminalSettings out = *this;
            out.fontSize = clampTerminalFontSize(fontSize);
            out.pagerThreshold = clampTerminalPagerThreshold(pagerThreshold);
            out.scrollbackLines = clampTerminalScrollbackLines(scrollbackLines);
            out.historyMaxEntries = clampTerminalHistoryMaxEntries(historyMaxEntries);
            return out;
        }

        auto operator<=>(const TerminalSettings&) const = default;
    };
} // namespace gf::settings::bo
