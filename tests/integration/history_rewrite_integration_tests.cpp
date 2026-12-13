#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/history_inventory_reader.hpp"
#include "core/modules/plugins/bl/history_rewrite_safety.hpp"
#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "../unit/support/fake_settings_store.hpp"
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

namespace
{
    /// Damages the repository like a half-finished filter-repo run, then fails (or reports a cancellation).
    class HalfwayFailingProvider final : public gf::plugins::ports::IHistoryRewriterProvider
    {
    public:
        FilterRepoSandbox* sandbox = nullptr;
        bool cancel = false;
        mutable FilterRepoEnvironment seenEnvironment;

        std::string_view pluginId() const noexcept override { return kGitFilterRepoPluginId; }
        std::expected<std::string, PluginError>
        detectVersion(const PluginLaunchSpec&, const FilterRepoEnvironment&, std::stop_token) const override
        {
            return std::string("fake");
        }
        std::expected<RepoAnalysisReport, PluginError>
        analyze(const PluginLaunchSpec&, const std::filesystem::path&, const FilterRepoEnvironment&, std::stop_token,
                HistoryRewriteProgressCallback) const override
        {
            return std::unexpected(PluginError{PluginErrorCode::ExecutionFailed, "unused"});
        }
        std::expected<RewriteRunResult, PluginError>
        rewrite(const PluginLaunchSpec&, const std::filesystem::path&, const RewritePlan&,
                const FilterRepoEnvironment& env, std::stop_token, HistoryRewriteProgressCallback) const override
        {
            seenEnvironment = env;
            sandbox->git({"commit", "-q", "--amend", "-m", "half rewritten"});
            sandbox->git({"branch", "-D", "feature"});
            sandbox->git({"remote", "remove", "origin"});
            sandbox->write("src/app.cpp", "garbage\n");
            if (cancel) return std::unexpected(PluginError{PluginErrorCode::Cancelled, "Cancelled."});
            return std::unexpected(PluginError{PluginErrorCode::ExecutionFailed, "git-filter-repo failed: boom"});
        }
    };

    class FixedPythonResolver final : public gf::plugins::ports::IScriptRuntimeResolver
    {
    public:
        std::filesystem::path interpreter;
        std::expected<gf::plugins::ports::ScriptRuntimeInfo, PluginError>
        resolve(PluginRuntime, std::string_view, const std::filesystem::path&) const override
        {
            return gf::plugins::ports::ScriptRuntimeInfo{interpreter, {}, "3.12.0"};
        }
    };

    struct RewriteServiceRig
    {
        OfficialPluginCatalog catalog;
        gf::tests::FakeSettingsStore store;
        gf::infra::process::NativeExternalProcessRunner runner;
        std::unique_ptr<PluginManagerService> manager;
        std::unique_ptr<HistoryRewriteService> service;

        RewriteServiceRig(FilterRepoSandbox& sandbox,
                          const gf::plugins::ports::IHistoryRewriterProvider& provider,
                          const gf::plugins::ports::IScriptRuntimeResolver& resolver,
                          const std::filesystem::path& script)
        {
            manager = std::make_unique<PluginManagerService>(catalog, store, runner, PlatformTarget::LinuxX64, &resolver);
            REQUIRE(manager->recordManagedInstall(kGitFilterRepoPluginId, "2.47.0", script).has_value());
            service = std::make_unique<HistoryRewriteService>(
                *manager, std::vector<const gf::plugins::ports::IHistoryRewriterProvider*>{&provider},
                sandbox.executor.get(),
                HistoryRewriteServiceConfig{.gitExecutableDirectory = sandbox.gitExecutable.parent_path(),
                                            .defaultBackupRoot = sandbox.root / "backups"});
        }
    };

    void addRemoteAndFeature(FilterRepoSandbox& sandbox)
    {
        sandbox.git({"branch", "feature"});
        sandbox.git({"tag", "v1.0"});
        sandbox.git({"remote", "add", "origin", "https://example.invalid/repo.git"});
        sandbox.git({"config", "branch.main.remote", "origin"});
        sandbox.git({"config", "branch.main.merge", "refs/heads/main"});
        sandbox.git({"update-ref", "refs/remotes/origin/main", "HEAD"});
    }
} // namespace

TEST_CASE("HistoryRewriteService restores the repository when the rewrite fails or is cancelled",
          "[integration][plugins][history][rewrite]")
{
    FilterRepoSandbox sandbox("gf_history_rollback_it");
    sandbox.buildHistory();
    addRemoteAndFeature(sandbox);
    std::ofstream(sandbox.root / "git-filter-repo", std::ios::binary) << "#!/usr/bin/env python3\n";
    std::ofstream(sandbox.root / "python3", std::ios::binary) << "";

    HalfwayFailingProvider provider;
    provider.sandbox = &sandbox;
    FixedPythonResolver resolver;
    resolver.interpreter = sandbox.root / "python3";
    RewriteServiceRig rig(sandbox, provider, resolver, sandbox.root / "git-filter-repo");

    const std::string refsBefore = sandbox.git({"for-each-ref", "--format=%(objectname) %(refname)"});
    const RewritePlan plan{{RemovePaths{{{PathMatchKind::Literal, "secrets/.env"}}}}};

    const bool cancel = GENERATE(false, true);
    provider.cancel = cancel;
    const auto result = rig.service->rewrite(sandbox.repo, plan);
    REQUIRE_FALSE(result.has_value());
    if (cancel)
    {
        CHECK(result.error().code == PluginErrorCode::Cancelled);
        CHECK(result.error().message == "Rewrite cancelled: the repository was restored from the backup.");
    }
    else
    {
        CHECK(result.error().code == PluginErrorCode::ExecutionFailed);
        CHECK(result.error().message
              == "The repository was restored from the backup after this error: git-filter-repo failed: boom");
    }

    CHECK(provider.seenEnvironment.gitDirectory == std::filesystem::canonical(sandbox.repo / ".git"));
    CHECK(sandbox.git({"for-each-ref", "--format=%(objectname) %(refname)"}) == refsBefore);
    CHECK(sandbox.git({"status", "--porcelain"}).empty());
    CHECK(sandbox.git({"remote", "get-url", "origin"}) == "https://example.invalid/repo.git");
    CHECK(sandbox.git({"config", "branch.main.merge"}) == "refs/heads/main");
    CHECK(rig.service->listBackups(sandbox.repo).size() >= 1);
}

TEST_CASE("HistoryRewriteService refuses a dirty repository before any backup", "[integration][plugins][history][rewrite]")
{
    FilterRepoSandbox sandbox("gf_history_dirty_it");
    sandbox.buildHistory();
    sandbox.git({"branch", "feature"});
    std::ofstream(sandbox.root / "git-filter-repo", std::ios::binary) << "#!/usr/bin/env python3\n";
    std::ofstream(sandbox.root / "python3", std::ios::binary) << "";
    HalfwayFailingProvider provider;
    provider.sandbox = &sandbox;
    FixedPythonResolver resolver;
    resolver.interpreter = sandbox.root / "python3";
    RewriteServiceRig rig(sandbox, provider, resolver, sandbox.root / "git-filter-repo");

    sandbox.write("src/app.cpp", "dirty\n");
    const auto result = rig.service->rewrite(sandbox.repo, RewritePlan{{StripBlobsBiggerThan{1024}}});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().code == PluginErrorCode::InvalidArgument);
    CHECK(result.error().message == "Commit or stash your changes first. 1");
    CHECK(rig.service->listBackups(sandbox.repo).empty());
    CHECK_FALSE(std::filesystem::exists(sandbox.root / "backups"));

    // An invalid plan is refused before touching anything.
    const auto invalid = rig.service->rewrite(sandbox.repo, RewritePlan{});
    REQUIRE_FALSE(invalid.has_value());
    CHECK(invalid.error().code == PluginErrorCode::InvalidArgument);
}

TEST_CASE("HistoryRewriteService rewrites a real repository with the real script",
          "[integration][plugins][history][rewrite]")
{
    FilterRepoTool tool;
    if (!tool.launch)
    {
        SKIP("git-filter-repo or Python 3 not available (set GF_TEST_GIT_FILTER_REPO)");
    }

    FilterRepoSandbox sandbox("gf_history_rewrite_real_it");
    sandbox.buildHistory();
    addRemoteAndFeature(sandbox);

    GitFilterRepoAdapter adapter(tool.runner);
    PythonRuntimeResolver resolver(tool.runner);
    const auto script = gf::core::utf8ToPath(tool.launch->prefixArguments.back());
    RewriteServiceRig rig(sandbox, adapter, resolver, script);

    const std::string oldHead = sandbox.git({"rev-parse", "HEAD"});
    const RewritePlan plan{{
        RemovePaths{{{PathMatchKind::Literal, "secrets/.env"}}},
        ReplaceText{{{"supersecret-123", ""}}},
        StripBlobsBiggerThan{100000},
    }};
    std::vector<std::string> progress;
    const auto outcome = rig.service->rewrite(sandbox.repo, plan, {}, [&progress](const HistoryRewriteProgress& p)
    {
        progress.push_back(p.message);
    });
    INFO((outcome ? std::string() : outcome.error().message));
    REQUIRE(outcome.has_value());

    CHECK(outcome->run.commitsSeen == 3);
    // "drop big file" only deleted the stripped blob: it became empty and was pruned.
    CHECK(outcome->run.commitsRewritten == 2);
    CHECK(outcome->run.commitsRemoved == 1);
    CHECK(std::ranges::find(outcome->run.changedRefs, "refs/heads/main") != outcome->run.changedRefs.end());
    CHECK(outcome->before.headCommit == oldHead);
    CHECK(outcome->after.headCommit == sandbox.git({"rev-parse", "HEAD"}));
    CHECK(outcome->after.headCommit != oldHead);
    CHECK(outcome->restoredRemotes == std::vector<std::string>{"origin"});
    CHECK(std::filesystem::is_regular_file(outcome->backup.bundlePath));
    CHECK(std::ranges::find(progress, "Creating backup...") != progress.end());

    // The secret file, the secret text and the big blob are gone from every commit.
    CHECK(sandbox.git({"log", "--all", "--format=%H", "--", "secrets/.env"}).empty());
    CHECK(sandbox.git({"log", "--all", "--format=%H", "--", "big.bin"}).empty());
    CHECK(sandbox.git({"log", "--all", "-p", "--format=%H"}).find("supersecret-123") == std::string::npos);
    CHECK(sandbox.git({"show", "HEAD:src/app.cpp"}) == "int main() { return 1; } // ***REMOVED***");

    // Remotes and upstreams are back; GitFlux decides when to push.
    CHECK(sandbox.git({"remote", "get-url", "origin"}) == "https://example.invalid/repo.git");
    CHECK(sandbox.git({"config", "branch.main.remote"}) == "origin");

    // The backup still holds the old history and restores it.
    const auto backups = rig.service->listBackups(sandbox.repo);
    REQUIRE(backups.size() == 1);
    REQUIRE(rig.service->restoreBackup(sandbox.repo, backups.front()).has_value());
    CHECK(sandbox.git({"rev-parse", "HEAD"}) == oldHead);
    CHECK(sandbox.git({"show", "HEAD:secrets/.env"}) == "API_TOKEN=supersecret-123");

    // A second rewrite right away works too (filter-repo's already_ran marker is cleared).
    const auto again = rig.service->rewrite(sandbox.repo, RewritePlan{{RemovePaths{{{PathMatchKind::Literal, "secrets/.env"}}}}});
    INFO((again ? std::string() : again.error().message));
    REQUIRE(again.has_value());
    CHECK(sandbox.git({"log", "--all", "--format=%H", "--", "secrets/.env"}).empty());
}

TEST_CASE("HistoryRewriteService force-pushes rewritten branches only over the expected remote value",
          "[integration][plugins][history][push]")
{
    FilterRepoSandbox sandbox("gf_history_push_it");
    sandbox.buildHistory();
    const auto remoteDir = sandbox.root / "remote.git";
    sandbox.git({"init", "-q", "--bare", gf::core::pathToUtf8(remoteDir)}, sandbox.root);
    sandbox.git({"remote", "add", "origin", gf::core::pathToUtf8(remoteDir)});
    sandbox.git({"push", "-q", "-u", "origin", "main"});

    std::ofstream(sandbox.root / "git-filter-repo", std::ios::binary) << "#!/usr/bin/env python3\n";
    std::ofstream(sandbox.root / "python3", std::ios::binary) << "";
    HalfwayFailingProvider provider;
    provider.sandbox = &sandbox;
    FixedPythonResolver resolver;
    resolver.interpreter = sandbox.root / "python3";
    RewriteServiceRig rig(sandbox, provider, resolver, sandbox.root / "git-filter-repo");
    HistoryRewriteSafety safety(*sandbox.executor);

    // "Rewrite": main gets a new commit id, plus a local-only branch that was never pushed.
    auto before = safety.snapshot(sandbox.repo);
    REQUIRE(before.has_value());
    sandbox.git({"commit", "-q", "--amend", "-m", "rewritten"});
    sandbox.git({"branch", "local-only"});
    const std::string rewritten = sandbox.git({"rev-parse", "HEAD"});

    ForcePushRequest request{.remote = "origin", .branches = {"main", "local-only"}, .before = *before};
    const auto pushed = rig.service->forcePush(sandbox.repo, request);
    INFO((pushed ? std::string() : pushed.error().message));
    REQUIRE(pushed.has_value());
    REQUIRE(pushed->size() == 2);
    CHECK(std::ranges::all_of(*pushed, [](const auto& r) { return r.pushed; }));
    CHECK(sandbox.git({"rev-parse", "refs/heads/main"}, remoteDir) == rewritten);
    CHECK(sandbox.git({"rev-parse", "refs/heads/local-only"}, remoteDir) == rewritten);

    // Someone pushes to the remote meanwhile: the stale lease rejects the push instead of overwriting.
    const auto other = sandbox.root / "other";
    sandbox.git({"clone", "-q", "-b", "main", gf::core::pathToUtf8(remoteDir), gf::core::pathToUtf8(other)}, sandbox.root);
    sandbox.git({"-c", "user.name=O", "-c", "user.email=o@x", "commit", "-q", "--allow-empty", "-m", "theirs"}, other);
    sandbox.git({"push", "-q", "origin", "main"}, other);
    const std::string theirs = sandbox.git({"rev-parse", "HEAD"}, other);

    auto beforeSecond = safety.snapshot(sandbox.repo);
    REQUIRE(beforeSecond.has_value());
    sandbox.git({"commit", "-q", "--amend", "-m", "rewritten again"});
    const auto rejected = rig.service->forcePush(sandbox.repo, ForcePushRequest{.remote = "origin", .branches = {"main"},
                                                                                 .before = *beforeSecond});
    REQUIRE(rejected.has_value());
    REQUIRE(rejected->size() == 1);
    CHECK_FALSE(rejected->front().pushed);
    CHECK(rejected->front().branch == "main");
    CHECK(sandbox.git({"rev-parse", "refs/heads/main"}, remoteDir) == theirs);

    // Unknown remotes and option-like names are refused before git runs.
    CHECK_FALSE(rig.service->forcePush(sandbox.repo, ForcePushRequest{.remote = "--exec=x", .branches = {"main"},
                                                                       .before = *beforeSecond}).has_value());
    CHECK_FALSE(rig.service->forcePush(sandbox.repo, ForcePushRequest{.remote = "origin", .branches = {"-f"},
                                                                       .before = *beforeSecond}).has_value());
}

TEST_CASE("git-filter-repo applies identity, message, tag and folder operations", "[integration][plugins][history][rewrite]")
{
    FilterRepoTool tool;
    if (!tool.launch)
    {
        SKIP("git-filter-repo or Python 3 not available (set GF_TEST_GIT_FILTER_REPO)");
    }

    FilterRepoSandbox sandbox("gf_history_more_ops_it");
    sandbox.buildHistory();
    sandbox.git({"commit", "-q", "--allow-empty", "-m", "deploy with password=hunter2"});
    sandbox.git({"tag", "-a", "v1.0", "-m", "first release"});
    sandbox.git({"tag", "v1.1"});

    GitFilterRepoAdapter adapter(tool.runner);
    PythonRuntimeResolver resolver(tool.runner);
    const auto script = gf::core::utf8ToPath(tool.launch->prefixArguments.back());
    RewriteServiceRig rig(sandbox, adapter, resolver, script);

    const RewritePlan plan{{
        RewriteIdentities{{{"", "tester@gitflux.local", "Renamed Tester", "renamed@gitflux.local"}}},
        ReplaceMessageText{{{"password=hunter2", ""}}},
        RenameTags{"v", "release-"},
        MoveToSubdirectory{"legacy"},
    }};
    const auto outcome = rig.service->rewrite(sandbox.repo, plan);
    INFO((outcome ? std::string() : outcome.error().message));
    REQUIRE(outcome.has_value());

    CHECK(sandbox.git({"log", "-1", "--format=%an <%ae>"}) == "Renamed Tester <renamed@gitflux.local>");
    CHECK(sandbox.git({"log", "--all", "--format=%B"}).find("hunter2") == std::string::npos);
    CHECK(sandbox.git({"log", "-1", "--format=%s"}) == "deploy with ***REMOVED***");
    CHECK(sandbox.git({"tag", "--list"}) == "release-1.0\nrelease-1.1");
    CHECK(sandbox.git({"ls-tree", "-r", "--name-only", "HEAD"}) == "legacy/secrets/.env\nlegacy/src/app.cpp");

    // Extracting the folder again brings the files back to the root.
    const auto extracted = rig.service->rewrite(sandbox.repo, RewritePlan{{ExtractSubdirectory{"legacy"}}});
    INFO((extracted ? std::string() : extracted.error().message));
    REQUIRE(extracted.has_value());
    CHECK(sandbox.git({"ls-tree", "-r", "--name-only", "HEAD"}) == "secrets/.env\nsrc/app.cpp");
}

TEST_CASE("HistoryInventoryReader lists every path, identity and tag of the history", "[integration][plugins][history][inventory]")
{
    FilterRepoSandbox sandbox("gf_history_inventory_it");
    sandbox.buildHistory();
    // Same content at two paths (empty files): both paths are listed.
    sandbox.write("pkg/__init__.py", "");
    sandbox.write("pkg/sub/__init__.py", "");
    sandbox.write("dir with space/file name.txt", "x");
    sandbox.write(".gitignore", "*.log\n");
    sandbox.write("pkg/.gitignore", "/local/\n");
    sandbox.git({"add", "-A"});
    sandbox.git({"-c", "user.name=Alice", "-c", "user.email=alice@x.org", "commit", "-q", "-m", "more"});
    sandbox.git({"tag", "v1.0"});
    sandbox.git({"tag", "-a", "v2.0", "-m", "two"});

    HistoryInventoryReader reader(*sandbox.executor);
    const auto inv = reader.read(sandbox.repo);
    INFO((inv ? std::string() : inv.error().message));
    REQUIRE(inv.has_value());
    CHECK_FALSE(inv->truncated);

    const auto find = [&inv](const std::string& path, const bool dir) -> const HistoryPathEntry*
    {
        for (const auto& p : inv->paths)
        {
            if (p.path == path && p.isDirectory == dir) return &p;
        }
        return nullptr;
    };
    const auto* big = find("big.bin", false);
    REQUIRE(big != nullptr);
    CHECK_FALSE(big->inHead);
    CHECK(big->maxBlobBytes == 200000);
    CHECK(big->versions == 1);
    CHECK(big->diskBytes > 0);

    const auto* app = find("src/app.cpp", false);
    REQUIRE(app != nullptr);
    CHECK(app->inHead);
    CHECK(app->versions == 2);

    CHECK(find("pkg/__init__.py", false) != nullptr);
    CHECK(find("pkg/sub/__init__.py", false) != nullptr);
    CHECK(find("dir with space/file name.txt", false) != nullptr);
    const auto* pkg = find("pkg", true);
    REQUIRE(pkg != nullptr);
    CHECK(pkg->fileCount == 3);
    CHECK(pkg->inHead);
    const auto* secrets = find("secrets", true);
    REQUIRE(secrets != nullptr);
    CHECK(secrets->fileCount == 1);

    // Parents right before their content.
    std::vector<std::string> order;
    for (const auto& p : inv->paths) order.push_back(p.path);
    const auto pos = [&order](const std::string& p) { return std::ranges::find(order, p) - order.begin(); };
    CHECK(pos("pkg") < pos("pkg/__init__.py"));
    CHECK(pos("pkg/__init__.py") < pos("pkg/sub"));
    CHECK(pos("pkg/sub") < pos("pkg/sub/__init__.py"));

    REQUIRE(inv->identities.size() == 2);
    CHECK(inv->identities[0] == HistoryIdentity{"Tester", "tester@gitflux.local", 3});
    CHECK(inv->identities[1].email == "alice@x.org");
    CHECK(inv->tags == std::vector<std::string>{"v1.0", "v2.0"});

    // Who changed each file, as indexes into the identities.
    CHECK(app->authors == std::vector<std::uint32_t>{0});
    const auto* init = find("pkg/__init__.py", false);
    REQUIRE(init != nullptr);
    CHECK(init->authors == std::vector<std::uint32_t>{1});
    CHECK(pkg->authors.empty()); // folders: none

    // The .gitignore files of HEAD, parents first.
    REQUIRE(inv->gitignores.size() == 2);
    CHECK(inv->gitignores[0] == HistoryGitignore{"", "*.log\n"});
    CHECK(inv->gitignores[1] == HistoryGitignore{"pkg", "/local/\n"});

    CHECK(HistoryInventoryReader::pathLess("a/b", "a.txt"));
    CHECK(HistoryInventoryReader::pathLess("a", "a/b"));
    CHECK_FALSE(HistoryInventoryReader::pathLess("b", "a/z"));
}
