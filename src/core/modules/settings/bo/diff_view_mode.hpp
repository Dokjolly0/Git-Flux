#pragma once

#include <optional>
#include <string_view>

namespace gf::settings::bo
{
    /// Layout the diff viewer opens with. Blame is not offered as a default: it runs `git blame` on every file.
    enum class DiffViewMode
    {
        Inline, // unified, one column
        Split,  // side by side
        Hunk    // one card per hunk
    };

    inline constexpr DiffViewMode kDefaultDiffViewMode = DiffViewMode::Split;

    /// Persisted value; also the DiffViewModel::viewMode identifier used by the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const DiffViewMode mode) noexcept
    {
        switch (mode)
        {
        case DiffViewMode::Inline: return "inline";
        case DiffViewMode::Split: return "split";
        case DiffViewMode::Hunk: return "hunk";
        }
        return "split";
    }

    [[nodiscard]] constexpr std::optional<DiffViewMode> parseDiffViewMode(const std::string_view code) noexcept
    {
        if (code == "inline") return DiffViewMode::Inline;
        if (code == "split") return DiffViewMode::Split;
        if (code == "hunk") return DiffViewMode::Hunk;
        return std::nullopt;
    }
} // namespace gf::settings::bo
