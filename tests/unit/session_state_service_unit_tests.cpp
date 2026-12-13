#include <catch2/catch_test_macros.hpp>

#include "core/modules/session/bl/session_state_service.hpp"
#include "core/modules/settings/bo/setting_key.hpp"
#include "support/fake_settings_store.hpp"

using namespace gf::session::bo;
using gf::repositories::bo::RepositoryId;
using gf::session::bl::SessionStateService;
using gf::tests::FakeSettingsStore;

TEST_CASE("SessionStateService starts with no session and the default layout", "[unit][session]")
{
    FakeSettingsStore store;
    const SessionStateService service(store);

    const auto session = service.loadLastSession();
    REQUIRE(session.has_value());
    CHECK(session->empty());
    CHECK(*session == LastSession{});

    const auto layout = service.loadLayout();
    REQUIRE(layout.has_value());
    CHECK(*layout == SessionLayout{});
    CHECK_FALSE(layout->window.hasSize());
}

TEST_CASE("SessionStateService saves and reloads the last session", "[unit][session]")
{
    FakeSettingsStore store;
    const SessionStateService service(store);

    const LastSession saved{
        .kind = LastSessionKind::Workspace,
        .sourceId = "ws-1",
        .openRepositoryIds = {RepositoryId("repo-b"), RepositoryId("repo-a"), RepositoryId("repo-c")},
        .activeRepositoryId = RepositoryId("repo-a")
    };
    REQUIRE(service.saveLastSession(saved));
    CHECK(store.data.contains(gf::settings::bo::keys::kLastSession));

    const auto loaded = service.loadLastSession();
    REQUIRE(loaded.has_value());
    CHECK(*loaded == saved); // tab order included

    // An empty session (every tab closed) replaces the previous one
    REQUIRE(service.saveLastSession(LastSession{}));
    CHECK(service.loadLastSession()->empty());
}

TEST_CASE("SessionStateService reads damaged or partial sessions safely", "[unit][session]")
{
    SECTION("garbage is an empty session")
    {
        CHECK(SessionStateService::decodeLastSession("not a session\n=\n\n").empty());
    }
    SECTION("a group without its id comes back as single tabs")
    {
        const auto s = SessionStateService::decodeLastSession("kind=group\ntab=a\ntab=b\n");
        CHECK(s.kind == LastSessionKind::Single);
        CHECK(s.openRepositoryIds.size() == 2);
    }
    SECTION("an unknown kind is single")
    {
        CHECK(SessionStateService::decodeLastSession("kind=galaxy\nsource=x\ntab=a\n").kind == LastSessionKind::Single);
    }
    SECTION("an active tab that is not among the tabs is dropped")
    {
        const auto s = SessionStateService::decodeLastSession("tab=a\nactive=zzz\n");
        CHECK_FALSE(s.activeRepositoryId.has_value());
    }
    SECTION("duplicate tabs, CRLF line ends and unknown keys from a later version")
    {
        const auto s = SessionStateService::decodeLastSession(
            "version=9\r\nkind=single\r\ntab=a\r\nfuture=1\r\ntab=a\r\ntab=b\r\nactive=b\r\n");
        REQUIRE(s.openRepositoryIds == std::vector{RepositoryId("a"), RepositoryId("b")});
        CHECK(s.activeRepositoryId == RepositoryId("b"));
    }
    SECTION("ids with a line break are not written")
    {
        const LastSession s{.openRepositoryIds = {RepositoryId("ok"), RepositoryId("bad\nid")}};
        const auto back = SessionStateService::decodeLastSession(SessionStateService::encode(s));
        CHECK(back.openRepositoryIds == std::vector{RepositoryId("ok")});
    }
}

TEST_CASE("SessionStateService saves the layout and clamps the panel sizes", "[unit][session]")
{
    FakeSettingsStore store;
    const SessionStateService service(store);

    const SessionLayout saved{
        .window = {.x = -1910, .y = 12, .width = 1700, .height = 1000, .maximized = true},
        .inspectorWidth = 500,
        .terminalHeight = 333,
        .diffSidebarWidth = 610,
        .diffSidebarListPermille = 420,
        .terminalVisible = true,
        .terminalMaximized = true
    };
    REQUIRE(service.saveLayout(saved));
    const auto loaded = service.loadLayout();
    REQUIRE(loaded.has_value());
    CHECK(*loaded == saved);

    const auto clamped = SessionStateService::decodeLayout(
        "inspector.width=9999\nterminal.height=3\ndiff_sidebar.width=12\ndiff_sidebar.list_permille=990\n");
    CHECK(clamped.inspectorWidth == kMaxInspectorWidth);
    CHECK(clamped.terminalHeight == kMinTerminalHeight);
    CHECK(clamped.diffSidebarWidth == kMinDiffSidebarWidth);
    CHECK(clamped.diffSidebarListPermille == kMaxDiffSidebarListPermille);
    // 0 (or less) keeps the automatic width: one third of the view
    CHECK(SessionStateService::decodeLayout("diff_sidebar.width=-4\n").diffSidebarWidth == kAutoDiffSidebarWidth);

    // A window size missing a part is no size; the maximized flag still counts
    const auto partial = SessionStateService::decodeLayout("window.x=10\nwindow.width=800\nwindow.maximized=true\n");
    CHECK_FALSE(partial.window.hasSize());
    CHECK(partial.window.maximized);

    const auto junk = SessionStateService::decodeLayout("inspector.width=wide\nwindow.height=-5\n");
    CHECK(junk == SessionLayout{});
}

TEST_CASE("SessionStateService reports storage failures", "[unit][session]")
{
    FakeSettingsStore store;
    store.failing = true;
    const SessionStateService service(store);
    CHECK_FALSE(service.loadLastSession().has_value());
    CHECK_FALSE(service.saveLastSession(LastSession{}).has_value());
    CHECK_FALSE(service.loadLayout().has_value());
    CHECK_FALSE(service.saveLayout(SessionLayout{}).has_value());
}
