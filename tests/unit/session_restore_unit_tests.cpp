#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"
#include "support/fake_settings_store.hpp"

#include "core/modules/session/bl/session_state_service.hpp"
#include "core/modules/settings/bl/settings_service.hpp"
#include "desktop/viewmodels/session_layout_viewmodel.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "desktop/viewmodels/terminal_session_viewmodel.hpp"

#include <QSignalSpy>

namespace
{
    using gf::desktop::SessionLayoutViewModel;
    using gf::desktop::SettingsViewModel;
    using gf::session::bl::SessionStateService;

    /// Git services over a mock: the restore tests never look at git data.
    struct MockGit
    {
        MockFullGitOps ops;
        gf::git::bl::GitWorkingTreeService status{ops};
        gf::git::bl::GitStagingService staging{ops};
        gf::git::bl::GitDiffService diff{ops};
        gf::git::bl::GitBranchService branch{ops};
        gf::git::bl::GitHistoryService history{ops};
        gf::git::bl::GitRemoteMergeService remoteMerge{ops};
        gf::git::bl::GitStashService stash{ops};
        gf::git::bl::GitRebaseService rebase{ops};
        gf::git::bl::GitConflictService conflict{ops};
    };

    /// One run of the application: a session view model over the shared catalog and state store. Creating a
    /// second one after the first is destroyed is a restart.
    struct AppRun
    {
        MockGit git;
        std::unique_ptr<WorkspaceSessionViewModel> vm;

        AppRun(TestContext& ctx, SessionStateService& state, SettingsViewModel* settings = nullptr)
        {
            vm = std::make_unique<WorkspaceSessionViewModel>(
                *ctx.repoService, *ctx.workspaceService, git.status, git.staging, git.diff, git.branch, git.history,
                git.remoteMerge, git.stash, git.rebase, git.conflict);
            vm->setGroupService(ctx.groupService.get());
            vm->setSessionStateService(&state);
            if (settings) vm->setSettingsViewModel(settings);
        }

        ~AppRun()
        {
            vm->waitForIdle();
            vm->flushSessionState(); // what AppBootstrap does at exit
        }

        AppRun(const AppRun&) = delete;
        AppRun& operator=(const AppRun&) = delete;
    };

    struct Repos
    {
        QString a;
        QString b;
        QString c;
    };

    Repos registerRepos(TestContext& ctx)
    {
        const auto reg = [&](const std::filesystem::path& path, const char* name)
        {
            return QString::fromStdString(
                ctx.repoService->registerRepository({.localPath = path, .displayName = name}).value().id.value());
        };
        return {reg(ctx.repoAPath, "alpha"), reg(ctx.repoBPath, "beta"), reg(ctx.repoCPath, "gamma")};
    }

    /// Lists one shell and starts nothing: the terminal only has to open.
    class IdleTerminalRunner final : public gf::terminal::ports::ITerminalProcessRunner
    {
    public:
        std::vector<gf::terminal::bo::TerminalShellInfo> availableShells() const override
        {
            return {{gf::terminal::bo::TerminalShellKind::PosixShell, "sh", "sh", {}}};
        }
        std::expected<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>, std::string>
        start(const gf::terminal::bo::TerminalExecutionRequest&, gf::terminal::bo::TerminalExecutionCallbacks) override
        {
            return std::unexpected(std::string("no process in tests"));
        }
    };

    QStringList tabNames(const WorkspaceSessionViewModel& vm)
    {
        QStringList names;
        for (const auto& t : vm.tabs()) names << t.toMap().value("name").toString();
        return names;
    }

    gf::repositories::bo::RepositoryId rid(const QString& id)
    {
        return gf::repositories::bo::RepositoryId{id.toStdString()};
    }
} // namespace

TEST_CASE("Last session: single tabs and the active tab come back after a restart", "[viewmodel][session][restore]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);
    const auto repos = registerRepos(ctx);

    {
        AppRun run(ctx, state);
        CHECK_FALSE(run.vm->restoreLastSession()); // first run: nothing saved
        run.vm->openRepositories({repos.c, repos.a, repos.b});
        run.vm->setActiveTabIndex(1);
    }

    AppRun next(ctx, state);
    REQUIRE(next.vm->restoreLastSession());
    CHECK(tabNames(*next.vm) == QStringList{"gamma", "alpha", "beta"});
    CHECK(next.vm->activeRepoName() == "alpha");
    CHECK(next.vm->sessionKind() == "single");
    // Tabs already open: a second restore does nothing
    CHECK_FALSE(next.vm->restoreLastSession());
}

TEST_CASE("Last session: closing every tab means the next run starts from the Home", "[viewmodel][session][restore]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);
    const auto repos = registerRepos(ctx);

    {
        AppRun run(ctx, state);
        run.vm->openRepositories({repos.a, repos.b});
        run.vm->flushSessionState();
        run.vm->closeAllTabs();
    }

    AppRun next(ctx, state);
    CHECK_FALSE(next.vm->restoreLastSession());
    CHECK_FALSE(next.vm->hasOpenTabs());
}

TEST_CASE("Last session: the setting turns the restore off", "[viewmodel][session][restore]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore stateStore;
    SessionStateService state(stateStore);
    gf::tests::FakeSettingsStore settingsStore;
    gf::settings::bl::SettingsService settingsService(settingsStore);
    SettingsViewModel settings(settingsService);
    const auto repos = registerRepos(ctx);

    REQUIRE(settings.restoreLastSession()); // on by default
    {
        AppRun run(ctx, state, &settings);
        run.vm->openRepositories({repos.a});
    }

    settings.setRestoreLastSession(false);
    {
        AppRun next(ctx, state, &settings);
        CHECK_FALSE(next.vm->restoreLastSession());
        CHECK_FALSE(next.vm->hasOpenTabs());
        next.vm->openRepositories({repos.b});
    }

    // Turned off, the tabs are still saved: turning it back on brings the last ones
    settings.setRestoreLastSession(true);
    AppRun again(ctx, state, &settings);
    CHECK(again.vm->restoreLastSession());
    CHECK(tabNames(*again.vm) == QStringList{"beta"});
}

TEST_CASE("Last session: repositories removed or whose folder is gone are skipped", "[viewmodel][session][restore]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);
    const auto repos = registerRepos(ctx);

    {
        AppRun run(ctx, state);
        run.vm->openRepositories({repos.a, repos.b, repos.c});
        run.vm->setActiveTabIndex(1);
    }

    std::filesystem::remove_all(ctx.repoBPath);                         // folder deleted outside the app
    REQUIRE(ctx.repoService->unregisterRepository(rid(repos.c)).has_value()); // removed from the catalog

    AppRun next(ctx, state);
    REQUIRE(next.vm->restoreLastSession());
    CHECK(tabNames(*next.vm) == QStringList{"alpha"});
    CHECK(next.vm->activeRepoName() == "alpha"); // the saved active tab is gone: the first one
}

TEST_CASE("Last session: a group session comes back as that group", "[viewmodel][session][restore]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);
    const auto repos = registerRepos(ctx);
    const auto group = ctx.groupService->createGroup("Team", {rid(repos.a), rid(repos.b), rid(repos.c)}).value();
    const QString groupId = QString::fromStdString(group.id.value());

    {
        AppRun run(ctx, state);
        run.vm->openGroup("Team", {repos.a, repos.b, repos.c}, groupId);
        run.vm->closeTab(1); // beta
    }

    {
        AppRun next(ctx, state);
        REQUIRE(next.vm->restoreLastSession());
        CHECK(next.vm->sessionKind() == "group");
        CHECK(next.vm->currentGroupName() == "Team");
        CHECK(tabNames(*next.vm) == QStringList{"alpha", "gamma"});
    }

    // Group deleted since: its tabs still come back, as single tabs
    REQUIRE(ctx.groupService->deleteGroup(group.id).has_value());
    AppRun last(ctx, state);
    REQUIRE(last.vm->restoreLastSession());
    CHECK(last.vm->sessionKind() == "single");
    CHECK(tabNames(*last.vm) == QStringList{"alpha", "gamma"});
}

TEST_CASE("Workspace memory: reopening a workspace brings back the tabs it was left with",
          "[viewmodel][session][restore][workspace]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);
    const auto repos = registerRepos(ctx);
    const auto ws = ctx.workspaceService->createWorkspace("Prod", {}, {rid(repos.a), rid(repos.b)}).value();
    const QString wsId = QString::fromStdString(ws.id.value());

    AppRun run(ctx, state);
    auto& vm = *run.vm;

    // First opening: every member
    vm.openWorkspace(wsId);
    CHECK(tabNames(vm) == QStringList{"alpha", "beta"});

    // Beta closed, then the user moves to something else before the delayed save: the change is not lost
    vm.closeTab(1);
    vm.openRepositories({repos.c});
    CHECK(tabNames(vm) == QStringList{"alpha", "gamma"}); // single tab added on top of the workspace
    vm.openGroup("Other", {repos.c});
    vm.openWorkspace(wsId);
    CHECK(tabNames(vm) == QStringList{"alpha", "gamma"}); // beta stays closed, the extra tab comes back
    CHECK(vm.sessionKind() == "workspace");

    // A member added to the workspace since opens too; a member closed before stays closed
    vm.closeTab(1); // gamma
    vm.flushSessionState();
    REQUIRE(ctx.workspaceService->updateWorkspaceComposition(ws.id, {}, {rid(repos.a), rid(repos.b), rid(repos.c)}));
    vm.openGroup("Other", {repos.c});
    vm.openWorkspace(wsId);
    CHECK(tabNames(vm) == QStringList{"alpha", "gamma"});

    // A member removed from the workspace since does not come back
    vm.flushSessionState();
    REQUIRE(ctx.workspaceService->updateWorkspaceComposition(ws.id, {}, {rid(repos.b), rid(repos.c)}));
    vm.openGroup("Other", {repos.c});
    vm.openWorkspace(wsId);
    CHECK(tabNames(vm) == QStringList{"gamma"});

    // Every saved tab gone and no new member: all the members again (beta, closed long ago, included)
    vm.flushSessionState();
    REQUIRE(ctx.workspaceService->updateWorkspaceComposition(ws.id, {}, {rid(repos.b)}));
    vm.openGroup("Other", {repos.c});
    vm.openWorkspace(wsId);
    CHECK(tabNames(vm) == QStringList{"beta"});
}

TEST_CASE("Last session: a workspace session comes back as that workspace after a restart",
          "[viewmodel][session][restore][workspace]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);
    const auto repos = registerRepos(ctx);
    const auto ws = ctx.workspaceService->createWorkspace("Prod", {}, {rid(repos.a), rid(repos.b), rid(repos.c)})
                        .value();

    {
        AppRun run(ctx, state);
        run.vm->openWorkspace(QString::fromStdString(ws.id.value()));
        run.vm->closeTab(0);         // alpha
        run.vm->setActiveTabIndex(1); // gamma
    }

    AppRun next(ctx, state);
    REQUIRE(next.vm->restoreLastSession());
    CHECK(next.vm->sessionKind() == "workspace");
    CHECK(next.vm->currentGroupName() == "Prod");
    CHECK(tabNames(*next.vm) == QStringList{"beta", "gamma"});
    CHECK(next.vm->activeRepoName() == "gamma");
}

TEST_CASE("Session layout: window and panel sizes are kept between runs", "[viewmodel][session][layout]")
{
    ensureQtApp();
    gf::tests::FakeSettingsStore store;
    SessionStateService state(store);

    {
        SessionLayoutViewModel layout(&state);
        CHECK(layout.inspectorWidth() == gf::session::bo::kDefaultInspectorWidth);
        CHECK(layout.terminalHeight() == gf::session::bo::kDefaultTerminalHeight);
        CHECK_FALSE(layout.windowMaximized());

        QSignalSpy inspectorSpy(&layout, &SessionLayoutViewModel::inspectorWidthChanged);
        layout.setInspectorWidth(512.4);
        layout.setInspectorWidth(9000); // clamped
        CHECK(layout.inspectorWidth() == gf::session::bo::kMaxInspectorWidth);
        CHECK(inspectorSpy.count() == 2);
        layout.setTerminalHeight(321);
        CHECK(layout.diffSidebarWidth() == gf::session::bo::kAutoDiffSidebarWidth);
        layout.setDiffSidebarWidth(640.6);
        layout.setDiffSidebarListHeight(300, 1000);
        layout.setDiffSidebarListHeight(5, 1000); // clamped
        layout.setWindowGeometry(40, 50, 1300, 800);
        // Maximizing drops a geometry reported in the same instant: it is the maximized one
        layout.setWindowGeometry(0, 0, 2560, 1400);
        layout.setWindowMaximized(true);
    } // written at destruction

    const auto saved = state.loadLayout().value();
    CHECK(saved.inspectorWidth == gf::session::bo::kMaxInspectorWidth);
    CHECK(saved.terminalHeight == 321);
    CHECK(saved.diffSidebarWidth == 641);
    CHECK(saved.diffSidebarListPermille == gf::session::bo::kMinDiffSidebarListPermille);
    CHECK(saved.window.maximized);
    CHECK_FALSE(saved.window.hasSize()); // both geometries were still pending when the window was maximized

    {
        SessionLayoutViewModel layout(&state);
        CHECK(layout.windowMaximized());
        CHECK(layout.terminalHeight() == 321);
        layout.setWindowMaximized(false);
        layout.setWindowGeometry(40, 50, 1300, 800);
        layout.flush();
    }
    const auto normal = state.loadLayout().value();
    CHECK_FALSE(normal.window.maximized);
    CHECK(normal.window == gf::session::bo::WindowGeometry{.x = 40, .y = 50, .width = 1300, .height = 800});
}

TEST_CASE("Session layout: a saved window only comes back where a screen can show it", "[viewmodel][session][layout]")
{
    using gf::session::bo::WindowGeometry;
    const QList<QRect> screens{QRect(0, 0, 1920, 1040), QRect(1920, 0, 2560, 1400)};

    // On the second screen: kept as is
    CHECK(SessionLayoutViewModel::placeWindow({.x = 2000, .y = 100, .width = 1600, .height = 1000}, screens)
          == QRect(2000, 100, 1600, 1000));

    // Larger than its screen: shrunk and moved inside it
    CHECK(SessionLayoutViewModel::placeWindow({.x = 100, .y = 10, .width = 2500, .height = 1300}, screens)
          == QRect(0, 0, 1920, 1040));

    // On a screen that is gone (or with the title bar out of reach): default size, centered on the primary one
    const QRect fallback = SessionLayoutViewModel::placeWindow({.x = -3000, .y = 0, .width = 1400, .height = 900},
                                                               screens);
    CHECK(fallback.size() == QSize(SessionLayoutViewModel::kDefaultWindowWidth,
                                   SessionLayoutViewModel::kDefaultWindowHeight));
    CHECK(fallback.center() == QRect(0, 0, 1920, 1040).center());
    CHECK(SessionLayoutViewModel::placeWindow({.x = 100, .y = -500, .width = 1400, .height = 900}, screens).y() >= 0);

    // Never saved: the default, centered
    CHECK(SessionLayoutViewModel::placeWindow(WindowGeometry{}, screens) == fallback);

    // Smaller than the window minimum: grown to it
    CHECK(SessionLayoutViewModel::placeWindow({.x = 10, .y = 10, .width = 300, .height = 200}, screens).size()
          == QSize(SessionLayoutViewModel::kMinWindowWidth, SessionLayoutViewModel::kMinWindowHeight));
}

TEST_CASE("Terminal settings: opening a repository shows the terminal, restoring the session does not",
          "[viewmodel][session][terminal]")
{
    TestContext ctx;
    gf::tests::FakeSettingsStore stateStore;
    SessionStateService state(stateStore);
    gf::tests::FakeSettingsStore settingsStore;
    gf::settings::bl::SettingsService settingsService(settingsStore);
    SettingsViewModel settings(settingsService);
    const auto repos = registerRepos(ctx);
    IdleTerminalRunner runner;

    SECTION("Off by default")
    {
        AppRun run(ctx, state, &settings);
        gf::desktop::TerminalSessionViewModel terminal(&runner, nullptr, nullptr);
        run.vm->setTerminalViewModel(&terminal);
        run.vm->openRepositories({repos.a});
        CHECK_FALSE(terminal.isVisible());
    }

    SECTION("On: every way of opening repositories in new tabs, but not switching or restoring")
    {
        settings.setTerminalOpenOnRepositoryOpen(true);
        {
            AppRun run(ctx, state, &settings);
            gf::desktop::TerminalSessionViewModel terminal(&runner, nullptr, nullptr);
            run.vm->setTerminalViewModel(&terminal);

            run.vm->openRepositories({repos.a, repos.b});
            CHECK(terminal.isVisible());
            CHECK(terminal.activeRepoName() == QStringLiteral("alpha"));
            CHECK(terminal.tabs().size() == 1); // opened on the active repository

            // Switching to a tab already open leaves the terminal as the user put it
            terminal.setIsVisible(false);
            run.vm->openRepositories({repos.b});
            CHECK_FALSE(terminal.isVisible());

            run.vm->openRepository(repos.c, QStringLiteral("gamma"), QString::fromStdString(ctx.repoCPath.string()));
            CHECK(terminal.isVisible());
            CHECK(terminal.activeRepoName() == QStringLiteral("gamma"));
        }

        AppRun next(ctx, state, &settings);
        gf::desktop::TerminalSessionViewModel terminal(&runner, nullptr, nullptr);
        next.vm->setTerminalViewModel(&terminal);
        REQUIRE(next.vm->restoreLastSession());
        CHECK_FALSE(terminal.isVisible()); // the startup preference decides
        // The restore leaves nothing pending: the next tab switch does not open it either
        next.vm->setActiveTabIndex(0);
        CHECK_FALSE(terminal.isVisible());
    }
}
