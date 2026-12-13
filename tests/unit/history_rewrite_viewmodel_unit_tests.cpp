#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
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
