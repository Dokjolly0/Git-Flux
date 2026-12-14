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

TEST_CASE("Graph and diff can swap, stack and share tabs without losing split sizes", "[dock]")
{
    DockLayout layout;
    auto view = desktop;
    view.width = 1600;
    view.diffOpen = true;
    layout.diffWidth = 540;
    layout.diffHeight = 210;
    REQUIRE(movePanel(layout, "diff", "right"));
    auto f = arrange(layout, view);
    CHECK(f.main.x == 0);
    CHECK(f.diff.width == 540);
    CHECK(f.diff.x == f.main.width + f.reviewHandle.width);
    REQUIRE(movePanel(layout, "graph", "right"));
    f = arrange(layout, view);
    CHECK(f.diff.x == 0);
    CHECK(f.main.x == 546);
    view.width = 1120;
    f = arrange(layout, view);
    CHECK(f.reviewStacked);
    CHECK(f.diff.height == 210);
    CHECK(f.main.y == 216);
    view.width = 1600;
    CHECK(arrange(layout, view).diff.width == 540);
    REQUIRE(movePanel(layout, "diff", "tabs"));
    f = arrange(layout, view);
    CHECK(f.main == f.diff);
    CHECK(f.reviewHandle == DockRect{});
    view.diffOpen = false;
    CHECK(arrange(layout, view).diff == DockRect{});
    REQUIRE(movePanel(layout, "graph", "afterInspector"));
    CHECK(arrange(layout, view).inspector.x == 0);
}

TEST_CASE("Independent staging and operations share tabs on either side", "[dock]")
{
    DockLayout layout;
    REQUIRE(movePanel(layout, "staging", "opposite"));
    REQUIRE(movePanel(layout, "operations", "opposite"));
    auto f = arrange(layout, desktop);
    CHECK(f.staging == f.operations);
    CHECK(f.auxiliary == f.operations);
    CHECK(f.auxiliary.x == 0);
    CHECK(f.inspector.x > f.main.x);
    REQUIRE(movePanel(layout, "inspector", "left"));
    REQUIRE(movePanel(layout, "operations", "tabs"));
    f = arrange(layout, desktop);
    CHECK(f.operations == f.inspector);
    CHECK(f.staging.x > f.main.x);
    auto history = desktop;
    history.diffSidebar = true;
    history.diffOpen = true;
    const auto temp = arrange(layout, history);
    CHECK(temp.operations == DockRect{});
    CHECK(temp.staging == DockRect{});
    CHECK(temp.diff == temp.main);
    CHECK(arrange(layout, desktop).staging == f.staging);
    const auto saved = layout;
    CHECK_FALSE(movePanel(layout, "staging", "under"));
    CHECK_FALSE(movePanel(layout, "operations", "top"));
    CHECK(layout == saved);
    REQUIRE(movePanel(layout, "operations", "default"));
    REQUIRE(movePanel(layout, "staging", "default"));
    CHECK(arrange(layout, desktop).auxiliaryHandle == DockRect{});
}

TEST_CASE("All review and tool groups tile the viewport without overlapping other groups", "[dock]")
{
    for (const auto* review : {"top", "bottom", "left", "right", "tabs", "replace"})
    for (const auto* terminal : {"top", "bottom", "under", "tabs"})
    for (const auto* staging : {"opposite", "tabs", "default"})
    for (const int width : {0, 5, 600, 1108, 1600, 2400})
    {
        CAPTURE(review, terminal, staging, width);
        DockLayout layout;
        REQUIRE(movePanel(layout, "diff", review));
        REQUIRE(movePanel(layout, "terminal", terminal));
        REQUIRE(movePanel(layout, "staging", staging));
        REQUIRE(movePanel(layout, "operations", "opposite"));
        const DockViewport v{width, width / 2, 650, 4000, true, true, false, false, true};
        const auto tree = compose(layout, v);
        for (auto k : {DockKind::Main, DockKind::Diff, DockKind::Terminal, DockKind::Inspector, DockKind::Operations})
            CHECK(count(tree, k) == 1);
        CHECK(count(tree, DockKind::Staging) == (layout.staging != ToolPosition::Default));
        const auto f = arrange(layout, v);
        const auto panels = std::array{f.main, f.main == f.diff ? DockRect{} : f.diff, f.inspector,
            f.auxiliary, layout.terminal == TerminalPosition::Tabbed ? DockRect{} : f.terminal,
            f.inspectorHandle, f.auxiliaryHandle, f.terminalHandle, f.reviewHandle};
        int total = 0;
        for (const auto& a : panels)
        {
            if (a.width == 0 || a.height == 0) continue;
            CHECK(a.x >= 0);
            CHECK(a.y >= 0);
            CHECK(a.x + a.width <= v.width);
            CHECK(a.y + a.height <= v.height);
            for (const auto& b : panels)
            {
                if (&a == &b || b.width == 0 || b.height == 0) continue;
                const bool separate = a.x >= b.x + b.width || b.x >= a.x + a.width
                    || a.y >= b.y + b.height || b.y >= a.y + a.height;
                REQUIRE(separate);
            }
            total += a.width * a.height;
        }
        CHECK(total == v.width * v.height);
    }
}

#include "core/modules/layouts/bo/diff_profile.hpp"

TEST_CASE("A sparse diff profile overrides only the fields it sets", "[dock][diff-profile]")
{
    using gf::settings::bo::DiffViewMode;
    gf::settings::bo::AppSettings settings;
    settings.diffDefaultViewMode = DiffViewMode::Inline;
    settings.diffDefaultContextLines = 25;
    const auto base = profileFromSettings(settings);
    CHECK(presentFields(base).size() == 7);

    const DiffProfile workspace{.mode = DiffViewMode::Split};
    const auto effective = resolve(base, workspace);
    CHECK(effective.mode == DiffViewMode::Split);
    CHECK(effective.contextLines == 25);
    CHECK(effective.wrapMarkdown == true);
    CHECK(changedFields(base, effective) == std::vector<std::string_view>{kDiffMode});
    CHECK(presentFields(workspace) == std::vector<std::string_view>{kDiffMode});
    CHECK(resolve(base, DiffProfile{}) == base);

    const DiffProfile full{.mode = DiffViewMode::Hunk, .contextLines = -1, .wrapCode = true, .wrapMarkdown = false,
                           .markdownPreview = true, .svgPreview = true, .sidebarOnRight = true};
    CHECK(resolve(base, full) == full);
    applyToSettings(DiffProfile{.contextLines = -7, .sidebarOnRight = true}, settings);
    CHECK(settings.diffDefaultContextLines == gf::settings::bo::kDiffContextFullFile);
    CHECK(settings.diffSidebarOnRight);
    CHECK(settings.diffDefaultViewMode == DiffViewMode::Inline);
}
