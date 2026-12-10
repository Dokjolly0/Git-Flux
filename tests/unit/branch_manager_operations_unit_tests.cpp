#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"
#include "core/modules/git/bl/unified_diff_parser.hpp"

TEST_CASE (
"BranchManagerViewModel passes the saved token of each remote to fetch, pull and push"
,
"[viewmodel][branch][remote][credentials]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    mockOps.remotesToReturn = {
        {.name = "origin", .fetchUrl = "https://github.com/octocat/hello-world.git",
         .pushUrl = "https://github.com/octocat/hello-world.git"},
        {.name = "lan", .fetchUrl = "http://192.168.1.122:3000/octocat/hello-world.git",
         .pushUrl = "git@git.example.com:octocat/hello-world.git"},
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
    CHECK(resolvedOnGuiThread.contains("git@git.example.com:octocat/hello-world.git"));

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
    CHECK(branchVm.setRemoteUrl("origin", "https://github.com/octocat/Git-Flux.git"));
    REQUIRE(branchVm.waitForIdle());
    CHECK(branchVm.remoteUrl() == "https://github.com/octocat/Git-Flux.git");

    CHECK(branchVm.convertRemoteToSsh("origin"));
    REQUIRE(branchVm.waitForIdle());
    CHECK(branchVm.remoteUrl() == "git@github.com:octocat/Git-Flux.git");

    // Pull Request URL Generation
    QString githubPrUrl = branchVm.buildPullRequestUrl("feature/drag-and-drop", "main", "Feature PR", "PR Description");
    CHECK(githubPrUrl.contains("https://github.com/octocat/Git-Flux/compare/main...feature/drag-and-drop"));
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
        {.name = "origin", .fetchUrl = "https://github.com/octocat/Git-Flux.git",
         .pushUrl = "https://github.com/octocat/Git-Flux.git"},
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

namespace
{
    gf::git::bo::GitCommitLogItem lineItem(const std::string& sha, const std::string& date,
                                           std::vector<std::string> parents = {})
    {
        return gf::git::bo::GitCommitLogItem{.sha = sha, .shortSha = sha, .parents = std::move(parents),
                                             .committerDateIso = date, .subject = sha};
    }

    struct LineHistoryFixture
    {
        MockFullGitOps mockOps;
        gf::git::bl::GitBranchService branchService{mockOps};
        gf::git::bl::GitHistoryService historyService{mockOps};
        gf::git::bl::GitRemoteMergeService remoteMergeService{mockOps};
        std::unique_ptr<BranchManagerViewModel> vm;

        LineHistoryFixture()
        {
            ensureQtApp();
            // Full graph: main = c1 <- c2 <- c3 <- c4 (HEAD), plus a merge m1 of a branch b1 into c3
            auto head = lineItem("c4", "2026-01-04T10:00:00+00:00", {"m1"});
            head.refDecorations = {"HEAD -> main"};
            mockOps.setCommitLog({
                head,
                lineItem("m1", "2026-01-03T12:00:00+00:00", {"c3", "b1"}),
                lineItem("b1", "2026-01-03T11:00:00+00:00", {"c2"}),
                lineItem("c3", "2026-01-03T10:00:00+00:00", {"c2"}),
                lineItem("c2", "2026-01-02T10:00:00+00:00", {"c1"}),
                lineItem("c1", "2026-01-01T10:00:00+00:00"),
            });
            // The block was changed by m1 (a merge), c2 and c1
            mockOps.lineHistoryToReturn = {
                {.commit = lineItem("m1", "2026-01-03T12:00:00+00:00", {"c3", "b1"}), .path = "src/a.cpp"},
                {.commit = lineItem("c2", "2026-01-02T10:00:00+00:00", {"c1"}), .path = "src/a.cpp", .startLine = 10,
                 .endLine = 14, .additions = 2, .deletions = 1},
                {.commit = lineItem("c1", "2026-01-01T10:00:00+00:00"), .path = "old/a.cpp", .startLine = 8,
                 .endLine = 12, .additions = 5},
            };
            // Every commit of the file (--follow leaves the merge out), with the path in each
            mockOps.fileHistoryWithPathsToReturn = {
                {.commit = lineItem("c4", "2026-01-04T10:00:00+00:00", {"m1"}), .path = "src/a.cpp"},
                {.commit = lineItem("c3", "2026-01-03T10:00:00+00:00", {"c2"}), .path = "src/a.cpp"},
                {.commit = lineItem("c2", "2026-01-02T10:00:00+00:00", {"c1"}), .path = "src/a.cpp"},
                {.commit = lineItem("c1", "2026-01-01T10:00:00+00:00"), .path = "old/a.cpp"},
            };
            vm = std::make_unique<BranchManagerViewModel>(branchService, historyService, remoteMergeService);
            const auto tempDir = std::filesystem::temp_directory_path() / "gf_line_history_vm";
            std::filesystem::create_directories(tempDir);
            vm->setRepositoryPath(QString::fromStdString(tempDir.string()));
            REQUIRE(vm->waitForIdle());
        }

        [[nodiscard]] QStringList listedShas() const
        {
            QStringList shas;
            auto* model = vm->commitHistory();
            for (int i = 0; i < model->rowCount(); ++i)
            {
                shas << model->data(model->index(i, 0), CommitHistoryListModel::ShaRole).toString();
            }
            return shas;
        }

        [[nodiscard]] QVariant role(const QString& sha, const int role) const
        {
            auto* model = vm->commitHistory();
            const int row = model->indexOfSha(sha);
            REQUIRE(row >= 0);
            return model->data(model->index(row, 0), role);
        }
    };
} // namespace

TEST_CASE("Line history: lists the block's commits and keeps them across refreshes", "[viewmodel][branch][linehistory]")
{
    LineHistoryFixture f;
    QSignalSpy changed(f.vm.get(), &BranchManagerViewModel::lineHistoryChanged);

    REQUIRE(f.vm->loadLineHistory("src\\a.cpp", 10, 14, "HEAD"));
    REQUIRE(f.vm->waitForIdle());
    CHECK(changed.count() == 1);
    CHECK(f.vm->lineHistoryActive());
    CHECK(f.vm->lineHistoryPath() == "src/a.cpp");
    CHECK(f.vm->lineHistoryStartLine() == 10);
    CHECK(f.vm->lineHistoryEndLine() == 14);
    CHECK(f.vm->lineHistoryRevision() == "HEAD");
    CHECK(f.mockOps.lastLineHistoryOptions.startRevision == "HEAD");
    CHECK(f.mockOps.lastLineHistoryOptions.path == "src/a.cpp");
    CHECK(f.listedShas() == QStringList{"m1", "c2", "c1"});

    CHECK(f.role("c2", CommitHistoryListModel::LineRangeStartRole).toInt() == 10);
    CHECK(f.role("c2", CommitHistoryListModel::LineRangeEndRole).toInt() == 14);
    CHECK(f.role("c2", CommitHistoryListModel::LineAdditionsRole).toInt() == 2);
    CHECK(f.role("c2", CommitHistoryListModel::LineDeletionsRole).toInt() == 1);
    CHECK(f.role("c2", CommitHistoryListModel::TouchesSelectionRole).toBool());
    CHECK(f.role("c1", CommitHistoryListModel::HistoryPathRole).toString() == "old/a.cpp");
    CHECK(f.role("m1", CommitHistoryListModel::IsMergeRole).toBool());
    CHECK(f.role("m1", CommitHistoryListModel::InferredBranchRole).toString() == "main");

    const auto commit = f.vm->commitHistory()->getCommit(f.vm->commitHistory()->indexOfSha("c1"));
    CHECK(commit.value("historyPath").toString() == "old/a.cpp");
    CHECK(commit.value("lineRangeStart").toInt() == 8);
    CHECK(commit.value("touchesSelection").toBool());
    CHECK_FALSE(commit.value("lineBlockDeleted").toBool());

    // A refresh (file watcher, terminal...) neither reloads the full history nor reruns git log -L
    const int calls = f.mockOps.lineHistoryCalls;
    f.vm->refresh();
    REQUIRE(f.vm->waitForIdle());
    CHECK(f.listedShas() == QStringList{"m1", "c2", "c1"});
    CHECK(f.mockOps.lineHistoryCalls == calls);
    CHECK(f.role("c2", CommitHistoryListModel::LineRangeStartRole).toInt() == 10);
    CHECK(f.role("c2", CommitHistoryListModel::InferredBranchRole).toString() == "main");

    // No WIP row in this mode
    f.vm->setWipStatus(true, 3);
    CHECK(f.listedShas() == QStringList{"m1", "c2", "c1"});

    // Leaving it reloads the full history
    f.vm->clearLineHistory();
    REQUIRE(f.vm->waitForIdle());
    CHECK_FALSE(f.vm->lineHistoryActive());
    CHECK(f.vm->commitHistory()->indexOfSha("c4") >= 0);
    CHECK(f.vm->commitHistory()->indexOfSha("b1") >= 0);
}

TEST_CASE("Line history: all file commits, with the block's ones marked", "[viewmodel][branch][linehistory]")
{
    LineHistoryFixture f;
    REQUIRE(f.vm->loadLineHistory("src/a.cpp", 10, 14, "abc123"));
    REQUIRE(f.vm->waitForIdle());
    CHECK(f.mockOps.lastLineHistoryOptions.startRevision == "abc123");

    f.vm->setLineHistoryShowAll(true);
    REQUIRE(f.vm->waitForIdle());
    CHECK(f.vm->lineHistoryShowAll());
    // The merge that --follow left out is placed by date
    CHECK(f.listedShas() == QStringList{"c4", "m1", "c3", "c2", "c1"});
    CHECK_FALSE(f.role("c4", CommitHistoryListModel::TouchesSelectionRole).toBool());
    CHECK_FALSE(f.role("c3", CommitHistoryListModel::TouchesSelectionRole).toBool());
    CHECK(f.role("m1", CommitHistoryListModel::TouchesSelectionRole).toBool());
    CHECK(f.role("c2", CommitHistoryListModel::TouchesSelectionRole).toBool());
    CHECK(f.role("c3", CommitHistoryListModel::HistoryPathRole).toString() == "src/a.cpp");
    CHECK(f.role("c1", CommitHistoryListModel::HistoryPathRole).toString() == "old/a.cpp");
    CHECK(f.role("c4", CommitHistoryListModel::InferredBranchRole).toString() == "main");

    // Back and forth: the file list is loaded once
    f.vm->setLineHistoryShowAll(false);
    CHECK(f.listedShas() == QStringList{"m1", "c2", "c1"});
    f.vm->setLineHistoryShowAll(true);
    REQUIRE(f.vm->waitForIdle());
    CHECK(f.listedShas().size() == 5);
    CHECK(f.mockOps.fileHistoryWithPathsCalls == 1);
}

TEST_CASE("Line history: exclusive with the file history", "[viewmodel][branch][linehistory]")
{
    LineHistoryFixture f;
    f.mockOps.pathFilteredCommitLog = std::vector<gf::git::bo::GitCommitLogItem>{
        lineItem("c2", "2026-01-02T10:00:00+00:00", {"c1"}), lineItem("c1", "2026-01-01T10:00:00+00:00")};

    REQUIRE(f.vm->loadFileHistory("src/a.cpp"));
    REQUIRE(f.vm->waitForIdle());
    REQUIRE(f.vm->fileHistoryPath() == "src/a.cpp");

    QSignalSpy fileChanged(f.vm.get(), &BranchManagerViewModel::fileHistoryPathChanged);
    REQUIRE(f.vm->loadLineHistory("src/a.cpp", 10, 14, "HEAD"));
    REQUIRE(f.vm->waitForIdle());
    CHECK(f.vm->lineHistoryActive());
    CHECK(f.vm->fileHistoryPath().isEmpty());
    CHECK(fileChanged.count() == 1);

    QSignalSpy lineChanged(f.vm.get(), &BranchManagerViewModel::lineHistoryChanged);
    REQUIRE(f.vm->loadFileHistory("src/a.cpp"));
    REQUIRE(f.vm->waitForIdle());
    CHECK_FALSE(f.vm->lineHistoryActive());
    CHECK(f.vm->fileHistoryPath() == "src/a.cpp");
    CHECK(lineChanged.count() == 1);
    CHECK(f.listedShas() == QStringList{"c2", "c1"});
    CHECK_FALSE(f.role("c2", CommitHistoryListModel::TouchesSelectionRole).toBool());
}

TEST_CASE("Line history: staged line numbers are moved to HEAD first", "[viewmodel][branch][linehistory]")
{
    LineHistoryFixture f;
    // HEAD -> index: two lines added at the top
    f.mockOps.diffToReturn = gf::git::bl::UnifiedDiffParser::parseSingle(
        "diff --git a/src/a.cpp b/src/a.cpp\n--- a/src/a.cpp\n+++ b/src/a.cpp\n"
        "@@ -1,1 +1,3 @@\n+new1\n+new2\n first\n").value();

    SECTION("lines that exist in HEAD")
    {
        REQUIRE(f.vm->loadLineHistory("src/a.cpp", 12, 16, "INDEX"));
        REQUIRE(f.vm->waitForIdle());
        CHECK(f.mockOps.lastLineHistoryOptions.startLine == 10);
        CHECK(f.mockOps.lastLineHistoryOptions.endLine == 14);
        CHECK(f.mockOps.lastLineHistoryOptions.startRevision == "HEAD");
        CHECK(f.vm->lineHistoryActive());
        CHECK(f.vm->lineHistoryStartLine() == 10);
    }

    SECTION("lines added in the index have no history")
    {
        QSignalSpy unavailable(f.vm.get(), &BranchManagerViewModel::lineHistoryUnavailable);
        REQUIRE(f.vm->loadLineHistory("src/a.cpp", 1, 2, "INDEX"));
        REQUIRE(f.vm->waitForIdle());
        CHECK(unavailable.count() == 1);
        CHECK_FALSE(f.vm->lineHistoryActive());
        CHECK(f.mockOps.lineHistoryCalls == 0);
        CHECK(f.vm->commitHistory()->indexOfSha("c4") >= 0); // the normal history stays
    }
}

TEST_CASE("Line history: a slow git log -L is stopped, never waited for", "[viewmodel][branch][linehistory]")
{
    LineHistoryFixture f;
    f.mockOps.lineHistoryDelayMs = 20'000;

    SECTION("by a newer request (latest wins)")
    {
        REQUIRE(f.vm->loadLineHistory("src/a.cpp", 1, 2, "HEAD"));
        QTest::qWait(50);
        f.mockOps.lineHistoryDelayMs = 0;
        REQUIRE(f.vm->loadLineHistory("src/a.cpp", 10, 14, "HEAD"));
        REQUIRE(f.vm->waitForIdle(5000));
        CHECK(f.mockOps.lineHistoryWasStopped);
        CHECK(f.vm->lineHistoryStartLine() == 10);
    }

    SECTION("by leaving the mode")
    {
        REQUIRE(f.vm->loadLineHistory("src/a.cpp", 1, 2, "HEAD"));
        QTest::qWait(50);
        f.vm->clearLineHistory();
        REQUIRE(f.vm->waitForIdle(5000));
        CHECK(f.mockOps.lineHistoryWasStopped);
        CHECK_FALSE(f.vm->lineHistoryActive());
        CHECK_FALSE(f.vm->isLoadingLineHistory());
    }

    SECTION("by closing the view")
    {
        REQUIRE(f.vm->loadLineHistory("src/a.cpp", 1, 2, "HEAD"));
        QTest::qWait(50);
        QElapsedTimer timer;
        timer.start();
        f.vm.reset();
        CHECK(timer.elapsed() < 5000);
        CHECK(f.mockOps.lineHistoryWasStopped);
    }
}

TEST_CASE("Toolbar remote operations use the repository's default remote", "[viewmodel][branch][remote]")
{
    ensureQtApp();
    MockFullGitOps mockOps;
    // No "origin": the only remote is "gitea", and the current branch tracks it
    mockOps.remotesToReturn = {gf::git::bo::GitRemote{.name = "gitea", .fetchUrl = "x", .pushUrl = "x"}};
    mockOps.branchesToReturn = {gf::git::bo::GitBranch{.name = "main", .upstream = "gitea/main", .isCurrent = true}};
    gf::git::bl::GitBranchService branchSvc(mockOps);
    gf::git::bl::GitHistoryService histSvc(mockOps);
    gf::git::bl::GitRemoteMergeService remoteSvc(mockOps);
    gf::desktop::BranchManagerViewModel vm(branchSvc, histSvc, remoteSvc);
    vm.setRepositoryPath(QString::fromStdString(std::filesystem::temp_directory_path().string()));
    REQUIRE(vm.waitForIdle());

    REQUIRE(vm.fetchRemote(QString(), false));
    REQUIRE(vm.waitForIdle());
    {
        std::lock_guard lock(mockOps.remoteOptsMutex);
        REQUIRE_FALSE(mockOps.remoteOpsLog.empty());
        CHECK(mockOps.remoteOpsLog.back().starts_with("fetch:gitea:"));
    }
    // A named remote is used as given
    REQUIRE(vm.fetchRemote(QStringLiteral("other"), false));
    REQUIRE(vm.waitForIdle());
    {
        std::lock_guard lock(mockOps.remoteOptsMutex);
        CHECK(mockOps.remoteOpsLog.back().starts_with("fetch:other:"));
    }

    // A-31: fetch --all resolves HTTPS credentials from the repository's default remote (not hardcoded "origin")
    mockOps.remotesToReturn = {gf::git::bo::GitRemote{
        .name = "gitea",
        .fetchUrl = "https://git.example.dev/org/repo.git",
        .pushUrl = "https://git.example.dev/org/repo.git"
    }};
    vm.refresh();
    REQUIRE(vm.waitForIdle());

    QString resolvedCredentialUrl;
    vm.setHttpsCredentialResolver([&](const QString& url) -> gf::git::bo::HttpsCredentialLoader
    {
        resolvedCredentialUrl = url;
        return []() -> std::optional<gf::git::bo::HttpsCredential>
        {
            return gf::git::bo::HttpsCredential{.username = "u", .password = "tok", .host = "git.example.dev"};
        };
    });
    REQUIRE(vm.fetchRemote(QString(), true));
    REQUIRE(vm.waitForIdle());
    CHECK(resolvedCredentialUrl == QStringLiteral("https://git.example.dev/org/repo.git"));

    // convertRemoteToSsh("") resolves the default remote ("gitea") instead of hardcoding "origin"
    REQUIRE(vm.convertRemoteToSsh(QString()));
    REQUIRE(vm.waitForIdle());
    CHECK(vm.remoteUrl() == QStringLiteral("git@git.example.dev:org/repo.git"));
}
