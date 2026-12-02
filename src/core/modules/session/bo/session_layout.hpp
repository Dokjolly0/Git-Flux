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

        bool operator==(const SessionLayout&) const = default;
    };
} // namespace gf::session::bo
