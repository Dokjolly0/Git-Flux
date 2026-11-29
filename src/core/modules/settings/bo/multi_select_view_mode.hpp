#pragma once

#include <optional>
#include <string_view>

namespace gf::settings::bo
{
    /// How the file list is presented when several commits (possibly on different branches)
    /// are selected in the history graph.
    enum class MultiSelectViewMode
    {
        Total,    // aggregated changes of all selected commits
        ByCommit  // changes grouped per commit
    };

    inline constexpr MultiSelectViewMode kDefaultMultiSelectViewMode = MultiSelectViewMode::Total;

    /// Persisted value; matches the identifiers already used by the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const MultiSelectViewMode mode) noexcept
    {
        switch (mode)
        {
        case MultiSelectViewMode::Total: return "total";
        case MultiSelectViewMode::ByCommit: return "by_commit";
        }
        return "total";
    }

    [[nodiscard]] constexpr std::optional<MultiSelectViewMode> parseMultiSelectViewMode(
        const std::string_view code) noexcept
    {
        if (code == "total") return MultiSelectViewMode::Total;
        if (code == "by_commit") return MultiSelectViewMode::ByCommit;
        return std::nullopt;
    }
} // namespace gf::settings::bo
