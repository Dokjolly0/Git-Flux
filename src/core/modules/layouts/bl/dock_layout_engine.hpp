#pragma once

#include "core/modules/layouts/bo/dock_layout.hpp"

#include <string_view>

namespace gf::layouts::bl
{
    // Stable panel and destination ids shared by the drag targets and the keyboard menu.
    [[nodiscard]] bool movePanel(bo::DockLayout& layout, std::string_view panel, std::string_view destination);

    // Build the tree from supported placements only. Tabs share a frame, including when the terminal is hidden.
    [[nodiscard]] bo::DockNode compose(const bo::DockLayout& layout, const bo::DockViewport& view);
    [[nodiscard]] bo::DockFrames arrange(const bo::DockLayout& layout, const bo::DockViewport& view);
} // namespace gf::layouts::bl
