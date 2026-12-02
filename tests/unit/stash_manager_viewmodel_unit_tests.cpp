#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

TEST_CASE (
"StashListModel and StashManagerViewModel operations"
,
"[viewmodel][stash]"
)
 {
    ensureQtApp();

    SECTION("StashListModel manages items and exposes correct roles") {
        StashListModel model;
        CHECK(model.rowCount() == 0);

        std::vector<gf::git::bo::GitStashItem> stashes = {
            gf::git::bo::GitStashItem{
                .index = 0,
                .selector = "stash@{0}",
                .commitSha = "abc123456789",
                .dateIso = "2026-11-07T12:00:00Z",
                .message = "WIP work on feature",
                .branchName = "main"
            },
            gf::git::bo::GitStashItem{
                .index = 1,
                .selector = "stash@{1}",
                .commitSha = "def987654321",
                .dateIso = "2026-11-06T10:00:00Z",
                .message = "On dev: quick fix",
                .branchName = "dev"
            }
        };

        model.setStashes(stashes);
        REQUIRE(model.rowCount() == 2);

        auto idx0 = model.index(0);
        CHECK(model.data(idx0, StashListModel::IndexRole).toLongLong() == 0);
        CHECK(model.data(idx0, StashListModel::SelectorRole).toString() == "stash@{0}");
        CHECK(model.data(idx0, StashListModel::CommitShaRole).toString() == "abc123456789");
        CHECK(model.data(idx0, StashListModel::DateIsoRole).toString() == "2026-11-07T12:00:00Z");
        CHECK(model.data(idx0, StashListModel::MessageRole).toString() == "WIP work on feature");
        CHECK(model.data(idx0, StashListModel::BranchNameRole).toString() == "main");

        auto idx1 = model.index(1);
        CHECK(model.data(idx1, StashListModel::IndexRole).toLongLong() == 1);
        CHECK(model.data(idx1, StashListModel::SelectorRole).toString() == "stash@{1}");

        model.clear();
        CHECK(model.rowCount() == 0);
    }

    SECTION("StashManagerViewModel interacts with GitStashService and signals") {
        MockFullGitOps mockOps;
        mockOps.stashesToReturn = {
            gf::git::bo::GitStashItem{
                .index = 0,
                .selector = "stash@{0}",
                .commitSha = "1111",
                .dateIso = "2026-11-07T12:00:00Z",
                .message = "Stash #1",
                .branchName = "main"
            }
        };

        gf::git::bl::GitStashService stashService(mockOps);
        StashManagerViewModel vm(stashService);

        auto tempDir = std::filesystem::temp_directory_path();
        vm.setRepoPath(QString::fromStdString(tempDir.string()));
        CHECK(vm.repoPath().toStdString() == tempDir.string());

        QSignalSpy opSpy(&vm, &StashManagerViewModel::operationSucceeded);

        // Refresh populates stashesModel (asynchronously)
        vm.refresh();
        REQUIRE(vm.waitForIdle());
        CHECK(vm.stashesModel()->rowCount() == 1);

        // Push
        bool pushed = vm.push("New stash message", true, false);
        CHECK(pushed);
        REQUIRE(vm.waitForIdle());
        CHECK(mockOps.stashPushCalled);
        CHECK(opSpy.count() == 1);
        CHECK(opSpy.takeFirst().at(0).toString() == "push");

        // Apply
        bool applied = vm.apply(0, false);
        CHECK(applied);
        REQUIRE(vm.waitForIdle());
        CHECK(mockOps.stashApplyCalled);
        CHECK(opSpy.count() == 1);
        CHECK(opSpy.takeFirst().at(0).toString() == "apply");

        // Pop
        bool popped = vm.pop(0, false);
        CHECK(popped);
        REQUIRE(vm.waitForIdle());
        CHECK(mockOps.stashPopCalled);
        CHECK(opSpy.count() == 1);
        CHECK(opSpy.takeFirst().at(0).toString() == "pop");

        // Drop
        bool dropped = vm.drop(0);
        CHECK(dropped);
        REQUIRE(vm.waitForIdle());
        CHECK(mockOps.stashDropCalled);
        CHECK(opSpy.count() == 1);
        CHECK(opSpy.takeFirst().at(0).toString() == "drop");

        // Clear
        bool cleared = vm.clear();
        CHECK(cleared);
        REQUIRE(vm.waitForIdle());
        CHECK(mockOps.stashClearCalled);
        CHECK(opSpy.count() == 1);
        CHECK(opSpy.takeFirst().at(0).toString() == "clear");

        // Failures are reported, not swallowed
        QSignalSpy failSpy(&vm, &StashManagerViewModel::operationFailed);
        mockOps.stashPopFails = true;
        CHECK(vm.pop(0, false));
        REQUIRE(vm.waitForIdle());
        REQUIRE(failSpy.count() == 1);
        CHECK(failSpy.at(0).at(0).toString() == "pop");
        CHECK(vm.hasError());
        CHECK(opSpy.count() == 0);
    }
}

