#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/changelog_service.hpp"
#include "core/modules/plugins/bl/code_search_service.hpp"
#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "core/modules/plugins/bl/git_cliff_adapter.hpp"
#include "core/modules/plugins/bl/gitleaks_json_parser.hpp"
#include "core/modules/plugins/bl/gitleaks_secret_scanner_adapter.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/modules/plugins/bl/ripgrep_code_search_adapter.hpp"
#include "core/modules/plugins/bl/ripgrep_json_parser.hpp"
#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/bl/tokei_code_stats_adapter.hpp"
#include "core/modules/plugins/bl/tokei_json_parser.hpp"
#include "core/shared/utf8_path.hpp"
#include "support/fake_settings_store.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;
using namespace gf::plugins::ports;
using gf::tests::FakeSettingsStore;

namespace
{
    struct TempFileGuard
    {
        std::filesystem::path dir;
        std::filesystem::path file;

        explicit TempFileGuard(const std::string& folderName, const std::string& fileName)
        {
            dir = std::filesystem::temp_directory_path() / gf::core::utf8ToPath(folderName);
            std::filesystem::create_directories(dir);
            file = dir / gf::core::utf8ToPath(fileName);
            std::ofstream ofs(file, std::ios::binary);
            ofs << "dummy-binary";
        }

        ~TempFileGuard()
        {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    };

    class MockExternalProcessRunner final : public IExternalProcessRunner
    {
    public:
        std::optional<std::filesystem::path> pathLookupResult;
        std::vector<ExternalProcessRequest> recordedRequests;
        std::expected<ExternalProcessResult, ExternalProcessError> nextResult = ExternalProcessResult{0, "{}", "", 12};
        std::expected<ExternalProcessResult, ExternalProcessError> versionResult =
            ExternalProcessResult{0, "tokei 12.1.2 compiled with serialization support: json\n", "", 3};

        std::expected<ExternalProcessResult, ExternalProcessError>
        run(const ExternalProcessRequest& request, std::stop_token) override
        {
            recordedRequests.push_back(request);
            if (request.arguments.size() == 1 && request.arguments[0] == "--version")
            {
                return versionResult;
            }
            return nextResult;
        }

        std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override
        {
            return pathLookupResult;
        }
    };

    class MixedOriginCatalog final : public IPluginCatalogProvider
    {
    public:
        std::vector<PluginDescriptor> entries;

        std::vector<PluginDescriptor> listPlugins() const override { return entries; }

        std::optional<PluginDescriptor> findPlugin(const std::string_view pluginId) const override
        {
            for (const auto& e : entries)
            {
                if (e.id == pluginId) return e;
            }
            return std::nullopt;
        }
    };
} // namespace

TEST_CASE("OfficialPluginCatalog provides verified prebuilt metadata for all 5 official plugins",
          "[unit][plugins][catalog]")
{
    OfficialPluginCatalog catalog;
    const auto list = catalog.listPlugins();
    REQUIRE(list.size() == 5);

    const auto tokei = catalog.findPlugin(kTokeiPluginId);
    REQUIRE(tokei.has_value());
    CHECK(tokei->origin == PluginOrigin::Official);
    CHECK(tokei->capability == PluginCapability::CodeStats);
    CHECK(tokei->executableBaseName == "tokei");
    CHECK(tokei->latestVersion == "12.1.2");

    for (const auto platform : {PlatformTarget::WindowsX64, PlatformTarget::LinuxX64, PlatformTarget::LinuxArm64,
                                PlatformTarget::MacOsX64})
    {
        const auto asset = tokei->findAssetFor(platform);
        REQUIRE(asset.has_value());
        CHECK(asset->downloadUrl.starts_with("https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/"));
        CHECK(asset->sha256Hex.size() == 64);
        CHECK(asset->expectedSizeBytes > 0);
    }

    // macOS arm64 and Windows arm64 have no upstream v12.1.2 binary: gracefully absent so SystemPath/CustomPath is selected.
    CHECK_FALSE(tokei->findAssetFor(PlatformTarget::MacOsArm64).has_value());
    CHECK_FALSE(tokei->findAssetFor(PlatformTarget::WindowsArm64).has_value());

    // Gitleaks, git-cliff, and ripgrep ship official prebuilt binaries for all 6 platforms
    for (const auto id : {kGitleaksPluginId, kGitCliffPluginId, kRipgrepPluginId})
    {
        const auto desc = catalog.findPlugin(id);
        REQUIRE(desc.has_value());
        CHECK(desc->origin == PluginOrigin::Official);
        for (const auto platform : {PlatformTarget::WindowsX64, PlatformTarget::WindowsArm64, PlatformTarget::LinuxX64,
                                    PlatformTarget::LinuxArm64, PlatformTarget::MacOsX64, PlatformTarget::MacOsArm64})
        {
            const auto asset = desc->findAssetFor(platform);
            REQUIRE(asset.has_value());
            CHECK(asset->downloadUrl.starts_with("https://github.com/"));
            CHECK(asset->sha256Hex.size() == 64);
            CHECK(asset->expectedSizeBytes > 0);
            CHECK_FALSE(asset->binaryRelativePathInArchive.empty());
        }
    }

    CHECK_FALSE(catalog.findPlugin("unknown").has_value());
}

TEST_CASE("PluginManagerService enforces Official-only policy gate", "[unit][plugins][policy]")
{
    OfficialPluginCatalog official;
    MixedOriginCatalog mixed;
    mixed.entries = official.listPlugins();

    PluginDescriptor thirdParty;
    thirdParty.id = "community-linter";
    thirdParty.displayName = "Community Linter";
    thirdParty.origin = PluginOrigin::ThirdParty;
    thirdParty.capability = PluginCapability::CodeStats;
    mixed.entries.push_back(thirdParty);

    FakeSettingsStore store;
    MockExternalProcessRunner runner;
    PluginManagerService manager(mixed, store, runner, PlatformTarget::WindowsX64);

    // listPlugins filters out ThirdParty plugins
    const auto listed = manager.listPlugins();
    REQUIRE(listed.has_value());
    REQUIRE(listed->size() == 5);
    CHECK((*listed)[0].descriptor.id == kTokeiPluginId);

    // Direct operations on a ThirdParty plugin fail explicitly with ThirdPartyPluginsDisabled
    const auto getRes = manager.getPluginState("community-linter");
    REQUIRE_FALSE(getRes.has_value());
    CHECK(getRes.error().code == PluginErrorCode::ThirdPartyPluginsDisabled);

    const auto enableRes = manager.setEnabled("community-linter", true);
    REQUIRE_FALSE(enableRes.has_value());
    CHECK(enableRes.error().code == PluginErrorCode::ThirdPartyPluginsDisabled);
}

TEST_CASE("PluginManagerService resolves Managed, SystemPath, and CustomPath modes with UTF-8 paths",
          "[unit][plugins][manager]")
{
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    MockExternalProcessRunner runner;

    TempFileGuard managedBin("gf_plugin_test_managed_caf\xc3\xa9", "tokei.exe");
    TempFileGuard systemBin("gf_plugin_test_system_bin", "tokei.exe");
    TempFileGuard customBin("gf_plugin_test_custom_\xd0\xbf\xd0\xb0\xd0\xbf\xd0\xba\xd0\xb0", "my_tokei.exe");
    runner.pathLookupResult = systemBin.file;

    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);

    // Initial state: Managed default on WindowsX64, not installed yet, system binary detected
    auto initial = manager.getPluginState(kTokeiPluginId);
    REQUIRE(initial.has_value());
    CHECK(initial->config.binaryMode == BinaryResolutionMode::Managed);
    CHECK(initial->status == PluginInstallStatus::NotInstalled);
    CHECK(initial->hasPrebuiltForCurrentPlatform);
    CHECK(initial->detectedSystemPath == systemBin.file);
    CHECK_FALSE(initial->isReady());

    // Record managed install -> auto-enables and marks InstalledManaged
    auto installed = manager.recordManagedInstall(kTokeiPluginId, "12.1.2", managedBin.file);
    REQUIRE(installed.has_value());
    CHECK(installed->status == PluginInstallStatus::InstalledManaged);
    CHECK(installed->config.enabled);
    CHECK(installed->resolvedBinaryPath == managedBin.file);
    CHECK(installed->detectedVersion == "12.1.2");
    CHECK(installed->isReady());

    // Switch to SystemPath mode
    auto sysState = manager.setBinaryMode(kTokeiPluginId, BinaryResolutionMode::SystemPath);
    REQUIRE(sysState.has_value());
    CHECK(sysState->status == PluginInstallStatus::DetectedInSystem);
    CHECK(sysState->resolvedBinaryPath == systemBin.file);

    // Relative custom paths are rejected
    auto badCustom = manager.setCustomBinaryPath(kTokeiPluginId, "relative/tokei.exe");
    REQUIRE_FALSE(badCustom.has_value());
    CHECK(badCustom.error().code == PluginErrorCode::InvalidCustomPath);

    // Absolute non-ASCII custom path works and persists
    REQUIRE(manager.setBinaryMode(kTokeiPluginId, BinaryResolutionMode::CustomPath).has_value());
    auto customState = manager.setCustomBinaryPath(kTokeiPluginId, gf::core::pathToUtf8(customBin.file));
    REQUIRE(customState.has_value());
    CHECK(customState->status == PluginInstallStatus::CustomConfigured);
    CHECK(customState->resolvedBinaryPath == customBin.file);

    // Clear managed install while in Managed mode disables plugin cleanly
    REQUIRE(manager.setBinaryMode(kTokeiPluginId, BinaryResolutionMode::Managed).has_value());
    auto cleared = manager.clearManagedInstall(kTokeiPluginId);
    REQUIRE(cleared.has_value());
    CHECK(cleared->status == PluginInstallStatus::NotInstalled);
    CHECK_FALSE(cleared->config.enabled);

    // On platforms without prebuilt assets (MacOsArm64), default mode is SystemPath
    FakeSettingsStore freshStore;
    PluginManagerService armMacManager(catalog, freshStore, runner, PlatformTarget::MacOsArm64);
    auto armState = armMacManager.getPluginState(kTokeiPluginId);
    REQUIRE(armState.has_value());
    CHECK_FALSE(armState->hasPrebuiltForCurrentPlatform);
    CHECK(armState->config.binaryMode == BinaryResolutionMode::SystemPath);
    CHECK(armState->status == PluginInstallStatus::DetectedInSystem);
}

TEST_CASE("PluginSettingsCodec persists Tokei options and parses exclude patterns", "[unit][plugins][settings]")
{
    FakeSettingsStore store;
    REQUIRE(PluginSettingsCodec::saveOption(store, kTokeiPluginId, option_keys::kTokeiExcludePatterns,
                                            "build, node_modules; dist\nbuild")
                .has_value());
    REQUIRE(PluginSettingsCodec::saveOption(store, kTokeiPluginId, option_keys::kTokeiIncludeHidden, "true").has_value());
    REQUIRE(PluginSettingsCodec::saveOption(store, kTokeiPluginId, option_keys::kTokeiSortBy, "files").has_value());

    const auto cfg = PluginSettingsCodec::loadConfig(store, kTokeiPluginId, BinaryResolutionMode::Managed);
    REQUIRE(cfg.has_value());

    const auto opts = PluginSettingsCodec::extractCodeStatsOptions(*cfg);
    CHECK(opts.includeHidden);
    CHECK(opts.sortBy == CodeStatsSortBy::Files);
    REQUIRE(opts.excludePatterns.size() == 3);
    CHECK(opts.excludePatterns[0] == "build");
    CHECK(opts.excludePatterns[1] == "node_modules");
    CHECK(opts.excludePatterns[2] == "dist");
    CHECK(PluginSettingsCodec::formatExcludePatterns(opts.excludePatterns) == "build, node_modules, dist");
}

TEST_CASE("TokeiJsonParser parses valid tokei JSON without double-counting Total", "[unit][plugins][tokei]")
{
    constexpr std::string_view kSampleJson = R"json({
        "C++": {
            "blanks": 50,
            "code": 400,
            "comments": 50,
            "reports": [
                {"name": "src/main.cpp", "stats": {"blanks": 20, "code": 200, "comments": 30, "blobs": {}}},
                {"name": "src/app.cpp", "stats": {"blanks": 30, "code": 200, "comments": 20, "blobs": {}}}
            ],
            "inaccurate": false
        },
        "QML": {
            "blanks": 10,
            "code": 100,
            "comments": 15,
            "reports": [
                {"name": "ui/main.qml", "stats": {"blanks": 10, "code": 100, "comments": 15, "blobs": {}}}
            ],
            "inaccurate": false
        },
        "Total": {
            "blanks": 60,
            "code": 500,
            "comments": 65,
            "reports": [],
            "children": {
                "C++": [{"name": "src/main.cpp"}],
                "QML": [{"name": "ui/main.qml"}]
            },
            "inaccurate": false
        }
    })json";

    const auto parsed = TokeiJsonParser::parse(kSampleJson);
    REQUIRE(parsed.has_value());
    CHECK(parsed->totalFiles == 3);
    CHECK(parsed->totalCode == 500);
    CHECK(parsed->totalComments == 65);
    CHECK(parsed->totalBlanks == 60);
    CHECK(parsed->totalLines == 625);
    REQUIRE(parsed->languages.size() == 2);

    // Default sorted by Code descending
    CHECK(parsed->languages[0].language == "C++");
    CHECK(parsed->languages[0].files == 2);
    CHECK(parsed->languages[0].code == 400);
    CHECK(parsed->languages[0].codeSharePercent == Catch::Approx(80.0));
    CHECK(parsed->languages[1].language == "QML");
    CHECK(parsed->languages[1].codeSharePercent == Catch::Approx(20.0));

    // Sorting modes
    auto copy = *parsed;
    TokeiJsonParser::sortLanguages(copy, CodeStatsSortBy::Name);
    CHECK(copy.languages[0].language == "C++");
    CHECK(copy.languages[1].language == "QML");
}

TEST_CASE("TokeiJsonParser handles empty objects, Unicode escapes, and malformed JSON safely",
          "[unit][plugins][tokei]")
{
    const auto empty = TokeiJsonParser::parse("{}");
    REQUIRE(empty.has_value());
    CHECK(empty->languages.empty());
    CHECK(empty->totalLines == 0);

    // Unicode surrogate pair + escape in language key
    const auto unicode = TokeiJsonParser::parse(
        R"json({"Caf\u00e9 \uD83D\uDE80":{"blanks":1,"code":9,"comments":0,"reports":[{"name":"a"}]}})json");
    REQUIRE(unicode.has_value());
    REQUIRE(unicode->languages.size() == 1);
    CHECK(unicode->languages[0].language == "Caf\xc3\xa9 \xf0\x9f\x9a\x80");
    CHECK(unicode->languages[0].code == 9);

    // Malformed / truncated / trailing garbage
    CHECK_FALSE(TokeiJsonParser::parse("").has_value());
    CHECK_FALSE(TokeiJsonParser::parse("[]").has_value());
    CHECK_FALSE(TokeiJsonParser::parse("{\"C++\":{\"code\":10}").has_value());
    CHECK_FALSE(TokeiJsonParser::parse("{} trailing").has_value());

    // Excessively nested JSON is refused instead of overflowing the stack
    std::string deep = "{\"A\":{\"reports\":";
    for (int i = 0; i < 80; ++i) deep.push_back('[');
    for (int i = 0; i < 80; ++i) deep.push_back(']');
    deep += "}}";
    const auto deepRes = TokeiJsonParser::parse(deep);
    REQUIRE_FALSE(deepRes.has_value());
    CHECK(deepRes.error().code == PluginErrorCode::ParseError);
}

TEST_CASE("TokeiCodeStatsAdapter builds safe arguments and CodeStatsService formats Markdown",
          "[unit][plugins][tokei][service]")
{
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    MockExternalProcessRunner runner;
    TempFileGuard tokeiBin("gf_tokei_adapter_bin", "tokei.exe");

    runner.nextResult = ExternalProcessResult{
        .exitCode = 0,
        .stdOut = R"({"Rust":{"blanks":5,"code":120,"comments":10,"reports":[{"name":"lib.rs"}]}})",
        .stdErr = "",
        .elapsedMs = 18
    };

    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kTokeiPluginId, "12.1.2", tokeiBin.file).has_value());
    REQUIRE(manager.setPluginOption(kTokeiPluginId, option_keys::kTokeiExcludePatterns, "target, build").has_value());
    REQUIRE(manager.setPluginOption(kTokeiPluginId, option_keys::kTokeiIncludeHidden, "true").has_value());

    TokeiCodeStatsAdapter adapter(runner);
    CodeStatsService service(manager, {&adapter});

    const auto avail = service.isAvailable();
    REQUIRE(avail.has_value());
    CHECK(*avail);

    // Repository path starting with '-' must still follow "--" safely
    const auto report = service.analyzeRepository(gf::core::utf8ToPath("/tmp/-weird-repo"));
    REQUIRE(report.has_value());
    CHECK(report->providerPluginId == "tokei");
    CHECK(report->providerVersion == "12.1.2");
    CHECK(report->elapsedMs == 18);
    REQUIRE(report->languages.size() == 1);
    CHECK(report->languages[0].language == "Rust");

    REQUIRE(runner.recordedRequests.size() == 1);
    const auto& args = runner.recordedRequests[0].arguments;
    REQUIRE(args.size() == 9);
    CHECK(args[0] == "--output");
    CHECK(args[1] == "json");
    CHECK(args[2] == "--hidden");
    CHECK(args[3] == "--exclude");
    CHECK(args[4] == "target");
    CHECK(args[5] == "--exclude");
    CHECK(args[6] == "build");
    CHECK(args[7] == "--");
    // Tokei runs inside the repository on ".": the path never reaches the command line.
    CHECK(args[8] == ".");
    CHECK(runner.recordedRequests[0].workingDirectory == gf::core::utf8ToPath("/tmp/-weird-repo"));

    const std::string md = CodeStatsService::formatReportAsMarkdown(*report, "GitFlux");
    CHECK(md.find("### Code Statistics — GitFlux") != std::string::npos);
    CHECK(md.find("| Rust | 1 | 120 | 10 | 5 | 135 | 100.0% |") != std::string::npos);
    CHECK(md.find("| **Total** | **1** | **120**") != std::string::npos);
}

TEST_CASE("TokeiJsonParser reads files, embedded code and the inaccurate flag", "[unit][plugins][tokei]")
{
    // Shape of `tokei --output json -- .` run inside the repository, with a Bash block inside a Markdown file.
    constexpr std::string_view kJson = R"json({
        "Markdown": {
            "blanks": 10, "code": 0, "comments": 40,
            "reports": [
                {"stats": {"blanks": 6, "code": 0, "comments": 30,
                           "blobs": {"BASH": {"blanks": 1, "code": 3, "comments": 2, "blobs": {}}}},
                 "name": "./docs/guide.md"},
                {"stats": {"blanks": 4, "code": 0, "comments": 10, "blobs": {}}, "name": "./README.md"}
            ],
            "children": {
                "BASH": [{"stats": {"blanks": 1, "code": 3, "comments": 2, "blobs": {}}, "name": "./docs/guide.md"}]
            },
            "inaccurate": false
        },
        "C++": {
            "blanks": 5, "code": 50, "comments": 5,
            "reports": [{"stats": {"blanks": 5, "code": 50, "comments": 5, "blobs": {}}, "name": "./src/main.cpp"}],
            "children": {},
            "inaccurate": true
        },
        "Total": {"blanks": 15, "code": 50, "comments": 45, "reports": [], "children": {}, "inaccurate": false}
    })json";

    auto parsed = TokeiJsonParser::parse(kJson);
    REQUIRE(parsed.has_value());

    REQUIRE(parsed->files.size() == 3);
    CHECK_FALSE(parsed->filesTruncated);
    const auto guide = std::ranges::find(parsed->files, std::string("docs/guide.md"), &FileCodeStats::path);
    REQUIRE(guide != parsed->files.end());
    CHECK(guide->language == "Markdown");
    CHECK(guide->comments == 30);
    CHECK(guide->embeddedCode == 3);
    CHECK(guide->embeddedComments == 2);
    CHECK(guide->embeddedBlanks == 1);
    CHECK(guide->lines(false) == 36);
    CHECK(guide->lines(true) == 42);

    REQUIRE(parsed->ownLanguages.size() == 2);
    REQUIRE(parsed->embeddedLanguages.size() == 1);
    CHECK(parsed->embeddedLanguages[0].language == "BASH");
    CHECK(parsed->embeddedLanguages[0].files == 1);

    // Included by default, like Tokei's own summary: a BASH row with no file of its own.
    CHECK(parsed->embeddedIncluded);
    CHECK(parsed->totalFiles == 3);
    CHECK(parsed->totalCode == 53);
    REQUIRE(parsed->languages.size() == 3);
    const auto bash = std::ranges::find(parsed->languages, std::string("BASH"), &LanguageCodeStats::language);
    REQUIRE(bash != parsed->languages.end());
    CHECK(bash->files == 0);
    CHECK(bash->code == 3);
    CHECK(bash->embeddedCode == 3);
    const auto cpp = std::ranges::find(parsed->languages, std::string("C++"), &LanguageCodeStats::language);
    REQUIRE(cpp != parsed->languages.end());
    CHECK(cpp->inaccurate);
    CHECK(cpp->codeSharePercent == Catch::Approx(50.0 * 100.0 / 53.0));

    TokeiJsonParser::applyEmbedded(*parsed, false);
    CHECK_FALSE(parsed->embeddedIncluded);
    CHECK(parsed->totalCode == 50);
    CHECK(parsed->totalLines == 110);
    CHECK(parsed->languages.size() == 2);
    CHECK(parsed->languages[0].language == "C++");
    CHECK(parsed->languages[0].codeSharePercent == Catch::Approx(100.0));

    TokeiJsonParser::applyEmbedded(*parsed, true);
    CHECK(parsed->totalCode == 53);
    CHECK(parsed->languages.size() == 3);
}

TEST_CASE("TokeiJsonParser makes file names relative to the repository", "[unit][plugins][tokei]")
{
    CHECK(TokeiJsonParser::relativeReportPath("./src/a.cpp", {}) == "src/a.cpp");
    CHECK(TokeiJsonParser::relativeReportPath("/repo/src/a.cpp", "/repo") == "src/a.cpp");
    CHECK(TokeiJsonParser::relativeReportPath("/repo/src/a.cpp", "/repo/") == "src/a.cpp");
    CHECK(TokeiJsonParser::relativeReportPath("/repository/a.cpp", "/repo") == "/repository/a.cpp");
    CHECK(TokeiJsonParser::relativeReportPath("C:\\work\\repo\\src\\a.cpp", "C:\\work\\repo") == "src/a.cpp");
    CHECK(TokeiJsonParser::relativeReportPath("/h\xc3\xa9/r\xc3\xa9po/a.rs", "/h\xc3\xa9/r\xc3\xa9po") == "a.rs");

    const auto parsed = TokeiJsonParser::parse(
        R"json({"Rust":{"blanks":0,"code":1,"comments":0,"reports":[{"name":"/w/r/lib.rs","stats":{"blanks":0,"code":1,"comments":0,"blobs":{}}}]}})json",
        "/w/r");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->files.size() == 1);
    CHECK(parsed->files[0].path == "lib.rs");
}

TEST_CASE("TokeiJsonParser caps the file list but keeps the totals", "[unit][plugins][tokei]")
{
    const std::size_t count = TokeiJsonParser::kMaxFileEntries + 3;
    std::string json = R"({"C":{"blanks":0,"code":)" + std::to_string(count) + R"(,"comments":0,"reports":[)";
    json.reserve(json.size() + count * 64);
    for (std::size_t i = 0; i < count; ++i)
    {
        if (i > 0) json.push_back(',');
        json += R"({"name":"f)" + std::to_string(i) + R"(.c","stats":{"blanks":0,"code":1,"comments":0,"blobs":{}}})";
    }
    json += "]}}";

    const auto parsed = TokeiJsonParser::parse(json);
    REQUIRE(parsed.has_value());
    CHECK(parsed->filesTruncated);
    CHECK(parsed->files.size() == TokeiJsonParser::kMaxFileEntries);
    CHECK(parsed->totalFiles == count);
    CHECK(parsed->totalCode == count);
}

TEST_CASE("TokeiCodeStatsAdapter merges global and repository exclusions and the ignore flags",
          "[unit][plugins][tokei]")
{
    CodeStatsOptions options;
    options.excludePatterns = {"build", " vendor ", ""};
    options.repositoryExcludePatterns = {"vendor", "/docs/", "*.min.js"};

    auto args = TokeiCodeStatsAdapter::buildArguments(gf::core::utf8ToPath("/repo"), options);
    REQUIRE(args.has_value());
    CHECK(*args == std::vector<std::string>{"--output", "json", "--exclude", "build", "--exclude", "vendor",
                                            "--exclude", "/docs/", "--exclude", "*.min.js", "--", "."});

    options.respectVcsIgnore = false;
    args = TokeiCodeStatsAdapter::buildArguments(gf::core::utf8ToPath("/repo"), options);
    REQUIRE(args.has_value());
    CHECK(std::ranges::count(*args, std::string("--no-ignore-vcs")) == 1);
    CHECK(std::ranges::count(*args, std::string("--no-ignore")) == 0);

    // --no-ignore implies --no-ignore-vcs: only one flag.
    options.respectIgnoreFiles = false;
    args = TokeiCodeStatsAdapter::buildArguments(gf::core::utf8ToPath("/repo"), options);
    REQUIRE(args.has_value());
    CHECK(std::ranges::count(*args, std::string("--no-ignore")) == 1);
    CHECK(std::ranges::count(*args, std::string("--no-ignore-vcs")) == 0);
    CHECK(args->at(args->size() - 2) == "--");
    CHECK(args->back() == ".");

    options.repositoryExcludePatterns.push_back("bad\npattern");
    const auto refused = TokeiCodeStatsAdapter::buildArguments(gf::core::utf8ToPath("/repo"), options);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().code == PluginErrorCode::InvalidArgument);
}

TEST_CASE("PluginSettingsCodec stores the code statistics settings of each repository",
          "[unit][plugins][tokei][settings]")
{
    RepositoryCodeStatsSettingsMap map;
    map["/repo/a"] = RepositoryCodeStatsSettings{.excludePatterns = {"vendor/", "na\"me\\"}, .respectIgnoreFiles = true,
                                                 .respectVcsIgnore = false};
    map["/repo/b"] = RepositoryCodeStatsSettings{}; // default: left out
    map["/r\xc3\xa9po"] = RepositoryCodeStatsSettings{.excludePatterns = {"*.min.js"}};

    const std::string json = PluginSettingsCodec::encodeRepositoryCodeStatsSettings(map);
    CHECK(json.find("/repo/b") == std::string::npos);

    const auto decoded = PluginSettingsCodec::decodeRepositoryCodeStatsSettings(json);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->size() == 2);
    CHECK(decoded->at("/repo/a") == map["/repo/a"]);
    CHECK(decoded->at("/r\xc3\xa9po") == map["/r\xc3\xa9po"]);

    // Unknown keys are skipped, empty text is an empty map, broken JSON is an error.
    const auto withUnknown = PluginSettingsCodec::decodeRepositoryCodeStatsSettings(
        R"({"/x":{"exclude":["a"],"future":{"k":[1,2]},"ignoreFiles":false}})");
    REQUIRE(withUnknown.has_value());
    CHECK(withUnknown->at("/x").excludePatterns == std::vector<std::string>{"a"});
    CHECK_FALSE(withUnknown->at("/x").respectIgnoreFiles);
    CHECK(PluginSettingsCodec::decodeRepositoryCodeStatsSettings("")->empty());
    CHECK_FALSE(PluginSettingsCodec::decodeRepositoryCodeStatsSettings("{\"/x\":").has_value());

    CHECK(PluginSettingsCodec::normalizeRepositoryKey(gf::core::utf8ToPath("/nowhere/gf-repo/")) ==
          PluginSettingsCodec::normalizeRepositoryKey(gf::core::utf8ToPath("/nowhere/./gf-repo")));
}

TEST_CASE("CodeStatsService applies, saves and exports the exclusions of a repository",
          "[unit][plugins][tokei][service]")
{
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    MockExternalProcessRunner runner;
    TempFileGuard tokeiBin("gf_tokei_repo_settings_bin", "tokei.exe");
    runner.nextResult = ExternalProcessResult{
        .exitCode = 0,
        .stdOut = R"({"Rust":{"blanks":5,"code":120,"comments":10,"reports":[{"name":"./src/lib, \"core\".rs","stats":{"blanks":5,"code":120,"comments":10,"blobs":{}}}]}})",
        .stdErr = "",
        .elapsedMs = 3
    };

    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kTokeiPluginId, "13.0.0", tokeiBin.file).has_value());
    REQUIRE(manager.setPluginOption(kTokeiPluginId, option_keys::kTokeiExcludePatterns, "target").has_value());

    TokeiCodeStatsAdapter adapter(runner);
    CodeStatsService service(manager, {&adapter});
    const auto repoA = tokeiBin.dir / "repoA";
    const auto repoB = tokeiBin.dir / "repoB";

    CHECK(service.loadRepositorySettings(repoA).isDefault());
    REQUIRE(service.saveRepositorySettings(
        repoA, RepositoryCodeStatsSettings{.excludePatterns = {"/docs/"}, .respectIgnoreFiles = true,
                                           .respectVcsIgnore = false}).has_value());
    CHECK(service.loadRepositorySettings(repoA).excludePatterns == std::vector<std::string>{"/docs/"});
    CHECK(service.loadRepositorySettings(repoB).isDefault());

    const auto options = service.loadOptionsFor(repoA);
    CHECK(options.excludePatterns == std::vector<std::string>{"target"});
    CHECK(options.repositoryExcludePatterns == std::vector<std::string>{"/docs/"});
    CHECK_FALSE(options.respectVcsIgnore);

    const auto report = service.analyzeRepository(repoA);
    REQUIRE(report.has_value());
    REQUIRE(runner.recordedRequests.size() == 1);
    const auto& args = runner.recordedRequests[0].arguments;
    CHECK(std::ranges::count(args, std::string("--no-ignore-vcs")) == 1);
    CHECK(std::ranges::find(args, std::string("/docs/")) != args.end());
    CHECK(report->appliedExcludePatterns == std::vector<std::string>{"target", "/docs/"});
    REQUIRE(report->files.size() == 1);
    CHECK(report->files[0].path == "src/lib, \"core\".rs");

    // Back to the defaults: the entry goes away.
    REQUIRE(service.saveRepositorySettings(repoA, RepositoryCodeStatsSettings{}).has_value());
    CHECK(service.loadRepositorySettings(repoA).isDefault());
    const auto state = manager.getPluginState(kTokeiPluginId);
    REQUIRE(state.has_value());
    CHECK(state->config.options.at(std::string(option_keys::kTokeiRepositorySettings)) == "{}");

    const std::string md = CodeStatsService::formatReportAsMarkdown(*report, "Repo");
    CHECK(md.find("Excluded: `target`, `/docs/`") != std::string::npos);

    const std::string csv = CodeStatsService::formatReportAsCsv(*report);
    CHECK(csv.starts_with("Language,Files,Code,Comments,Blanks,Total,Share\r\n"));
    CHECK(csv.find("Rust,1,120,10,5,135,100.0\r\n") != std::string::npos);
    CHECK(csv.find("Total,1,120,10,5,135,100.0\r\n") != std::string::npos);

    const std::string json = CodeStatsService::formatReportAsJson(*report, "Re\"po", true);
    CHECK(json.find(R"("repository": "Re\"po")") != std::string::npos);
    CHECK(json.find(R"("excluded": ["target", "/docs/"])") != std::string::npos);
    CHECK(json.find(R"("path": "src/lib, \"core\".rs")") != std::string::npos);
    CHECK(json.find(R"("name": "Rust", "files": 1, "code": 120)") != std::string::npos);
    CHECK(CodeStatsService::formatReportAsJson(*report).find("\"files\": [") == std::string::npos);

    const auto& presets = CodeStatsService::builtInExclusionPresets();
    REQUIRE(presets.size() == 4);
    CHECK(std::ranges::all_of(presets, [](const CodeStatsExclusionPreset& p) { return !p.patterns.empty(); }));
}

TEST_CASE("GitleaksJsonParser masks secrets and GitleaksSecretScannerAdapter builds safe CLI args",
          "[unit][plugins][gitleaks]")
{
    constexpr std::string_view kReport = R"json([
        {
            "RuleID": "github-pat",
            "Description": "GitHub Personal Access Token",
            "File": "src/config.env",
            "StartLine": 12,
            "EndLine": 12,
            "Match": "GH_TOKEN=ghp_1234567890abcdef1234567890",
            "Secret": "ghp_1234567890abcdef1234567890",
            "Commit": "abcdef1234567890",
            "Author": "Alice",
            "Date": "2026-12-08T10:00:00Z",
            "Entropy": 4.25
        }
    ])json";

    const auto masked = GitleaksJsonParser::parse(kReport, true);
    REQUIRE(masked.has_value());
    REQUIRE(masked->size() == 1);
    CHECK((*masked)[0].ruleId == "github-pat");
    CHECK((*masked)[0].file == "src/config.env");
    CHECK((*masked)[0].startLine == 12);
    CHECK((*masked)[0].secretPreview.starts_with("ghp"));
    CHECK((*masked)[0].secretPreview.ends_with("890"));
    CHECK((*masked)[0].secretPreview.find("1234567890") == std::string::npos);
    CHECK((*masked)[0].matchedText == "GH_TOKEN=REDACTED");
    CHECK((*masked)[0].entropy == Catch::Approx(4.25));

    const auto unmasked = GitleaksJsonParser::parse(kReport, false);
    REQUIRE(unmasked.has_value());
    CHECK((*unmasked)[0].matchedText == "GH_TOKEN=ghp_1234567890abcdef1234567890");

    const auto redactedReport = GitleaksJsonParser::parse(
        R"json([{"Secret":"REDACTED","Match":"GH_TOKEN=REDACTED"}])json");
    REQUIRE(redactedReport.has_value());
    CHECK((*redactedReport)[0].matchedText == "GH_TOKEN=REDACTED");

    const auto missingSecret = GitleaksJsonParser::parse(R"json([{"Match":"GH_TOKEN=unknown"}])json");
    REQUIRE(missingSecret.has_value());
    CHECK((*missingSecret)[0].matchedText.empty());

    // Empty / null reports produce 0 findings cleanly
    CHECK(GitleaksJsonParser::parse("[]", true)->empty());
    CHECK(GitleaksJsonParser::parse("null", true)->empty());
    CHECK(GitleaksJsonParser::parse("", true)->empty());
    CHECK_FALSE(GitleaksJsonParser::parse("{bad}").has_value());

    // CLI argument construction for all 3 scopes with `--` before repo path
    const auto stagedArgs = GitleaksSecretScannerAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/-repo"), gf::core::utf8ToPath("/tmp/rep.json"),
        SecretScanOptions{SecretScanScope::Staged, true});
    REQUIRE(stagedArgs.has_value());
    CHECK((*stagedArgs)[0] == "git");
    CHECK((*stagedArgs)[1] == "--staged");
    CHECK(std::ranges::find(*stagedArgs, "--redact") != stagedArgs->end());
    CHECK((*stagedArgs)[stagedArgs->size() - 2] == "--");
    CHECK((*stagedArgs).back() == "/tmp/-repo");

    const auto dirArgs = GitleaksSecretScannerAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/repo"), gf::core::utf8ToPath("/tmp/rep.json"),
        SecretScanOptions{SecretScanScope::WorkingTree, false},
        gf::core::utf8ToPath("/tmp/cfg.toml"));
    REQUIRE(dirArgs.has_value());
    CHECK((*dirArgs)[0] == "dir");
    CHECK(std::ranges::find(*dirArgs, "--redact") == dirArgs->end());
    CHECK(std::ranges::find(*dirArgs, "--no-color") != dirArgs->end());
    CHECK(std::ranges::find(*dirArgs, "--max-target-megabytes") != dirArgs->end());
    CHECK(std::ranges::find(*dirArgs, "--config") != dirArgs->end());
    CHECK(std::ranges::find(*dirArgs, "/tmp/cfg.toml") != dirArgs->end());

    // GitHistory passes --log-opts when historyCommitLimit > 0 and omits it when 0 (All)
    SecretScanOptions histOpts;
    histOpts.scope = SecretScanScope::GitHistory;
    histOpts.historyCommitLimit = 250;
    const auto histArgs = GitleaksSecretScannerAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/repo"), gf::core::utf8ToPath("/tmp/rep.json"), histOpts);
    REQUIRE(histArgs.has_value());
    CHECK((*histArgs)[0] == "git");
    CHECK(std::ranges::find(*histArgs, "--log-opts") != histArgs->end());
    CHECK(std::ranges::find(*histArgs, "-n 250") != histArgs->end());

    // The commits the AI secret check reads (tasks 7b.2 and 7b.3): ids only, never an option for git log
    histOpts.revisions = "0123abcd..4567ef89";
    const auto spanArgs = GitleaksSecretScannerAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/repo"), gf::core::utf8ToPath("/tmp/rep.json"), histOpts);
    REQUIRE(spanArgs.has_value());
    CHECK(std::ranges::find(*spanArgs, "0123abcd..4567ef89") != spanArgs->end());
    CHECK(std::ranges::find(*spanArgs, "-n 250") == spanArgs->end());
    histOpts.revisions = "-1 0123abcd";
    CHECK(GitleaksSecretScannerAdapter::buildArguments(gf::core::utf8ToPath("/tmp/repo"), gf::core::utf8ToPath("/tmp/rep.json"), histOpts)
              .has_value());
    for (const char* bad : {"--all", "HEAD~3..HEAD", "0123abcd..4567ef89 --output=/tmp/x", "-1 0123abcd --all", "..", "-1 "})
    {
        INFO(bad);
        histOpts.revisions = bad;
        CHECK_FALSE(GitleaksSecretScannerAdapter::buildArguments(gf::core::utf8ToPath("/tmp/repo"),
                                                                 gf::core::utf8ToPath("/tmp/rep.json"), histOpts).has_value());
    }
    histOpts.revisions.clear();

    histOpts.historyCommitLimit = 0;
    const auto fullHistArgs = GitleaksSecretScannerAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/repo"), gf::core::utf8ToPath("/tmp/rep.json"), histOpts);
    REQUIRE(fullHistArgs.has_value());
    CHECK(std::ranges::find(*fullHistArgs, "--log-opts") == fullHistArgs->end());

    // TOML gitignore allowlist config builder escapes paths and anchors to repo root
    const std::string toml = GitleaksSecretScannerAdapter::buildGitIgnoreConfigToml(
        gf::core::utf8ToPath("/tmp/my.repo"), {"build/", "third_party/libwebrtc/", "gen/a.pb.go"});
    CHECK(toml.find("useDefault = true") != std::string::npos);
    CHECK(toml.find(R"(my\\.repo)") != std::string::npos);
    CHECK(toml.find("build") != std::string::npos);
    CHECK(toml.find("libwebrtc") != std::string::npos);
    CHECK(toml.find(R"(a\\.pb\\.go$)") != std::string::npos);

    // Progress line sanitizer strips ANSI codes, zerolog timestamps, and never echoes raw Secret lines
    CHECK(GitleaksSecretScannerAdapter::sanitizeProgressLine("\x1b[90m3:29PM\x1b[0m INF 494 commits scanned.")
          == "494 commits scanned.");
    CHECK(GitleaksSecretScannerAdapter::sanitizeProgressLine("Secret: ghp_supersecret").empty());
    CHECK(GitleaksSecretScannerAdapter::computeGoMaxProcs(0) >= 1);
    CHECK(GitleaksSecretScannerAdapter::computeGoMaxProcs(3) == 3);

    // End-to-end via SecretScanService
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    MockExternalProcessRunner runner;
    TempFileGuard glBin("gf_gitleaks_bin", "gitleaks.exe");
    runner.nextResult = ExternalProcessResult{0, std::string(kReport), "", 21};

    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kGitleaksPluginId, "8.30.1", glBin.file).has_value());
    GitleaksSecretScannerAdapter adapter(runner);
    SecretScanService svc(manager, {&adapter});

    std::vector<std::string> progressMessages;
    const auto scanRes = svc.scanRepository(
        gf::core::utf8ToPath("/tmp/repo"),
        std::nullopt,
        {},
        [&](const SecretScanProgress& p) { progressMessages.push_back(p.message); });
    REQUIRE(scanRes.has_value());
    REQUIRE(scanRes->findings.size() == 1);
    CHECK_FALSE(progressMessages.empty());
    REQUIRE_FALSE(runner.recordedRequests.empty());
    const auto& env = runner.recordedRequests.back().extraEnvironment;
    CHECK(std::ranges::any_of(env, [](const auto& kv) { return kv.first == "GOMAXPROCS" && !kv.second.empty(); }));
    const std::string md = SecretScanService::formatReportAsMarkdown(*scanRes, "GitFlux");
    CHECK(md.find("### Secret Scan Report — GitFlux") != std::string::npos);
    CHECK(md.find("`github-pat`") != std::string::npos);
}

TEST_CASE("GitCliffAdapter validates tag arguments and ChangelogService writes safely inside repo",
          "[unit][plugins][git-cliff]")
{
    // Leading '-' tag is rejected (argument injection defense)
    const auto badTag = GitCliffAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/repo"), ChangelogOptions{ChangelogScope::Unreleased, "--output=/etc/evil", false});
    REQUIRE_FALSE(badTag.has_value());
    CHECK(badTag.error().code == PluginErrorCode::InvalidArgument);

    const auto goodArgs = GitCliffAdapter::buildArguments(
        gf::core::utf8ToPath("/tmp/repo"), ChangelogOptions{ChangelogScope::LatestTag, "v1.2.0", true});
    REQUIRE(goodArgs.has_value());
    CHECK((*goodArgs)[0] == "--repository");
    CHECK((*goodArgs)[2] == "--latest");
    CHECK(std::ranges::find(*goodArgs, "--tag") != goodArgs->end());
    CHECK(std::ranges::find(*goodArgs, "v1.2.0") != goodArgs->end());
    CHECK(std::ranges::find(*goodArgs, "--strip") != goodArgs->end());

    // Service + safe file write
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    MockExternalProcessRunner runner;
    TempFileGuard cliffBin("gf_cliff_bin", "git-cliff.exe");
    runner.nextResult = ExternalProcessResult{0, "## [1.2.0]\n\n### Features\n- Add plugins\n", "", 9};

    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kGitCliffPluginId, "2.14.2", cliffBin.file).has_value());
    GitCliffAdapter adapter(runner);
    ChangelogService svc(manager, {&adapter});

    const auto report = svc.generateChangelog(cliffBin.dir);
    REQUIRE(report.has_value());
    CHECK(report->markdown.find("### Features") != std::string::npos);

    // Path traversal outside repo is refused
    const auto unsafeWrite = ChangelogService::writeToRepositoryFile(cliffBin.dir, "../escape.md", report->markdown);
    REQUIRE_FALSE(unsafeWrite.has_value());
    CHECK(unsafeWrite.error().code == PluginErrorCode::InvalidArgument);

    // Safe relative path writes inside repo
    const auto okWrite = ChangelogService::writeToRepositoryFile(cliffBin.dir, "CHANGELOG.md", report->markdown);
    REQUIRE(okWrite.has_value());
    CHECK(std::filesystem::is_regular_file(*okWrite));
}

TEST_CASE("RipgrepJsonParser parses NDJSON matches and CodeSearchService aggregates multi-repo search",
          "[unit][plugins][ripgrep]")
{
    const std::string ndjson =
        R"({"type":"begin","data":{"path":{"text":"/tmp/repoA/src/main.cpp"}}})" "\n"
        R"({"type":"match","data":{"path":{"text":"/tmp/repoA/src/main.cpp"},"lines":{"text":"int main() { return 0; }\n"},"line_number":42,"absolute_offset":100,"submatches":[{"match":{"text":"main"},"start":4,"end":8}]}})" "\n"
        R"({"type":"match","data":{"path":{"text":"/tmp/repoA/src/app.cpp"},"lines":{"text":"// call main()\r\n"},"line_number":7,"absolute_offset":20,"submatches":[{"match":{"text":"main"},"start":8,"end":12}]}})" "\n"
        R"({"type":"end","data":{"path":{"text":"/tmp/repoA/src/main.cpp"}}})" "\n";

    const auto parsed = RipgrepJsonParser::parse(ndjson, gf::core::utf8ToPath("/tmp/repoA"), "RepoA", 10);
    REQUIRE(parsed.has_value());
    CHECK_FALSE(parsed->truncated);
    CHECK(parsed->matchedFiles == 2);
    REQUIRE(parsed->matches.size() == 2);
    CHECK(parsed->matches[0].filePath == "src/main.cpp");
    CHECK(parsed->matches[0].lineNumber == 42);
    CHECK(parsed->matches[0].column == 5);
    CHECK(parsed->matches[0].matchStart == 4);
    CHECK(parsed->matches[0].matchLength == 4);
    CHECK(parsed->matches[0].lineText == "int main() { return 0; }");

    // Truncation cap works
    const auto capped = RipgrepJsonParser::parse(ndjson, gf::core::utf8ToPath("/tmp/repoA"), "RepoA", 1);
    REQUIRE(capped.has_value());
    CHECK(capped->truncated);
    CHECK(capped->matches.size() == 1);

    // Argument safety: query starting with '-' follows '--'
    CodeSearchOptions opts;
    opts.query = "--version";
    opts.caseSensitive = true;
    opts.wholeWord = true;
    opts.globFilters = {"*.cpp", "!build/**"};
    const auto args = RipgrepCodeSearchAdapter::buildArguments(gf::core::utf8ToPath("/tmp/repoA"), opts);
    REQUIRE(args.has_value());
    REQUIRE(args->size() >= 3);
    CHECK((*args)[args->size() - 3] == "--");
    CHECK((*args)[args->size() - 2] == "--version");
    CHECK((*args)[args->size() - 1] == "/tmp/repoA");

    // Multi-repo aggregation + exit code 1 (no matches) is NOT an error
    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    MockExternalProcessRunner runner;
    TempFileGuard rgBin("gf_rg_bin", "rg.exe");
    runner.nextResult = ExternalProcessResult{0, ndjson, "", 5};

    PluginManagerService manager(catalog, store, runner, PlatformTarget::WindowsX64);
    REQUIRE(manager.recordManagedInstall(kRipgrepPluginId, "16.0.0", rgBin.file).has_value());
    RipgrepCodeSearchAdapter adapter(runner);
    CodeSearchService svc(manager, {&adapter});

    CodeSearchOptions searchOpts;
    searchOpts.query = "main";
    searchOpts.maxResults = 10;
    const auto multiRes = svc.searchRepositories(
        {{gf::core::utf8ToPath("/tmp/repoA"), "RepoA"}, {gf::core::utf8ToPath("/tmp/repoB"), "RepoB"}},
        searchOpts);
    REQUIRE(multiRes.has_value());
    CHECK(multiRes->searchedRepositories == 2);
    CHECK(multiRes->matches.size() == 4);

    // Exit code 1 -> empty report, no error
    runner.nextResult = ExternalProcessResult{1, "", "", 2};
    const auto emptyRes = svc.searchRepositories({{gf::core::utf8ToPath("/tmp/repoA"), "RepoA"}}, searchOpts);
    REQUIRE(emptyRes.has_value());
    CHECK(emptyRes->matches.empty());
}
