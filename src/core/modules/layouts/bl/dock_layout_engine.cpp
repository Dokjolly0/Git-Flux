#include "core/modules/layouts/bl/dock_layout_engine.hpp"

#include "core/modules/session/bo/session_layout.hpp"

#include <algorithm>

namespace gf::layouts::bl
{
    using namespace bo;

    bool movePanel(DockLayout& layout, const std::string_view panel, const std::string_view destination)
    {
        if (layout.locked) return false;
        if (panel == "inspector")
        {
            if (destination != "left" && destination != "right") return false;
            layout.inspectorLeft = destination == "left";
            layout.inspectorHidden = false;
        }
        else if (panel == "terminal")
        {
            if (destination == "under") layout.terminal = TerminalPosition::UnderMain;
            else if (destination == "top") layout.terminal = TerminalPosition::Top;
            else if (destination == "bottom") layout.terminal = TerminalPosition::Bottom;
            else if (destination == "tabs")
            {
                layout.terminal = TerminalPosition::Tabbed;
                layout.inspectorHidden = false;
            }
            else return false;
        }
        else return false;
        return true;
    }

    DockNode compose(const DockLayout& layout, const DockViewport& view)
    {
        // File/line history needs a full-height sidebar containing its graph and inspector. Keep the
        // user's underlying layout untouched, including a terminal that normally shares the inspector.
        const bool left = view.diffSidebar ? !view.diffSidebarRight : layout.inspectorLeft;
        const auto position = view.diffSidebar ? TerminalPosition::UnderMain : layout.terminal;
        DockNode main{DockKind::Main};
        const DockNode terminal{DockKind::Terminal};
        DockNode side{DockKind::Inspector};
        if (position == TerminalPosition::Tabbed)
        {
            side = {DockKind::Tabs, {side, terminal}};
        }
        else if (view.terminalVisible && position == TerminalPosition::UnderMain)
        {
            main = {DockKind::Vertical, {main, terminal}};
        }

        if (view.diffSidebar || !layout.inspectorHidden || position == TerminalPosition::Tabbed)
        {
            main = left ? DockNode{DockKind::Horizontal, {side, main}}
                        : DockNode{DockKind::Horizontal, {main, side}};
        }
        if (view.terminalVisible && position == TerminalPosition::Top)
            return {DockKind::Vertical, {terminal, main}};
        if (view.terminalVisible && position == TerminalPosition::Bottom)
            return {DockKind::Vertical, {main, terminal}};
        return main;
    }

    namespace
    {
        // Keep both panes on screen even while the host is smaller than their combined minima
        // (e.g. during startup). Never write these temporary sizes back as user preferences.
        int fit(const int preferred, const int available, const int minimum, const int reserved)
        {
            if (available < minimum + reserved) return available * minimum / (minimum + reserved);
            return std::clamp(preferred, minimum, available - reserved);
        }

        void place(const DockNode& node, const DockRect area, const DockViewport& view, DockFrames& frames)
        {
            constexpr int handleSize = 6;
            switch (node.kind)
            {
            case DockKind::Main: frames.main = area; return;
            case DockKind::Inspector: frames.inspector = area; return;
            case DockKind::Terminal: frames.terminal = area; return;
            case DockKind::Tabs:
                for (const auto& child : node.children) place(child, area, view, frames);
                return;
            case DockKind::Horizontal:
            {
                const auto& first = node.children.front();
                const bool left = first.kind == DockKind::Inspector || first.kind == DockKind::Tabs;
                const auto& side = left ? first : node.children.back();
                const int gap = std::min(handleSize, area.width);
                const int available = area.width - gap;
                const int preferred = view.diffSidebar
                    ? (view.inspectorWidth > 0 ? view.inspectorWidth : area.width / 3)
                    : session::bo::clampInspectorWidth(view.inspectorWidth);
                const int minimum = view.diffSidebar ? session::bo::kMinDiffSidebarWidth
                    : (side.kind == DockKind::Tabs ? 480 : session::bo::kMinInspectorWidth);
                const int width = fit(preferred, available, minimum, 480);
                const int firstWidth = left ? width : available - width;
                frames.inspectorHandle = {area.x + firstWidth, area.y, gap, area.height};
                place(first, {area.x, area.y, firstWidth, area.height}, view, frames);
                place(node.children.back(), {area.x + firstWidth + gap, area.y, available - firstWidth, area.height},
                      view, frames);
                return;
            }
            case DockKind::Vertical:
            {
                const bool top = node.children.front().kind == DockKind::Terminal;
                const int gap = std::min(handleSize, area.height);
                const int available = area.height - gap;
                const int preferred = view.terminalMaximized ? static_cast<int>(area.height * 0.7)
                                                             : session::bo::clampTerminalHeight(view.terminalHeight);
                const auto& aboveOrBelow = top ? node.children.back() : node.children.front();
                // A full-width terminal shares height with the inspector as well as the graph.
                const int reserved = aboveOrBelow.kind == DockKind::Horizontal ? 360 : 160;
                const int height = fit(preferred, available, session::bo::kMinTerminalHeight, reserved);
                const int firstHeight = top ? height : available - height;
                frames.terminalHandle = {area.x, area.y + firstHeight, area.width, gap};
                place(node.children.front(), {area.x, area.y, area.width, firstHeight}, view, frames);
                place(node.children.back(), {area.x, area.y + firstHeight + gap, area.width, available - firstHeight},
                      view, frames);
                return;
            }
            }
        }
    } // namespace

    DockFrames arrange(const DockLayout& layout, const DockViewport& view)
    {
        DockFrames frames;
        place(compose(layout, view), {0, 0, std::max(0, view.width), std::max(0, view.height)}, view, frames);
        return frames;
    }
} // namespace gf::layouts::bl
