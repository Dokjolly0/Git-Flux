#pragma once

namespace gf::session::bo
{
    // Commit inspector (right pane of the repository view), in pixels
    inline constexpr int kMinInspectorWidth = 350;
    inline constexpr int kMaxInspectorWidth = 650;
    inline constexpr int kDefaultInspectorWidth = 420;

    // Bottom terminal dock, in pixels (the view caps it again to the space actually available)
    inline constexpr int kMinTerminalHeight = 150;
    inline constexpr int kMaxTerminalHeight = 4000;
    inline constexpr int kDefaultTerminalHeight = 280;

    // Sidebar (commit list + commit files) shown next to an open diff, in pixels; 0 = one third of the view
    inline constexpr int kAutoDiffSidebarWidth = 0;
    inline constexpr int kMinDiffSidebarWidth = 360;
    inline constexpr int kMaxDiffSidebarWidth = 4000;
    // Share of the sidebar height taken by the commit list, in thousandths (the files get the rest)
    inline constexpr int kMinDiffSidebarListPermille = 150;
    inline constexpr int kMaxDiffSidebarListPermille = 850;
    inline constexpr int kDefaultDiffSidebarListPermille = 500;

    [[nodiscard]] constexpr int clampDiffSidebarWidth(const int width) noexcept
    {
        if (width <= 0) return kAutoDiffSidebarWidth;
        return width < kMinDiffSidebarWidth ? kMinDiffSidebarWidth : (width > kMaxDiffSidebarWidth ? kMaxDiffSidebarWidth : width);
    }

    [[nodiscard]] constexpr int clampDiffSidebarListPermille(const int permille) noexcept
    {
        return permille < kMinDiffSidebarListPermille
                   ? kMinDiffSidebarListPermille
                   : (permille > kMaxDiffSidebarListPermille ? kMaxDiffSidebarListPermille : permille);
    }

    [[nodiscard]] constexpr int clampInspectorWidth(const int width) noexcept
    {
        return width < kMinInspectorWidth ? kMinInspectorWidth : (width > kMaxInspectorWidth ? kMaxInspectorWidth : width);
    }

    [[nodiscard]] constexpr int clampTerminalHeight(const int height) noexcept
    {
        return height < kMinTerminalHeight ? kMinTerminalHeight : (height > kMaxTerminalHeight ? kMaxTerminalHeight : height);
    }

    /// Normal (not maximized) geometry of the main window, in virtual desktop coordinates. Whether it still
    /// fits the current screens is the desktop layer's business.
    struct WindowGeometry
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool maximized = false;

        /// False until the window has been saved once.
        [[nodiscard]] constexpr bool hasSize() const noexcept { return width > 0 && height > 0; }

        bool operator==(const WindowGeometry&) const = default;
    };

    /// Window and panel sizes, the same for every tab and session.
    struct SessionLayout
    {
        WindowGeometry window{};
        int inspectorWidth = kDefaultInspectorWidth;
        int terminalHeight = kDefaultTerminalHeight;
        int diffSidebarWidth = kAutoDiffSidebarWidth;
        int diffSidebarListPermille = kDefaultDiffSidebarListPermille;
        // Terminal dock at the last exit: reopened as it was when the terminal startup preference says so
        bool terminalVisible = false;
        bool terminalMaximized = false;

        bool operator==(const SessionLayout&) const = default;
    };
} // namespace gf::session::bo
