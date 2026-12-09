#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace gf::plugins::bo
{
    enum class ChangelogScope
    {
        Unreleased,
        LatestTag,
        AllHistory
    };

    [[nodiscard]] constexpr std::string_view toCode(const ChangelogScope scope) noexcept
    {
        switch (scope)
        {
        case ChangelogScope::Unreleased: return "unreleased";
        case ChangelogScope::LatestTag: return "latest";
        case ChangelogScope::AllHistory: return "all";
        }
        return "unreleased";
    }

    [[nodiscard]] inline std::optional<ChangelogScope> parseChangelogScope(const std::string_view text) noexcept
    {
        if (text == "unreleased") return ChangelogScope::Unreleased;
        if (text == "latest") return ChangelogScope::LatestTag;
        if (text == "all") return ChangelogScope::AllHistory;
        return std::nullopt;
    }

    struct ChangelogOptions
    {
        ChangelogScope scope = ChangelogScope::Unreleased;
        std::string tagName; // optional --tag override (e.g. "v1.2.0")
        bool stripHeader = false;

        [[nodiscard]] bool operator==(const ChangelogOptions&) const = default;
    };

    struct ChangelogReport
    {
        std::string repositoryPath;
        std::string providerPluginId;
        std::string providerVersion;
        ChangelogScope scope = ChangelogScope::Unreleased;
        std::int64_t elapsedMs = 0;
        std::string markdown;
    };
} // namespace gf::plugins::bo
