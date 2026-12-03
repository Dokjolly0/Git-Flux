#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

TEST_CASE (
"WorkingTreeViewModel and CommitBoxViewModel reactive behavior"
,
"[viewmodel][session]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitWorkingTreeService statusService(mockOps);
    gf::git::bl::GitStagingService stagingService(mockOps);

    auto validTempDir = std::filesystem::temp_directory_path();

    SECTION("WorkingTreeViewModel refreshes and manages changes") {
        WorkingTreeViewModel wtVm(statusService, stagingService);

        mockOps.statusToReturn.branch.headName = "feature/phase2";
        mockOps.statusToReturn.branch.ahead = 2;
        mockOps.statusToReturn.stagedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
            .path = "a.txt",
            .originalPath = {},
            .kind = gf::git::bo::FileChangeKind::Added,
            .statusCode = 'A'
        });
        mockOps.statusToReturn.unstagedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
            .path = "b.txt",
            .originalPath = {},
            .kind = gf::git::bo::FileChangeKind::Modified,
            .statusCode = 'M'
        });
        mockOps.statusToReturn.conflictedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
            .path = "merge.txt",
            .originalPath = {},
            .kind = gf::git::bo::FileChangeKind::Conflicted,
            .statusCode = 'U'
        });

        QSignalSpy statusSpy(&wtVm, &WorkingTreeViewModel::statusChanged);
        QSignalSpy refreshedSpy(&wtVm, &WorkingTreeViewModel::refreshed);
        bool refreshed = wtVm.refresh(QString::fromStdString(validTempDir.string()));
        REQUIRE(refreshed);
        // Asynchronous: nothing is applied until the git worker delivers the status
        CHECK(statusSpy.count() == 0);
        REQUIRE(wtVm.waitForIdle());
        CHECK(statusSpy.count() == 1);
        CHECK(refreshedSpy.count() == 1);
        CHECK(wtVm.branchName().toStdString() == "feature/phase2");
        CHECK(wtVm.stagedCount() == 1);
        CHECK(wtVm.unstagedCount() == 1);
        CHECK_FALSE(wtVm.isClean());

        // The WIP file list flags unmerged paths: opening one starts the conflict resolver
        const auto wipFiles = wtVm.getAllWorkingFiles();
        REQUIRE(wipFiles.size() == 3);
        QHash<QString, bool> conflicted;
        for (const auto& f : wipFiles)
        {
            const auto m = f.toMap();
            conflicted[m.value("path").toString()] = m.value("isConflicted").toBool();
        }
        CHECK(conflicted.value("merge.txt"));
        CHECK_FALSE(conflicted.value("b.txt"));
        CHECK_FALSE(conflicted.value("a.txt"));

        // A refresh with nothing new still reports completion, without statusChanged
        CHECK(wtVm.refresh(QString::fromStdString(validTempDir.string())));
        REQUIRE(wtVm.waitForIdle());
        CHECK(statusSpy.count() == 1);
        CHECK(refreshedSpy.count() == 2);

        // Stage file trigger (busy while the operation runs, then a status re-read)
        QSignalSpy busySpy(&wtVm, &WorkingTreeViewModel::isBusyChanged);
        CHECK(wtVm.stageFile(QString::fromStdString(validTempDir.string()), "b.txt"));
        CHECK(wtVm.isBusy());
        REQUIRE(wtVm.waitForIdle());
        CHECK_FALSE(wtVm.isBusy());
        CHECK(busySpy.count() == 2);
        CHECK(mockOps.stageCalled);
        CHECK(refreshedSpy.count() == 3);

        // Unstage file trigger
        CHECK(wtVm.unstageFile(QString::fromStdString(validTempDir.string()), "a.txt"));
        REQUIRE(wtVm.waitForIdle());
        CHECK(mockOps.unstageCalled);

        // Discard file and discard all triggers
        CHECK(wtVm.discardFile(QString::fromStdString(validTempDir.string()), "a.txt"));
        REQUIRE(wtVm.waitForIdle());
        CHECK(mockOps.discardCalled);
        CHECK(wtVm.discardAll(QString::fromStdString(validTempDir.string())));
        REQUIRE(wtVm.waitForIdle());
    }

    SECTION("WorkingTreeViewModel coalesces refreshes and drops stale results") {
        WorkingTreeViewModel wtVm(statusService, stagingService);
        QSignalSpy refreshedSpy(&wtVm, &WorkingTreeViewModel::refreshed);
        const QString path = QString::fromStdString(validTempDir.string());

        // A burst (poll timer + fs watcher + focus) reads the status at most twice
        mockOps.getStatusCalls = 0;
        for (int i = 0; i < 10; ++i)
        {
            CHECK(wtVm.refresh(path));
        }
        REQUIRE(wtVm.waitForIdle());
        CHECK(mockOps.getStatusCalls.load() == 2);
        CHECK(refreshedSpy.count() == 2);

        // Clearing while a read is in flight: the late result must not resurrect the old state
        mockOps.statusToReturn.branch.headName = "stale";
        CHECK(wtVm.refresh(path));
        CHECK_FALSE(wtVm.refresh({}));
        REQUIRE(wtVm.waitForIdle());
        CHECK(wtVm.branchName().isEmpty());
        CHECK(refreshedSpy.count() == 2);
    }

    SECTION("Stage then commit stay ordered on a shared executor") {
        // The WIP "commit" button stages everything and commits right away: with a shared serial
        // executor the commit can't overtake a slow stage.
        SerialGitExecutor executor;
        WorkingTreeViewModel wtVm(statusService, stagingService, executor);
        CommitBoxViewModel commitVm(stagingService, executor);
        const QString path = QString::fromStdString(validTempDir.string());

        mockOps.stageAllDelayMs = 80;
        CHECK(wtVm.stageAll(path));
        commitVm.setCommitMessage("feat: stage and commit");
        CHECK(commitVm.executeCommit(path));
        REQUIRE(commitVm.waitForIdle());
        REQUIRE(wtVm.waitForIdle());

        CHECK(mockOps.stageAllOrder.load() == 1);
        CHECK(mockOps.commitOrder.load() == 2);
    }

    SECTION("CommitBoxViewModel validates message and triggers commit") {
        CommitBoxViewModel commitVm(stagingService);

        CHECK_FALSE(commitVm.executeCommit(QString::fromStdString(validTempDir.string())));

        commitVm.setCommitMessage("feat(core): initial implementation");

        QSignalSpy successSpy(&commitVm, &CommitBoxViewModel::commitSucceeded);
        bool committed = commitVm.executeCommit(QString::fromStdString(validTempDir.string()));
        REQUIRE(committed);
        // Running: busy, and a second commit can't start
        CHECK(commitVm.isBusy());
        CHECK_FALSE(commitVm.executeCommit(QString::fromStdString(validTempDir.string())));
        REQUIRE(commitVm.waitForIdle());
        CHECK(mockOps.commitCalled);
        CHECK(successSpy.count() == 1);

        // Upon commit completion, message is reset so a repeat executeCommit refuses to start
        CHECK_FALSE(commitVm.executeCommit(QString::fromStdString(validTempDir.string())));
    }

    SECTION("A refused commit is reported and keeps the message") {
        CommitBoxViewModel commitVm(stagingService);
        mockOps.commitError = gf::git::ports::GitOpsError{
            .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed, .exitCode = 1,
            .message = "pre-commit hook failed: lint errors", .command = "git commit"};
        commitVm.setCommitMessage("feat: blocked by the hook");

        QSignalSpy successSpy(&commitVm, &CommitBoxViewModel::commitSucceeded);
        QSignalSpy failedSpy(&commitVm, &CommitBoxViewModel::commitFailed);
        REQUIRE(commitVm.executeCommit(QString::fromStdString(validTempDir.string())));
        REQUIRE(commitVm.waitForIdle());
        CHECK(successSpy.isEmpty());
        REQUIRE(failedSpy.count() == 1);
        CHECK(failedSpy.at(0).at(0).toString().contains(QStringLiteral("pre-commit hook failed")));
        // The message is kept: committing again (after fixing the cause) starts right away
        mockOps.commitError.reset();
        CHECK(commitVm.executeCommit(QString::fromStdString(validTempDir.string())));
        REQUIRE(commitVm.waitForIdle());
        CHECK(successSpy.count() == 1);
        mockOps.commitError.reset();
    }
}

