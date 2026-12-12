#include "support/terminal_test_prelude.hpp"

#include "desktop/viewmodels/session_layout_viewmodel.hpp"
#include "desktop/viewmodels/terminal_startup.hpp"

using gf::settings::bo::TerminalSettings;
using gf::settings::bo::TerminalStartupMode;

namespace
{
    /// Two shells and no process: enough for the default shell and the opening rules.
    class TwoShellRunner final : public gf::terminal::ports::ITerminalProcessRunner
    {
    public:
        std::vector<TerminalShellInfo> availableShells() const override
        {
            return {{TerminalShellKind::PosixShell, "bash", "Bash", {}}, {TerminalShellKind::PosixShell, "zsh", "Zsh", {}}};
        }
        std::expected<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>, std::string>
        start(const TerminalExecutionRequest&, TerminalExecutionCallbacks) override
        {
            return std::unexpected(std::string("no process in tests"));
        }
    };

    [[nodiscard]] QString activeShell(const TerminalSessionViewModel& vm)
    {
        return vm.tabs().at(vm.activeTabIndex()).toMap().value(QStringLiteral("shellId")).toString();
    }
} // namespace

TEST_CASE("Terminal settings drive the pager, the lines kept, suggestions, Enter and the font",
          "[viewmodels][terminal][settings]")
{
    ensureTerminalTestQtApp();
    const auto discovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(discovery.has_value());
    const auto gitExe = discovery->directBinaryPath.empty() ? discovery->discoveredInPath : discovery->directBinaryPath;
    gf::infra::git::NativeGitCommandExecutor gitExec(gitExe);
    gf::infra::terminal::NativeTerminalProcessRunner runner(gitExe);
    GitCatalogService catalog(&gitExec);
    catalog.discoverAllCommands();

    QTemporaryDir repo;
    REQUIRE(repo.isValid());
    TerminalSessionViewModel vm(&runner, &catalog, &gitExec);
    vm.setActiveRepository(QStringLiteral("id-a"), QStringLiteral("RepoA"), repo.path(), QStringLiteral("main"));
    vm.setIsVisible(true);

    // `git -p` pages any command: the list of git commands is long enough for the pager, short of 1000 lines
    const QString pagedCommand = QStringLiteral("git -p help -a");
    TerminalSettings settings;

    SECTION("The pager opens past the threshold, unless it is turned off or the threshold is higher")
    {
        vm.executeCommand(pagedCommand);
        REQUIRE(vm.waitForIdle(10000));
        REQUIRE(vm.pagerActive());
        const int lines = vm.pagerLineCount();
        REQUIRE(lines > settings.pagerThreshold);
        REQUIRE(lines < gf::settings::bo::kMaxTerminalPagerThreshold);
        vm.closePager();

        settings.pagerThreshold = gf::settings::bo::kMaxTerminalPagerThreshold;
        vm.applySettings(settings);
        vm.executeCommand(pagedCommand);
        REQUIRE(vm.waitForIdle(10000));
        CHECK_FALSE(vm.pagerActive());

        settings = TerminalSettings{};
        settings.pagerEnabled = false;
        vm.applySettings(settings);
        vm.executeCommand(pagedCommand);
        REQUIRE(vm.waitForIdle(10000));
        CHECK_FALSE(vm.pagerActive());
        CHECK(vm.activeOutputModel()->count() > lines);
    }

    SECTION("Lines kept per tab apply to open tabs and to new ones")
    {
        CHECK(vm.activeOutputModel()->maxLines() == gf::settings::bo::kDefaultTerminalScrollbackLines);
        settings.pagerEnabled = false; // the whole output in the tab
        vm.applySettings(settings);
        vm.executeCommand(pagedCommand);
        REQUIRE(vm.waitForIdle(10000));
        REQUIRE(vm.activeOutputModel()->count() > 50);

        settings.scrollbackLines = 10; // clamped to the minimum
        vm.applySettings(settings);
        CHECK(vm.activeOutputModel()->maxLines() == gf::settings::bo::kMinTerminalScrollbackLines);
        CHECK(vm.activeOutputModel()->count() <= gf::settings::bo::kMinTerminalScrollbackLines);

        vm.createTab();
        CHECK(vm.activeOutputModel()->maxLines() == gf::settings::bo::kMinTerminalScrollbackLines);
    }

    SECTION("Inline suggestions from the history can be turned off")
    {
        vm.executeCommand(QStringLiteral("echo zebra-unique-42"));
        REQUIRE(vm.waitForIdle(10000));
        const QString typed = QStringLiteral("echo zebra-u");
        vm.updateCompletions(typed, static_cast<int>(typed.size()));
        CHECK(vm.ghostText() == QStringLiteral("nique-42"));

        settings.inlineSuggestions = false;
        vm.applySettings(settings);
        CHECK(vm.ghostText().isEmpty()); // the suggestion on screen goes too
        vm.updateCompletions(typed, static_cast<int>(typed.size()));
        CHECK(vm.ghostText() != QStringLiteral("nique-42"));
    }

    SECTION("Enter continues unfinished commands only while the setting is on")
    {
        // Ends with the active shell's escape character: ^ in cmd, ` in PowerShell, \ elsewhere
        using gf::terminal::bo::TerminalShellKind;
        const auto kind = gf::terminal::bo::shellKindFromId(activeShell(vm).toStdString());
        const QString unfinished = QStringLiteral("echo one ")
            + (kind == TerminalShellKind::Cmd ? QStringLiteral("^")
                                              : kind == TerminalShellKind::PowerShell ? QStringLiteral("`")
                                                                                       : QStringLiteral("\\"));
        CHECK(vm.needsContinuation(unfinished));
        settings.smartEnter = false;
        vm.applySettings(settings);
        CHECK_FALSE(vm.needsContinuation(unfinished));
    }

    SECTION("The font size is clamped and notified once per change")
    {
        QSignalSpy fontSpy(&vm, &TerminalSessionViewModel::fontSizeChanged);
        settings.fontSize = 40;
        vm.applySettings(settings);
        CHECK(vm.fontSize() == gf::settings::bo::kMaxTerminalFontSize);
        vm.applySettings(settings);
        CHECK(fontSpy.count() == 1);
    }
}

TEST_CASE("New terminal tabs use the preferred shell when it was detected", "[viewmodels][terminal][settings]")
{
    ensureTerminalTestQtApp();
    QTemporaryDir repo;
    REQUIRE(repo.isValid());
    TwoShellRunner runner;
    TerminalSessionViewModel vm(&runner, nullptr, nullptr);
    vm.setActiveRepository(QStringLiteral("id-a"), QStringLiteral("RepoA"), repo.path(), QStringLiteral("main"));
    vm.setIsVisible(true);
    CHECK(activeShell(vm) == QStringLiteral("bash")); // automatic: the first one detected

    TerminalSettings settings;
    settings.defaultShell = "zsh";
    vm.applySettings(settings);
    CHECK(activeShell(vm) == QStringLiteral("bash")); // open tabs keep theirs
    vm.createTab();
    CHECK(activeShell(vm) == QStringLiteral("zsh"));
    // An explicit choice still wins
    vm.createTab(QStringLiteral("bash"));
    CHECK(activeShell(vm) == QStringLiteral("bash"));

    settings.defaultShell = "fish"; // not installed: back to the first one
    vm.applySettings(settings);
    vm.createTab();
    CHECK(activeShell(vm) == QStringLiteral("bash"));
}

TEST_CASE("The terminal opens at startup as the setting says and its state is kept for the next one",
          "[viewmodels][terminal][settings]")
{
    ensureTerminalTestQtApp();
    TwoShellRunner runner;

    SECTION("Closed and open")
    {
        TerminalSessionViewModel hidden(&runner, nullptr, nullptr);
        SessionLayoutViewModel hiddenLayout(nullptr);
        hiddenLayout.setTerminalState(true, false);
        setUpTerminalStartup(hidden, hiddenLayout, TerminalStartupMode::Hidden);
        CHECK_FALSE(hidden.isVisible());
        CHECK_FALSE(hiddenLayout.terminalVisible()); // the saved state follows the dock

        TerminalSessionViewModel open(&runner, nullptr, nullptr);
        SessionLayoutViewModel openLayout(nullptr);
        setUpTerminalStartup(open, openLayout, TerminalStartupMode::Open);
        CHECK(open.isVisible());
        CHECK_FALSE(open.isMaximized());
        CHECK(openLayout.terminalVisible());
    }

    SECTION("As last time, then following every change")
    {
        TerminalSessionViewModel vm(&runner, nullptr, nullptr);
        SessionLayoutViewModel layout(nullptr);
        layout.setTerminalState(true, true);
        setUpTerminalStartup(vm, layout, TerminalStartupMode::Restore);
        CHECK(vm.isVisible());
        CHECK(vm.isMaximized());

        vm.setIsMaximized(false);
        CHECK_FALSE(layout.terminalMaximized());
        vm.toggleVisible();
        CHECK_FALSE(layout.terminalVisible());

        TerminalSessionViewModel next(&runner, nullptr, nullptr);
        SessionLayoutViewModel nextLayout(nullptr);
        nextLayout.setTerminalState(false, false);
        setUpTerminalStartup(next, nextLayout, TerminalStartupMode::Restore);
        CHECK_FALSE(next.isVisible());
    }
}
