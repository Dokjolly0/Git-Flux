#include "core/modules/layouts/bl/dock_layout_engine.hpp"

#include "core/modules/session/bo/session_layout.hpp"

#include <algorithm>
#include <utility>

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
        else if (panel == "graph" && (destination == "beforeInspector" || destination == "afterInspector"))
        {
            layout.inspectorLeft = destination == "afterInspector";
            layout.inspectorHidden = false;
        }
        else if (panel == "diff" || panel == "graph")
        {
            const bool graph = panel == "graph";
            if (destination == "left") layout.diff = graph ? DiffPosition::Right : DiffPosition::Left;
            else if (destination == "right") layout.diff = graph ? DiffPosition::Left : DiffPosition::Right;
            else if (destination == "top") layout.diff = graph ? DiffPosition::Bottom : DiffPosition::Top;
            else if (destination == "bottom") layout.diff = graph ? DiffPosition::Top : DiffPosition::Bottom;
            else if (destination == "tabs") layout.diff = DiffPosition::Tabbed;
            else if (destination == "replace" && !graph) layout.diff = DiffPosition::Replace;
            else return false;
        }
        else if (panel == "staging" || panel == "operations")
        {
            auto& tool = panel == "staging" ? layout.staging : layout.operations;
            if (destination == "tabs")
            {
                tool = ToolPosition::WithInspector;
                layout.inspectorHidden = false;
            }
            else if (destination == "opposite") tool = ToolPosition::Opposite;
            else if (destination == "default") tool = ToolPosition::Default;
            else return false;
        }
        else return false;
        return true;
    }

    namespace
    {
        constexpr int handleSize = 6;
        constexpr int toolMinimum = session::bo::kMinInspectorWidth;

        DockNode split(DockNode flexible, DockNode sized, DockKind axis, DockSplit role, bool first)
        {
            DockNode node{axis, {}, role, first};
            if (first) std::swap(flexible, sized);
            node.children.push_back(std::move(flexible));
            node.children.push_back(std::move(sized));
            return node;
        }

        DockNode review(DiffPosition position)
        {
            if (position == DiffPosition::Replace || position == DiffPosition::Tabbed)
                return {DockKind::Tabs, {{DockKind::Main}, {DockKind::Diff}}};
            const bool stacked = position == DiffPosition::Top || position == DiffPosition::Bottom;
            const bool first = position == DiffPosition::Left || position == DiffPosition::Top;
            return split({DockKind::Main}, {DockKind::Diff}, stacked ? DockKind::Vertical : DockKind::Horizontal,
                         DockSplit::Review, first);
        }

        DockNode tools(const DockLayout& layout, const ToolPosition group)
        {
            DockNode node{DockKind::Tabs};
            if (group == ToolPosition::WithInspector)
            {
                node.children.push_back({DockKind::Inspector});
                if (layout.terminal == TerminalPosition::Tabbed) node.children.push_back({DockKind::Terminal});
            }
            if (layout.staging == group) node.children.push_back({DockKind::Staging});
            if (layout.operations == group) node.children.push_back({DockKind::Operations});
            if (node.children.size() == 1) return std::move(node.children.front());
            return node;
        }

        bool hasAuxiliary(const DockLayout& layout)
        {
            return layout.staging == ToolPosition::Opposite || layout.operations == ToolPosition::Opposite;
        }

        // Temporary constraints while resizing must not overwrite preferred sizes.
        int fit(int preferred, int available, int minimum, int reserved)
        {
            if (available < minimum + reserved) return available * minimum / (minimum + reserved);
            return std::clamp(preferred, minimum, available - reserved);
        }

        void place(const DockNode& node, DockRect area, const DockLayout& layout,
                   const DockViewport& view, DockFrames& frames)
        {
            switch (node.kind)
            {
            case DockKind::Main: frames.main = area; return;
            case DockKind::Diff: frames.diff = area; return;
            case DockKind::Inspector: frames.inspector = area; return;
            case DockKind::Terminal: frames.terminal = area; return;
            case DockKind::Staging: frames.staging = area; return;
            case DockKind::Operations: frames.operations = area; return;
            case DockKind::Tabs:
                for (const auto& child : node.children) place(child, area, layout, view, frames);
                return;
            case DockKind::Horizontal:
            case DockKind::Vertical:
                break;
            }

            // Stack narrow reviews instead of sacrificing either the graph or the diff toolbar.
            const bool vertical = node.kind == DockKind::Vertical
                || (node.split == DockSplit::Review && area.width < 760);
            const int length = vertical ? area.height : area.width;
            const int gap = std::min(handleSize, length);
            const int available = length - gap;
            int size = 0;
            DockRect* handle = nullptr;
            switch (node.split)
            {
            case DockSplit::Inspector:
            {
                const int preferred = view.diffSidebar
                    ? (view.inspectorWidth > 0 ? view.inspectorWidth : area.width / 3)
                    : session::bo::clampInspectorWidth(view.inspectorWidth);
                const bool extra = hasAuxiliary(layout);
                const int minimum = view.diffSidebar ? session::bo::kMinDiffSidebarWidth
                    : (layout.terminal == TerminalPosition::Tabbed && !extra ? 480 : toolMinimum);
                size = fit(preferred, available, minimum, extra ? 390 + handleSize + toolMinimum : 480);
                handle = &frames.inspectorHandle;
                break;
            }
            case DockSplit::Auxiliary:
                size = fit(session::bo::clampInspectorWidth(layout.auxiliaryWidth), available, toolMinimum, 390);
                handle = &frames.auxiliaryHandle;
                break;
            case DockSplit::Terminal:
            {
                const int preferred = view.terminalMaximized ? static_cast<int>(area.height * 0.7)
                                                             : session::bo::clampTerminalHeight(view.terminalHeight);
                const bool twoPanes = view.diffOpen && layout.diff != DiffPosition::Replace
                    && layout.diff != DiffPosition::Tabbed;
                const auto sibling = node.children[node.sizedFirst ? 1 : 0].split;
                const bool fullWidth = sibling == DockSplit::Inspector || sibling == DockSplit::Auxiliary;
                const int reserved = fullWidth ? 360 : (twoPanes ? 326 : 160);
                size = fit(preferred, available, session::bo::kMinTerminalHeight, reserved);
                handle = &frames.terminalHandle;
                break;
            }
            case DockSplit::Review:
            {
                frames.reviewStacked = vertical;
                const int preferred = vertical ? layout.diffHeight : layout.diffWidth;
                size = fit(preferred > 0 ? preferred : available / 2, available,
                           vertical ? 160 : 390, vertical ? 160 : 350);
                handle = &frames.reviewHandle;
                break;
            }
            case DockSplit::None: return;
            }
            const int first = node.sizedFirst ? size : available - size;
            auto a = area;
            auto b = area;
            if (vertical)
            {
                a.height = first;
                b.y += first + gap;
                b.height = available - first;
                *handle = {area.x, area.y + first, area.width, gap};
            }
            else
            {
                a.width = first;
                b.x += first + gap;
                b.width = available - first;
                *handle = {area.x + first, area.y, gap, area.height};
            }
            if (node.split == DockSplit::Auxiliary) frames.auxiliary = node.sizedFirst ? a : b;
            place(node.children.front(), a, layout, view, frames);
            place(node.children.back(), b, layout, view, frames);
        }

        DockLayout effectiveLayout(const DockLayout& layout, const DockViewport& view)
        {
            if (!view.diffSidebar) return layout;
            DockLayout temporary;
            temporary.inspectorLeft = !view.diffSidebarRight;
            return temporary;
        }
    } // namespace

    DockNode compose(const DockLayout& choices, const DockViewport& view)
    {
        const auto layout = effectiveLayout(choices, view);
        DockNode main = view.diffOpen ? review(layout.diff) : DockNode{DockKind::Main};
        if (view.terminalVisible && layout.terminal == TerminalPosition::UnderMain)
            main = split(std::move(main), {DockKind::Terminal}, DockKind::Vertical, DockSplit::Terminal, false);
        if (hasAuxiliary(layout))
            main = split(std::move(main), tools(layout, ToolPosition::Opposite), DockKind::Horizontal,
                         DockSplit::Auxiliary, !layout.inspectorLeft);
        if (!layout.inspectorHidden || layout.inspectorHasTabs())
            main = split(std::move(main), tools(layout, ToolPosition::WithInspector), DockKind::Horizontal,
                         DockSplit::Inspector, layout.inspectorLeft);
        if (view.terminalVisible && (layout.terminal == TerminalPosition::Top || layout.terminal == TerminalPosition::Bottom))
            main = split(std::move(main), {DockKind::Terminal}, DockKind::Vertical, DockSplit::Terminal,
                         layout.terminal == TerminalPosition::Top);
        return main;
    }

    DockFrames arrange(const DockLayout& layout, const DockViewport& view)
    {
        DockFrames frames;
        place(compose(layout, view), {0, 0, std::max(0, view.width), std::max(0, view.height)},
              effectiveLayout(layout, view), view, frames);
        return frames;
    }
} // namespace gf::layouts::bl
