#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/history_rewrite_safety.hpp"
#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/utf8_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;

namespace
{
    /// The real git-filter-repo script: $GF_TEST_GIT_FILTER_REPO, else `git-filter-repo` in PATH.
    std::optional<std::filesystem::path> findFilterRepoScript(const gf::infra::process::NativeExternalProcessRunner& runner)
    {
        if (const auto env = gf::core::getEnvVar("GF_TEST_GIT_FILTER_REPO"); env && !env->empty())
        {
            const auto path = gf::core::utf8ToPath(*env);
            if (std::filesystem::is_regular_file(path)) return path;
        }
        return runner.findExecutableInPath("git-filter-repo");
    }

    struct FilterRepoSandbox
    {
        std::filesystem::path root;
        std::filesystem::path repo;
        std::filesystem::path gitExecutable;
        std::unique_ptr<gf::infra::git::NativeGitCommandExecutor> executor;

        explicit FilterRepoSandbox(const std::string& name)
        {
            root = std::filesystem::temp_directory_path() / gf::core::utf8ToPath(name);
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
            repo = root / gf::core::utf8ToPath("repo caf\xc3\xa9");
            std::filesystem::create_directories(repo);
            const auto discovered = gf::infra::git::GitDiscovery::discover();
            REQUIRE(discovered.has_value());
            gitExecutable = discovered->directBinaryPath.empty() ? discovered->discoveredInPath
                                                                 : discovered->directBinaryPath;
            executor = std::make_unique<gf::infra::git::NativeGitCommandExecutor>(gitExecutable);
        }

        ~FilterRepoSandbox()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        std::string git(std::vector<std::string> args, const std::filesystem::path& cwd = {})
        {
            auto res = executor->execute(gf::git::bo::GitCommand{
                .args = std::move(args),
                .workingDirectory = cwd.empty() ? repo : cwd,
                .lockPolicy = gf::git::bo::GitLockPolicy::Standard,
                .timeout = std::chrono::milliseconds{60'000}
            });
            REQUIRE(res.has_value());
            INFO(res->stderrBytes);
            REQUIRE(res->exitCode == 0);
            std::string out = res->stdoutBytes;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
            return out;
        }

        void write(const std::string& relative, const std::string& content)
        {
            const auto file = repo / gf::core::utf8ToPath(relative);
            std::filesystem::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << content;
        }

        /// main: c1 adds src/app.cpp, big.bin and secrets/.env; c2 deletes big.bin; c3 edits app.cpp.
        void buildHistory()
        {
            git({"init", "-q", "-b", "main"});
            git({"config", "user.name", "Tester"});
            git({"config", "user.email", "tester@gitflux.local"});
            git({"config", "commit.gpgsign", "false"});
            write("src/app.cpp", "int main() { return 0; }\n");
            write("big.bin", std::string(200000, 'x'));
            write("secrets/.env", "API_TOKEN=supersecret-123\n");
            git({"add", "-A"});
            git({"commit", "-q", "-m", "first"});
            git({"rm", "-q", "big.bin"});
            git({"commit", "-q", "-m", "drop big file"});
            write("src/app.cpp", "int main() { return 1; } // supersecret-123\n");
            git({"commit", "-q", "-am", "edit app"});
        }

        [[nodiscard]] FilterRepoEnvironment environment() const
        {
            return FilterRepoEnvironment{.gitExecutableDirectory = gitExecutable.parent_path(),
                                         .timeout = std::chrono::seconds(120)};
        }
    };

    struct FilterRepoTool
    {
        gf::infra::process::NativeExternalProcessRunner runner;
        std::optional<PluginLaunchSpec> launch;

        FilterRepoTool()
        {
            const auto script = findFilterRepoScript(runner);
            if (!script) return;
            PythonRuntimeResolver resolver(runner);
            const auto python = resolver.resolve(PluginRuntime::Python3, "3.6", {});
            if (!python) return;
            PluginLaunchSpec spec{.executable = python->interpreter, .prefixArguments = python->interpreterArguments};
            spec.prefixArguments.push_back(gf::core::pathToUtf8(*script));
            launch = std::move(spec);
        }
    };
} // namespace

TEST_CASE("GitFilterRepoAdapter analyzes a real repository with the real script",
          "[integration][plugins][history]")
{
    FilterRepoTool tool;
    if (!tool.launch)
    {
        SKIP("git-filter-repo or Python 3 not available (set GF_TEST_GIT_FILTER_REPO)");
    }

    FilterRepoSandbox sandbox("gf_filter_repo_analyze_it");
    sandbox.buildHistory();

    GitFilterRepoAdapter adapter(tool.runner);
    const auto version = adapter.detectVersion(*tool.launch, sandbox.environment());
    REQUIRE(version.has_value());
    CHECK_FALSE(version->empty());

    std::vector<std::string> progress;
    const auto report = adapter.analyze(*tool.launch, sandbox.repo, sandbox.environment(), {},
                                        [&progress](const HistoryRewriteProgress& p) { progress.push_back(p.message); });
    INFO((report ? std::string() : report.error().message));
    REQUIRE(report.has_value());
    CHECK(report->commitCount == 3);
    CHECK(report->fileCount == 3);
    REQUIRE_FALSE(report->deletedPaths.empty());
    CHECK(report->deletedPaths.front().name == "big.bin");
    CHECK(report->deletedPaths.front().isDeleted());
    REQUIRE_FALSE(report->blobs.empty());
    CHECK(report->blobs.front().paths.front() == "big.bin");
    CHECK_FALSE(progress.empty());

    // Analysis is read-only: no report left inside the repository, history untouched.
    CHECK_FALSE(std::filesystem::exists(sandbox.repo / ".git" / "filter-repo" / "analysis"));
    CHECK(sandbox.git({"rev-list", "--count", "HEAD"}) == "3");
}

TEST_CASE("HistoryRewriteSafety preflight blocks unsafe repositories and warns about the rest",
          "[integration][plugins][history][preflight]")
{
    FilterRepoSandbox sandbox("gf_history_preflight_it");
    HistoryRewriteSafety safety(*sandbox.executor);

    // Not a repository yet
    {
        const auto res = safety.preflight(sandbox.repo);
        REQUIRE(res.has_value());
        REQUIRE_FALSE(res->canProceed());
        CHECK(res->blockers.front().code == PreflightIssueCode::NotARepository);
    }

    // Empty repository: nothing to rewrite
    sandbox.git({"init", "-q", "-b", "main"});
    {
        const auto res = safety.preflight(sandbox.repo);
        REQUIRE(res.has_value());
        CHECK_FALSE(res->canProceed());
        CHECK(std::ranges::any_of(res->blockers, [](const auto& b) { return b.code == PreflightIssueCode::NoCommits; }));
    }

    sandbox.git({"config", "user.name", "Tester"});
    sandbox.git({"config", "user.email", "tester@gitflux.local"});
    sandbox.git({"config", "commit.gpgsign", "false"});
    sandbox.write("a.txt", "one\n");
    sandbox.git({"add", "-A"});
    sandbox.git({"commit", "-q", "-m", "one"});
    sandbox.git({"remote", "add", "origin", "https://example.invalid/repo.git"});

    // Clean repository with a remote: can proceed, warns about the force push
    {
        const auto res = safety.preflight(sandbox.repo);
        REQUIRE(res.has_value());
        INFO((res->blockers.empty() ? std::string() : res->blockers.front().message));
        CHECK(res->canProceed());
        CHECK_FALSE(res->gitVersion.empty());
        CHECK(std::ranges::any_of(res->warnings, [](const auto& w) { return w.code == PreflightIssueCode::RemotesConfigured; }));
        CHECK(res->snapshot.headRef == "refs/heads/main");
        CHECK(res->snapshot.remoteNames() == std::vector<std::string>{"origin"});
    }

    // Untracked files only warn; modified tracked files block
    sandbox.write("untracked.txt", "x\n");
    sandbox.write("a.txt", "changed\n");
    {
        const auto res = safety.preflight(sandbox.repo);
        REQUIRE(res.has_value());
        CHECK_FALSE(res->canProceed());
        CHECK(std::ranges::any_of(res->blockers, [](const auto& b) { return b.code == PreflightIssueCode::UncommittedChanges; }));
        CHECK(std::ranges::any_of(res->warnings, [](const auto& w) { return w.code == PreflightIssueCode::UntrackedFiles; }));
    }
    sandbox.git({"checkout", "-q", "--", "a.txt"});

    // A merge in progress blocks
    sandbox.git({"checkout", "-q", "-b", "side"});
    sandbox.write("a.txt", "side\n");
    sandbox.git({"commit", "-q", "-am", "side"});
    sandbox.git({"checkout", "-q", "main"});
    sandbox.write("a.txt", "main\n");
    sandbox.git({"commit", "-q", "-am", "main"});
    (void)sandbox.executor->execute(gf::git::bo::GitCommand{.args = {"merge", "side"}, .workingDirectory = sandbox.repo,
                                                           .lockPolicy = gf::git::bo::GitLockPolicy::Standard});
    {
        const auto res = safety.preflight(sandbox.repo);
        REQUIRE(res.has_value());
        CHECK(std::ranges::any_of(res->blockers, [](const auto& b)
        {
            return b.code == PreflightIssueCode::OperationInProgress && b.detail == "merge";
        }));
    }
}

TEST_CASE("HistoryRewriteSafety backs up and restores every ref, HEAD and the remotes",
          "[integration][plugins][history][backup]")
{
    FilterRepoSandbox sandbox("gf_history_backup_it");
    sandbox.buildHistory();
    sandbox.git({"branch", "feature"});
    sandbox.git({"tag", "v1.0"});
    sandbox.git({"remote", "add", "origin", "https://example.invalid/repo.git"});
    sandbox.git({"config", "branch.main.remote", "origin"});
    sandbox.git({"config", "branch.main.merge", "refs/heads/main"});
    sandbox.git({"update-ref", "refs/remotes/origin/main", "HEAD~1"});

    HistoryRewriteSafety safety(*sandbox.executor);
    const auto snap = safety.snapshot(sandbox.repo);
    REQUIRE(snap.has_value());
    CHECK(snap->upstreams == std::vector<BranchUpstream>{{"main", "origin", "refs/heads/main"}});
    CHECK(snap->refObjectId("refs/remotes/origin/main") == sandbox.git({"rev-parse", "HEAD~1"}));

    const auto backupRoot = sandbox.root / "backups";
    const auto backup = safety.createBackup(sandbox.repo, *snap, backupRoot, {"Remove paths: secrets/.env"});
    INFO((backup ? std::string() : backup.error().message));
    REQUIRE(backup.has_value());
    CHECK(std::filesystem::is_regular_file(backup->bundlePath));
    CHECK(std::filesystem::is_regular_file(backup->manifestPath));
    CHECK(backup->bundleBytes > 0);

    const auto listed = HistoryRewriteSafety::listBackups(backupRoot, sandbox.repo);
    REQUIRE(listed.size() == 1);
    CHECK(listed.front().headCommit == snap->headCommit);
    CHECK(listed.front().refs == snap->refs);

    // Simulate a rewrite: new commits, a deleted branch, a new ref, the origin remote gone.
    const std::string before = sandbox.git({"for-each-ref", "--format=%(objectname) %(refname)"});
    sandbox.git({"commit", "-q", "--amend", "-m", "rewritten"});
    sandbox.git({"branch", "-D", "feature"});
    sandbox.git({"update-ref", "refs/replace/" + snap->headCommit, "HEAD"});
    sandbox.git({"checkout", "-q", "-b", "created-by-rewrite"});
    sandbox.git({"remote", "remove", "origin"});

    const auto restored = safety.restoreBackup(sandbox.repo, *backup);
    INFO((restored ? std::string() : restored.error().message));
    REQUIRE(restored.has_value());

    CHECK(sandbox.git({"for-each-ref", "--format=%(objectname) %(refname)"}) == before);
    CHECK(sandbox.git({"symbolic-ref", "HEAD"}) == "refs/heads/main");
    CHECK(sandbox.git({"rev-parse", "HEAD"}) == snap->headCommit);
    CHECK(sandbox.git({"status", "--porcelain", "--untracked-files=no"}).empty());
    CHECK(sandbox.git({"remote", "get-url", "origin"}) == "https://example.invalid/repo.git");
    CHECK(sandbox.git({"config", "branch.main.remote"}) == "origin");

    // Pruning keeps the newest backups only.
    const auto second = safety.createBackup(sandbox.repo, *snap, backupRoot, {});
    REQUIRE(second.has_value());
    CHECK(HistoryRewriteSafety::listBackups(backupRoot, sandbox.repo).size() == 2);
    CHECK(HistoryRewriteSafety::pruneBackups(backupRoot, sandbox.repo, 1) == 1);
    const auto remaining = HistoryRewriteSafety::listBackups(backupRoot, sandbox.repo);
    REQUIRE(remaining.size() == 1);
    CHECK(remaining.front().directory == second->directory);

    // A relative backup folder is refused before anything is written.
    const auto relative = safety.createBackup(sandbox.repo, *snap, "relative/backups", {});
    REQUIRE_FALSE(relative.has_value());
    CHECK(relative.error().code == PluginErrorCode::InvalidArgument);
}
