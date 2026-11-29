#pragma once

#include <optional>
#include <string_view>

namespace gf::settings::bo
{
    /// Which commits can be selected together in the history graph.
    enum class MultiSelectScope
    {
        SingleBranch, // only commits on the same line (--first-parent) of one branch
        CrossBranch   // commits of different branches can be selected and compared
    };

    inline constexpr MultiSelectScope kDefaultMultiSelectScope = MultiSelectScope::SingleBranch;

    /// Persisted value; also the identifier used by the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const MultiSelectScope scope) noexcept
    {
        switch (scope)
        {
        case MultiSelectScope::SingleBranch: return "single_branch";
        case MultiSelectScope::CrossBranch: return "cross_branch";
        }
        return "single_branch";
    }

    [[nodiscard]] constexpr std::optional<MultiSelectScope> parseMultiSelectScope(const std::string_view code) noexcept
    {
        if (code == "single_branch") return MultiSelectScope::SingleBranch;
        if (code == "cross_branch") return MultiSelectScope::CrossBranch;
        return std::nullopt;
    }
} // namespace gf::settings::bo
