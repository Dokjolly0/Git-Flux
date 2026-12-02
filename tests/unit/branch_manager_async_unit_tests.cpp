#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"
#include "support/async_test_utils.hpp"

TEST_CASE (
"BranchManagerViewModel asks the history to follow HEAD"
,
"[viewmodel][branch][manager][head]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    QSignalSpy headSpy(&branchVm, &BranchManagerViewModel::followHeadRequested);

    const auto commit = [](std::string sha, std::vector<std::string> decorations = {}) {
        return gf::git::bo::GitCommitLogItem{.sha = std::move(sha), .refDecorations = std::move(decorations)};
    };

    const auto repoA = std::filesystem::temp_directory_path() / "gf-head-a";
    const auto repoB = std::filesystem::temp_directory_path() / "gf-head-b";
    std::filesystem::create_directories(repoA);
    std::filesystem::create_directories(repoB);

    // First load of a repository: nothing "moved"
    mockOps.setCommitLog({commit("c2", {"HEAD -> main"}), commit("c1")});
    branchVm.setRepositoryPath(QString::fromStdString(repoA.string()));
    REQUIRE(branchVm.waitForIdle());
    CHECK(headSpy.count() == 0);

    // Reload with HEAD unchanged: no signal
    branchVm.refresh();
    REQUIRE(branchVm.waitForIdle());
    CHECK(headSpy.count() == 0);

    // Checkout of an older commit (detached HEAD)
    mockOps.setCommitLog({commit("c2", {"main"}), commit("c1", {"HEAD"})});
    branchVm.refresh();
    REQUIRE(branchVm.waitForIdle());
    REQUIRE(headSpy.count() == 1);
    CHECK(headSpy.at(0).at(0).toString() == "c1");

    // New commit / merge on top: HEAD moves forward
    mockOps.setCommitLog({commit("c3", {"HEAD -> main"}), commit("c2"), commit("c1")});
    branchVm.refresh();
    REQUIRE(branchVm.waitForIdle());
    REQUIRE(headSpy.count() == 2);
    CHECK(headSpy.at(1).at(0).toString() == "c3");

    // Pull with nothing new: HEAD doesn't move, but the view must still go back to HEAD
    CHECK(branchVm.pullRemote("origin", "default"));
    REQUIRE(branchVm.waitForIdle());
    REQUIRE(headSpy.count() == 3);
    CHECK(headSpy.at(2).at(0).toString() == "c3");

    // The request is one-shot: a later plain reload doesn't repeat it
    branchVm.refresh();
    REQUIRE(branchVm.waitForIdle());
    CHECK(headSpy.count() == 3);

    // Checkout of a branch on the same commit also selects HEAD
    CHECK(branchVm.checkoutBranch("main"));
    REQUIRE(branchVm.waitForIdle());
    REQUIRE(headSpy.count() == 4);
    CHECK(headSpy.at(3).at(0).toString() == "c3");

    // Switching to another repository is not a HEAD move
    mockOps.setCommitLog({commit("x1", {"HEAD -> main"})});
    branchVm.setRepositoryPath(QString::fromStdString(repoB.string()));
    REQUIRE(branchVm.waitForIdle());
    CHECK(headSpy.count() == 4);

    std::error_code ec;
    std::filesystem::remove_all(repoA, ec);
    std::filesystem::remove_all(repoB, ec);
}

TEST_CASE (
"BranchManagerViewModel runs local operations asynchronously"
,
"[viewmodel][branch][async][operations]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    const auto repoA = std::filesystem::temp_directory_path() / "gf-ops-a";
    const auto repoB = std::filesystem::temp_directory_path() / "gf-ops-b";
    std::filesystem::create_directories(repoA);
    std::filesystem::create_directories(repoB);

    branchVm.setRepositoryPath(QString::fromStdString(repoA.string()));
    REQUIRE(branchVm.waitForIdle());

    QSignalSpy finishedSpy(&branchVm, &BranchManagerViewModel::operationFinished);
    QSignalSpy conflictsSpy(&branchVm, &BranchManagerViewModel::conflictsChanged);

    SECTION("each operation gets its own id, reported with its outcome") {
        REQUIRE(branchVm.createTag("v1"));
        const int tagId = branchVm.lastOperationId();
        REQUIRE(branchVm.deleteBranch("old"));
        const int deleteId = branchVm.lastOperationId();
        CHECK(tagId != deleteId);
        CHECK(branchVm.isBusy());
        CHECK(finishedSpy.count() == 0); // nothing ran on the GUI thread

        REQUIRE(branchVm.waitForIdle());
        REQUIRE(finishedSpy.count() == 2);
        // Serial executor: completions arrive in submission order
        CHECK(finishedSpy.at(0).at(0).toInt() == tagId);
        CHECK(finishedSpy.at(0).at(1).toBool());
        CHECK(finishedSpy.at(1).at(0).toInt() == deleteId);
        CHECK_FALSE(branchVm.isBusy());

        // Invalid input is rejected synchronously: no id, no completion
        const int before = branchVm.lastOperationId();
        CHECK_FALSE(branchVm.createTag("   "));
        CHECK(branchVm.lastOperationId() == before);
    }

    SECTION("a merge with conflicts exposes the conflicted files and fails") {
        mockOps.mergeConflicts = true;
        REQUIRE(branchVm.mergeBranch("feature"));
        REQUIRE(branchVm.waitForIdle());
        REQUIRE(finishedSpy.count() == 1);
        CHECK_FALSE(finishedSpy.at(0).at(1).toBool());
        CHECK(branchVm.hasConflicts());
        CHECK(branchVm.statusMessage().contains(QStringLiteral("2")));
    }

    SECTION("switching repository mid-operation reports the outcome but keeps the new state") {
        mockOps.mergeConflicts = true;
        mockOps.mergeDelayMs = 80;
        REQUIRE(branchVm.mergeBranch("feature"));
        branchVm.setRepositoryPath(QString::fromStdString(repoB.string()));
        REQUIRE(branchVm.waitForIdle());
        REQUIRE(finishedSpy.count() == 1);
        CHECK_FALSE(finishedSpy.at(0).at(1).toBool());
        // The conflicts belong to repo A: repo B, now shown, must not inherit them
        CHECK_FALSE(branchVm.hasConflicts());
        CHECK(conflictsSpy.count() == 0);
    }

    std::error_code ec;
    std::filesystem::remove_all(repoA, ec);
    std::filesystem::remove_all(repoB, ec);
}

TEST_CASE (
"BranchManagerViewModel runs fetch, pull and push off the GUI thread"
,
"[viewmodel][branch][async][remote]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    const auto repo = std::filesystem::temp_directory_path() / "gf-remote-a";
    std::filesystem::create_directories(repo);

    branchVm.setRepositoryPath(QString::fromStdString(repo.string()));
    REQUIRE(branchVm.waitForIdle());

    QSignalSpy finishedSpy(&branchVm, &BranchManagerViewModel::operationFinished);

    SECTION("a slow network operation returns immediately and completes later") {
        mockOps.remoteDelayMs = 150;
        QElapsedTimer timer;
        timer.start();
        REQUIRE(branchVm.fetchRemote("origin"));
        const int fetchId = branchVm.lastOperationId();
        REQUIRE(branchVm.pullRemote("origin", "default"));
        const int pullId = branchVm.lastOperationId();
        REQUIRE(branchVm.pushRemote("origin"));
        const int pushId = branchVm.lastOperationId();
        CHECK(timer.elapsed() < 100); // the GUI thread did not wait for the network
        CHECK(branchVm.isBusy());
        CHECK(branchVm.statusMessage().contains("Push"));
        CHECK(branchVm.remoteOperation() == "push"); // the last one started
        CHECK(finishedSpy.count() == 0);

        REQUIRE(branchVm.waitForIdle());
        REQUIRE(finishedSpy.count() == 3);
        // Same serial lane as the local operations: completions in submission order
        CHECK(finishedSpy.at(0).at(0).toInt() == fetchId);
        CHECK(finishedSpy.at(1).at(0).toInt() == pullId);
        CHECK(finishedSpy.at(2).at(0).toInt() == pushId);
        for (const auto& args : finishedSpy)
        {
            CHECK(args.at(1).toBool());
        }
        CHECK_FALSE(branchVm.isBusy());
        CHECK(branchVm.remoteOperation().isEmpty());
    }

    SECTION("a local operation or a reload does not count as a network operation") {
        branchVm.refresh();
        REQUIRE(branchVm.createTag("v1"));
        CHECK(branchVm.isBusy());
        CHECK(branchVm.remoteOperation().isEmpty());
        REQUIRE(branchVm.waitForIdle());
    }

    SECTION("a push without upstream is retried with --set-upstream on the worker") {
        mockOps.pushNeedsUpstream = true;
        REQUIRE(branchVm.pushRemote("origin"));
        REQUIRE(branchVm.waitForIdle());
        REQUIRE(finishedSpy.count() == 1);
        CHECK(finishedSpy.at(0).at(1).toBool());
        CHECK(mockOps.pushCalls == 2);
        CHECK(mockOps.lastPushSetUpstream);
    }

    SECTION("network failures are reported with a readable message") {
        mockOps.fetchFailsAuth = true;
        REQUIRE(branchVm.fetchRemote("origin"));
        REQUIRE(branchVm.waitForIdle());
        REQUIRE(finishedSpy.count() == 1);
        CHECK_FALSE(finishedSpy.at(0).at(1).toBool());
        CHECK(finishedSpy.at(0).at(2).toString().contains("SSH authentication failed"));
        CHECK(branchVm.statusMessage().contains("SSH authentication failed"));
    }

    SECTION("an empty repository path is rejected synchronously") {
        BranchManagerViewModel emptyVm(branchService, historyService, remoteMergeService);
        CHECK_FALSE(emptyVm.fetchRemote("origin"));
        CHECK_FALSE(emptyVm.pullRemote("origin"));
        CHECK_FALSE(emptyVm.pushRemote("origin"));
    }

    SECTION("a non-fast-forward rejection requests force-with-lease confirmation before retrying") {
        QSignalSpy completedSpy(&branchVm, &BranchManagerViewModel::operationCompleted);
        QSignalSpy confirmSpy(&branchVm, &BranchManagerViewModel::forcePushConfirmationRequested);

        mockOps.pushOverride = [](const gf::git::bo::RemoteOperationOptions& opts)
            -> std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        {
            if (!opts.force && !opts.forceUnconditional)
            {
                return std::unexpected(gf::git::ports::GitOpsError{
                    .kind = gf::git::ports::GitOpsError::Kind::RemoteRejected,
                    .exitCode = 1,
                    .message = "To origin\n ! [rejected] main -> main (non-fast-forward)\nerror: failed to push some refs"
                });
            }
            return gf::git::bo::RemoteOperationResult{.success = true};
        };

        REQUIRE(branchVm.pushRemote("origin", false, false, false));
        REQUIRE(branchVm.waitForIdle());

        REQUIRE(confirmSpy.count() == 1);
        CHECK(completedSpy.count() == 0); // no red toast behind the confirmation dialog
        REQUIRE(finishedSpy.count() == 1);
        CHECK_FALSE(finishedSpy.at(0).at(1).toBool());

        const auto args = confirmSpy.at(0);
        CHECK(args.at(0).toString() == "origin");
        CHECK(args.at(2).toBool() == false); // setUpstream
        CHECK(args.at(3).toBool() == false); // tags
        CHECK(args.at(4).toBool() == false); // requiresUnconditionalForce -> --force-with-lease suffices
        CHECK(args.at(5).toString().contains("diverge"));
        CHECK(args.at(6).toString().contains("non-fast-forward"));

        // User confirms the dialog -> retries with force-with-lease
        REQUIRE(branchVm.pushRemote(args.at(0).toString(), args.at(2).toBool(), true, args.at(3).toBool(),
                                    args.at(4).toBool()));
        REQUIRE(branchVm.waitForIdle());

        CHECK(mockOps.lastPushForce.load());
        CHECK_FALSE(mockOps.lastPushForceUnconditional.load());
        REQUIRE(completedSpy.count() == 1);
        CHECK(completedSpy.at(0).at(0).toBool());
        CHECK(completedSpy.at(0).at(1).toString().contains("force-with-lease"));
    }

    SECTION("a fetch-first rejection requests unconditional force confirmation and preserves auto set-upstream") {
        QSignalSpy completedSpy(&branchVm, &BranchManagerViewModel::operationCompleted);
        QSignalSpy confirmSpy(&branchVm, &BranchManagerViewModel::forcePushConfirmationRequested);

        mockOps.pushNeedsUpstream = true;
        mockOps.pushOverride = [](const gf::git::bo::RemoteOperationOptions& opts)
            -> std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        {
            if (!opts.forceUnconditional)
            {
                return std::unexpected(gf::git::ports::GitOpsError{
                    .kind = gf::git::ports::GitOpsError::Kind::RemoteRejected,
                    .exitCode = 1,
                    .message = "To origin\n ! [rejected] main -> main (fetch first)\nerror: failed to push some refs"
                });
            }
            return gf::git::bo::RemoteOperationResult{.success = true};
        };

        REQUIRE(branchVm.pushRemote("origin", false, false, false));
        REQUIRE(branchVm.waitForIdle());

        REQUIRE(confirmSpy.count() == 1);
        CHECK(completedSpy.count() == 0);
        const auto args = confirmSpy.at(0);
        CHECK(args.at(2).toBool() == true);  // setUpstream auto-retry preserved
        CHECK(args.at(4).toBool() == true);  // requiresUnconditionalForce -> --force needed

        // User confirms unconditional --force
        REQUIRE(branchVm.pushRemote(args.at(0).toString(), args.at(2).toBool(), true, args.at(3).toBool(),
                                    args.at(4).toBool()));
        REQUIRE(branchVm.waitForIdle());

        CHECK(mockOps.lastPushSetUpstream.load());
        CHECK(mockOps.lastPushForceUnconditional.load());
        REQUIRE(completedSpy.count() == 1);
        CHECK(completedSpy.at(0).at(0).toBool());
        CHECK(completedSpy.at(0).at(1).toString().contains("(force)"));
    }

    SECTION("a stale-info rejection on force-with-lease escalates to unconditional force, then stops") {
        QSignalSpy completedSpy(&branchVm, &BranchManagerViewModel::operationCompleted);
        QSignalSpy confirmSpy(&branchVm, &BranchManagerViewModel::forcePushConfirmationRequested);

        mockOps.pushOverride = [](const gf::git::bo::RemoteOperationOptions&)
            -> std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::RemoteRejected,
                .exitCode = 1,
                .message = "To origin\n ! [rejected] main -> main (stale info)\nerror: failed to push some refs"
            });
        };

        REQUIRE(branchVm.pushRemote("origin", false, true, false, false));
        REQUIRE(branchVm.waitForIdle());

        REQUIRE(confirmSpy.count() == 1);
        CHECK(confirmSpy.at(0).at(4).toBool() == true); // requiresUnconditionalForce

        // Even if unconditional --force somehow returns RemoteRejected, it must NOT prompt in a loop
        REQUIRE(branchVm.pushRemote("origin", false, true, false, true));
        REQUIRE(branchVm.waitForIdle());

        CHECK(confirmSpy.count() == 1);
        REQUIRE(completedSpy.count() == 1);
        CHECK_FALSE(completedSpy.at(0).at(0).toBool());
    }

    SECTION("a server-side remote rejected hook error does not prompt for force push") {
        QSignalSpy completedSpy(&branchVm, &BranchManagerViewModel::operationCompleted);
        QSignalSpy confirmSpy(&branchVm, &BranchManagerViewModel::forcePushConfirmationRequested);

        mockOps.pushOverride = [](const gf::git::bo::RemoteOperationOptions&)
            -> std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::RemoteRejected,
                .exitCode = 1,
                .message = "To origin\n ! [remote rejected] main -> main (protected branch hook declined)"
            });
        };

        REQUIRE(branchVm.pushRemote("origin", false, false, false));
        REQUIRE(branchVm.waitForIdle());

        CHECK(confirmSpy.count() == 0);
        REQUIRE(completedSpy.count() == 1);
        CHECK_FALSE(completedSpy.at(0).at(0).toBool());
    }

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}

TEST_CASE (
"Selection reads are asynchronous and only the latest result is applied"
,
"[viewmodel][async][latest]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    const auto repoDir = std::filesystem::temp_directory_path();
    const QString repoPath = QString::fromStdString(repoDir.string());
    gf::git::bo::DiffHunk hunk;
    hunk.header = "@@ -1 +1 @@";
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .content = "x"});
    mockOps.diffToReturn.hunks = {hunk};

    SECTION("a burst of commit-file diffs runs git at most twice and shows the last file") {
        gf::git::bl::GitDiffService diffService(mockOps);
        DiffViewModel diffVm(diffService);
        QSignalSpy loadedSpy(&diffVm, &DiffViewModel::diffLoaded);
        mockOps.echoCommitDiffPath = true;
        mockOps.readDelayMs = 30;

        for (int i = 0; i < 10; ++i)
        {
            REQUIRE(diffVm.loadCommitFileDiff(repoPath, "c0ffee1", QStringLiteral("file%1.cpp").arg(i)));
        }
        CHECK(diffVm.isLoading());
        REQUIRE(diffVm.waitForIdle());
        CHECK_FALSE(diffVm.isLoading());

        // The first request may already be running when the burst arrives; the 8 in between are
        // skipped before git runs.
        CHECK(mockOps.commitFileDiffCalls.load() <= 2);
        CHECK(diffVm.filePath() == "file9.cpp");
        CHECK(loadedSpy.count() == 1);
    }

    SECTION("clear() drops a diff that is still being read") {
        gf::git::bl::GitDiffService diffService(mockOps);
        DiffViewModel diffVm(diffService);
        mockOps.readDelayMs = 50;
        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "c0ffee1", "late.cpp"));
        diffVm.clear();
        CHECK_FALSE(diffVm.isLoading());
        // Give the late result time to arrive: it must not be applied
        QTest::qWait(150);
        CHECK(diffVm.filePath().isEmpty());
        CHECK(diffVm.isEmpty());
    }

    SECTION("commit files: only the selection the user stops on is reported") {
        gf::git::bl::GitBranchService branchService(mockOps);
        gf::git::bl::GitHistoryService historyService(mockOps);
        gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
        BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
        branchVm.setRepositoryPath(repoPath);
        REQUIRE(branchVm.waitForIdle());

        QSignalSpy filesSpy(&branchVm, &BranchManagerViewModel::commitFilesLoaded);
        mockOps.readDelayMs = 30;
        for (int i = 0; i < 10; ++i)
        {
            branchVm.requestCommitFiles(QStringLiteral("sha%1").arg(i));
        }
        CHECK(filesSpy.count() == 0); // nothing on the GUI thread
        REQUIRE(filesSpy.wait(5000));
        QTest::qWait(100); // a stale result arriving late would show up here
        REQUIRE(filesSpy.count() == 1);
        CHECK(filesSpy.at(0).at(0).toString() == "sha9");
        const auto files = filesSpy.at(0).at(1).toList();
        REQUIRE(files.size() == 1);
        CHECK(files.at(0).toMap().value("path").toString() == "file-of-sha9");
        CHECK(mockOps.commitFilesCalls.load() <= 2);
    }

    SECTION("leaving file history before it loads keeps the full history") {
        gf::git::bl::GitBranchService branchService(mockOps);
        gf::git::bl::GitHistoryService historyService(mockOps);
        gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
        BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
        branchVm.setRepositoryPath(repoPath);
        REQUIRE(branchVm.waitForIdle());

        QSignalSpy historySpy(&branchVm, &BranchManagerViewModel::fileHistoryPathChanged);
        REQUIRE(branchVm.loadFileHistory("src/main.cpp"));
        branchVm.clearFileHistory();
        REQUIRE(branchVm.waitForIdle());
        CHECK(branchVm.fileHistoryPath().isEmpty());
        CHECK(historySpy.count() == 0);
    }
}

TEST_CASE (
"BranchManagerViewModel coalesces refreshes and runs git reads off the GUI thread"
,
"[viewmodel][branch][async]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    mockOps.branchesToReturn = {
        gf::git::bo::GitBranch{.name = "main", .isCurrent = true},
        gf::git::bo::GitBranch{.name = "develop"}
    };
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);

    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    const auto tempDir = std::filesystem::temp_directory_path();

    // setRepositoryPath + several refresh() requests in the same event-loop iteration => one reload
    branchVm.setRepositoryPath(QString::fromStdString(tempDir.string()));
    branchVm.refresh();
    branchVm.refresh();
    branchVm.setRepositoryPath(QString::fromStdString(tempDir.string())); // same path: no reset
    branchVm.refresh();
    CHECK(mockOps.listBranchesCalls.load() == 0); // nothing ran synchronously

    REQUIRE(branchVm.waitForIdle());
    CHECK(mockOps.listBranchesCalls.load() == 1);
    {
        std::scoped_lock lock(mockOps.threadMutex);
        CHECK(mockOps.lastListBranchesThread != std::this_thread::get_id());
    }
    CHECK(branchVm.currentBranch() == "main");
    CHECK_FALSE(branchVm.isBusy());

    // Checkout returns immediately; branch state and signals arrive once the worker is done
    QSignalSpy switchedSpy(&branchVm, &BranchManagerViewModel::branchSwitched);
    mockOps.branchesToReturn = {
        gf::git::bo::GitBranch{.name = "main"},
        gf::git::bo::GitBranch{.name = "develop", .isCurrent = true}
    };
    REQUIRE(branchVm.checkoutBranch("develop"));
    CHECK(branchVm.isBusy());
    REQUIRE(branchVm.waitForIdle());
    CHECK(switchedSpy.count() == 1);
    CHECK(switchedSpy.at(0).at(0).toString() == "develop");
    CHECK(branchVm.currentBranch() == "develop");
    CHECK_FALSE(branchVm.isBusy());
}

TEST_CASE (
"Conflict file loading and fast-forward checks run off the GUI thread, latest wins"
,
"[viewmodel][conflict][branch][async][latest]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    mockOps.conflictFileToReturn = gf::git::bo::ConflictFile{
        .filePath = "src/a.cpp",
        .isBinary = false,
        .hunks = {
            gf::git::bo::ConflictHunk{
                .hunkIndex = 0, .startLine = 1, .baseContent = "",
                .oursContent = "ours", .theirsContent = "theirs",
                .chosenSide = std::nullopt, .customContent = std::nullopt, .isResolved = false
            }
        },
        .fullContentWithMarkers = "<<<<<<< HEAD\nours\n=======\ntheirs\n>>>>>>> feature\n"
    };
    mockOps.echoConflictFilePath = true;
    const auto repo = std::filesystem::temp_directory_path() / "gf-conflict-async";
    std::filesystem::create_directories(repo);

    SECTION("conflict resolver: only the last requested file is shown") {
        gf::git::bl::GitConflictService conflictService(mockOps);
        ConflictResolverViewModel vm(conflictService);
        vm.setRepoPath(QString::fromStdString(repo.string()));
        QSignalSpy fileSpy(&vm, &ConflictResolverViewModel::currentFilePathChanged);

        mockOps.readDelayMs = 40;
        for (int i = 0; i < 5; ++i)
        {
            REQUIRE(vm.loadFile(QStringLiteral("src/file%1.cpp").arg(i)));
        }
        CHECK(vm.isLoading());
        CHECK(vm.currentFilePath().isEmpty()); // nothing read on the GUI thread
        REQUIRE(vm.waitForIdle());
        CHECK(vm.currentFilePath() == "src/file4.cpp");
        CHECK(vm.totalHunks() == 1);
        CHECK(mockOps.conflictFileCalls <= 2); // superseded reads skipped before running git

        // Closing (clear) before the read completes: nothing lands afterwards
        REQUIRE(vm.loadFile("src/late.cpp"));
        vm.clear();
        CHECK_FALSE(vm.isLoading());
        REQUIRE(vm.waitForIdle());
        waitUntil([] { return false; }, 100);
        CHECK(vm.currentFilePath().isEmpty());
        CHECK(vm.totalHunks() == 0);
    }

    SECTION("conflict resolver: a failed read reports the error") {
        gf::git::bl::GitConflictService conflictService(mockOps);
        ConflictResolverViewModel vm(conflictService);
        vm.setRepoPath(QString::fromStdString((repo / "missing").string())); // fails path validation
        REQUIRE(vm.loadFile("src/a.cpp"));
        REQUIRE(vm.waitForIdle());
        CHECK(vm.hasError());
        CHECK(vm.currentFilePath().isEmpty());
    }

    SECTION("fast-forward check: asynchronous, only the latest answer is delivered") {
        gf::git::bl::GitBranchService branchService(mockOps);
        gf::git::bl::GitHistoryService historyService(mockOps);
        gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
        BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
        branchVm.setRepositoryPath(QString::fromStdString(repo.string()));
        REQUIRE(branchVm.waitForIdle());

        QSignalSpy ffSpy(&branchVm, &BranchManagerViewModel::fastForwardCheckReady);
        mockOps.readDelayMs = 40;
        branchVm.requestFastForwardCheck("feature", "main");
        branchVm.requestFastForwardCheck("origin/main", "feature"); // menu reopened on other branches
        CHECK(ffSpy.count() == 0);
        REQUIRE(ffSpy.wait(2000));
        waitUntil([] { return false; }, 120);
        REQUIRE(ffSpy.count() == 1);
        CHECK(ffSpy.at(0).at(0).toString() == "origin/main");
        CHECK(ffSpy.at(0).at(1).toString() == "feature");
        CHECK(ffSpy.at(0).at(2).toBool()); // "origin/" stripped: main -> feature is possible

        branchVm.requestFastForwardCheck("feature", "main");
        REQUIRE(ffSpy.wait(2000));
        CHECK_FALSE(ffSpy.last().at(2).toBool());

        // Invalid input still answers asynchronously (single code path for the menu)
        branchVm.requestFastForwardCheck("", "main");
        CHECK(ffSpy.count() == 2);
        REQUIRE(ffSpy.wait(2000));
        CHECK_FALSE(ffSpy.last().at(2).toBool());
    }

    SECTION("switching repository clears stale file history path and commit search filter") {
        gf::git::bl::GitBranchService branchService(mockOps);
        gf::git::bl::GitHistoryService historyService(mockOps);
        gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
        BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);

        const auto repoA = std::filesystem::temp_directory_path() / "gf-switch-repo-a";
        const auto repoB = std::filesystem::temp_directory_path() / "gf-switch-repo-b";
        std::filesystem::create_directories(repoA);
        std::filesystem::create_directories(repoB);

        branchVm.setRepositoryPath(QString::fromStdString(repoA.string()));
        REQUIRE(branchVm.waitForIdle());

        // Activate a file history filter and a search filter on repoA
        REQUIRE(branchVm.loadFileHistory("only-in-repo-a.cpp"));
        REQUIRE(branchVm.waitForIdle());
        REQUIRE(branchVm.fileHistoryPath() == "only-in-repo-a.cpp");
        branchVm.commitHistory()->setSearchFilter("only-in-repo-a");
        REQUIRE(branchVm.commitHistory()->searchFilter() == "only-in-repo-a");

        // Switching to repoB must clear both so repoB's commits are not filtered out
        QSignalSpy fileHistorySpy(&branchVm, &BranchManagerViewModel::fileHistoryPathChanged);
        branchVm.setRepositoryPath(QString::fromStdString(repoB.string()));
        CHECK(branchVm.fileHistoryPath().isEmpty());
        CHECK(fileHistorySpy.count() >= 1);
        CHECK(branchVm.commitHistory()->searchFilter().isEmpty());
        REQUIRE(branchVm.waitForIdle());

        std::error_code ecClean;
        std::filesystem::remove_all(repoA, ecClean);
        std::filesystem::remove_all(repoB, ecClean);
    }

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}

