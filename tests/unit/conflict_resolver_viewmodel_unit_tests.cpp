#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

TEST_CASE (
"ConflictHunkListModel and ConflictResolverViewModel 3-way conflict resolution"
,
"[viewmodel][conflict]"
)
 {
    ensureQtApp();

    SECTION("ConflictHunkListModel tracks resolution state") {
        ConflictHunkListModel model;
        CHECK(model.rowCount() == 0);
        CHECK_FALSE(model.allResolved()); // nothing loaded (or a binary file): nothing to apply

        std::vector<gf::git::bo::ConflictHunk> hunks = {
            gf::git::bo::ConflictHunk{
                .hunkIndex = 0,
                .startLine = 10,
                .baseContent = "int x = 0;\n",
                .oursContent = "int x = 1;\n",
                .theirsContent = "int x = 2;\n",
                .chosenSide = gf::git::bo::ConflictSide::Ours,
                .customContent = {},
                .isResolved = false
            },
            gf::git::bo::ConflictHunk{
                .hunkIndex = 1,
                .startLine = 25,
                .baseContent = "return true;\n",
                .oursContent = "return ok;\n",
                .theirsContent = "return valid;\n",
                .chosenSide = gf::git::bo::ConflictSide::Theirs,
                .customContent = {},
                .isResolved = false
            }
        };

        model.setHunks(hunks);
        REQUIRE(model.rowCount() == 2);
        CHECK(model.resolvedCount() == 0);
        CHECK_FALSE(model.allResolved());

        // Resolve first hunk with Ours
        model.resolveHunk(0, gf::git::bo::ConflictSide::Ours);
        CHECK(model.resolvedCount() == 1);
        CHECK_FALSE(model.allResolved());

        auto idx0 = model.index(0);
        CHECK(model.data(idx0, ConflictHunkListModel::IsResolvedRole).toBool() == true);
        CHECK(model.data(idx0, ConflictHunkListModel::ChosenSideRole).toInt() == static_cast<int>(gf::git::bo::ConflictSide::Ours));
        CHECK(model.data(idx0, ConflictHunkListModel::ResolvedPreviewRole).toString() == "int x = 1;\n");

        // Resolve second hunk with Custom text
        model.resolveHunk(1, gf::git::bo::ConflictSide::Custom, "return ok && valid;\n");
        CHECK(model.resolvedCount() == 2);
        CHECK(model.allResolved());

        auto idx1 = model.index(1);
        CHECK(model.data(idx1, ConflictHunkListModel::IsResolvedRole).toBool() == true);
        CHECK(model.data(idx1, ConflictHunkListModel::ChosenSideRole).toInt() == static_cast<int>(gf::git::bo::ConflictSide::Custom));
        CHECK(model.data(idx1, ConflictHunkListModel::CustomContentRole).toString() == "return ok && valid;\n");
        CHECK(model.data(idx1, ConflictHunkListModel::ResolvedPreviewRole).toString() == "return ok && valid;\n");

        model.clear();
        CHECK(model.rowCount() == 0);
    }

    SECTION("ConflictResolverViewModel loads file, manages resolution and applies") {
        MockFullGitOps mockOps;
        mockOps.conflictFileToReturn = gf::git::bo::ConflictFile{
            .filePath = "src/main.cpp",
            .isBinary = false,
            .hunks = {
                gf::git::bo::ConflictHunk{
                    .hunkIndex = 0,
                    .startLine = 5,
                    .baseContent = "base",
                    .oursContent = "ours",
                    .theirsContent = "theirs",
                    .chosenSide = gf::git::bo::ConflictSide::Ours,
                    .customContent = {},
                    .isResolved = false
                }
            },
            .fullContentWithMarkers = "<<<<<<< HEAD\nours\n=======\ntheirs\n>>>>>>> feature\n"
        };

        gf::git::bl::GitConflictService conflictService(mockOps);
        ConflictResolverViewModel vm(conflictService);

        auto tempDir = std::filesystem::temp_directory_path();
        vm.setRepoPath(QString::fromStdString(tempDir.string()));

        QSignalSpy resAppliedSpy(&vm, &ConflictResolverViewModel::resolutionApplied);

        // Load conflict file
        bool loaded = vm.loadFile("src/main.cpp");
        CHECK(loaded);
        CHECK(vm.isLoading());
        REQUIRE(vm.waitForIdle());
        CHECK_FALSE(vm.isLoading());
        CHECK(vm.currentFilePath() == "src/main.cpp");
        CHECK(vm.totalHunks() == 1);
        CHECK(vm.resolvedHunks() == 0);
        CHECK_FALSE(vm.allResolved());

        // Resolve hunk 0 with Theirs (side = 2)
        vm.resolveHunk(0, 2);
        CHECK(vm.resolvedHunks() == 1);
        CHECK(vm.allResolved());

        // Apply resolution
        bool applied = vm.applyResolution(true);
        CHECK(applied);
        CHECK(vm.isBusy());
        REQUIRE(vm.waitForIdle());
        CHECK(mockOps.applyConflictResolutionCalled);
        CHECK(resAppliedSpy.count() == 1);
        CHECK(resAppliedSpy.takeFirst().at(0).toString() == "src/main.cpp");
    }
}

