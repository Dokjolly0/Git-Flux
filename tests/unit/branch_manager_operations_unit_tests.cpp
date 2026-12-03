#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

TEST_CASE (
"BranchManagerViewModel passes the saved token of each remote to fetch, pull and push"
,
"[viewmodel][branch][remote][credentials]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    mockOps.remotesToReturn = {
        {.name = "origin", .fetchUrl = "https://github.com/Dokjolly0/RemoteViewer.git",
         .pushUrl = "https://github.com/Dokjolly0/RemoteViewer.git"},
        {.name = "lan", .fetchUrl = "http://192.168.1.122:3000/Dokjolly/FileHub.git",
         .pushUrl = "git@git.alexviolatto.dev:Dokjolly/FileHub.git"},
        {.name = "plain", .fetchUrl = "https://example.org/x.git", .pushUrl = "https://example.org/x.git"},
    };
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);

    QStringList resolvedOnGuiThread;
    branchVm.setHttpsCredentialResolver([&](const QString& url) -> gf::git::bo::HttpsCredentialLoader
    {
        CHECK(QThread::currentThread() == QCoreApplication::instance()->thread());
        resolvedOnGuiThread << url;
        if (url.startsWith("https://github.com/"))
        {
            return [] { return std::optional(gf::git::bo::HttpsCredential{"x-access-token", "ghp_saved", "github.com"}); };
        }
        if (url.startsWith("http://192.168.1.122"))
        {
            return [] { return std::optional(gf::git::bo::HttpsCredential{"alex", "forgejo", "192.168.1.122"}); };
        }
        return {};
    });

    const auto repo = std::filesystem::temp_directory_path() / "gf-remote-credentials";
    std::filesystem::create_directories(repo);
    branchVm.setRepositoryPath(QString::fromStdString(repo.string()));
    REQUIRE(branchVm.waitForIdle());

    REQUIRE(branchVm.fetchRemote("origin"));
    REQUIRE(branchVm.pullRemote("origin"));
    REQUIRE(branchVm.pushRemote("origin"));
    REQUIRE(branchVm.fetchRemote("lan"));
    REQUIRE(branchVm.pushRemote("lan")); // SSH push URL: no token
    REQUIRE(branchVm.fetchRemote("plain")); // no profile for this server
    REQUIRE(branchVm.fetchRemote("missing"));
    REQUIRE(branchVm.fetchRemote("whatever", true)); // --all: origin's token, bound to its host
    REQUIRE(branchVm.waitForIdle());

    const std::vector<std::string> expected{
        "fetch:x-access-token/ghp_saved@github.com",
        "pull:x-access-token/ghp_saved@github.com",
        "push:x-access-token/ghp_saved@github.com",
        "fetch:alex/forgejo@192.168.1.122",
        "push:",
        "fetch:",
        "fetch:",
        "fetch:x-access-token/ghp_saved@github.com",
    };
    CHECK(mockOps.takeCredentialsSeen() == expected);
    CHECK(resolvedOnGuiThread.contains("git@git.alexviolatto.dev:Dokjolly/FileHub.git"));

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}

TEST_CASE (
"BranchManagerViewModel operations and signal propagation"
,
"[viewmodel][branch][manager]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);

    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    auto tempDir = std::filesystem::temp_directory_path();

    branchVm.setRepositoryPath(QString::fromStdString(tempDir.string()));
    REQUIRE(branchVm.waitForIdle());

    QSignalSpy switchedSpy(&branchVm, &BranchManagerViewModel::branchSwitched);
    QSignalSpy completedSpy(&branchVm, &BranchManagerViewModel::operationCompleted);

    // Checkout
    bool checkedOut = branchVm.checkoutBranch("main");
    CHECK(checkedOut);
    // Checkout runs on the background worker: wait for it (and the coalesced refresh) to finish
    REQUIRE(branchVm.waitForIdle());
    CHECK_FALSE(branchVm.isBusy());
    CHECK(switchedSpy.count() == 1);
    CHECK(completedSpy.count() == 1);

    // Create branch
    bool created = branchVm.createBranch("feature/test", true);
    CHECK(created);
    REQUIRE(branchVm.waitForIdle());
    CHECK(switchedSpy.count() == 2);
    CHECK(completedSpy.count() == 2);

    // Delete branch
    bool deleted = branchVm.deleteBranch("feature/test", false);
    CHECK(deleted);
    REQUIRE(branchVm.waitForIdle());
    CHECK(completedSpy.count() == 3);

    // Rename branch
    bool renamed = branchVm.renameBranch("old-name", "new-name");
    CHECK(renamed);
    REQUIRE(branchVm.waitForIdle());
    CHECK(completedSpy.count() == 4);

    // Merge branch (defaults to --no-ff so an explicit Merge always creates a merge commit)
    mockOps.lastMergeNoFastForward = false;
    bool merged = branchVm.mergeBranch("feature/test");
    CHECK(merged);
    REQUIRE(branchVm.waitForIdle());
    CHECK(mockOps.lastMergeNoFastForward.load() == true);
    CHECK(completedSpy.count() == 5);

    // Remote operations with options
    CHECK(branchVm.fetchRemote("origin", false));
    CHECK(branchVm.fetchRemote("origin", true));
    CHECK(branchVm.pullRemote("origin", "default"));
    CHECK(branchVm.pullRemote("origin", "rebase"));
    CHECK(branchVm.pullRemote("origin", "ff-only"));
    CHECK(branchVm.pushRemote("origin", false, false, false));
    CHECK(branchVm.pushRemote("origin", true, false, false));
    CHECK(branchVm.pushRemote("origin", false, true, false));
    CHECK(branchVm.pushRemote("origin", false, false, true));
    REQUIRE(branchVm.waitForIdle());

    // Branch creation with custom start point
    CHECK(branchVm.createBranch("feature/from-commit", true, "a1b2c3d"));
    REQUIRE(branchVm.waitForIdle());

    // Remote URL manipulation and SSH conversion
    CHECK(branchVm.setRemoteUrl("origin", "https://github.com/Dokjolly0/Git-Flux.git"));
    REQUIRE(branchVm.waitForIdle());
    CHECK(branchVm.remoteUrl() == "https://github.com/Dokjolly0/Git-Flux.git");

    CHECK(branchVm.convertRemoteToSsh("origin"));
    REQUIRE(branchVm.waitForIdle());
    CHECK(branchVm.remoteUrl() == "git@github.com:Dokjolly0/Git-Flux.git");

    // Pull Request URL Generation
    QString githubPrUrl = branchVm.buildPullRequestUrl("feature/drag-and-drop", "main", "Feature PR", "PR Description");
    CHECK(githubPrUrl.contains("https://github.com/Dokjolly0/Git-Flux/compare/main...feature/drag-and-drop"));
    CHECK(githubPrUrl.contains("expand=1"));
    CHECK(githubPrUrl.contains("title=Feature"));

    // GitLab PR URL
    CHECK(branchVm.setRemoteUrl("origin", "https://gitlab.com/group/my-project.git"));
    REQUIRE(branchVm.waitForIdle());
    QString gitlabPrUrl = branchVm.buildPullRequestUrl("feature/x", "main", "Title", "Body");
    CHECK(gitlabPrUrl.contains("https://gitlab.com/group/my-project/-/merge_requests/new"));
    CHECK(gitlabPrUrl.contains("source_branch"));
    CHECK(gitlabPrUrl.contains("feature/x"));

    // Bitbucket PR URL
    CHECK(branchVm.setRemoteUrl("origin", "git@bitbucket.org:org/repo.git"));
    REQUIRE(branchVm.waitForIdle());
    QString bitbucketPrUrl = branchVm.buildPullRequestUrl("feature/y", "main");
    CHECK(bitbucketPrUrl.contains("https://bitbucket.org/org/repo/pull-requests/new"));
    CHECK(bitbucketPrUrl.contains("source=feature/y"));

    // Git operations: Checkout commit, Reset, Revert, Tag, Worktree, Cherry-pick, Rebase
    gf::git::bl::GitRebaseService rebaseService(mockOps);
    BranchManagerViewModel branchVmWithRebase(branchService, historyService, remoteMergeService, &rebaseService);
    branchVmWithRebase.setRepositoryPath(QString::fromStdString(tempDir.string()));
    REQUIRE(branchVmWithRebase.waitForIdle());

    CHECK(branchVmWithRebase.checkoutCommit("c0ffee1"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.resetCommit("c0ffee1", "soft"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.resetCommit("c0ffee1", "mixed"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.resetCommit("c0ffee1", "hard"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.revertCommit("c0ffee1"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.cherryPickCommit("c0ffee1"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.createTag("v1.0.0", "c0ffee1", "Annotated tag"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.deleteTag("v1.0.0"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.createWorktree(QString::fromStdString((tempDir / "wt_test").string()), "c0ffee1"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.rebaseOnto("main"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.rebaseBranch("feature/test", "main"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    mockOps.lastMergeNoFastForward = false;
    CHECK(branchVmWithRebase.mergeBranchInto("feature/test", "main"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(mockOps.lastMergeNoFastForward.load() == true);

    mockOps.lastMergeNoFastForward = false;
    CHECK(branchVmWithRebase.mergeBranchInto("feature/test", "develop"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(mockOps.lastMergeNoFastForward.load() == true);

    // File history & repository files
    QSignalSpy fileHistorySpy(&branchVmWithRebase, &BranchManagerViewModel::fileHistoryPathChanged);
    CHECK(branchVmWithRebase.fileHistoryPath().isEmpty());
    CHECK(branchVmWithRebase.loadFileHistory("src/main.cpp"));
    REQUIRE(branchVmWithRebase.waitForIdle());
    CHECK(branchVmWithRebase.fileHistoryPath() == "src/main.cpp");
    CHECK(fileHistorySpy.count() == 1);

    branchVmWithRebase.clearFileHistory();
    CHECK(branchVmWithRebase.fileHistoryPath().isEmpty());
    CHECK(fileHistorySpy.count() == 2);

    QSignalSpy repoFilesSpy(&branchVmWithRebase, &BranchManagerViewModel::repositoryFilesLoaded);
    branchVmWithRebase.requestRepositoryFiles();
    REQUIRE(branchVmWithRebase.waitForIdle());
    // Without a repository the (empty) answer is immediate, otherwise it arrives from the worker
    REQUIRE((repoFilesSpy.count() == 1 || repoFilesSpy.wait(5000)));
}

TEST_CASE("Multi-commit selection follows --first-parent by default, supports cross-branch flag and UI branch filter", "[viewmodels][multiselect]")
{
    ensureQtApp();

    // Build an interleaved multi-branch DAG with a merge commit:
    // row 0: C5 (develop) -> parent0 = C4
    // row 1: F2 (feat-x)  -> parent0 = F1
    // row 2: C4 (merge)   -> parent0 = C3, parent1 = M1 (side branch merged into develop)
    // row 3: M1 (side)    -> parent0 = C2
    // row 4: F1 (feat-x)  -> parent0 = C2
    // row 5: C3 (develop) -> parent0 = C2
    // row 6: C2 (develop) -> parent0 = C1
    // row 7: C1 (root)    -> parents = {}
    auto makeCommit = [](const char* sha, const char* subject, std::vector<std::string> parents,
                         std::vector<std::string> decs = {})
    {
        gf::git::bo::GitCommitLogItem item;
        item.sha = sha;
        item.shortSha = std::string(sha).substr(0, std::min<std::size_t>(7, std::strlen(sha)));
        item.subject = subject;
        item.authorName = "Dev";
        item.authorEmail = "dev@local";
        item.authorDateIso = "2026-11-27T12:00:00Z";
        item.parents = std::move(parents);
        item.refDecorations = std::move(decs);
        return item;
    };

    std::vector<gf::git::bo::GitCommitLogItem> dag = {
        makeCommit("c500000", "C5 tip", {"c400000"}, {"HEAD -> develop"}),
        makeCommit("f200000", "F2 feat", {"f100000"}, {"feat-x"}),
        makeCommit("c400000", "C4 merge side", {"c300000", "m100000"}),
        makeCommit("m100000", "M1 side commit", {"c200000"}),
        makeCommit("f100000", "F1 feat", {"c200000"}),
        makeCommit("c300000", "C3 develop", {"c200000"}),
        makeCommit("c200000", "C2 common", {"c100000"}),
        makeCommit("c100000", "C1 root", {})
    };

    MockFullGitOps mockOps;
    mockOps.setCommitLog(dag);
    mockOps.branchesToReturn = {
        gf::git::bo::GitBranch{.name = "develop", .isCurrent = true},
        gf::git::bo::GitBranch{.name = "feat-x", .isCurrent = false}
    };

    gf::git::bl::GitBranchService branchSvc(mockOps);
    gf::git::bl::GitHistoryService histSvc(mockOps);
    gf::git::bl::GitRemoteMergeService remoteSvc(mockOps);
    gf::desktop::BranchManagerViewModel vm(branchSvc, histSvc, remoteSvc);

    const auto tmpDir = std::filesystem::temp_directory_path() / "gf_vm_multiselect_test";
    std::filesystem::create_directories(tmpDir);
    vm.setRepositoryPath(QString::fromStdString(tmpDir.string()));
    REQUIRE(vm.waitForIdle());
    REQUIRE(vm.commitHistory()->rowCount() == 8);

    SECTION("Default mode (BranchOnly) selects strictly --first-parent chain and excludes interleaved/merged side commits")
    {
        REQUIRE_FALSE(vm.allowCrossBranchMultiSelect());
        REQUIRE(vm.multiSelectBranchFilterActive());

        // Select C5 (row 0), then Shift+Click C3 (row 5)
        vm.selectSingleCommit(0);
        REQUIRE(vm.selectCommitRangeTo(5));

        // Must contain ONLY C5 -> C4 -> C3 (skipping F2, M1, F1!)
        REQUIRE(vm.selectedCommitsCount() == 3);
        REQUIRE(vm.effectiveSelectedCommitsCount() == 3);
        REQUIRE(vm.isShaSelected(QStringLiteral("c500000")));
        REQUIRE(vm.isShaSelected(QStringLiteral("c400000")));
        REQUIRE(vm.isShaSelected(QStringLiteral("c300000")));
        REQUIRE_FALSE(vm.isShaSelected(QStringLiteral("f200000")));
        REQUIRE(vm.hasRawMultiSelection());
        REQUIRE(vm.isMultiSelectContiguousRange());
        REQUIRE(vm.multiSelectRangeBase() == QStringLiteral("c200000"));
        REQUIRE(vm.multiSelectRangeHead() == QStringLiteral("c500000"));

        // Shift+Click on F2 (row 1, different branch) is blocked in default branch-only mode
        REQUIRE_FALSE(vm.selectCommitRangeTo(1));
        CHECK_FALSE(vm.statusMessage().isEmpty());

        // Ctrl+Click on M1 (row 3, second parent of merge C4, NOT first-parent) is blocked in branch-only mode
        REQUIRE_FALSE(vm.toggleCommitSelectionAt(3));

        // Ctrl+Click on C1 (row 7, on --first-parent line) IS allowed, making selection non-contiguous (skips C2)
        REQUIRE(vm.toggleCommitSelectionAt(7));
        REQUIRE(vm.selectedCommitsCount() == 4);
        REQUIRE(vm.isShaSelected(QStringLiteral("c100000")));
        REQUIRE_FALSE(vm.isShaSelected(QStringLiteral("c200000")));
        REQUIRE_FALSE(vm.isMultiSelectContiguousRange());

        // Shift+Click to root C1 sets empty tree as baseRevision
        vm.selectSingleCommit(0);
        REQUIRE(vm.selectCommitRangeTo(7));
        REQUIRE(vm.isMultiSelectContiguousRange());
        REQUIRE(vm.multiSelectRangeBase() == QStringLiteral("4b825dc642cb6eb9a060e54bf8d69288fbee4904"));
    }

    SECTION("Cross-branch flag enables cross-branch selection, while UI branch toggle narrows/restores without losing raw selection")
    {
        vm.setAllowCrossBranchMultiSelect(true);
        REQUIRE(vm.allowCrossBranchMultiSelect());
        REQUIRE_FALSE(vm.multiSelectBranchFilterActive());

        // Click C5 (row 0), Shift+Click C3 (row 5): includes interleaved F2, M1, F1 across branches
        vm.selectSingleCommit(0);
        REQUIRE(vm.selectCommitRangeTo(5));
        REQUIRE(vm.selectedCommitsCount() == 6);
        REQUIRE(vm.effectiveSelectedCommitsCount() == 6);
        REQUIRE_FALSE(vm.isMultiSelectContiguousRange());
        REQUIRE(vm.isShaSelected(QStringLiteral("f200000")));
        REQUIRE(vm.isShaEffectivelySelected(QStringLiteral("f200000")));

        // Toggle UI "Solo branch" filter ON -> narrows effective selection to C5 -> C4 -> C3 and upgrades to contiguous range!
        vm.setMultiSelectBranchFilterActive(true);
        REQUIRE(vm.multiSelectBranchFilterActive());
        REQUIRE(vm.selectedCommitsCount() == 6); // raw selection preserved!
        REQUIRE(vm.effectiveSelectedCommitsCount() == 3);
        REQUIRE(vm.isShaEffectivelySelected(QStringLiteral("c500000")));
        REQUIRE(vm.isShaEffectivelySelected(QStringLiteral("c400000")));
        REQUIRE(vm.isShaEffectivelySelected(QStringLiteral("c300000")));
        REQUIRE(vm.isMultiSelectContiguousRange());
        REQUIRE(vm.isShaSelected(QStringLiteral("f200000")));
        REQUIRE_FALSE(vm.isShaEffectivelySelected(QStringLiteral("f200000")));

        // Toggle UI "Solo branch" filter OFF -> restores full 6-commit cross-branch selection!
        vm.setMultiSelectBranchFilterActive(false);
        REQUIRE(vm.effectiveSelectedCommitsCount() == 6);
        REQUIRE_FALSE(vm.isMultiSelectContiguousRange());
        REQUIRE(vm.isShaEffectivelySelected(QStringLiteral("f200000")));

        // Ctrl+Click toggles individual commit from another branch cleanly
        vm.selectSingleCommit(0);
        REQUIRE(vm.toggleCommitSelectionAt(1)); // add F2
        REQUIRE(vm.selectedCommitsCount() == 2);
        REQUIRE(vm.isShaSelected(QStringLiteral("c500000")));
        REQUIRE(vm.isShaSelected(QStringLiteral("f200000")));
        REQUIRE(vm.toggleCommitSelectionAt(1)); // remove F2 -> back to single commit C5
        REQUIRE(vm.selectedCommitsCount() == 1);
        REQUIRE(vm.isShaSelected(QStringLiteral("c500000")));
        REQUIRE_FALSE(vm.hasRawMultiSelection());

        // Esc / clearMultiSelection collapses back to anchor
        REQUIRE(vm.selectCommitRangeTo(5));
        REQUIRE(vm.hasRawMultiSelection());
        vm.clearMultiSelection();
        REQUIRE_FALSE(vm.hasRawMultiSelection());
        REQUIRE(vm.selectedCommitsCount() == 1);
        REQUIRE(vm.isShaSelected(QStringLiteral("c500000")));
    }

    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
}

TEST_CASE("BranchManagerViewModel supports push and pull for any local branch and resolves its upstream remote",
          "[viewmodel][branch][remote]")
{
    ensureQtApp();

    MockFullGitOps mockOps;
    mockOps.remotesToReturn = {
        {.name = "origin", .fetchUrl = "https://github.com/Dokjolly0/Git-Flux.git",
         .pushUrl = "https://github.com/Dokjolly0/Git-Flux.git"},
        {.name = "nas", .fetchUrl = "git@nas:Git-Flux.git", .pushUrl = "git@nas:Git-Flux.git"},
    };
    mockOps.branchesToReturn = {
        {.name = "develop", .shortName = "develop", .upstream = "origin/develop",
         .isCurrent = true, .type = gf::git::bo::BranchType::Local},
        {.name = "release", .shortName = "release", .upstream = "nas/release",
         .isCurrent = false, .type = gf::git::bo::BranchType::Local},
        {.name = "local-only", .shortName = "local-only", .upstream = "",
         .isCurrent = false, .type = gf::git::bo::BranchType::Local},
    };

    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);

    const auto repo = std::filesystem::temp_directory_path() / "gf-branch-remote-context";
    std::filesystem::create_directories(repo);
    branchVm.setRepositoryPath(QString::fromStdString(repo.string()));
    REQUIRE(branchVm.waitForIdle());
    REQUIRE(branchVm.currentBranch() == QStringLiteral("develop"));

    // Current branch: regular git pull & git push on resolved upstream remote ("origin")
    REQUIRE(branchVm.pullRemote(QString(), QStringLiteral("default"), QStringLiteral("develop")));
    REQUIRE(branchVm.pushRemote(QString(), false, false, false, false, QStringLiteral("develop")));

    // Non-current branch with custom upstream remote ("nas"):
    // pull uses `git fetch nas release:release` (safe fast-forward without touching HEAD), push targets "release".
    REQUIRE(branchVm.pullRemote(QString(), QStringLiteral("default"), QStringLiteral("release")));
    REQUIRE(branchVm.pushRemote(QString(), false, false, false, false, QStringLiteral("release")));

    // Non-current branch without upstream falls back to "origin"
    REQUIRE(branchVm.pushRemote(QString(), false, false, false, false, QStringLiteral("local-only")));
    REQUIRE(branchVm.waitForIdle());

    const std::vector<std::string> expected{
        "pull:origin:develop",
        "push:origin:develop",
        "fetch:nas:release:release",
        "push:nas:release",
        "push:origin:local-only",
    };
    CHECK(mockOps.takeRemoteOpsLog() == expected);

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}



TEST_CASE("File history: every commit gets the branch inferred on the full graph", "[viewmodel][branch][history]")
{
    ensureQtApp();

    // Full graph: main = m1 <- m2 <- m3, feature = m1 <- f1 (not merged)
    using Item = gf::git::bo::GitCommitLogItem;
    MockFullGitOps mockOps;
    mockOps.setCommitLog({
        Item{.sha = "m3", .parents = {"m2"}, .subject = "m3", .refDecorations = {"HEAD -> main"}},
        Item{.sha = "f1", .parents = {"m1"}, .subject = "f1", .refDecorations = {"feature"}},
        Item{.sha = "m2", .parents = {"m1"}, .subject = "m2"},
        Item{.sha = "m1", .subject = "m1"},
    });
    // The file was touched by f1, m2 and m1: none of them is a branch tip in the filtered list
    mockOps.pathFilteredCommitLog = std::vector<Item>{
        Item{.sha = "f1", .parents = {"m1"}, .subject = "f1"},
        Item{.sha = "m2", .parents = {"m1"}, .subject = "m2"},
        Item{.sha = "m1", .subject = "m1"},
    };

    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    const auto tempDir = std::filesystem::temp_directory_path() / "gf_file_history_branches";
    std::filesystem::create_directories(tempDir);
    branchVm.setRepositoryPath(QString::fromStdString(tempDir.string()));
    REQUIRE(branchVm.waitForIdle());

    const auto branchOf = [&](const QString& sha)
    {
        auto* model = branchVm.commitHistory();
        const int row = model->indexOfSha(sha);
        REQUIRE(row >= 0);
        return model->data(model->index(row, 0), CommitHistoryListModel::InferredBranchRole).toString();
    };

    REQUIRE(branchVm.loadFileHistory("a.txt"));
    REQUIRE(branchVm.waitForIdle());
    REQUIRE(branchVm.commitHistory()->rowCount() == 3);
    CHECK(branchOf("f1") == "feature");
    CHECK(branchOf("m2") == "main");
    CHECK(branchOf("m1") == "main");

    // A refresh in file history mode keeps them
    branchVm.refresh();
    REQUIRE(branchVm.waitForIdle());
    CHECK(branchOf("f1") == "feature");
    CHECK(branchOf("m2") == "main");
}
