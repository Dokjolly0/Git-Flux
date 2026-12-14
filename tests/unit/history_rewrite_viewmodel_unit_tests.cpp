#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/gitignore_matcher.hpp"
#include "core/modules/plugins/bl/history_cleanup_presets.hpp"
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

TEST_CASE("HistoryPathListModel lists, filters, nests and selects history paths", "[viewmodel][plugins][history][paths]")
{
    gf::tests::ensureQtApp();
    const auto entry = [](std::string path, const bool dir, const bool inHead, const std::uint64_t bytes, const std::uint32_t files = 1)
    {
        return HistoryPathEntry{.path = std::move(path), .isDirectory = dir, .inHead = inHead, .versions = 1,
                                .fileCount = files, .diskBytes = bytes, .maxBlobBytes = bytes};
    };
    // HistoryInventory order: parents first, '/' before other characters.
    const std::vector<HistoryPathEntry> paths{
        entry("assets", true, false, 3000, 1),
        entry("assets/video.bin", false, false, 3000),
        entry("config", true, true, 20, 2),
        entry("config/.env", false, true, 10),
        entry("config/app.ini", false, true, 10),
        entry("logs", true, true, 30, 2),
        entry("logs/a.log", false, true, 15),
        entry("logs/b.log", false, true, 15),
        entry("README.md", false, true, 5),
    };
    HistoryPathListModel model;
    QSignalSpy selection(&model, &HistoryPathListModel::selectionChanged);
    model.setInventory(paths);
    CHECK(model.totalFiles() == 6);

    // Flat list: every path, full names.
    REQUIRE(model.rowCount() == 9);
    const auto at = [&model](const int row, const int role) { return model.data(model.index(row), role); };
    CHECK(at(1, HistoryPathListModel::NameRole).toString() == QStringLiteral("assets/video.bin"));
    CHECK_FALSE(at(1, HistoryPathListModel::InHeadRole).toBool());

    model.setFilterText(QStringLiteral(".LOG"));
    REQUIRE(model.rowCount() == 2);
    CHECK(at(0, HistoryPathListModel::PathRole).toString() == QStringLiteral("logs/a.log"));
    model.setFilterText({});

    model.setSortMode(QStringLiteral("size"));
    CHECK(at(0, HistoryPathListModel::PathRole).toString() == QStringLiteral("assets"));
    model.setSortMode(QStringLiteral("name"));

    // Tree: folders first, collapsed; a search opens the folders leading to the matches.
    model.setViewMode(QStringLiteral("tree"));
    REQUIRE(model.rowCount() == 4);
    CHECK(at(0, HistoryPathListModel::NameRole).toString() == QStringLiteral("assets"));
    CHECK(at(3, HistoryPathListModel::NameRole).toString() == QStringLiteral("README.md"));
    model.toggleExpanded(2);
    REQUIRE(model.rowCount() == 6);
    CHECK(at(3, HistoryPathListModel::NameRole).toString() == QStringLiteral("a.log"));
    CHECK(at(3, HistoryPathListModel::DepthRole).toInt() == 1);
    model.collapseAll();
    model.setFilterText(QStringLiteral("env"));
    REQUIRE(model.rowCount() == 2);
    CHECK(at(0, HistoryPathListModel::PathRole).toString() == QStringLiteral("config"));
    CHECK(at(1, HistoryPathListModel::PathRole).toString() == QStringLiteral("config/.env"));

    // A folder covers its content; unchecking one entry keeps the rest of the folder.
    model.setFilterText({});
    model.setViewMode(QStringLiteral("flat"));
    model.toggleChecked(5); // logs
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("logs/")});
    CHECK(model.selectedFileCount() == 2);
    CHECK(at(6, HistoryPathListModel::CheckStateRole).toInt() == 1);
    model.toggleChecked(6); // logs/a.log
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("logs/b.log")});
    CHECK(at(5, HistoryPathListModel::CheckStateRole).toInt() == 2);
    model.toggleChecked(3); // config/.env
    CHECK(model.selectedCount() == 2);
    CHECK(selection.count() >= 3);

    model.selectPaths({QStringLiteral("config/"), QStringLiteral("unknown.txt")});
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("config/")});
    CHECK(model.contains(QStringLiteral("config/")));
    CHECK(model.contains(QStringLiteral("README.md")));
    CHECK_FALSE(model.contains(QStringLiteral("readme.md")));
    model.clearSelection();
    CHECK(model.selectedCount() == 0);

    // Single selection, folders only.
    model.setSelectionMode(QStringLiteral("single"));
    model.setDirectoriesOnly(true);
    REQUIRE(model.rowCount() == 3);
    model.toggleChecked(1);
    model.toggleChecked(2);
    CHECK(model.selectedPath() == QStringLiteral("logs/"));
    model.setDirectoriesOnly(false);

    // Large-file preview: only files bigger than the limit, biggest first.
    model.setSortMode(QStringLiteral("blob"));
    model.setMinBlobBytes(12);
    REQUIRE(model.rowCount() == 3);
    CHECK(at(0, HistoryPathListModel::PathRole).toString() == QStringLiteral("assets/video.bin"));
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
    CHECK(vm.page() == QStringLiteral("plan"));
    vm.setPage(QStringLiteral("review"));
    CHECK(vm.page() == QStringLiteral("plan"));
    vm.setPage(QStringLiteral("analysis"));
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

    // The editors read the plan back; secrets stay masked.
    const auto state = vm.planState();
    CHECK(state.value(QStringLiteral("pathMode")).toString() == QStringLiteral("remove"));
    CHECK(state.value(QStringLiteral("paths")).toStringList() == QStringList{QStringLiteral("secrets/.env"), QStringLiteral("big.bin")});
    CHECK(state.value(QStringLiteral("patterns")).toStringList() == QStringList{QStringLiteral("*.log")});
    CHECK(state.value(QStringLiteral("stripBytes")).toLongLong() == 20LL * 1024 * 1024);
    CHECK(state.value(QStringLiteral("stripInput")).toString() == QStringLiteral("20M"));
    REQUIRE(state.value(QStringLiteral("replace")).toList().size() == 2);
    CHECK_FALSE(state.value(QStringLiteral("replace")).toList().at(0).toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("supersecret")));
    const auto counts = state.value(QStringLiteral("counts")).toMap();
    CHECK(counts.value(QStringLiteral("files")).toInt() == 3);
    CHECK(counts.value(QStringLiteral("large")).toInt() == 1);
    CHECK(counts.value(QStringLiteral("text")).toInt() == 2);

    vm.removeReplaceText(0);
    CHECK(vm.planState().value(QStringLiteral("replace")).toList().size() == 1);
    vm.removeReplaceText(0);
    CHECK(vm.planOperations().size() == 2);
    CHECK(vm.setLargeFileLimit({}));
    CHECK(vm.planOperations().size() == 1);
    vm.removeOperationKind(QStringLiteral("remove"));
    CHECK_FALSE(vm.hasPlan());
    CHECK(vm.addPathsOperation(false, QStringLiteral("a.txt"), false));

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

TEST_CASE("HistoryRewriteViewModel loads the inventory and plans from the pickers", "[viewmodel][plugins][history][paths]")
{
    gf::tests::ensureQtApp();
    GitVmRig rig;
    const auto repo = rig.tmp.root / "repo";
    rig.run({"init", "-q", "-b", "main"}, repo);
    rig.run({"config", "user.name", "T"}, repo);
    rig.run({"config", "user.email", "t@x"}, repo);
    rig.run({"config", "commit.gpgsign", "false"}, repo);
    std::filesystem::create_directories(repo / "logs");
    std::ofstream(repo / "logs" / "a.log") << "a\n";
    std::ofstream(repo / "logs" / "b.log") << "b\n";
    std::ofstream(repo / "secret.env") << "TOKEN=1\n";
    std::ofstream(repo / "README.md") << "readme\n";
    rig.run({"add", "-A"}, repo);
    rig.run({"commit", "-q", "-m", "one"}, repo);
    rig.run({"rm", "-q", "secret.env"}, repo);
    rig.run({"commit", "-q", "-m", "two"}, repo);
    rig.run({"tag", "v1"}, repo);

    HistoryRewriteViewModel vm(*rig.service);
    vm.prepareRepository(pathToQString(repo), QStringLiteral("repo"));
    // A plan made before the inventory arrives (secret scan) shows up in the picker.
    REQUIRE(vm.addPathsOperation(false, QStringLiteral("secret.env"), false));
    CHECK_FALSE(vm.hasInventory());
    vm.loadInventory();
    CHECK(vm.busyTask() == QStringLiteral("inventory"));
    REQUIRE(waitUntilIdle(10000, [&vm]() { return !vm.isBusy(); }));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasInventory());
    const auto summary = vm.inventorySummary();
    CHECK(summary.value(QStringLiteral("fileCount")).toLongLong() == 4);
    CHECK(summary.value(QStringLiteral("deletedCount")).toLongLong() == 1);
    CHECK(vm.tags() == QStringList{QStringLiteral("v1")});
    REQUIRE(vm.identities().size() == 1);
    CHECK(vm.identities().front().toMap().value(QStringLiteral("email")).toString() == QStringLiteral("t@x"));

    auto* paths = vm.pathModel();
    CHECK(paths->selectedPaths() == QStringList{QStringLiteral("secret.env")});
    CHECK(vm.pickModel()->rowCount() == 5);

    // Picking a folder updates the plan; patterns come from the advanced field.
    paths->setFilterText(QStringLiteral("logs"));
    REQUIRE(paths->rowCount() == 3);
    paths->toggleChecked(0);
    REQUIRE(vm.applyPathSelection(false, QStringLiteral("*.tmp\n")));
    auto state = vm.planState();
    CHECK(state.value(QStringLiteral("paths")).toStringList() == QStringList{QStringLiteral("logs/"), QStringLiteral("secret.env")});
    CHECK(state.value(QStringLiteral("patterns")).toStringList() == QStringList{QStringLiteral("*.tmp")});

    // Keep only: the same selection, the other operation.
    REQUIRE(vm.applyPathSelection(true, {}));
    CHECK(vm.planState().value(QStringLiteral("pathMode")).toString() == QStringLiteral("keep"));

    // Refused together with "extract folder": the picker returns to what the plan holds.
    REQUIRE(vm.setExtractSubdirectory(QStringLiteral("docs")) == false);
    vm.removeOperationKind(QStringLiteral("keep"));
    CHECK(paths->selectedCount() == 0);
    REQUIRE(vm.setExtractSubdirectory(QStringLiteral("logs")));
    paths->setFilterText({});
    paths->toggleChecked(0);
    CHECK_FALSE(vm.applyPathSelection(false, {}));
    CHECK(paths->selectedCount() == 0);

    // A rewrite or another repository makes the inventory stale.
    vm.prepareRepository(pathToQString(rig.tmp.root), QStringLiteral("other"));
    CHECK_FALSE(vm.hasInventory());
    CHECK(vm.pathModel()->rowCount() == 0);
}

TEST_CASE("HistoryPathListModel deselects a folder whatever was picked inside it", "[viewmodel][plugins][history][paths][selection]")
{
    gf::tests::ensureQtApp();
    const auto entry = [](std::string path, const bool dir, const std::uint32_t files = 1)
    {
        return HistoryPathEntry{.path = std::move(path), .isDirectory = dir, .inHead = true, .versions = 1,
                                .fileCount = files, .diskBytes = 10ULL * files, .maxBlobBytes = 10};
    };
    const std::vector<HistoryPathEntry> paths{
        entry("src", true, 4),
        entry("src/a.cpp", false),
        entry("src/b.cpp", false),
        entry("src/sub", true, 2),
        entry("src/sub/c.cpp", false),
        entry("src/sub/d.cpp", false),
    };
    HistoryPathListModel model;
    model.setInventory(paths);
    const auto rowOf = [&model](const QString& path)
    {
        for (int r = 0; r < model.rowCount(); ++r)
            if (model.data(model.index(r), HistoryPathListModel::PathRole).toString() == path) return r;
        return -1;
    };
    const auto click = [&](const char* path)
    {
        const int row = rowOf(QString::fromUtf8(path));
        REQUIRE(row >= 0);
        model.toggleChecked(row);
    };

    for (const auto* mode : {"flat", "tree"})
    {
        DYNAMIC_SECTION("view " << mode)
        {
            model.setViewMode(QString::fromUtf8(mode));
            model.expandAll();

            // Folder on, folder off.
            click("src");
            CHECK(model.selectedFileCount() == 4);
            click("src");
            CHECK(model.selectedFileCount() == 0);

            // Folder on, one file off (the folder is partial), folder clicked: everything off.
            click("src");
            click("src/a.cpp");
            CHECK(model.selectedFileCount() == 3);
            click("src");
            CHECK(model.selectedFileCount() == 0);
            CHECK(model.selectedCount() == 0);

            // A file deep inside a selected folder, then the folder.
            click("src");
            click("src/sub/c.cpp");
            CHECK(model.selectedFileCount() == 3);
            click("src");
            CHECK(model.selectedFileCount() == 0);

            // Two clicks on the same entry give back the selection as it was.
            click("src");
            click("src/sub/c.cpp");
            click("src/sub/c.cpp");
            CHECK(model.selectedPaths() == QStringList{QStringLiteral("src/")});
            click("src");
            CHECK(model.selectedCount() == 0);

            // Picking every file of a folder one by one is the folder.
            click("src/sub/c.cpp");
            click("src/sub/d.cpp");
            CHECK(model.selectedPaths() == QStringList{QStringLiteral("src/sub/")});
            model.clearSelection();
        }
    }
}

TEST_CASE("HistoryPathListModel reverts the last toggle exactly", "[viewmodel][plugins][history][paths][selection]")
{
    gf::tests::ensureQtApp();
    const auto entry = [](std::string path, const bool dir, const std::uint32_t files = 1)
    {
        return HistoryPathEntry{.path = std::move(path), .isDirectory = dir, .inHead = true, .versions = 1,
                                .fileCount = files, .diskBytes = 10ULL * files, .maxBlobBytes = 10};
    };
    HistoryPathListModel model;
    model.setInventory({entry("src", true, 2), entry("src/a.cpp", false), entry("src/b.cpp", false), entry("z.txt", false)});
    model.setViewMode(QStringLiteral("tree"));
    model.expandAll();

    // A partly selected folder: the click clears it, the revert (double click to open it) brings it back.
    model.toggleChecked(1); // src/a.cpp
    REQUIRE(model.data(model.index(0), HistoryPathListModel::CheckStateRole).toInt() == 2);
    model.toggleChecked(0);
    CHECK(model.selectedCount() == 0);
    model.revertLastToggle();
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("src/a.cpp")});
    // Only once, and never across another change of the selection.
    model.revertLastToggle();
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("src/a.cpp")});
    model.toggleChecked(3); // z.txt
    model.clearSelection();
    model.revertLastToggle();
    CHECK(model.selectedCount() == 0);
}

TEST_CASE("HistoryPathListModel counts the selected files the search hides", "[viewmodel][plugins][history][paths][selection]")
{
    gf::tests::ensureQtApp();
    const auto entry = [](std::string path, const bool dir, const std::uint32_t files = 1)
    {
        return HistoryPathEntry{.path = std::move(path), .isDirectory = dir, .inHead = true, .versions = 1,
                                .fileCount = files, .diskBytes = 10ULL * files, .maxBlobBytes = 10};
    };
    HistoryPathListModel model;
    model.setInventory({entry("logs", true, 2), entry("logs/a.log", false), entry("logs/b.txt", false), entry("z.log", false)});
    QSignalSpy selection(&model, &HistoryPathListModel::selectionChanged);
    model.toggleChecked(0); // logs/
    model.toggleChecked(3); // z.log
    CHECK(model.hiddenSelectedFileCount() == 0);
    model.setFilterText(QStringLiteral(".log"));
    CHECK(model.hiddenSelectedFileCount() == 1); // logs/b.txt, through its folder
    CHECK(selection.count() == 3);
    model.setFilterText(QStringLiteral("z."));
    CHECK(model.hiddenSelectedFileCount() == 2);
    model.setFilterText({});
    CHECK(model.hiddenSelectedFileCount() == 0);
}

namespace
{
    HistoryPathEntry filterEntry(std::string path, const bool dir, const bool inHead, const std::uint64_t bytes,
                                 const std::uint32_t files = 1, std::vector<std::uint32_t> authors = {})
    {
        return HistoryPathEntry{.path = std::move(path), .isDirectory = dir, .inHead = inHead, .versions = 1,
                                .fileCount = files, .diskBytes = bytes, .maxBlobBytes = bytes, .authors = std::move(authors)};
    }

    // app/ (in HEAD, one deleted file), build/ (gone), README.md
    std::vector<HistoryPathEntry> filterInventory()
    {
        return {
            filterEntry("app", true, true, 1110, 3),
            filterEntry("app/__pycache__", true, false, 100, 1),
            filterEntry("app/__pycache__/m.pyc", false, false, 100, 1, {1}),
            filterEntry("app/main.py", false, true, 10, 1, {0}),
            filterEntry("app/old.py", false, false, 1000, 1, {0, 1}),
            filterEntry("build", true, false, 5000, 2),
            filterEntry("build/out.dll", false, false, 4000, 1, {1}),
            filterEntry("build/out.pdb", false, false, 1000, 1, {1}),
            filterEntry("README.md", false, true, 5, 1, {0}),
        };
    }

    int rowOfPath(const HistoryPathListModel& model, const QString& path)
    {
        for (int r = 0; r < model.rowCount(); ++r)
            if (model.data(model.index(r), HistoryPathListModel::PathRole).toString() == path) return r;
        return -1;
    }
} // namespace

TEST_CASE("HistoryPathListModel filters by status, type, size and author", "[viewmodel][plugins][history][paths][filters]")
{
    gf::tests::ensureQtApp();
    HistoryPathListModel model;
    model.setInventory(filterInventory());
    CHECK_FALSE(model.filtersActive());
    CHECK(model.visibleFileCount() == 6);

    // Folders know how many of their files are gone.
    const auto at = [&model](const QString& path, const int role)
    {
        const int row = rowOfPath(model, path);
        REQUIRE(row >= 0);
        return model.data(model.index(row), role);
    };
    CHECK(at(QStringLiteral("app"), HistoryPathListModel::DeletedFileCountRole).toInt() == 2);
    CHECK(at(QStringLiteral("build"), HistoryPathListModel::DeletedFileCountRole).toInt() == 2);
    CHECK(at(QStringLiteral("README.md"), HistoryPathListModel::DeletedFileCountRole).toInt() == 0);
    CHECK(at(QStringLiteral("app/main.py"), HistoryPathListModel::TypeRole).toString() == QStringLiteral("python"));
    CHECK(at(QStringLiteral("app"), HistoryPathListModel::MatchCountRole).toInt() == -1);

    // Only what is gone from HEAD: gone folders and deleted files.
    model.setStatusFilter(QStringLiteral("historyOnly"));
    CHECK(model.filtersActive());
    CHECK(model.activeFilterCount() == 1);
    CHECK(model.visibleFileCount() == 4);
    CHECK(rowOfPath(model, QStringLiteral("app")) < 0);
    CHECK(rowOfPath(model, QStringLiteral("build")) >= 0);
    CHECK(rowOfPath(model, QStringLiteral("app/old.py")) >= 0);

    // In the tree the folders leading to matches stay, closed, with the number of matches.
    model.setViewMode(QStringLiteral("tree"));
    REQUIRE(model.rowCount() == 2); // app, build
    CHECK(at(QStringLiteral("app"), HistoryPathListModel::MatchCountRole).toInt() == 2);
    model.toggleExpanded(0);
    CHECK(model.rowCount() == 4); // app, app/__pycache__, app/old.py, build
    model.setViewMode(QStringLiteral("flat"));

    // Types: files only, any of the chosen types.
    model.setStatusFilter(QStringLiteral("all"));
    model.toggleType(QStringLiteral("compiled"));
    CHECK(model.typeFilter() == QStringList{QStringLiteral("compiled")});
    CHECK(model.visibleFileCount() == 3); // m.pyc, out.dll, out.pdb
    model.toggleType(QStringLiteral("python"));
    CHECK(model.visibleFileCount() == 5);
    model.setTypeFilter({});

    // Size: the biggest version.
    model.setMinBlobBytes(999);
    CHECK(model.visibleFileCount() == 3); // old.py, out.dll, out.pdb
    model.setMinBlobBytes(0);

    // Authors: files changed by any of them.
    model.toggleAuthor(0);
    CHECK(model.visibleFileCount() == 3); // main.py, old.py, README.md
    model.setStatusFilter(QStringLiteral("historyOnly"));
    CHECK(model.visibleFileCount() == 1); // old.py
    CHECK(model.activeFilterCount() == 2);
    model.clearFilters();
    CHECK_FALSE(model.filtersActive());
    CHECK(model.visibleFileCount() == 6);

    // Types present, biggest first.
    const auto types = model.availableTypes();
    REQUIRE(types.size() == 3);
    CHECK(types.at(0).toMap().value(QStringLiteral("key")).toString() == QStringLiteral("compiled"));
    CHECK(types.at(0).toMap().value(QStringLiteral("fileCount")).toInt() == 3);
}

TEST_CASE("HistoryPathListModel selects and unselects what the filters show", "[viewmodel][plugins][history][paths][filters]")
{
    gf::tests::ensureQtApp();
    HistoryPathListModel model;
    model.setInventory(filterInventory());

    model.setStatusFilter(QStringLiteral("historyOnly"));
    model.selectVisible();
    // Whole folders become folders; the deleted file of app/ stays a file.
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("app/__pycache__/"), QStringLiteral("app/old.py"), QStringLiteral("build/")});
    CHECK(model.selectedFileCount() == 4);
    CHECK(model.hiddenSelectedFileCount() == 0);

    model.setStatusFilter(QStringLiteral("inHead"));
    CHECK(model.hiddenSelectedFileCount() == 4);
    model.setStatusFilter(QStringLiteral("all"));

    // Unselecting the .pdb splits build/.
    model.setFilterText(QStringLiteral(".pdb"));
    model.unselectVisible();
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("app/__pycache__/"), QStringLiteral("app/old.py"), QStringLiteral("build/out.dll")});
    model.setFilterText({});

    // Everything: the folders themselves.
    model.selectVisible();
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("app/"), QStringLiteral("build/"), QStringLiteral("README.md")});
    model.unselectVisible();
    CHECK(model.selectedCount() == 0);
}

TEST_CASE("HistoryPathListModel shows and edits another model's selection", "[viewmodel][plugins][history][paths][selection]")
{
    gf::tests::ensureQtApp();
    HistoryPathListModel files;
    HistoryPathListModel large;
    files.setInventory(filterInventory());
    large.setInventory(filterInventory());
    large.setSortMode(QStringLiteral("blob"));
    large.setMinBlobBytes(999);
    large.shareSelectionWith(&files);
    QSignalSpy largeSelection(&large, &HistoryPathListModel::selectionChanged);

    REQUIRE(large.rowCount() == 3);
    CHECK(large.data(large.index(0), HistoryPathListModel::PathRole).toString() == QStringLiteral("build/out.dll"));
    large.toggleChecked(0);
    CHECK(files.selectedPaths() == QStringList{QStringLiteral("build/out.dll")});
    CHECK(large.selectedPaths() == files.selectedPaths());
    CHECK(largeSelection.count() >= 1);

    // A folder picked in the file list checks its large files.
    files.toggleChecked(rowOfPath(files, QStringLiteral("build"))); // partly selected: clears
    files.toggleChecked(rowOfPath(files, QStringLiteral("build")));
    CHECK(files.selectedPaths() == QStringList{QStringLiteral("build/")});
    CHECK(large.data(large.index(rowOfPath(large, QStringLiteral("build/out.pdb"))), HistoryPathListModel::CheckStateRole).toInt() == 1);

    // Unchecking a large file keeps the rest of the folder.
    large.toggleChecked(rowOfPath(large, QStringLiteral("build/out.dll")));
    CHECK(files.selectedPaths() == QStringList{QStringLiteral("build/out.pdb")});
    large.clearSelection();
    CHECK(files.selectedCount() == 0);

    large.shareSelectionWith(nullptr);
    large.toggleChecked(0);
    CHECK(files.selectedCount() == 0);
    CHECK(large.selectedCount() == 1);
}

TEST_CASE("HistoryPathListModel matches presets and selects their safe files", "[viewmodel][plugins][history][paths][presets]")
{
    gf::tests::ensureQtApp();
    HistoryPathListModel model;
    model.setInventory(filterInventory());

    gf::plugins::bl::GitignoreMatcher matcher;
    matcher.addLine("__pycache__/");
    matcher.addLine("build/", {}, 1); // to review
    const auto match = model.matchPreset(matcher);
    CHECK(match.safeFiles == 1);
    CHECK(match.reviewFiles == 2);
    CHECK(match.safeBytes == 100);
    CHECK(match.reviewBytes == 5000);

    // As a filter: only what it matches, rules to review marked.
    model.setPresetFilter(match, QStringLiteral("Test"));
    CHECK(model.presetFilter() == QStringLiteral("Test"));
    CHECK(model.visibleFileCount() == 3);
    CHECK(model.data(model.index(rowOfPath(model, QStringLiteral("build/out.dll"))), HistoryPathListModel::PresetReviewRole).toBool());
    CHECK_FALSE(model.data(model.index(rowOfPath(model, QStringLiteral("app/__pycache__/m.pyc"))), HistoryPathListModel::PresetReviewRole).toBool());
    model.clearPresetFilter();
    CHECK_FALSE(model.filtersActive());

    // Applying adds to the selection; the rules to review only on request.
    model.toggleChecked(rowOfPath(model, QStringLiteral("README.md")));
    model.selectPresetMatch(match, false);
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("app/__pycache__/"), QStringLiteral("README.md")});
    model.selectPresetMatch(match, true);
    CHECK(model.selectedPaths() == QStringList{QStringLiteral("app/__pycache__/"), QStringLiteral("build/"), QStringLiteral("README.md")});

    // A new inventory drops the preset filter.
    model.setPresetFilter(match, QStringLiteral("Test"));
    model.setInventory(filterInventory());
    CHECK(model.presetFilter().isEmpty());
}

TEST_CASE("HistoryRewriteViewModel offers the repository's .gitignore and editable presets", "[viewmodel][plugins][history][presets]")
{
    gf::tests::ensureQtApp();
    GitVmRig rig;
    const auto repo = rig.tmp.root / "repo";
    rig.run({"init", "-q", "-b", "main"}, repo);
    rig.run({"config", "user.name", "T"}, repo);
    rig.run({"config", "user.email", "t@x"}, repo);
    rig.run({"config", "commit.gpgsign", "false"}, repo);
    std::filesystem::create_directories(repo / "app" / "__pycache__");
    std::filesystem::create_directories(repo / "app" / "local");
    std::ofstream(repo / "app" / "main.py") << "print()\n";
    std::ofstream(repo / "app" / "__pycache__" / "main.pyc") << "x\n";
    std::ofstream(repo / "app" / "local" / "cache.bin") << "x\n";
    std::ofstream(repo / "debug.log") << "log\n";
    rig.run({"add", "-A"}, repo);
    rig.run({"commit", "-q", "-m", "one"}, repo);
    rig.run({"rm", "-q", "-r", "--cached", "debug.log", "app/__pycache__", "app/local"}, repo);
    std::ofstream(repo / ".gitignore") << "*.log\n";
    std::ofstream(repo / "app" / ".gitignore") << "local/\n";
    rig.run({"add", ".gitignore", "app/.gitignore"}, repo);
    rig.run({"commit", "-q", "-m", "ignore"}, repo);

    HistoryRewriteViewModel vm(*rig.service);
    QSignalSpy presetsSpy(&vm, &HistoryRewriteViewModel::presetsChanged);
    const auto builtInCount = vm.cleanupPresets().size();
    CHECK(builtInCount == gf::plugins::bl::builtInCleanupPresets().size());
    vm.prepareRepository(pathToQString(repo), QStringLiteral("repo"));
    vm.loadInventory();
    REQUIRE(waitUntilIdle(10000, [&vm]() { return !vm.isBusy(); }));
    REQUIRE(vm.hasInventory());

    // The .gitignore of the repository comes first, its nested rules rewritten from the root.
    auto presets = vm.cleanupPresets();
    REQUIRE(presets.size() == builtInCount + 1);
    auto gitignore = presets.at(0).toMap();
    CHECK(gitignore.value(QStringLiteral("isGitignore")).toBool());
    CHECK_FALSE(gitignore.value(QStringLiteral("editable")).toBool());
    CHECK(gitignore.value(QStringLiteral("rules")).toString() == QStringLiteral("*.log\napp/**/local/"));
    CHECK_FALSE(gitignore.value(QStringLiteral("counted")).toBool());

    vm.refreshPresetMatches();
    presets = vm.cleanupPresets();
    gitignore = presets.at(0).toMap();
    CHECK(gitignore.value(QStringLiteral("safeFiles")).toInt() == 2); // debug.log, app/local/cache.bin
    const auto python = std::ranges::find_if(presets, [](const QVariant& p) { return p.toMap().value(QStringLiteral("id")) == QStringLiteral("python"); });
    REQUIRE(python != presets.end());
    const int pythonIndex = python->toMap().value(QStringLiteral("index")).toInt();
    CHECK(python->toMap().value(QStringLiteral("safeFiles")).toInt() == 1);

    // Preview as a filter, then apply: the selection and then the plan.
    vm.showPresetMatches(0);
    CHECK(vm.shownPreset() == 0);
    CHECK(vm.pathModel()->visibleFileCount() == 2);
    vm.pathModel()->clearFilters();
    CHECK(vm.shownPreset() == -1);
    REQUIRE(vm.applyPreset(pythonIndex, false));
    REQUIRE(vm.applyPreset(0, false));
    CHECK(vm.pathModel()->selectedPaths()
          == QStringList({QStringLiteral("app/__pycache__/"), QStringLiteral("app/local/"), QStringLiteral("debug.log")}));
    REQUIRE(vm.applyPathSelection(false, {}));
    CHECK(vm.planState().value(QStringLiteral("counts")).toMap().value(QStringLiteral("files")).toInt() == 3);

    // User presets: create, edit, duplicate a built-in one, delete; stored in the plugin options.
    const int mine = vm.savePreset(-1, QStringLiteral("Binaries"), QStringLiteral("*.bin\n# comment\n"), QStringLiteral("local/"));
    REQUIRE(mine >= 0);
    auto created = vm.cleanupPresets().at(mine).toMap();
    CHECK(created.value(QStringLiteral("editable")).toBool());
    CHECK(created.value(QStringLiteral("rules")).toString() == QStringLiteral("*.bin"));
    CHECK(created.value(QStringLiteral("reviewRules")).toString() == QStringLiteral("local/"));
    // Counts stay available. cache.bin is inside local/, matched by a rule to review: the folder decides.
    CHECK(created.value(QStringLiteral("safeFiles")).toInt() == 0);
    CHECK(created.value(QStringLiteral("reviewFiles")).toInt() == 1);
    CHECK(vm.savePreset(mine, QStringLiteral("Binaries 2"), QStringLiteral("*.bin"), {}) == mine);
    CHECK(vm.cleanupPresets().at(mine).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Binaries 2"));
    CHECK(vm.savePreset(-1, QStringLiteral("  "), QStringLiteral("*.x"), {}) == -1);
    CHECK(vm.savePreset(-1, QStringLiteral("Empty"), QStringLiteral("# nothing"), {}) == -1);

    const int copy = vm.duplicatePreset(pythonIndex);
    REQUIRE(copy >= 0);
    CHECK(vm.cleanupPresets().at(copy).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Python (copy)"));
    CHECK(vm.cleanupPresets().at(copy).toMap().value(QStringLiteral("editable")).toBool());
    CHECK_FALSE(vm.deletePreset(pythonIndex)); // built-in
    CHECK(rig.service->cleanupPresets().size() == builtInCount + 2);
    REQUIRE(vm.deletePreset(copy));
    REQUIRE(vm.deletePreset(mine));
    CHECK(vm.cleanupPresets().size() == builtInCount + 1);
    CHECK(presetsSpy.count() > 0);
}
