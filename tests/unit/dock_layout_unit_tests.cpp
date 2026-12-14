#include <catch2/catch_test_macros.hpp>

#include "core/modules/layouts/bl/dock_layout_engine.hpp"

#include <algorithm>
#include <array>

namespace
{
    using namespace gf::layouts::bo;
    using namespace gf::layouts::bl;

    constexpr DockViewport desktop{1200, 800, 420, 280, true, false, false, false};

    int count(const DockNode& node, DockKind kind)
    {
        int n = node.kind == kind ? 1 : 0;
        for (const auto& child : node.children) n += count(child, kind);
        return n;
    }
}

TEST_CASE("Classic docking retains the inspector and terminal sizes", "[dock]")
{
    DockLayout layout;
    auto frames = arrange(layout, desktop);
    CHECK(frames.main == DockRect{0, 0, 774, 514});
    CHECK(frames.terminal == DockRect{0, 520, 774, 280});
    CHECK(frames.inspector == DockRect{780, 0, 420, 800});
    REQUIRE(movePanel(layout, "inspector", "left"));
    frames = arrange(layout, desktop);
    CHECK(frames.main.x == 426);
    CHECK(frames.inspector.x == 0);
    CHECK(frames.terminal.x == 426);

    REQUIRE(movePanel(layout, "terminal", "top"));
    frames = arrange(layout, desktop);
    CHECK(frames.terminal == DockRect{0, 0, 1200, 280});
    CHECK(frames.inspector == DockRect{0, 286, 420, 514});
    REQUIRE(movePanel(layout, "terminal", "bottom"));
    CHECK(arrange(layout, desktop).terminal == DockRect{0, 520, 1200, 280});

    layout.inspectorHidden = true;
    CHECK(arrange(layout, desktop).main.width == desktop.width);
    REQUIRE(movePanel(layout, "terminal", "tabs"));
    CHECK_FALSE(layout.inspectorHidden);
    frames = arrange(layout, desktop);
    CHECK(frames.terminal == frames.inspector);
    CHECK(frames.terminalHandle == DockRect{});
    CHECK(frames.inspector.width >= 480);
}

TEST_CASE("Docking rejects unknown destinations and locked moves without touching the tree", "[dock]")
{
    DockLayout layout;
    CHECK_FALSE(movePanel(layout, "main", "bottom"));
    CHECK_FALSE(movePanel(layout, "terminal", "left"));
    CHECK_FALSE(movePanel(layout, "inspector", "tabs"));
    CHECK(layout == DockLayout{});
    layout.locked = true;
    const auto saved = layout;
    CHECK_FALSE(movePanel(layout, "inspector", "left"));
    CHECK_FALSE(movePanel(layout, "terminal", "top"));
    CHECK(layout == saved);
}

TEST_CASE("File history uses its own side, sizes and split without changing the user layout", "[dock]")
{
    DockLayout layout;
    REQUIRE(movePanel(layout, "terminal", "tabs"));
    auto history = desktop;
    history.diffSidebar = true;
    history.inspectorWidth = 0;
    CHECK(arrange(layout, history).inspector == DockRect{0, 0, 400, 800});
    CHECK(arrange(layout, history).terminal.height == 280);
    history.diffSidebarRight = true;
    history.inspectorWidth = 580;
    CHECK(arrange(layout, history).inspector == DockRect{620, 0, 580, 800});
    CHECK(arrange(layout, desktop).inspector == arrange(layout, desktop).terminal);
}

TEST_CASE("Dock trees contain one instance per panel and tile the viewport without overflow", "[dock]")
{
    for (const auto* side : {"left", "right"})
    for (const auto* position : {"top", "bottom", "under", "tabs"})
    for (const bool visible : {true, false})
    for (const int width : {0, 4, 300, 1120, 1920})
    {
        CAPTURE(side, position, visible, width);
        DockLayout layout;
        REQUIRE(movePanel(layout, "inspector", side));
        REQUIRE(movePanel(layout, "terminal", position));
        const DockViewport view{width, width / 2, 5000, 2000, visible, true, false, false};
        const auto tree = compose(layout, view);
        const bool tabs = layout.terminal == TerminalPosition::Tabbed;
        CHECK(count(tree, DockKind::Main) == 1);
        CHECK(count(tree, DockKind::Inspector) == 1);
        CHECK(count(tree, DockKind::Terminal) == (visible || tabs ? 1 : 0));
        CHECK(count(tree, DockKind::Tabs) == (tabs ? 1 : 0));
        const auto f = arrange(layout, view);
        const std::array rects{f.main, f.inspector, tabs ? DockRect{} : f.terminal, f.inspectorHandle, f.terminalHandle};
        int total = 0;
        for (const auto& r : rects)
        {
            CHECK(std::min({r.x, r.y, r.width, r.height}) >= 0);
            CHECK(r.x + r.width <= view.width);
            CHECK(r.y + r.height <= view.height);
            total += r.width * r.height;
        }
        CHECK(total == view.width * view.height);
        if (width >= 1120)
        {
            CHECK(f.main.width >= 480);
            CHECK(f.main.height >= 160);
        }
    }
}
