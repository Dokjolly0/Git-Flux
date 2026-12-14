#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/changelog_service.hpp"
#include "core/modules/plugins/bl/code_search_service.hpp"
#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "core/modules/plugins/bl/git_cliff_adapter.hpp"
#include "core/modules/plugins/bl/gitleaks_secret_scanner_adapter.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/ripgrep_code_search_adapter.hpp"
#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/bl/tokei_code_stats_adapter.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/plugin_prebuilt_installer.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/changelog_viewmodel.hpp"
#include "desktop/viewmodels/code_search_viewmodel.hpp"
#include "desktop/viewmodels/code_stats_viewmodel.hpp"
#include "desktop/viewmodels/plugins_viewmodel.hpp"
#include "desktop/viewmodels/secret_scan_viewmodel.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"
#include "support/fake_settings_store.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <optional>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QHash>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTranslator>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;
using namespace gf::plugins::ports;
using namespace gf::desktop;
using namespace gf::desktop::services;
using gf::tests::FakeSettingsStore;

namespace
{
    struct TempDirGuard
    {
        std::filesystem::path root;

        explicit TempDirGuard(const std::string& name)
        {
            root = std::filesystem::temp_directory_path() / gf::core::utf8ToPath(name);
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
            std::filesystem::create_directories(root);
        }

        ~TempDirGuard()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }
    };

    std::string sha256OfString(const std::string_view payload)
    {
        return QCryptographicHash::hash(
                   QByteArrayView(payload.data(), static_cast<qsizetype>(payload.size())),
                   QCryptographicHash::Sha256)
            .toHex()
            .toLower()
            .toStdString();
    }

    class StubProcessRunner final : public IExternalProcessRunner
    {
    public:
        std::optional<std::filesystem::path> systemPath;
        std::atomic<int> delayMs{0};
        std::atomic<int> runCount{0};
        mutable std::mutex argsMutex;
        std::vector<std::string> lastArguments;

        [[nodiscard]] std::vector<std::string> arguments() const
        {
            const std::scoped_lock lock(argsMutex);
            return lastArguments;
        }
        std::string jsonOutput = R"({
            "C++": {"blanks": 20, "code": 300, "comments": 30, "reports": [{"name": "a.cpp"}, {"name": "b.cpp"}]},
            "QML": {"blanks": 5, "code": 100, "comments": 10, "reports": [{"name": "a.qml"}]},
            "Total": {"blanks": 25, "code": 400, "comments": 40, "reports": []}
        })";

        std::expected<ExternalProcessResult, ExternalProcessError>
        run(const ExternalProcessRequest& request, const std::stop_token stopToken) override
        {
            if (request.arguments.size() == 1 && request.arguments[0] == "--version")
            {
                return ExternalProcessResult{0, "tokei 12.1.2\n", "", 2};
            }
            {
                const std::scoped_lock lock(argsMutex);
                lastArguments = request.arguments;
            }
            ++runCount;
            const int d = delayMs.load();
            for (int elapsed = 0; elapsed < d; elapsed += 10)
            {
                if (stopToken.stop_requested())
                {
                    return std::unexpected(ExternalProcessError{ExternalProcessErrorKind::Cancelled, "cancelled"});
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            if (stopToken.stop_requested())
            {
                return std::unexpected(ExternalProcessError{ExternalProcessErrorKind::Cancelled, "cancelled"});
            }
            return ExternalProcessResult{0, jsonOutput, "", 14};
        }

        std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override
        {
            return systemPath;
        }
    };
} // namespace

TEST_CASE("PluginPrebuiltInstaller enforces HTTPS allowlist, archive safety, and SHA-256 verification",
          "[viewmodel][plugins][installer][security]")
{
    gf::tests::ensureQtApp();

    // HTTPS host allowlist
    CHECK(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei.exe"))));
    CHECK(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("https://objects.githubusercontent.com/github-production-release-asset/123"))));
    CHECK(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("https://release-assets.githubusercontent.com/github-production-release-asset/123"))));
    CHECK_FALSE(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("http://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei.exe"))));
    CHECK_FALSE(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("https://evil.example.com/tokei.exe"))));
    CHECK_FALSE(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("https://github.com:8443/tokei.exe"))));
    // Single-file script plugins are fetched from the release tag on raw.githubusercontent.com
    CHECK(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("https://raw.githubusercontent.com/newren/git-filter-repo/v2.47.0/git-filter-repo"))));
    CHECK_FALSE(PluginPrebuiltInstaller::isAllowedDownloadUrl(
        QUrl(QStringLiteral("http://raw.githubusercontent.com/newren/git-filter-repo/v2.47.0/git-filter-repo"))));

    // Zip-Slip / archive traversal member validation
    CHECK(PluginPrebuiltInstaller::isSafeArchiveMemberName("tokei"));
    CHECK(PluginPrebuiltInstaller::isSafeArchiveMemberName("bin/tokei"));
    CHECK_FALSE(PluginPrebuiltInstaller::isSafeArchiveMemberName(""));
    CHECK_FALSE(PluginPrebuiltInstaller::isSafeArchiveMemberName("../tokei"));
    CHECK_FALSE(PluginPrebuiltInstaller::isSafeArchiveMemberName("dir/../../evil"));
    CHECK_FALSE(PluginPrebuiltInstaller::isSafeArchiveMemberName("/etc/passwd"));
    CHECK_FALSE(PluginPrebuiltInstaller::isSafeArchiveMemberName("\\windows\\system32\\cmd.exe"));
    CHECK_FALSE(PluginPrebuiltInstaller::isSafeArchiveMemberName("C:\\tokei.exe"));

    // Explicit -tzf / -xzf flags for TarGz (BusyBox/minimal tar compatibility) vs -tf / -xf for Zip
    const auto gzList = PluginPrebuiltInstaller::buildTarListArguments(ArchiveKind::TarGz, "/tmp/pkg.tar.gz");
    REQUIRE(gzList.size() == 2);
    CHECK(gzList[0] == "-tzf");
    const auto gzExtract =
        PluginPrebuiltInstaller::buildTarExtractArguments(ArchiveKind::TarGz, "/tmp/pkg.tar.gz", "/tmp/out", "tokei");
    REQUIRE(gzExtract.size() == 6);
    CHECK(gzExtract[0] == "-xzf");
    CHECK(gzExtract[4] == "--");
    CHECK(gzExtract[5] == "tokei");

    const auto zipList = PluginPrebuiltInstaller::buildTarListArguments(ArchiveKind::Zip, "/tmp/pkg.zip");
    REQUIRE(zipList.size() == 2);
    CHECK(zipList[0] == "-tf");
    const auto zipExtract = PluginPrebuiltInstaller::buildTarExtractArguments(
        ArchiveKind::Zip, "/tmp/pkg.zip", "/tmp/out", "gitleaks.exe");
    REQUIRE(zipExtract.size() == 6);
    CHECK(zipExtract[0] == "-xf");

    TempDirGuard tmp("gf_installer_unit_test");
    StubProcessRunner runner;
    const std::string payload = "MZ-fake-tokei-binary-payload";
    const std::string validHash = sha256OfString(payload);

    PluginPrebuiltInstaller installer(
        tmp.root,
        runner,
        [&payload](const QUrl&,
                   const std::filesystem::path& dest,
                   std::uint64_t,
                   const PluginInstallProgressCallback& onProgress,
                   std::stop_token) -> std::expected<void, PluginError>
        {
            if (onProgress) onProgress(PluginInstallProgress{PluginInstallStage::Downloading, payload.size(), payload.size()});
            std::ofstream ofs(dest, std::ios::binary);
            ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
            return {};
        });

    PluginDescriptor desc;
    desc.id = "tokei";
    desc.displayName = "Tokei";
    desc.origin = PluginOrigin::Official;
    desc.executableBaseName = "tokei";
    desc.latestVersion = "12.1.2";

    PluginReleaseAsset badAsset;
    badAsset.platform = PlatformTarget::WindowsX64;
    badAsset.downloadUrl = "https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei.exe";
    badAsset.sha256Hex = std::string(64, '0'); // wrong digest
    badAsset.archiveKind = ArchiveKind::RawExecutable;

    // Wrong SHA-256 fails cleanly with ChecksumMismatch and installs nothing
    const auto failRes = installer.installPrebuilt(desc, badAsset);
    REQUIRE_FALSE(failRes.has_value());
    CHECK(failRes.error().code == PluginErrorCode::ChecksumMismatch);
    CHECK_FALSE(std::filesystem::exists(tmp.root / "tokei"));

    // Valid SHA-256 installs binary under <root>/tokei/12.1.2/ and removes staging
    PluginReleaseAsset goodAsset = badAsset;
    goodAsset.sha256Hex = validHash;
    const auto okRes = installer.installPrebuilt(desc, goodAsset);
    REQUIRE(okRes.has_value());
    CHECK(okRes->version == "12.1.2");
    CHECK(std::filesystem::is_regular_file(okRes->installedBinaryPath));
    CHECK(installer.uninstallManaged("tokei").has_value());
    CHECK_FALSE(std::filesystem::exists(tmp.root / "tokei"));

    // A platform-independent script keeps its own name (no ".exe" on Windows) and is installed as is
    PluginDescriptor script;
    script.id = "git-filter-repo";
    script.displayName = "git-filter-repo";
    script.origin = PluginOrigin::Official;
    script.runtime = PluginRuntime::Python3;
    script.executableBaseName = "git-filter-repo";
    script.latestVersion = "2.47.0";
    PluginReleaseAsset scriptAsset;
    scriptAsset.platform = PlatformTarget::Any;
    scriptAsset.downloadUrl = "https://raw.githubusercontent.com/newren/git-filter-repo/v2.47.0/git-filter-repo";
    scriptAsset.sha256Hex = validHash;
    scriptAsset.archiveKind = ArchiveKind::RawExecutable;
    const auto scriptRes = installer.installPrebuilt(script, scriptAsset);
    REQUIRE(scriptRes.has_value());
    CHECK(scriptRes->installedBinaryPath == tmp.root / "git-filter-repo" / "2.47.0" / "git-filter-repo");
    CHECK(std::filesystem::is_regular_file(scriptRes->installedBinaryPath));
    CHECK(installer.uninstallManaged("git-filter-repo").has_value());

    // Third-party descriptor is rejected at installer layer too
    desc.origin = PluginOrigin::ThirdParty;
    const auto thirdPartyRes = installer.installPrebuilt(desc, goodAsset);
    REQUIRE_FALSE(thirdPartyRes.has_value());
    CHECK(thirdPartyRes.error().code == PluginErrorCode::ThirdPartyPluginsDisabled);
}

TEST_CASE("PluginsViewModel manages async install, uninstall, modes, and Tokei options",
          "[viewmodel][plugins]")
{
    gf::tests::ensureQtApp();

    TempDirGuard tmp("gf_plugins_vm_test");
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    StubProcessRunner runner;

    // Create a custom binary to verify CustomPath mode as well
    const auto customBin = tmp.root / "custom_tokei.exe";
    {
        std::ofstream ofs(customBin, std::ios::binary);
        ofs << "custom";
    }

    // Build an installer that writes a payload matching Tokei's asset hash? Instead, use a lightweight
    // mock IPluginInstaller so this test is completely platform-independent and verifies the ViewModel lifecycle.
    class FakeInstaller final : public IPluginInstaller
    {
    public:
        std::filesystem::path root;
        std::atomic<int> delayMs{20};

        std::expected<PluginInstallResult, PluginError>
        installPrebuilt(const PluginDescriptor& desc,
                        const PluginReleaseAsset&,
                        PluginInstallProgressCallback onProgress,
                        const std::stop_token stopToken) override
        {
            if (onProgress) onProgress(PluginInstallProgress{PluginInstallStage::Downloading, 50, 100});
            const int d = delayMs.load();
            for (int e = 0; e < d; e += 10)
            {
                if (stopToken.stop_requested())
                {
                    return std::unexpected(PluginError{PluginErrorCode::Cancelled, "cancelled"});
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            const auto out = root / "managed_tokei.exe";
            std::ofstream ofs(out, std::ios::binary);
            ofs << "managed";
            return PluginInstallResult{desc.latestVersion, out};
        }

        std::expected<void, PluginError> uninstallManaged(std::string_view) override
        {
            std::error_code ec;
            std::filesystem::remove(root / "managed_tokei.exe", ec);
            return {};
        }
    };

    FakeInstaller installer;
    installer.root = tmp.root;
    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    PluginsViewModel vm(manager, installer);

    REQUIRE(vm.plugins().size() == 5);
    CHECK_FALSE(vm.hasEnabledCodeStatsPlugin());
    CHECK_FALSE(vm.hasAnyEnabledPlugin());

    // Async install completes and auto-enables CodeStats capability
    vm.installPlugin(QStringLiteral("tokei"));
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isInstalling(); }));
    CHECK(vm.lastError().isEmpty());
    CHECK(vm.hasEnabledCodeStatsPlugin());
    CHECK(vm.plugins().at(0).toMap().value(QStringLiteral("status")).toString() == QStringLiteral("installed_managed"));

    // Tokei options persist and reflect back in the model
    vm.setTokeiOptions(QStringLiteral("build, third_party"), true, QStringLiteral("lines"));
    const auto mapAfterOpts = vm.plugins().at(0).toMap();
    CHECK(mapAfterOpts.value(QStringLiteral("excludePatterns")).toString() == QStringLiteral("build, third_party"));
    CHECK(mapAfterOpts.value(QStringLiteral("includeHidden")).toBool());
    CHECK(mapAfterOpts.value(QStringLiteral("sortBy")).toString() == QStringLiteral("lines"));

    // git-filter-repo backup options: absolute folder only, retention clamped
    const auto filterRepoItem = [&vm]()
    {
        for (const auto& v : vm.plugins())
        {
            const auto m = v.toMap();
            if (m.value(QStringLiteral("id")).toString() == QStringLiteral("git-filter-repo")) return m;
        }
        return QVariantMap{};
    };
    CHECK(filterRepoItem().value(QStringLiteral("keepBackups")).toInt() == 5);
    CHECK(filterRepoItem().value(QStringLiteral("backupDirectory")).toString().isEmpty());
    vm.setHistoryRewriteOptions(QStringLiteral("relative/dir"), 3);
    CHECK_FALSE(vm.lastError().isEmpty());
    CHECK(filterRepoItem().value(QStringLiteral("keepBackups")).toInt() == 5);
    vm.setHistoryRewriteOptions(pathToQString(tmp.root / "backups"), 500);
    CHECK(filterRepoItem().value(QStringLiteral("backupDirectory")).toString() == pathToQString(tmp.root / "backups"));
    CHECK(filterRepoItem().value(QStringLiteral("keepBackups")).toInt() == 100);
    vm.setHistoryRewriteOptions({}, 0);
    CHECK(filterRepoItem().value(QStringLiteral("backupDirectory")).toString().isEmpty());
    CHECK(filterRepoItem().value(QStringLiteral("keepBackups")).toInt() == 0);

    // Custom path mode works
    vm.setBinaryMode(QStringLiteral("tokei"), QStringLiteral("custom"));
    vm.setCustomBinaryPath(QStringLiteral("tokei"), pathToQString(customBin));
    CHECK(vm.plugins().at(0).toMap().value(QStringLiteral("status")).toString() == QStringLiteral("custom_configured"));

    // Switch back to Managed and uninstall cleanly disables plugin
    vm.setBinaryMode(QStringLiteral("tokei"), QStringLiteral("managed"));
    vm.uninstallPlugin(QStringLiteral("tokei"));
    CHECK_FALSE(vm.hasEnabledCodeStatsPlugin());
    CHECK(vm.plugins().at(0).toMap().value(QStringLiteral("status")).toString() == QStringLiteral("not_installed"));
}

TEST_CASE("CodeStatsViewModel analyzes asynchronously, filters, sorts, and handles missing binaries",
          "[viewmodel][plugins][codestats]")
{
    gf::tests::ensureQtApp();

    TempDirGuard tmp("gf_codestats_vm_test");
    const auto fakeTokei = tmp.root / "tokei.exe";
    {
        std::ofstream ofs(fakeTokei, std::ios::binary);
        ofs << "bin";
    }

    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    StubProcessRunner runner;
    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    TokeiCodeStatsAdapter adapter(runner);
    CodeStatsService statsService(manager, {&adapter});
    CodeStatsViewModel vm(statsService);

    // Before enabling Tokei, analysis reports missingBinaryError so UI can link to Settings > Plugins
    vm.analyzeRepository(pathToQString(tmp.root), QStringLiteral("SampleRepo"));
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isAnalyzing(); }));
    CHECK_FALSE(vm.hasReport());
    CHECK(vm.missingBinaryError());
    CHECK_FALSE(vm.errorMessage().isEmpty());

    // After installing/enabling Tokei, analysis succeeds and populates totals, chart, sort & filter
    REQUIRE(manager.recordManagedInstall(kTokeiPluginId, "12.1.2", fakeTokei).has_value());
    vm.analyzeRepository(pathToQString(tmp.root), QStringLiteral("SampleRepo"));
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isAnalyzing(); }));

    REQUIRE(vm.hasReport());
    CHECK_FALSE(vm.missingBinaryError());
    CHECK(vm.errorMessage().isEmpty());
    CHECK(vm.totalFiles() == 3);
    CHECK(vm.totalCode() == 400);
    CHECK(vm.totalComments() == 40);
    CHECK(vm.totalBlanks() == 25);
    CHECK(vm.totalLines() == 465);
    REQUIRE(vm.languages().size() == 2);
    CHECK(vm.languages().at(0).toMap().value(QStringLiteral("language")).toString() == QStringLiteral("C++"));
    REQUIRE(vm.chartSegments().size() == 2);

    // Client-side filter & sort
    vm.setFilterText(QStringLiteral("qm"));
    REQUIRE(vm.languages().size() == 1);
    CHECK(vm.languages().at(0).toMap().value(QStringLiteral("language")).toString() == QStringLiteral("QML"));

    vm.setFilterText({});
    vm.setSortBy(QStringLiteral("name"));
    REQUIRE(vm.languages().size() == 2);
    CHECK(vm.languages().at(0).toMap().value(QStringLiteral("language")).toString() == QStringLiteral("C++"));

    // Rapid repository switch discards stale slow response cleanly
    runner.delayMs.store(120);
    vm.analyzeRepository(pathToQString(tmp.root / "repoA"), QStringLiteral("RepoA"));
    runner.delayMs.store(0);
    vm.analyzeRepository(pathToQString(tmp.root / "repoB"), QStringLiteral("RepoB"));
    REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isAnalyzing(); }));
    CHECK(vm.repositoryName() == QStringLiteral("RepoB"));
    CHECK(vm.hasReport());
}

TEST_CASE("CodeStatsViewModel shows folders and files, edits the exclusions and caches reports",
          "[viewmodel][plugins][codestats]")
{
    gf::tests::ensureQtApp();

    TempDirGuard tmp("gf_codestats_vm_paths_test");
    const auto fakeTokei = tmp.root / "tokei.exe";
    {
        std::ofstream ofs(fakeTokei, std::ios::binary);
        ofs << "bin";
    }
    const auto repo = tmp.root / "repo";
    std::filesystem::create_directories(repo);

    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    StubProcessRunner runner;
    runner.jsonOutput = R"({
        "C++": {"blanks": 0, "code": 180, "comments": 0, "reports": [
            {"name": "./src/core/a.cpp", "stats": {"blanks": 0, "code": 100, "comments": 0, "blobs": {}}},
            {"name": "./src/core/b.cpp", "stats": {"blanks": 0, "code": 50, "comments": 0, "blobs": {}}},
            {"name": "./src/ui/c.cpp", "stats": {"blanks": 0, "code": 30, "comments": 0, "blobs": {}}}]},
        "Markdown": {"blanks": 0, "code": 0, "comments": 10, "reports": [
            {"name": "./docs/x.md", "stats": {"blanks": 0, "code": 0, "comments": 10,
                                               "blobs": {"BASH": {"blanks": 0, "code": 4, "comments": 0, "blobs": {}}}}}],
            "children": {"BASH": [{"name": "./docs/x.md", "stats": {"blanks": 0, "code": 4, "comments": 0, "blobs": {}}}]}}
    })";
    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kTokeiPluginId, "13.0.0", fakeTokei).has_value());
    TokeiCodeStatsAdapter adapter(runner);
    CodeStatsService statsService(manager, {&adapter});
    CodeStatsViewModel vm(statsService);
    const auto idle = [&vm]() { return !vm.isAnalyzing() && !vm.reanalysisPending(); };

    vm.analyzeRepository(pathToQString(repo), QStringLiteral("Repo"));
    REQUIRE(waitUntilIdle(3000, idle));
    REQUIRE(vm.hasReport());
    CHECK(runner.runCount.load() == 1);
    CHECK_FALSE(vm.fromCache());

    // Embedded code: counted by default, left out without running Tokei again.
    CHECK(vm.hasEmbeddedCode());
    CHECK(vm.totalCode() == 184);
    vm.setIncludeEmbedded(false);
    CHECK(vm.totalCode() == 180);
    CHECK(runner.runCount.load() == 1);

    // Folder tree: folders first, by code; opening a folder shows its content.
    auto& paths = vm.paths();
    const auto rowValue = [&paths](const int row, const int role)
    {
        return paths.data(paths.index(row, 0), role);
    };
    vm.setViewMode(QStringLiteral("folders"));
    REQUIRE(paths.rowCount() == 2);
    CHECK(rowValue(0, CodeStatsPathListModel::PathRole).toString() == QStringLiteral("src"));
    CHECK(rowValue(0, CodeStatsPathListModel::CodeRole).toLongLong() == 180);
    CHECK(rowValue(0, CodeStatsPathListModel::FilesRole).toLongLong() == 3);
    CHECK(rowValue(1, CodeStatsPathListModel::PathRole).toString() == QStringLiteral("docs"));
    paths.toggleExpanded(0);
    REQUIRE(paths.rowCount() == 4);
    CHECK(rowValue(1, CodeStatsPathListModel::PathRole).toString() == QStringLiteral("src/core"));
    CHECK(rowValue(1, CodeStatsPathListModel::DepthRole).toInt() == 1);
    CHECK(rowValue(1, CodeStatsPathListModel::CodeRole).toLongLong() == 150);
    paths.collapseAll();
    CHECK(paths.rowCount() == 2);

    // The search opens the folders leading to the matches.
    vm.setFilterText(QStringLiteral("c.cpp"));
    REQUIRE(paths.rowCount() == 3);
    CHECK(rowValue(2, CodeStatsPathListModel::PathRole).toString() == QStringLiteral("src/ui/c.cpp"));
    vm.setFilterText({});

    // Flat list, biggest first; a language shows only its files.
    vm.setViewMode(QStringLiteral("files"));
    REQUIRE(paths.rowCount() == 4);
    CHECK(rowValue(0, CodeStatsPathListModel::PathRole).toString() == QStringLiteral("src/core/a.cpp"));
    CHECK(rowValue(0, CodeStatsPathListModel::LanguageRole).toString() == QStringLiteral("C++"));
    vm.showLanguageFiles(QStringLiteral("Markdown"));
    REQUIRE(paths.rowCount() == 1);
    CHECK(rowValue(0, CodeStatsPathListModel::CodeRole).toLongLong() == 0);
    vm.setIncludeEmbedded(true);
    CHECK(rowValue(0, CodeStatsPathListModel::CodeRole).toLongLong() == 4);
    vm.setLanguageFilter({});
    CHECK(paths.rowCount() == 4);

    // Patterns for a path: anchored to the root, '/' last for a folder, glob characters escaped.
    CHECK(CodeStatsViewModel::patternForPath(QStringLiteral("./src/core/"), true) == QStringLiteral("/src/core/"));
    CHECK(CodeStatsViewModel::patternForPath(QStringLiteral("a[1]/b*.c"), false) == QStringLiteral("/a\\[1\\]/b\\*.c"));
    CHECK(CodeStatsViewModel::patternForPath(QStringLiteral("  "), true).isEmpty());

    // Quick edits are saved at once and run Tokei once, with both patterns.
    REQUIRE(vm.excludePath(QStringLiteral("src/core"), true));
    REQUIRE(vm.addExcludePattern(QStringLiteral(" vendor/ ")));
    CHECK(vm.reanalysisPending());
    CHECK_FALSE(vm.addExcludePattern(QStringLiteral("vendor/")));
    CHECK_FALSE(vm.addExcludePattern(QStringLiteral("bad\npattern")));
    CHECK(vm.repositoryExcludePatterns() == QStringList{QStringLiteral("/src/core/"), QStringLiteral("vendor/")});
    CHECK(vm.activeExclusionCount() == 2);
    REQUIRE(waitUntilIdle(3000, idle));
    CHECK(runner.runCount.load() == 2);
    {
        const auto args = runner.arguments();
        CHECK(std::ranges::find(args, std::string("/src/core/")) != args.end());
        CHECK(std::ranges::find(args, std::string("vendor/")) != args.end());
    }

    // Presets add and remove all their patterns.
    const auto presetActive = [&vm](const QString& id)
    {
        for (const auto& item : vm.exclusionPresets())
        {
            const auto preset = item.toMap();
            if (preset.value(QStringLiteral("id")).toString() == id) return preset.value(QStringLiteral("active")).toBool();
        }
        return false;
    };
    vm.togglePreset(QStringLiteral("lockfiles"));
    CHECK(presetActive(QStringLiteral("lockfiles")));
    CHECK(vm.repositoryExcludePatterns().contains(QStringLiteral("Cargo.lock")));
    vm.togglePreset(QStringLiteral("lockfiles"));
    CHECK_FALSE(presetActive(QStringLiteral("lockfiles")));
    CHECK(vm.repositoryExcludePatterns().size() == 2);

    vm.setRespectVcsIgnore(false);
    REQUIRE(waitUntilIdle(3000, idle));
    {
        const auto args = runner.arguments();
        CHECK(std::ranges::find(args, std::string("--no-ignore-vcs")) != args.end());
    }
    const int runsBeforeReopen = runner.runCount.load();

    // Reopening reuses the cached report; Refresh runs Tokei again.
    vm.analyzeRepository(pathToQString(repo), QStringLiteral("Repo"));
    REQUIRE(waitUntilIdle(3000, idle));
    CHECK(vm.fromCache());
    CHECK(runner.runCount.load() == runsBeforeReopen);
    vm.refresh();
    REQUIRE(waitUntilIdle(3000, idle));
    CHECK_FALSE(vm.fromCache());
    CHECK(runner.runCount.load() == runsBeforeReopen + 1);

    // The settings are stored: another view model of the same repository reads them.
    CodeStatsViewModel other(statsService);
    other.analyzeRepository(pathToQString(repo), QStringLiteral("Repo"));
    REQUIRE(waitUntilIdle(3000, [&other]() { return !other.isAnalyzing(); }));
    CHECK(other.repositoryExcludePatterns() == vm.repositoryExcludePatterns());
    CHECK_FALSE(other.respectVcsIgnore());

    // Exports.
    CHECK(vm.exportText(QStringLiteral("csv"), false).startsWith(QStringLiteral("Language,Files,Code")));
    CHECK(vm.suggestedExportFileName(QStringLiteral("json")) == QStringLiteral("Repo-code-stats.json"));
    const auto exported = tmp.root / "stats.json";
    REQUIRE(vm.saveExport(QUrl::fromLocalFile(pathToQString(exported)), QStringLiteral("json")));
    QFile file(pathToQString(exported));
    REQUIRE(file.open(QIODevice::ReadOnly));
    const QByteArray json = file.readAll();
    CHECK(json.contains("\"files\": ["));
    CHECK(json.contains("src/ui/c.cpp"));
    CHECK(json.contains("\"excluded\": [\"/src/core/\", \"vendor/\"]"));
}

TEST_CASE("CodeStatsViewModel drops cached reports when the working tree changes, not .git",
          "[viewmodel][plugins][codestats]")
{
    gf::tests::ensureQtApp();

    TempDirGuard tmp("gf_codestats_vm_changes_test");
    const auto fakeTokei = tmp.root / "tokei.exe";
    {
        std::ofstream ofs(fakeTokei, std::ios::binary);
        ofs << "bin";
    }
    const auto repo = tmp.root / "repo";
    std::filesystem::create_directories(repo / "src");
    const QString repoPath = pathToQString(repo);
    const auto inRepo = [&repo](const char* relative) { return pathToQString(repo / gf::core::utf8ToPath(relative)); };

    CHECK(CodeStatsViewModel::changesTouchWorkingTree(repoPath, {inRepo("src/a.cpp")}));
    CHECK(CodeStatsViewModel::changesTouchWorkingTree(repoPath, {}));
    CHECK_FALSE(CodeStatsViewModel::changesTouchWorkingTree(repoPath, {inRepo(".git/index"), inRepo(".git/refs/heads/main")}));
    CHECK_FALSE(CodeStatsViewModel::changesTouchWorkingTree(repoPath, {inRepo("modules/lib/.git/HEAD")}));
    CHECK_FALSE(CodeStatsViewModel::changesTouchWorkingTree(repoPath, {pathToQString(tmp.root / "repo2" / "a.cpp")}));
    CHECK(CodeStatsViewModel::changesTouchWorkingTree(repoPath, {inRepo(".git/HEAD"), inRepo(".github/ci.yml")}));

    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    StubProcessRunner runner;
    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kTokeiPluginId, "13.0.0", fakeTokei).has_value());
    TokeiCodeStatsAdapter adapter(runner);
    CodeStatsService statsService(manager, {&adapter});
    CodeStatsViewModel vm(statsService);
    const auto idle = [&vm]() { return !vm.isAnalyzing() && !vm.reanalysisPending(); };

    vm.analyzeRepository(repoPath, QStringLiteral("Repo"));
    REQUIRE(waitUntilIdle(3000, idle));
    REQUIRE(vm.cachedReportCount() == 1);
    CHECK(runner.runCount.load() == 1);

    // Changes inside .git, or in another repository, keep the cached report.
    vm.onRepositoryFilesChanged(repoPath, {inRepo(".git/index"), inRepo(".git/HEAD")});
    vm.onRepositoryFilesChanged(pathToQString(tmp.root / "other"), {pathToQString(tmp.root / "other" / "x.cpp")});
    CHECK(vm.cachedReportCount() == 1);
    CHECK_FALSE(vm.outdated());
    vm.analyzeRepository(repoPath, QStringLiteral("Repo"));
    REQUIRE(waitUntilIdle(3000, idle));
    CHECK(vm.fromCache());
    CHECK(runner.runCount.load() == 1);

    // A file of the working tree changes: the report shown is outdated and reopening runs Tokei again.
    vm.onRepositoryFilesChanged(repoPath, {inRepo("src/a.cpp")});
    CHECK(vm.cachedReportCount() == 0);
    CHECK(vm.outdated());
    vm.analyzeRepository(repoPath, QStringLiteral("Repo"));
    REQUIRE(waitUntilIdle(3000, idle));
    CHECK_FALSE(vm.fromCache());
    CHECK_FALSE(vm.outdated());
    CHECK(runner.runCount.load() == 2);
    CHECK(vm.cachedReportCount() == 1);

    // A change while Tokei runs: the result is shown as outdated and not cached.
    runner.delayMs.store(150);
    vm.refresh();
    REQUIRE(vm.isAnalyzing());
    vm.onRepositoryFilesChanged(repoPath, {inRepo("src/b.cpp")});
    REQUIRE(waitUntilIdle(3000, idle));
    runner.delayMs.store(0);
    CHECK(vm.hasReport());
    CHECK(vm.outdated());
    CHECK(vm.cachedReportCount() == 0);
}

TEST_CASE("SecretScanViewModel, ChangelogViewModel, and CodeSearchViewModel execute asynchronously",
          "[viewmodel][plugins][gitleaks][git-cliff][ripgrep]")
{
    gf::tests::ensureQtApp();

    TempDirGuard tmp("gf_new_plugins_vms_test");
    const auto fakeBin = tmp.root / "plugin.exe";
    {
        std::ofstream ofs(fakeBin, std::ios::binary);
        ofs << "bin";
    }

    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    StubProcessRunner runner;
    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);

    // 1. SecretScanViewModel (Gitleaks)
    {
        GitleaksSecretScannerAdapter adapter(runner);
        SecretScanService svc(manager, {&adapter});
        SecretScanViewModel vm(svc);

        REQUIRE(manager.recordManagedInstall(kGitleaksPluginId, "8.30.1", fakeBin).has_value());
        runner.jsonOutput = R"([
            {"RuleID":"aws-key","Description":"AWS Access Key","File":"app/env.txt","StartLine":4,"EndLine":4,"Secret":"AKIA1234567890ABCDEF","Match":"ACCESS_KEY=AKIA1234567890ABCDEF","Commit":"1234567890abcdef","Author":"Bob","Date":"2026-12-08","Entropy":3.9}
        ])";

        vm.prepareRepository(pathToQString(tmp.root), QStringLiteral("DemoRepo"));
        CHECK_FALSE(vm.isScanning());
        CHECK_FALSE(vm.hasReport());
        CHECK(vm.repositoryName() == QStringLiteral("DemoRepo"));
        CHECK(vm.respectGitIgnore());
        CHECK(vm.historyCommitLimit() == 500);
        CHECK(vm.maxTargetMegabytes() == 5);
        CHECK(vm.timeoutSeconds() == 300);

        vm.scanRepository(pathToQString(tmp.root), QStringLiteral("DemoRepo"));
        REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isScanning(); }));
        INFO("SecretScanViewModel error: " << vm.errorMessage().toStdString());
        REQUIRE(vm.hasReport());
        CHECK(vm.totalFindings() == 1);
        CHECK(vm.affectedFiles() == 1);
        REQUIRE(vm.findings().size() == 1);
        const auto finding = vm.findings().at(0).toMap();
        CHECK(finding.value(QStringLiteral("ruleId")).toString() == QStringLiteral("aws-key"));
        CHECK(finding.value(QStringLiteral("matchedText")).toString() == QStringLiteral("ACCESS_KEY=REDACTED"));
        CHECK(finding.value(QStringLiteral("commit")).toString() == QStringLiteral("1234567890abcdef"));

        {
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("testVm"), &vm);
            QQmlComponent component(&engine);
            component.setData(R"qml(
                import QtQuick
                import QtQuick.Window
                import "views" as V
                Window {
                    width: 1024; height: 768; visible: true
                    V.SecretScanModal { secretScanVm: testVm; Component.onCompleted: open() }
                }
            )qml", QUrl::fromLocalFile(pathToQString(gf::tests::mainQmlPath())));
            INFO(component.errorString().toStdString());
            std::unique_ptr<QObject> window(component.create());
            auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
            REQUIRE(quickWindow != nullptr);
            REQUIRE(QTest::qWaitForWindowExposed(quickWindow));
            QQuickItem* inspect = nullptr;
            REQUIRE(gf::tests::waitUntil([&] {
                inspect = gf::tests::findItemByName(quickWindow->contentItem(), QStringLiteral("inspectSecretFindingButton"));
                return inspect && inspect->isVisible() && inspect->width() > 0;
            }));
            const auto click = inspect->mapToScene(QPointF(inspect->width() / 2, inspect->height() / 2)).toPoint();
            QTest::mouseClick(quickWindow, Qt::LeftButton, {}, click);

            const auto item = [&](const char* name) {
                return gf::tests::findItemByName(quickWindow->contentItem(), QString::fromLatin1(name));
            };
            const QQuickItem* excerpt = nullptr;
            REQUIRE(gf::tests::waitUntil([&] {
                excerpt = item("secretFindingExcerpt");
                return excerpt && excerpt->isVisible();
            }));
            CHECK(excerpt->property("text").toString() == QStringLiteral("ACCESS_KEY=REDACTED"));
            REQUIRE(item("secretFindingLocation"));
            CHECK(item("secretFindingLocation")->property("text").toString() == QStringLiteral("app/env.txt:4"));
            REQUIRE(item("secretFindingCommit"));
            CHECK(item("secretFindingCommit")->property("text").toString()
                  == QStringLiteral("Commit 1234567890abcdef"));
        }

        // History Cleanup hand-off: a redacted report can only send the file.
        CHECK_FALSE(vm.canCleanHistory());
        CHECK_FALSE(vm.sendFindingToHistoryCleanup(0, false));
        struct CleanupCall
        {
            QString repoPath, repoName, filePath;
            std::string secret;
        };
        std::vector<CleanupCall> cleanupCalls;
        vm.setHistoryCleanupHandler([&cleanupCalls](const QString& repoPath, const QString& repoName,
                                                    const QString& filePath, const std::string& secret)
        {
            cleanupCalls.push_back({repoPath, repoName, filePath, secret});
            return true;
        });
        CHECK(vm.canCleanHistory());
        CHECK_FALSE(vm.findings().at(0).toMap().value(QStringLiteral("secretReplaceable")).toBool());
        CHECK_FALSE(vm.sendFindingToHistoryCleanup(0, true));
        CHECK_FALSE(vm.errorMessage().isEmpty());
        CHECK_FALSE(vm.sendFindingToHistoryCleanup(7, false));
        CHECK(vm.sendFindingToHistoryCleanup(0, false));
        REQUIRE(cleanupCalls.size() == 1);
        CHECK(cleanupCalls[0].filePath == QStringLiteral("app/env.txt"));
        CHECK(cleanupCalls[0].repoName == QStringLiteral("DemoRepo"));
        CHECK(cleanupCalls[0].secret.empty());

        vm.setFilterText(QStringLiteral("nomatch"));
        CHECK(vm.findings().isEmpty());
        vm.setFilterText(QStringLiteral("env.txt"));
        CHECK(vm.findings().size() == 1);

        // Switching scope clears stale report without auto-launching a scan
        vm.setScope(QStringLiteral("git_history"));
        CHECK_FALSE(vm.isScanning());
        CHECK_FALSE(vm.hasReport());
        vm.setHistoryCommitLimit(200);
        CHECK(vm.historyCommitLimit() == 200);
        vm.setMaxTargetMegabytes(20);
        CHECK(vm.maxTargetMegabytes() == 20);
        vm.setTimeoutSeconds(600);
        CHECK(vm.timeoutSeconds() == 600);
        vm.setRespectGitIgnore(false);
        CHECK_FALSE(vm.respectGitIgnore());

        vm.setRedactSecrets(false);
        vm.refresh();
        REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isScanning(); }));
        REQUIRE(vm.hasReport());
        REQUIRE(vm.findings().size() == 1);
        CHECK(vm.findings().at(0).toMap().value(QStringLiteral("matchedText")).toString()
              == QStringLiteral("ACCESS_KEY=AKIA1234567890ABCDEF"));
        // Without redaction the raw secret itself can be replaced in history.
        CHECK(vm.findings().at(0).toMap().value(QStringLiteral("secretReplaceable")).toBool());
        CHECK(vm.sendFindingToHistoryCleanup(vm.findings().at(0).toMap().value(QStringLiteral("findingIndex")).toInt(), true));
        REQUIRE(cleanupCalls.size() == 2);
        CHECK(cleanupCalls[1].secret == "AKIA1234567890ABCDEF");
        CHECK(cleanupCalls[1].filePath.isEmpty());
        vm.setRedactSecrets(true);
        CHECK_FALSE(vm.hasReport());
        CHECK(vm.findings().isEmpty());
    }

    // 2. ChangelogViewModel (git-cliff)
    {
        GitCliffAdapter adapter(runner);
        ChangelogService svc(manager, {&adapter});
        ChangelogViewModel vm(svc);

        REQUIRE(manager.recordManagedInstall(kGitCliffPluginId, "2.14.2", fakeBin).has_value());
        runner.jsonOutput = "## [0.3.0]\n\n### Features\n- Add official plugins\n";

        vm.generateForRepository(pathToQString(tmp.root), QStringLiteral("DemoRepo"));
        REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isGenerating(); }));
        REQUIRE(vm.hasReport());
        CHECK(vm.markdown().contains(QStringLiteral("Add official plugins")));
        REQUIRE(vm.markdownChunks().size() >= 1);
        CHECK(vm.markdownChunks().join(QStringLiteral("\n")).contains(QStringLiteral("Add official plugins")));
        CHECK_FALSE(vm.saveToRepository(QStringLiteral("../escape.md")));
        CHECK(vm.saveToRepository(QStringLiteral("CHANGELOG.md")));
        CHECK(std::filesystem::is_regular_file(tmp.root / "CHANGELOG.md"));
    }

    // 3. CodeSearchViewModel (ripgrep) — multi-repo search & highlight slicing
    {
        RipgrepCodeSearchAdapter adapter(runner);
        CodeSearchService svc(manager, {&adapter});
        CodeSearchViewModel vm(svc);

        REQUIRE(manager.recordManagedInstall(kRipgrepPluginId, "16.0.0", fakeBin).has_value());
        runner.jsonOutput =
            R"({"type":"match","data":{"path":{"text":"src/main.cpp"},"lines":{"text":"return findPlugin(id);\n"},"line_number":15,"submatches":[{"match":{"text":"findPlugin"},"start":7,"end":17}]}})"
            "\n";

        QVariantList targets;
        QVariantMap t1;
        t1[QStringLiteral("path")] = pathToQString(tmp.root);
        t1[QStringLiteral("name")] = QStringLiteral("RepoOne");
        targets.append(t1);
        QVariantMap t2;
        t2[QStringLiteral("path")] = pathToQString(tmp.root);
        t2[QStringLiteral("name")] = QStringLiteral("RepoTwo");
        targets.append(t2);

        vm.search(QStringLiteral("findPlugin"), targets);
        REQUIRE(waitUntilIdle(3000, [&vm]() { return !vm.isSearching(); }));
        REQUIRE(vm.hasReport());
        CHECK(vm.searchedRepositories() == 2);
        CHECK(vm.totalMatches() == 2);
        REQUIRE(vm.matches().size() == 2);
        const auto m0 = vm.matches().at(0).toMap();
        CHECK(m0.value(QStringLiteral("prefix")).toString() == QStringLiteral("return "));
        CHECK(m0.value(QStringLiteral("matchText")).toString() == QStringLiteral("findPlugin"));
        CHECK(m0.value(QStringLiteral("suffix")).toString() == QStringLiteral("(id);"));
    }
}

TEST_CASE("PluginsViewModel translates Core summaries and errors when a translator is installed",
          "[viewmodel][plugins][i18n]")
{
    gf::tests::ensureQtApp();

    class FakePluginCoreTranslator final : public QTranslator
    {
    public:
        QString translate(const char* context, const char* sourceText, const char* disambiguation,
                          int n) const override
        {
            Q_UNUSED(disambiguation)
            Q_UNUSED(n)
            if (QString::fromUtf8(context) != QStringLiteral("CoreMessages"))
            {
                return {};
            }
            static const QHash<QString, QString> table{
                {QStringLiteral("Fast repository code statistics broken down by language (files, code, comments, blanks)."),
                 QStringLiteral("Statistiche rapide del codice del repository suddivise per linguaggio (file, codice, commenti, righe vuote).")},
                {QStringLiteral("Executable not found in system PATH: "),
                 QStringLiteral("Eseguibile non trovato nel PATH di sistema: ")},
            };
            return table.value(QString::fromUtf8(sourceText));
        }
        bool isEmpty() const override { return false; }
    };

    struct NoopInstaller final : IPluginInstaller
    {
        std::expected<PluginInstallResult, PluginError> installPrebuilt(
            const PluginDescriptor&, const PluginReleaseAsset&, PluginInstallProgressCallback, std::stop_token) override
        {
            return std::unexpected(PluginError{PluginErrorCode::NotFound, "unused"});
        }
        std::expected<void, PluginError> uninstallManaged(std::string_view) override { return {}; }
    };

    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    StubProcessRunner runner;
    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    NoopInstaller installer;
    PluginsViewModel vm(manager, installer);

    // Trigger a system-PATH missing-binary diagnostic for tokei
    vm.setBinaryMode(QStringLiteral("tokei"), QStringLiteral("system"));
    const auto enMap = vm.plugins().at(0).toMap();
    CHECK(enMap.value(QStringLiteral("summary")).toString().startsWith(QStringLiteral("Fast repository code statistics")));
    CHECK(enMap.value(QStringLiteral("lastError")).toString() ==
          QStringLiteral("Executable not found in system PATH: tokei"));

    FakePluginCoreTranslator translator;
    QCoreApplication::installTranslator(&translator);
    struct Guard
    {
        QTranslator* tr;
        ~Guard() { QCoreApplication::removeTranslator(tr); }
    } guard{&translator};

    vm.refresh();
    const auto itMap = vm.plugins().at(0).toMap();
    CHECK(itMap.value(QStringLiteral("summary")).toString().startsWith(QStringLiteral("Statistiche rapide del codice")));
    CHECK(itMap.value(QStringLiteral("lastError")).toString() ==
          QStringLiteral("Eseguibile non trovato nel PATH di sistema: tokei"));
}

TEST_CASE("ChangelogViewModel::chunkMarkdown splits large changelogs into small Markdown-safe chunks",
          "[viewmodel][plugins][git-cliff]")
{
    // Empty / whitespace input produces no chunks
    CHECK(ChangelogViewModel::chunkMarkdown(QString()).isEmpty());
    CHECK(ChangelogViewModel::chunkMarkdown(QStringLiteral("   \r\n\n  ")).isEmpty());

    // Headings split into distinct chunks and fenced code blocks stay intact
    const QString fencedDoc = QStringLiteral(
        "## [0.2.0]\n\n"
        "### Features\n"
        "- Add fenced snippet:\n\n"
        "```cpp\n"
        "int main() {\n"
        "    // ## Not a heading inside fence\n"
        "    return 0;\n"
        "}\n"
        "```\n\n"
        "## [0.1.0]\n"
        "- Initial release\n");
    const QStringList fencedChunks = ChangelogViewModel::chunkMarkdown(fencedDoc);
    REQUIRE(fencedChunks.size() >= 2);
    bool foundCompleteFence = false;
    for (const QString& c : fencedChunks)
    {
        if (c.contains(QStringLiteral("```cpp")))
        {
            CHECK(c.contains(QStringLiteral("return 0;")));
            CHECK(c.count(QStringLiteral("```")) == 2);
            foundCompleteFence = true;
        }
    }
    CHECK(foundCompleteFence);
    CHECK(fencedChunks.last().contains(QStringLiteral("Initial release")));

    // Large ~1,800-line / >100 KB changelog splits cleanly into small GPU-safe chunks preserving all entries
    QString largeDoc;
    largeDoc.reserve(120000);
    for (int rel = 0; rel < 6; ++rel)
    {
        largeDoc.append(QStringLiteral("## [1.%1.0] - 2026-0%2-01\n\n### Features\n\n").arg(rel).arg(rel + 1));
        for (int i = 0; i < 300; ++i)
        {
            largeDoc.append(
                QStringLiteral("- *(module-%1)* Implement virtualized changelog rendering entry #%2 for full history\n")
                    .arg(rel)
                    .arg(i));
        }
        largeDoc.append(QLatin1Char('\n'));
    }

    const QStringList largeChunks = ChangelogViewModel::chunkMarkdown(largeDoc);
    REQUIRE(largeChunks.size() >= 40);
    for (const QString& chunk : largeChunks)
    {
        CHECK_FALSE(chunk.trimmed().isEmpty());
        CHECK(chunk.size() <= 4500);
    }
    // First and very last entry are preserved end-to-end
    CHECK(largeChunks.first().contains(QStringLiteral("## [1.0.0]")));
    CHECK(largeChunks.last().contains(QStringLiteral("entry #299")));
}
