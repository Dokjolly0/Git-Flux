#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "support/fake_settings_store.hpp"
#include "support/qt_test_app.hpp"

#include <QSignalSpy>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;
using namespace gf::plugins::ports;
using namespace gf::desktop;

namespace
{
    struct HistoryVmTempDir
    {
        std::filesystem::path root;

        explicit HistoryVmTempDir(const std::string& name)
            : root(std::filesystem::temp_directory_path() / gf::core::utf8ToPath(name))
        {
            std::filesystem::remove_all(root);
            std::filesystem::create_directories(root / "repo");
            std::ofstream(root / "git-filter-repo", std::ios::binary) << "#!/usr/bin/env python3\n";
            std::ofstream(root / "python3", std::ios::binary) << "";
        }

        ~HistoryVmTempDir()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }
    };

    class NoProcessRunner final : public IExternalProcessRunner
    {
    public:
        std::expected<ExternalProcessResult, ExternalProcessError> run(const ExternalProcessRequest&, std::stop_token) override
        {
            return std::unexpected(ExternalProcessError{ExternalProcessErrorKind::NotFound, "unused"});
        }
        std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override { return std::nullopt; }
    };

    class StaticResolver final : public IScriptRuntimeResolver
    {
    public:
        std::filesystem::path interpreter;
        std::expected<ScriptRuntimeInfo, PluginError>
        resolve(PluginRuntime, std::string_view, const std::filesystem::path&) const override
        {
            return ScriptRuntimeInfo{interpreter, {}, "3.12.0"};
        }
    };

    class FakeHistoryProvider final : public IHistoryRewriterProvider
    {
    public:
        std::atomic<int> delayMs{0};
        std::atomic<int> analyzeCalls{0};

        std::string_view pluginId() const noexcept override { return kGitFilterRepoPluginId; }

        std::expected<std::string, PluginError>
        detectVersion(const PluginLaunchSpec&, const FilterRepoEnvironment&, std::stop_token) const override
        {
            return std::string("a40bce548d2c");
        }

        std::expected<RepoAnalysisReport, PluginError>
        analyze(const PluginLaunchSpec&, const std::filesystem::path& repo, const FilterRepoEnvironment&,
                std::stop_token stop, HistoryRewriteProgressCallback onProgress) const override
        {
            const_cast<FakeHistoryProvider*>(this)->analyzeCalls++;
            if (onProgress) onProgress(HistoryRewriteProgress{"Processed 3 commits"});
            for (int waited = 0; waited < delayMs.load(); waited += 10)
            {
                if (stop.stop_requested()) return std::unexpected(PluginError{PluginErrorCode::Cancelled, "cancelled"});
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            RepoAnalysisReport report;
            report.repositoryPath = gf::core::pathToUtf8(repo);
            report.commitCount = 3;
            report.fileCount = 4;
            report.totalPackedBytes = 3 * 1024 * 1024;
            report.paths = {{"assets/video.mp4", 2000000, 2100000, "2025-01-02"},
                            {"src/main.cpp", 400, 300, ""}};
            report.deletedPaths = {{"assets/video.mp4", 2000000, 2100000, "2025-01-02"}};
            report.extensions = {{".mp4", 2000000, 2100000, "2025-01-02"}, {".cpp", 400, 300, ""}};
            report.blobs = {{"159f3733a36885299b942edd89050be35517852f", 2000000, 2100000, {"assets/video.mp4"}}};
            return report;
        }

        std::expected<RewriteRunResult, PluginError>
        rewrite(const PluginLaunchSpec&, const std::filesystem::path&, const RewritePlan&, const FilterRepoEnvironment&,
                std::stop_token, HistoryRewriteProgressCallback) const override
        {
            return std::unexpected(PluginError{PluginErrorCode::ExecutionFailed, "not used"});
        }
    };

    struct HistoryVmFixture
    {
        HistoryVmTempDir tmp{"gf_history_rewrite_vm_test"};
        OfficialPluginCatalog catalog;
        gf::tests::FakeSettingsStore store;
        NoProcessRunner runner;
        StaticResolver resolver;
        FakeHistoryProvider provider;
        PluginManagerService manager{catalog, store, runner, PlatformTarget::LinuxX64, &resolver};
        HistoryRewriteService service{manager, {&provider}};

        HistoryVmFixture()
        {
            resolver.interpreter = tmp.root / "python3";
        }

        void enablePlugin()
        {
            REQUIRE(manager.recordManagedInstall(kGitFilterRepoPluginId, "2.47.0", tmp.root / "git-filter-repo").has_value());
        }

        [[nodiscard]] QString repoPath() const { return pathToQString(tmp.root / "repo"); }
    };
} // namespace

TEST_CASE("HistoryRewriteViewModel analyzes asynchronously and filters the report", "[viewmodel][plugins][history]")
{
    gf::tests::ensureQtApp();
    HistoryVmFixture fx;
    HistoryRewriteViewModel vm(fx.service);

    vm.prepareRepository(fx.repoPath(), QStringLiteral("Demo"));
    CHECK(vm.repositoryName() == QStringLiteral("Demo"));
    CHECK_FALSE(vm.hasAnalysis());

    // Plugin disabled: the error asks for the plugin settings.
    vm.analyze();
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isBusy(); }));
    CHECK_FALSE(vm.hasAnalysis());
    CHECK_FALSE(vm.errorMessage().isEmpty());
    CHECK(vm.missingBinaryError());
    vm.clearError();
    CHECK(vm.errorMessage().isEmpty());

    fx.enablePlugin();
    vm.analyze();
    CHECK(vm.isBusy());
    CHECK(vm.busyTask() == QStringLiteral("analyze"));
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isBusy(); }));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasAnalysis());
    CHECK(vm.analysisSummary().value(QStringLiteral("commitCount")).toLongLong() == 3);
    CHECK(vm.analysisSummary().value(QStringLiteral("deletedCount")).toLongLong() == 1);
    REQUIRE(vm.analysisRows().size() == 2);
    CHECK(vm.analysisRows().at(0).toMap().value(QStringLiteral("deletedOn")).toString() == QStringLiteral("2025-01-02"));

    vm.setAnalysisFilter(QStringLiteral("MAIN"));
    REQUIRE(vm.analysisRows().size() == 1);
    CHECK(vm.analysisRows().at(0).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("src/main.cpp"));
    vm.setAnalysisFilter({});

    vm.setAnalysisView(QStringLiteral("blobs"));
    CHECK(vm.analysisView() == QStringLiteral("blobs"));
    REQUIRE(vm.analysisRows().size() == 1);
    CHECK(vm.analysisRows().at(0).toMap().value(QStringLiteral("objectId")).toString().size() == 40);
    vm.setAnalysisView(QStringLiteral("bogus"));
    CHECK(vm.analysisView() == QStringLiteral("blobs"));
    vm.setAnalysisView(QStringLiteral("extensions"));
    CHECK(vm.analysisRows().size() == 2);

    // A long analysis can be cancelled; the previous report stays.
    fx.provider.delayMs.store(2000);
    vm.analyze();
    vm.cancel();
    CHECK_FALSE(vm.isBusy());
    CHECK(vm.errorMessage().isEmpty());
    CHECK(vm.hasAnalysis());

    // Another repository starts from scratch.
    vm.prepareRepository(pathToQString(fx.tmp.root), QStringLiteral("Other"));
    CHECK_FALSE(vm.hasAnalysis());
    CHECK(vm.analysisRows().isEmpty());
}

TEST_CASE("HistoryRewriteViewModel edits a typed rewrite plan", "[viewmodel][plugins][history][plan]")
{
    gf::tests::ensureQtApp();
    HistoryVmFixture fx;
    HistoryRewriteViewModel vm(fx.service);
    vm.prepareRepository(fx.repoPath(), QStringLiteral("Demo"));
    QSignalSpy planSpy(&vm, &HistoryRewriteViewModel::planChanged);

    CHECK(HistoryRewriteViewModel::parseSizeText(QStringLiteral("10M")) == 10ULL * 1024 * 1024);
    CHECK(HistoryRewriteViewModel::parseSizeText(QStringLiteral(" 500 kb ")) == 500ULL * 1024);
    CHECK(HistoryRewriteViewModel::parseSizeText(QStringLiteral("1,5G")) == 1536ULL * 1024 * 1024);
    CHECK(HistoryRewriteViewModel::parseSizeText(QStringLiteral("2048")) == 2048ULL);
    CHECK(HistoryRewriteViewModel::parseSizeText(QStringLiteral("1MiB")) == 1024ULL * 1024);
    CHECK_FALSE(HistoryRewriteViewModel::parseSizeText(QStringLiteral("ten")).has_value());
    CHECK_FALSE(HistoryRewriteViewModel::parseSizeText(QStringLiteral("0")).has_value());
    CHECK_FALSE(HistoryRewriteViewModel::parseSizeText(QStringLiteral("-5M")).has_value());

    // Review needs a plan.
    vm.setPage(QStringLiteral("review"));
    CHECK(vm.page() == QStringLiteral("analysis"));
    vm.setPage(QStringLiteral("plan"));
    CHECK(vm.page() == QStringLiteral("plan"));

    CHECK_FALSE(vm.addPathsOperation(false, QStringLiteral("  \n "), false));
    CHECK_FALSE(vm.planError().isEmpty());
    CHECK(vm.addPathsOperation(false, QStringLiteral("secrets/.env\r\nbig.bin\nsecrets/.env"), false));
    CHECK(vm.planError().isEmpty());
    CHECK(vm.addPathsOperation(false, QStringLiteral("*.log"), true));
    CHECK_FALSE(vm.addPathsOperation(true, QStringLiteral("src/"), false));
    CHECK_FALSE(vm.addPathsOperation(false, QStringLiteral("../outside"), false));
    CHECK_FALSE(vm.planError().isEmpty());
    CHECK(vm.setStripBlobsBiggerThan(QStringLiteral("10M")));
    CHECK(vm.setStripBlobsBiggerThan(QStringLiteral("20M")));
    CHECK_FALSE(vm.setStripBlobsBiggerThan(QStringLiteral("lots")));
    CHECK(vm.addReplaceText(QStringLiteral("supersecret-123\nhunter2"), {}));
    CHECK(vm.addRenamePath(QStringLiteral("old/"), QStringLiteral("new/")));
    CHECK_FALSE(vm.addRenamePath(QStringLiteral("a:b"), QStringLiteral("c")));
    CHECK(planSpy.count() > 0);

    const auto ops = vm.planOperations();
    REQUIRE(ops.size() == 4);
    const auto remove = ops.at(0).toMap();
    CHECK(remove.value(QStringLiteral("kind")).toString() == QStringLiteral("remove"));
    CHECK(remove.value(QStringLiteral("count")).toInt() == 3);
    CHECK(ops.at(1).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("strip"));
    CHECK(ops.at(1).toMap().value(QStringLiteral("title")).toString().contains(QStringLiteral("20")));
    const auto replace = ops.at(2).toMap();
    CHECK(replace.value(QStringLiteral("kind")).toString() == QStringLiteral("replace"));
    // Secrets are never displayed in full.
    for (const auto& detail : replace.value(QStringLiteral("details")).toStringList())
    {
        CHECK_FALSE(detail.contains(QStringLiteral("supersecret-123")));
        CHECK_FALSE(detail.contains(QStringLiteral("hunter2")));
        CHECK(detail.contains(QStringLiteral("***REMOVED***")));
    }
    CHECK(ops.at(3).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("rename"));

    vm.removePlanOperation(3);
    vm.removePlanOperation(99);
    CHECK(vm.planOperations().size() == 3);

    // Rows of the analysis go to the "remove" operation (extensions as patterns, directories as folders).
    fx.enablePlugin();
    vm.analyze();
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isBusy(); }));
    REQUIRE(vm.hasAnalysis());
    vm.clearPlan();
    CHECK_FALSE(vm.hasPlan());
    vm.setAnalysisView(QStringLiteral("extensions"));
    CHECK(vm.addAnalysisRowToPlan(0));
    vm.setAnalysisView(QStringLiteral("blobs"));
    CHECK(vm.addAnalysisRowToPlan(0));
    CHECK_FALSE(vm.addAnalysisRowToPlan(42));
    const auto details = vm.planOperations().at(0).toMap().value(QStringLiteral("details")).toStringList();
    CHECK(details.size() == 2);
    CHECK(details.at(0).contains(QStringLiteral("*.mp4")));
    CHECK(details.at(1) == QStringLiteral("assets/video.mp4"));

    // Without a git executor the review reports that rewriting is unavailable; the button stays disabled.
    vm.setPage(QStringLiteral("review"));
    CHECK(vm.page() == QStringLiteral("review"));
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isBusy(); }));
    CHECK_FALSE(vm.hasPreflight());
    CHECK_FALSE(vm.canRewrite());
    CHECK_FALSE(vm.errorMessage().isEmpty());
    vm.rewrite(QStringLiteral("Demo"));
    CHECK_FALSE(vm.isBusy());
}

namespace
{
    /// "Rewrites" by amending HEAD with git, like a filter-repo run that changed the last commit.
    class AmendingProvider final : public IHistoryRewriterProvider
    {
    public:
        gf::git::ports::IGitCommandExecutor* git = nullptr;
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
        rewrite(const PluginLaunchSpec&, const std::filesystem::path& repo, const RewritePlan&,
                const FilterRepoEnvironment&, std::stop_token, HistoryRewriteProgressCallback progress) const override
        {
            if (progress) progress(HistoryRewriteProgress{"Rewriting history..."});
            auto res = git->execute(gf::git::bo::GitCommand{.args = {"commit", "-q", "--amend", "-m", "rewritten"},
                                                            .workingDirectory = repo,
                                                            .lockPolicy = gf::git::bo::GitLockPolicy::Standard});
            if (!res || res->exitCode != 0) return std::unexpected(PluginError{PluginErrorCode::ExecutionFailed, "amend failed"});
            return RewriteRunResult{.commitsSeen = 1, .commitsRewritten = 1, .commitsRemoved = 0,
                                    .changedRefs = {"refs/heads/main"}, .elapsedMs = 5};
        }
    };

    struct GitVmRig
    {
        HistoryVmTempDir tmp{"gf_history_rewrite_vm_git_test"};
        std::filesystem::path gitExe;
        std::unique_ptr<gf::infra::git::NativeGitCommandExecutor> git;
        OfficialPluginCatalog catalog;
        gf::tests::FakeSettingsStore store;
        NoProcessRunner runner;
        StaticResolver resolver;
        AmendingProvider provider;
        std::unique_ptr<PluginManagerService> manager;
        std::unique_ptr<HistoryRewriteService> service;

        GitVmRig()
        {
            const auto discovered = gf::infra::git::GitDiscovery::discover();
            REQUIRE(discovered.has_value());
            gitExe = discovered->directBinaryPath.empty() ? discovered->discoveredInPath : discovered->directBinaryPath;
            git = std::make_unique<gf::infra::git::NativeGitCommandExecutor>(gitExe);
            provider.git = git.get();
            resolver.interpreter = tmp.root / "python3";
            manager = std::make_unique<PluginManagerService>(catalog, store, runner, PlatformTarget::LinuxX64, &resolver);
            REQUIRE(manager->recordManagedInstall(kGitFilterRepoPluginId, "2.47.0", tmp.root / "git-filter-repo").has_value());
            service = std::make_unique<HistoryRewriteService>(
                *manager, std::vector<const IHistoryRewriterProvider*>{&provider}, git.get(),
                HistoryRewriteServiceConfig{.gitExecutableDirectory = {}, .defaultBackupRoot = tmp.root / "backups"});
        }

        std::string run(std::vector<std::string> args, const std::filesystem::path& cwd)
        {
            auto res = git->execute(gf::git::bo::GitCommand{.args = std::move(args), .workingDirectory = cwd,
                                                            .lockPolicy = gf::git::bo::GitLockPolicy::Standard});
            REQUIRE(res.has_value());
            INFO(res->stderrBytes);
            REQUIRE(res->exitCode == 0);
            std::string out = res->stdoutBytes;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
            return out;
        }
    };
} // namespace

TEST_CASE("HistoryRewriteViewModel runs the whole wizard: review, rewrite, push, restore",
          "[viewmodel][plugins][history][wizard]")
{
    gf::tests::ensureQtApp();
    GitVmRig rig;
    const auto repo = rig.tmp.root / "repo";
    const auto remote = rig.tmp.root / "remote.git";
    rig.run({"init", "-q", "-b", "main"}, repo);
    rig.run({"config", "user.name", "T"}, repo);
    rig.run({"config", "user.email", "t@x"}, repo);
    rig.run({"config", "commit.gpgsign", "false"}, repo);
    std::ofstream(repo / "a.txt") << "a\n";
    rig.run({"add", "-A"}, repo);
    rig.run({"commit", "-q", "-m", "one"}, repo);
    rig.run({"init", "-q", "--bare", gf::core::pathToUtf8(remote)}, rig.tmp.root);
    rig.run({"remote", "add", "origin", gf::core::pathToUtf8(remote)}, repo);
    rig.run({"push", "-q", "-u", "origin", "main"}, repo);
    const std::string original = rig.run({"rev-parse", "HEAD"}, repo);

    HistoryRewriteViewModel vm(*rig.service);
    QSignalSpy rewrittenSpy(&vm, &HistoryRewriteViewModel::repositoryRewritten);
    vm.prepareRepository(pathToQString(repo), QStringLiteral("repo"));
    REQUIRE(vm.addPathsOperation(false, QStringLiteral("secret.txt"), false));
    vm.setPage(QStringLiteral("review"));
    REQUIRE(waitUntilIdle(5000, [&vm]() { return !vm.isBusy(); }));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasPreflight());
    CHECK(vm.preflightBlockers().isEmpty());
    CHECK_FALSE(vm.preflightWarnings().isEmpty()); // the remote
    REQUIRE(vm.canRewrite());

    // The repository name must be typed exactly.
    vm.rewrite(QStringLiteral("rep"));
    CHECK_FALSE(vm.isBusy());
    CHECK_FALSE(vm.errorMessage().isEmpty());
    CHECK(rig.run({"rev-parse", "HEAD"}, repo) == original);

    vm.rewrite(QStringLiteral("repo"));
    CHECK(vm.busyTask() == QStringLiteral("rewrite"));
    REQUIRE(waitUntilIdle(10000, [&vm]() { return !vm.isBusy(); }));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.page() == QStringLiteral("done"));
    CHECK(rewrittenSpy.count() == 1);
    CHECK(vm.rewriteSummary().value(QStringLiteral("commitsRewritten")).toLongLong() == 1);
    CHECK_FALSE(vm.hasPlan());
    const std::string rewritten = rig.run({"rev-parse", "HEAD"}, repo);
    CHECK(rewritten != original);

    CHECK(vm.pushRemotes() == QStringList{QStringLiteral("origin")});
    CHECK(vm.defaultPushRemote() == QStringLiteral("origin"));
    const auto branches = vm.pushBranches();
    REQUIRE(branches.size() == 1);
    const auto mainBranch = branches.front().toMap();
    CHECK(mainBranch.value(QStringLiteral("changed")).toBool());
    CHECK(mainBranch.value(QStringLiteral("remoteValues")).toMap().value(QStringLiteral("origin")).toString()
          == QString::fromStdString(original.substr(0, 10)));

    vm.forcePush(QStringLiteral("origin"), {QStringLiteral("main")});
    REQUIRE(waitUntilIdle(10000, [&vm]() { return !vm.isBusy(); }));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.pushResults().size() == 1);
    CHECK(vm.pushResults().front().toMap().value(QStringLiteral("pushed")).toBool());
    CHECK(rig.run({"rev-parse", "refs/heads/main"}, remote) == rewritten);

    // The backup taken before the rewrite restores the original history.
    vm.setPage(QStringLiteral("backups"));
    REQUIRE(vm.backups().size() == 1);
    vm.restoreBackup(0, QStringLiteral("nope"));
    CHECK_FALSE(vm.isBusy());
    vm.restoreBackup(0, QStringLiteral("repo"));
    REQUIRE(waitUntilIdle(10000, [&vm]() { return !vm.isBusy(); }));
    INFO(vm.errorMessage().toStdString());
    CHECK(vm.errorMessage().isEmpty());
    CHECK(rig.run({"rev-parse", "HEAD"}, repo) == original);
    CHECK(vm.rewriteSummary().value(QStringLiteral("restored")).toBool());
    CHECK(rewrittenSpy.count() >= 3);
}

TEST_CASE("HistoryRewriteViewModel plans the purge of a secret-scan finding", "[viewmodel][plugins][history][plan]")
{
    gf::tests::ensureQtApp();
    HistoryVmFixture fx;
    HistoryRewriteViewModel vm(fx.service);

    CHECK(vm.planFromSecretFinding(fx.repoPath(), QStringLiteral("Demo"), {}, "AKIA1234567890ABCDEF"));
    CHECK(vm.page() == QStringLiteral("plan"));
    CHECK(vm.repositoryName() == QStringLiteral("Demo"));
    // Same secret twice: one replacement only.
    CHECK(vm.planFromSecretFinding(fx.repoPath(), QStringLiteral("Demo"), {}, "AKIA1234567890ABCDEF"));
    CHECK(vm.planFromSecretFinding(fx.repoPath(), QStringLiteral("Demo"), QStringLiteral("app/env.txt"), {}));
    const auto ops = vm.planOperations();
    REQUIRE(ops.size() == 2);
    CHECK(ops.at(0).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("remove"));
    CHECK(ops.at(0).toMap().value(QStringLiteral("details")).toStringList() == QStringList{QStringLiteral("app/env.txt")});
    const auto replace = ops.at(1).toMap();
    CHECK(replace.value(QStringLiteral("count")).toInt() == 1);
    CHECK_FALSE(replace.value(QStringLiteral("details")).toStringList().join(QString()).contains(QStringLiteral("AKIA1234567890ABCDEF")));

    // Invalid file paths are refused by the plan validation.
    CHECK_FALSE(vm.planFromSecretFinding(fx.repoPath(), QStringLiteral("Demo"), QStringLiteral("/etc/passwd"), {}));
    CHECK_FALSE(vm.planError().isEmpty());
}

TEST_CASE("HistoryRewriteViewModel plans identities, messages, folders and tags", "[viewmodel][plugins][history][plan]")
{
    gf::tests::ensureQtApp();
    HistoryVmFixture fx;
    HistoryRewriteViewModel vm(fx.service);
    vm.prepareRepository(fx.repoPath(), QStringLiteral("Demo"));

    CHECK(vm.addIdentityMapping({}, QStringLiteral(" old@x.org "), QStringLiteral("New Name"), QStringLiteral("new@x.org")));
    // Same identity again: replaced, not duplicated.
    CHECK(vm.addIdentityMapping({}, QStringLiteral("old@x.org"), QStringLiteral("Newer"), {}));
    CHECK_FALSE(vm.addIdentityMapping({}, {}, QStringLiteral("X"), {}));
    CHECK(vm.addMessageReplacement(QStringLiteral("password=hunter2"), {}));
    CHECK(vm.setMoveToSubdirectory(QStringLiteral("legacy")));
    CHECK(vm.setMoveToSubdirectory(QStringLiteral("old")));
    CHECK(vm.setTagRename(QStringLiteral("v"), QStringLiteral("release-")));
    CHECK_FALSE(vm.setTagRename(QStringLiteral("v"), QStringLiteral("bad name")));
    CHECK(vm.setExtractSubdirectory(QStringLiteral("libs/core")));
    CHECK_FALSE(vm.addPathsOperation(false, QStringLiteral("x"), false));

    const auto ops = vm.planOperations();
    REQUIRE(ops.size() == 5);
    const auto ids = ops.at(0).toMap();
    CHECK(ids.value(QStringLiteral("kind")).toString() == QStringLiteral("identities"));
    CHECK(ids.value(QStringLiteral("details")).toStringList() == QStringList{QStringLiteral("old@x.org → Newer")});
    const auto messages = ops.at(1).toMap();
    CHECK(messages.value(QStringLiteral("kind")).toString() == QStringLiteral("messages"));
    CHECK_FALSE(messages.value(QStringLiteral("details")).toStringList().join(QString()).contains(QStringLiteral("hunter2")));
    CHECK(ops.at(2).toMap().value(QStringLiteral("title")).toString().contains(QStringLiteral("old")));
    CHECK(ops.at(3).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("tags"));
    CHECK(ops.at(4).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("extract"));
}
