#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

TEST_CASE (
"BatchOperationsViewModel - Batch Execution & Status Reporting"
,
"[desktop][viewmodels][batch]"
)
 {
    TestContext ctx;
    auto r1Res = ctx.repoService->registerRepository({
        .localPath = ctx.repoAPath,
        .displayName = "Repo Batch 1"
    });
    REQUIRE(r1Res.has_value());

    auto r2Res = ctx.repoService->registerRepository({
        .localPath = ctx.repoBPath,
        .displayName = "Repo Batch 2"
    });
    REQUIRE(r2Res.has_value());

    auto gRes = ctx.groupService->createGroup("Batch Group", {r1Res->id, r2Res->id});
    REQUIRE(gRes.has_value());

    MockFullGitOps mockOps;
    gf::git::bl::GitWorkingTreeService statusService(mockOps);
    gf::git::bl::GitStagingService stagingService(mockOps);
    gf::git::bl::GitDiffService diffService(mockOps);
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    gf::git::bl::GitStashService stashService(mockOps);
    gf::git::bl::GitRebaseService rebaseService(mockOps);
    gf::git::bl::GitConflictService conflictService(mockOps);

    gf::tasks::bl::BackgroundTaskRunner runner(2);
    gf::git::bl::MultiRepoBatchCoordinator coordinator(
        *ctx.groupService,
        *ctx.workspaceService,
        remoteMergeService,
        runner
    );

    BatchOperationsViewModel batchVm(coordinator);

    CHECK_FALSE(batchVm.isRunning());
    CHECK(batchVm.progressPercentage() == 0);
    CHECK(batchVm.succeededCount() == 0);
    CHECK(batchVm.failedCount() == 0);

    QSignalSpy completedSpy(&batchVm, &BatchOperationsViewModel::operationCompleted);
    QSignalSpy isRunningSpy(&batchVm, &BatchOperationsViewModel::isRunningChanged);

    // 1. Fetch Group
    batchVm.fetchGroup(QString::fromStdString(gRes->id.value()), "origin");
    CHECK(batchVm.isRunning());
    CHECK(batchVm.currentOperationName() == "Fetch Gruppo");

    // Wait for completion (with timeout)
    for (int i = 0; i < 50 && batchVm.isRunning(); ++i) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    CHECK_FALSE(batchVm.isRunning());
    CHECK(batchVm.succeededCount() == 2);
    CHECK(batchVm.failedCount() == 0);
    CHECK(batchVm.lastReportItems().size() == 2);
    CHECK(completedSpy.count() >= 1);

    // 2. Cancel batch operation test
    auto wsRes = ctx.workspaceService->createWorkspace("Batch WS", {gRes->id});
    REQUIRE(wsRes.has_value());
    batchVm.fetchWorkspace(QString::fromStdString(wsRes->id.value()), "origin");

    if (batchVm.isRunning()) {
        bool canceled = batchVm.cancelCurrentOperation();
        CHECK(canceled);
    }
}

