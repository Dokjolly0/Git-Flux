#pragma once

#include "core/modules/repositories/bo/repository_id.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::session::bo
{
    /// How the tabs of the last session were opened: it decides how they are reopened (a workspace and a group
    /// come back with their name, color and member menus; single repositories come back as plain tabs).
    enum class LastSessionKind
    {
        Single,
        Group,
        Workspace
    };

    [[nodiscard]] constexpr std::string_view toCode(const LastSessionKind kind) noexcept
    {
        switch (kind)
        {
        case LastSessionKind::Single: return "single";
        case LastSessionKind::Group: return "group";
        case LastSessionKind::Workspace: return "workspace";
        }
        return "single";
    }

    [[nodiscard]] constexpr std::optional<LastSessionKind> parseLastSessionKind(const std::string_view code) noexcept
    {
        if (code == "single") return LastSessionKind::Single;
        if (code == "group") return LastSessionKind::Group;
        if (code == "workspace") return LastSessionKind::Workspace;
        return std::nullopt;
    }

    /// The tabs open when the application was last closed, reopened at the next startup.
    struct LastSession
    {
        LastSessionKind kind = LastSessionKind::Single;
        std::string sourceId{}; // group or workspace id; empty for Single
        std::vector<repositories::bo::RepositoryId> openRepositoryIds{}; // in tab order
        std::optional<repositories::bo::RepositoryId> activeRepositoryId{};

        /// No tab open: the next startup shows the Home.
        [[nodiscard]] bool empty() const noexcept { return openRepositoryIds.empty(); }

        bool operator==(const LastSession&) const = default;
    };
} // namespace gf::session::bo
