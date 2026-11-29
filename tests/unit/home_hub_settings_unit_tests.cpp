#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/home_hub_viewmodel.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"

#include <QSignalSpy>

using gf::desktop::AppBootstrap;
using gf::desktop::HomeHubViewModel;

namespace
{
    struct BootstrapFixture
    {
        AppBootstrap bootstrap{":memory:"};

        BootstrapFixture() { bootstrap.initialize(); }

        HomeHubViewModel& hub() { return bootstrap.homeHubViewModel(); }
        gf::desktop::SettingsViewModel& settings() { return bootstrap.settingsViewModel(); }
    };
} // namespace

TEST_CASE("HomeHubViewModel Home column visibility is persisted through the settings", "[unit][settings][home]")
{
    BootstrapFixture fx;

    CHECK(fx.hub().showGroups());
    QSignalSpy hubSpy(&fx.hub(), &HomeHubViewModel::showGroupsChanged);

    fx.hub().setShowGroups(false);

    CHECK_FALSE(fx.hub().showGroups());
    CHECK(hubSpy.count() == 1);
    CHECK_FALSE(fx.settings().showGroups());
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->showGroups);
}

TEST_CASE("HomeHubViewModel follows Home column changes made from the settings", "[unit][settings][home]")
{
    BootstrapFixture fx;
    QSignalSpy hubSpy(&fx.hub(), &HomeHubViewModel::showWorkspacesChanged);

    fx.settings().setShowWorkspaces(false);

    CHECK_FALSE(fx.hub().showWorkspaces());
    CHECK(hubSpy.count() == 1);
    CHECK(hubSpy.first().first().toBool() == false);

    fx.hub().toggleShowWorkspaces();
    CHECK(fx.hub().showWorkspaces());
    CHECK(fx.settings().showWorkspaces());
}

TEST_CASE("HomeHubViewModel cannot hide the last visible column", "[unit][settings][home]")
{
    BootstrapFixture fx;

    fx.hub().setShowRepositories(false);
    fx.hub().setShowGroups(false);
    fx.hub().setShowWorkspaces(false);

    CHECK_FALSE(fx.hub().showRepositories());
    CHECK_FALSE(fx.hub().showGroups());
    CHECK(fx.hub().showWorkspaces());
    CHECK(fx.bootstrap.settingsService().loadAll()->hasVisibleHomeColumn());
}

TEST_CASE("HomeHubViewModel shares the default clone folder with the settings", "[unit][settings][home]")
{
    BootstrapFixture fx;
    QSignalSpy hubSpy(&fx.hub(), &HomeHubViewModel::lastCloneDestinationPathChanged);

    fx.hub().setLastCloneDestinationPath(QStringLiteral("D:/Projects"));
    CHECK(fx.settings().cloneDefaultParentFolder() == QStringLiteral("D:/Projects"));
    CHECK(fx.bootstrap.settingsService().loadAll()->cloneDefaultParentFolder == "D:/Projects");
    CHECK(hubSpy.count() == 1);

    fx.settings().setCloneDefaultParentFolder(QStringLiteral("E:/Work"));
    CHECK(fx.hub().lastCloneDestinationPath() == QStringLiteral("E:/Work"));
    CHECK(hubSpy.count() == 2);
}

TEST_CASE("HomeHubViewModel keeps working in memory when no settings are linked", "[unit][settings][home]")
{
    BootstrapFixture fx;
    HomeHubViewModel standalone(fx.bootstrap.repositoryService(), fx.bootstrap.groupService(),
                                fx.bootstrap.workspaceService());

    standalone.setShowRepositories(false);
    standalone.setShowGroups(false);
    standalone.setShowWorkspaces(false); // refused: last visible column

    CHECK_FALSE(standalone.showRepositories());
    CHECK_FALSE(standalone.showGroups());
    CHECK(standalone.showWorkspaces());

    standalone.toggleShowGroups();
    CHECK(standalone.showGroups());
}

TEST_CASE("BranchManagerViewModel cross-branch selection follows the settings", "[unit][settings][commits]")
{
    BootstrapFixture fx;
    auto* branchManager = fx.bootstrap.workspaceSessionViewModel().branchManager();

    CHECK_FALSE(branchManager->allowCrossBranchMultiSelect()); // default: single branch

    fx.settings().setMultiSelectScope(QStringLiteral("cross_branch"));
    CHECK(branchManager->allowCrossBranchMultiSelect());
    CHECK(fx.bootstrap.settingsService().loadAll()->multiSelectScope ==
          gf::settings::bo::MultiSelectScope::CrossBranch);

    fx.settings().setMultiSelectScope(QStringLiteral("single_branch"));
    CHECK_FALSE(branchManager->allowCrossBranchMultiSelect());
}
