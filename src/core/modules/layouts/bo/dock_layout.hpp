#pragma once

#include <vector>

namespace gf::layouts::bo
{
    enum class TerminalPosition { UnderMain, Top, Bottom, Tabbed };

    /// User choices, independent of visibility, screen size and temporary file history views.
    struct DockLayout
    {
        bool inspectorLeft = false;
        TerminalPosition terminal = TerminalPosition::UnderMain;
        bool inspectorHidden = false;
        bool locked = false;

        bool operator==(const DockLayout&) const = default;
    };

    // The main pane hosts history or its diff. The inspector hosts commit details or the working tree.
    enum class DockKind { Main, Inspector, Terminal, Horizontal, Vertical, Tabs };

    struct DockNode
    {
        DockKind kind;
        std::vector<DockNode> children{};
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
        DockRect inspector;
        DockRect terminal;
        DockRect inspectorHandle;
        DockRect terminalHandle;
    };
} // namespace gf::layouts::bo
