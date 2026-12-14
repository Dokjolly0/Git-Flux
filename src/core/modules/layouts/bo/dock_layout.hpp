#pragma once

#include <vector>

namespace gf::layouts::bo
{
    enum class TerminalPosition { UnderMain, Top, Bottom, Tabbed };
    enum class DiffPosition { Replace, Left, Right, Top, Bottom, Tabbed };
    // Default staging follows WIP selection. Default operations are hidden.
    enum class ToolPosition { Default, WithInspector, Opposite };

    /// User choices, independent of visibility, screen size and temporary file history views.
    struct DockLayout
    {
        bool inspectorLeft = false;
        TerminalPosition terminal = TerminalPosition::UnderMain;
        bool inspectorHidden = false;
        bool locked = false;
        DiffPosition diff = DiffPosition::Replace;
        ToolPosition staging = ToolPosition::Default;
        ToolPosition operations = ToolPosition::Default;
        int inspectorWidth = 0; // 0 uses the legacy application preference
        int terminalHeight = 0;
        int auxiliaryWidth = 370;
        int diffWidth = 0;  // 0 = half of the review area
        int diffHeight = 0;

        [[nodiscard]] bool inspectorHasTabs() const
        {
            return terminal == TerminalPosition::Tabbed || staging == ToolPosition::WithInspector
                || operations == ToolPosition::WithInspector;
        }

        bool operator==(const DockLayout&) const = default;
    };

    enum class DockKind { Main, Diff, Inspector, Terminal, Staging, Operations, Horizontal, Vertical, Tabs };
    enum class DockSplit { None, Inspector, Auxiliary, Terminal, Review };

    struct DockNode
    {
        DockKind kind;
        std::vector<DockNode> children{};
        DockSplit split = DockSplit::None;
        bool sizedFirst = false; // which child owns the preferred size
    };

    struct DockViewport
    {
        int width;
        int height;
        int inspectorWidth;
        int terminalHeight;
        bool terminalVisible;
        bool terminalMaximized;
        bool diffSidebar;
        bool diffSidebarRight;
        bool diffOpen = false;
    };

    struct DockRect
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;

        bool operator==(const DockRect&) const = default;
    };

    struct DockFrames
    {
        DockRect main;
        DockRect diff;
        DockRect inspector;
        DockRect terminal;
        DockRect staging;
        DockRect operations;
        DockRect auxiliary;
        DockRect inspectorHandle;
        DockRect terminalHandle;
        DockRect auxiliaryHandle;
        DockRect reviewHandle;
        bool reviewStacked = false;
    };
} // namespace gf::layouts::bo
