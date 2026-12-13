#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/filter_repo_analysis_parser.hpp"
#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/history_rewrite_plan.hpp"
#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/shared/utf8_path.hpp"
#include "support/fake_settings_store.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;
using namespace gf::plugins::ports;
using gf::tests::FakeSettingsStore;

namespace
{
    // Real `git filter-repo --analyze` output (v2.47.0) for a two-commit repository.
    constexpr std::string_view kReadme = R"(== Overall Statistics ==
  Number of commits: 2
  Number of filenames: 3
  Number of directories: 3
  Number of file extensions: 3

  Total unpacked size (bytes): 300010
  Total packed size (bytes): 300168

== Caveats ==
=== Sizes ===
Packed size represents what size your repository would be if no
)";

    constexpr std::string_view kPathAll = R"(=== All paths by reverse accumulated size ===
Format: unpacked size, packed size, date deleted, path name
      300000     300113 2026-12-13 big.bin
           8         38 <present>  src/a.cpp
           2         17 <present>  dir with space/f ile.txt
)";

    constexpr std::string_view kBlobs = R"(=== Files by sha and associated pathnames in reverse size ===
Format: sha, unpacked size, packed size, filename(s) object stored as
  159f3733a36885299b942edd89050be35517852f     300000     300113 big.bin
  452af58f5e5515a0d04c368dc98773a0dbd864cc          5         20 src/a.cpp
  587be6b4c3f93f93c489c0111bba5596147a26cb          2         17 [docs/a b.txt, old/name.txt]
)";

    struct TempDir
    {
        std::filesystem::path path;

        explicit TempDir(const std::string& name)
            : path(std::filesystem::temp_directory_path() / gf::core::utf8ToPath(name))
        {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }

        ~TempDir()
        {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }

        std::filesystem::path write(const std::string& name, const std::string_view content) const
        {
            const auto file = path / gf::core::utf8ToPath(name);
            std::filesystem::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << content;
            return file;
        }
    };

    /// Records requests; `--analyze` writes the canned report into the requested directory.
    class FakeFilterRepoRunner final : public IExternalProcessRunner
    {
    public:
        std::vector<ExternalProcessRequest> requests;
        int exitCode = 0;
        std::string stdErr;

        std::expected<ExternalProcessResult, ExternalProcessError>
        run(const ExternalProcessRequest& request, std::stop_token) override
        {
            requests.push_back(request);
            const auto& args = request.arguments;
            if (const auto it = std::ranges::find(args, "--report-dir"); it != args.end() && exitCode == 0)
            {
                const auto dir = gf::core::utf8ToPath(*(it + 1));
                std::filesystem::create_directories(dir);
                std::ofstream(dir / "README", std::ios::binary) << kReadme;
                std::ofstream(dir / "path-all-sizes.txt", std::ios::binary) << kPathAll;
                std::ofstream(dir / "blob-shas-and-paths.txt", std::ios::binary) << kBlobs;
                if (request.onOutputLine) request.onOutputLine(false, "Processed 2 commits\r\n");
            }
            if (std::ranges::find(args, "--version") != args.end())
            {
                return ExternalProcessResult{0, "a40bce548d2c\n", "", 1};
            }
            return ExternalProcessResult{exitCode, "", stdErr, 5};
        }

        std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override
        {
            return std::nullopt;
        }
    };

    class FixedRuntimeResolver final : public IScriptRuntimeResolver
    {
    public:
        std::filesystem::path interpreter;

        std::expected<ScriptRuntimeInfo, PluginError>
        resolve(PluginRuntime, std::string_view, const std::filesystem::path&) const override
        {
            return ScriptRuntimeInfo{interpreter, {}, "3.12.0"};
        }
    };
} // namespace

TEST_CASE("OfficialPluginCatalog ships git-filter-repo as a pinned Python script", "[unit][plugins][catalog][history]")
{
    OfficialPluginCatalog catalog;
    const auto desc = catalog.findPlugin(kGitFilterRepoPluginId);
    REQUIRE(desc.has_value());
    CHECK(desc->origin == PluginOrigin::Official);
    CHECK(desc->capability == PluginCapability::HistoryRewriter);
    CHECK(desc->runtime == PluginRuntime::Python3);
    CHECK(desc->minRuntimeVersion == "3.6");
    CHECK(desc->executableBaseName == "git-filter-repo");
    REQUIRE(desc->releaseAssets.size() == 1);
    const auto& asset = desc->releaseAssets.front();
    CHECK(asset.platform == PlatformTarget::Any);
    CHECK(asset.archiveKind == ArchiveKind::RawExecutable);
    CHECK(asset.downloadUrl == "https://raw.githubusercontent.com/newren/git-filter-repo/v2.47.0/git-filter-repo");
    CHECK(asset.sha256Hex.size() == 64);
    CHECK(asset.expectedSizeBytes > 0);
    for (const auto platform : {PlatformTarget::WindowsX64, PlatformTarget::WindowsArm64, PlatformTarget::LinuxX64,
                                PlatformTarget::LinuxArm64, PlatformTarget::MacOsX64, PlatformTarget::MacOsArm64})
    {
        CHECK(desc->findAssetFor(platform).has_value());
    }
}

TEST_CASE("FilterRepoAnalysisParser reads the README and size tables", "[unit][plugins][history][parser]")
{
    RepoAnalysisReport report;
    FilterRepoAnalysisParser::parseReadme(kReadme, report);
    CHECK(report.commitCount == 2);
    CHECK(report.fileCount == 3);
    CHECK(report.directoryCount == 3);
    CHECK(report.extensionCount == 3);
    CHECK(report.totalUnpackedBytes == 300010);
    CHECK(report.totalPackedBytes == 300168);

    bool truncated = false;
    const auto paths = FilterRepoAnalysisParser::parseSizeTable(kPathAll, 100, &truncated);
    CHECK_FALSE(truncated);
    REQUIRE(paths.size() == 3);
    CHECK(paths[0] == AnalysisSizeEntry{"big.bin", 300000, 300113, "2026-12-13"});
    CHECK(paths[0].isDeleted());
    CHECK(paths[1] == AnalysisSizeEntry{"src/a.cpp", 8, 38, ""});
    CHECK(paths[2].name == "dir with space/f ile.txt");

    const auto capped = FilterRepoAnalysisParser::parseSizeTable(kPathAll, 2, &truncated);
    CHECK(capped.size() == 2);
    CHECK(truncated);

    // Names starting with spaces survive: the date column is fixed-width.
    const auto spaced = FilterRepoAnalysisParser::parseSizeLine("           1          2 <present>    lead.txt");
    REQUIRE(spaced.has_value());
    CHECK(spaced->name == "  lead.txt");

    // Malformed rows are skipped, never misread.
    CHECK_FALSE(FilterRepoAnalysisParser::parseSizeLine("  abc 12 <present>  x").has_value());
    CHECK_FALSE(FilterRepoAnalysisParser::parseSizeLine("  1 2 yesterday  x").has_value());
    CHECK_FALSE(FilterRepoAnalysisParser::parseSizeLine("  1 2 <present>").has_value());
    CHECK_FALSE(FilterRepoAnalysisParser::parseSizeLine("").has_value());
}

TEST_CASE("FilterRepoAnalysisParser reads blobs with one or several paths", "[unit][plugins][history][parser]")
{
    const auto blobs = FilterRepoAnalysisParser::parseBlobTable(kBlobs, 100);
    REQUIRE(blobs.size() == 3);
    CHECK(blobs[0].objectId == "159f3733a36885299b942edd89050be35517852f");
    CHECK(blobs[0].packedBytes == 300113);
    CHECK(blobs[0].paths == std::vector<std::string>{"big.bin"});
    CHECK(blobs[2].paths == std::vector<std::string>{"docs/a b.txt", "old/name.txt"});

    CHECK_FALSE(FilterRepoAnalysisParser::parseBlobLine("  nothex 1 2 x").has_value());
    CHECK_FALSE(FilterRepoAnalysisParser::parseBlobLine("  159f3733a36885299b942edd89050be35517852f 1 2").has_value());
}

TEST_CASE("FilterRepoAnalysisParser makes untrusted names valid UTF-8", "[unit][plugins][history][parser]")
{
    CHECK(FilterRepoAnalysisParser::toDisplayUtf8("caf\xc3\xa9.txt") == "caf\xc3\xa9.txt");
    CHECK(FilterRepoAnalysisParser::toDisplayUtf8("bad\xff.txt") == "bad\xEF\xBF\xBD.txt");
    CHECK(FilterRepoAnalysisParser::toDisplayUtf8("over\xc0\xaflong") == "over\xEF\xBF\xBD\xEF\xBF\xBDlong");
    CHECK(FilterRepoAnalysisParser::toDisplayUtf8("ctl\x1b[31m") == "ctl\xEF\xBF\xBD[31m");
    CHECK(FilterRepoAnalysisParser::toDisplayUtf8("cut\xe2\x82") == "cut\xEF\xBF\xBD\xEF\xBF\xBD");
}

TEST_CASE("FilterRepoAnalysisParser reads a report directory and fails without README", "[unit][plugins][history][parser]")
{
    TempDir dir("gf_filter_repo_report_test");
    const auto missing = FilterRepoAnalysisParser::parseReportDirectory(dir.path);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == PluginErrorCode::ParseError);

    dir.write("README", kReadme);
    dir.write("path-all-sizes.txt", kPathAll);
    dir.write("path-deleted-sizes.txt", "=== Deleted paths ===\n      300000     300113 2026-12-13 big.bin\n");
    dir.write("blob-shas-and-paths.txt", kBlobs);
    const auto report = FilterRepoAnalysisParser::parseReportDirectory(dir.path);
    REQUIRE(report.has_value());
    CHECK(report->commitCount == 2);
    CHECK(report->paths.size() == 3);
    CHECK(report->deletedPaths.size() == 1);
    CHECK(report->blobs.size() == 3);
    CHECK(report->directories.empty());
}

TEST_CASE("GitFilterRepoAdapter builds safe requests", "[unit][plugins][history][adapter]")
{
    CHECK(GitFilterRepoAdapter::buildAnalyzeArguments("/tmp/report dir")
          == std::vector<std::string>{"--analyze", "--report-dir", "/tmp/report dir"});

    const auto env = GitFilterRepoAdapter::buildEnvironment(FilterRepoEnvironment{
        .gitExecutableDirectory = gf::core::utf8ToPath("/opt/git caf\xc3\xa9/bin"),
        .timeout = std::chrono::seconds(10)});
    const auto find = [&env](const std::string& key) -> std::optional<std::string>
    {
        for (const auto& [k, v] : env)
            if (k == key) return v;
        return std::nullopt;
    };
    CHECK(find("LANGUAGE") == "C");
    CHECK(find("GIT_TERMINAL_PROMPT") == "0");
    REQUIRE(find("PATH").has_value());
    CHECK(find("PATH")->starts_with("/opt/git caf\xc3\xa9/bin"));

    CHECK_FALSE(GitFilterRepoAdapter::buildEnvironment({}).empty());
    for (const auto& [k, v] : GitFilterRepoAdapter::buildEnvironment({})) CHECK(k != "PATH");

    CHECK(GitFilterRepoAdapter::sanitizeProgressLine("Parsed 10 commits\rParsed 20 commits\r\n") == "Parsed 20 commits");
    CHECK(GitFilterRepoAdapter::sanitizeProgressLine("\x1b[1mBold\x1b[0m done") == "Bold done");
    CHECK(GitFilterRepoAdapter::sanitizeProgressLine("   ") == "");
}

TEST_CASE("HistoryRewriteService analyzes through the enabled git-filter-repo plugin", "[unit][plugins][history][service]")
{
    TempDir dir("gf_history_analyze_service_test");
    const auto script = dir.write("git-filter-repo", "#!/usr/bin/env python3\n");
    const auto python = dir.write("python3", "");
    const auto repo = dir.path / "repo";
    std::filesystem::create_directories(repo);

    OfficialPluginCatalog catalog;
    FakeSettingsStore store;
    FakeFilterRepoRunner runner;
    FixedRuntimeResolver resolver;
    resolver.interpreter = python;
    PluginManagerService manager(catalog, store, runner, PlatformTarget::LinuxX64, &resolver);
    GitFilterRepoAdapter adapter(runner);
    HistoryRewriteService service(manager, {&adapter}, "/usr/local/git/bin");

    // Disabled plugin: explicit error, no process started.
    const auto disabled = service.analyze(repo);
    REQUIRE_FALSE(disabled.has_value());
    CHECK(disabled.error().code == PluginErrorCode::PluginDisabled);
    CHECK(runner.requests.empty());
    CHECK(service.isAvailable() == false);

    REQUIRE(manager.recordManagedInstall(kGitFilterRepoPluginId, "2.47.0", script).has_value());
    CHECK(service.isAvailable() == true);

    std::vector<std::string> progress;
    const auto report = service.analyze(repo, {}, [&progress](const HistoryRewriteProgress& p)
    {
        progress.push_back(p.message);
    });
    REQUIRE(report.has_value());
    CHECK(report->commitCount == 2);
    CHECK(report->providerVersion == "2.47.0");
    CHECK(report->providerPluginId == "git-filter-repo");
    CHECK(std::ranges::find(progress, "Processed 2 commits") != progress.end());

    REQUIRE(runner.requests.size() == 1);
    const auto& request = runner.requests.front();
    CHECK(request.executable == python);
    REQUIRE(request.arguments.size() == 4);
    CHECK(request.arguments[0] == gf::core::pathToUtf8(script));
    CHECK(request.arguments[1] == "--analyze");
    CHECK(request.workingDirectory == repo);
    // The temporary report directory is removed afterwards.
    CHECK_FALSE(std::filesystem::exists(gf::core::utf8ToPath(request.arguments[3])));

    // A failing run surfaces the tool's own message.
    runner.exitCode = 1;
    runner.stdErr = "fatal: not a git repository\n";
    const auto failed = service.analyze(repo);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().code == PluginErrorCode::ExecutionFailed);
    CHECK(failed.error().message.find("not a git repository") != std::string::npos);

    const auto md = HistoryRewriteService::formatAnalysisAsMarkdown(*report, "demo");
    CHECK(md.find("### History Analysis — demo") != std::string::npos);
    CHECK(md.find("`big.bin`") != std::string::npos);
    CHECK(HistoryRewriteService::formatBytes(512) == "512 B");
    CHECK(HistoryRewriteService::formatBytes(1536) == "1.5 KiB");
}

TEST_CASE("HistoryRewritePlanBuilder validates every operation", "[unit][plugins][history][plan]")
{
    using B = HistoryRewritePlanBuilder;
    const auto plan = [](std::vector<RewriteOperation> ops) { return RewritePlan{std::move(ops)}; };
    const auto rejects = [](const RewritePlan& p)
    {
        const auto r = B::validate(p);
        return !r.has_value() && r.error().code == PluginErrorCode::InvalidArgument;
    };

    CHECK(rejects(plan({})));
    CHECK(B::validate(plan({RemovePaths{{{PathMatchKind::Literal, "secrets/.env"}}}})).has_value());
    CHECK(B::validate(plan({RemovePaths{{{PathMatchKind::Glob, "*.zip"}, {PathMatchKind::Literal, "build/"}}}})).has_value());

    // Paths stay inside the repository and cannot smuggle filter-repo syntax.
    for (const char* bad : {"", "/etc/passwd", "C:/x", "a/../b", "./a", "a\nb", "a\\b", "old==>new", ".git/config", "x/.git"})
    {
        INFO(bad);
        CHECK(rejects(plan({RemovePaths{{{PathMatchKind::Literal, bad}}}})));
    }
    CHECK(rejects(plan({RemovePaths{}})));
    CHECK(rejects(plan({RemovePaths{{{PathMatchKind::Literal, "a"}}}, KeepOnlyPaths{{{PathMatchKind::Literal, "b"}}}})));

    CHECK(rejects(plan({StripBlobsBiggerThan{0}})));
    CHECK(B::validate(plan({StripBlobsBiggerThan{10 * 1024 * 1024}})).has_value());

    CHECK(rejects(plan({ReplaceText{}})));
    CHECK(rejects(plan({ReplaceText{{{"", ""}}}})));
    CHECK(rejects(plan({ReplaceText{{{"multi\nline", ""}}}})));
    CHECK(rejects(plan({ReplaceText{{{"secret", "a==>b"}}}})));
    CHECK(B::validate(plan({ReplaceText{{{"tok==>en", ""}, {"#regex:x", "SAFE"}}}})).has_value());

    CHECK(B::validate(plan({RenamePath{"old/", "new/"}})).has_value());
    CHECK(B::validate(plan({RenamePath{"sub/", ""}})).has_value());
    CHECK(B::validate(plan({RenamePath{"a.txt", "b.txt"}})).has_value());
    CHECK(rejects(plan({RenamePath{"file.txt", ""}})));
    CHECK(rejects(plan({RenamePath{"dir/", "file"}})));
    CHECK(rejects(plan({RenamePath{"a:b", "c"}})));
    CHECK(rejects(plan({RenamePath{"same", "same"}})));
}

TEST_CASE("HistoryRewritePlanBuilder builds files and arguments, never callbacks", "[unit][plugins][history][plan]")
{
    const std::filesystem::path dir = gf::core::utf8ToPath("/tmp/gf args");
    const RewritePlan plan{{
        RenamePath{"old/", "new/"},
        RemovePaths{{{PathMatchKind::Literal, "#notes.txt"}, {PathMatchKind::Glob, "*.zip"}}},
        StripBlobsBiggerThan{5 * 1024 * 1024},
        ReplaceText{{{"supersecret-123", ""}, {"tok==>en", "TOKEN"}}},
    }};
    const auto built = HistoryRewritePlanBuilder::build(plan, dir);
    REQUIRE(built.has_value());

    const auto pathOf = [&dir](const char* name) { return gf::core::pathToUtf8(dir / name); };
    const std::vector<std::string> expected{
        "--force",
        "--invert-paths", "--paths-from-file", pathOf("paths-remove.txt"),
        "--strip-blobs-bigger-than", "5242880",
        "--replace-text", pathOf("replace-text-1.txt"),
        "--path-rename", "old/:new/",
    };
    CHECK(built->arguments == expected);
    for (const auto& arg : built->arguments) CHECK(arg.find("callback") == std::string::npos);

    REQUIRE(built->files.size() == 2);
    CHECK(built->files[0].fileName == "paths-remove.txt");
    CHECK(built->files[0].content == "literal:#notes.txt\nglob:*.zip\n");
    CHECK_FALSE(built->files[0].sensitive);
    CHECK(built->files[1].fileName == "replace-text-1.txt");
    CHECK(built->files[1].content == "literal:supersecret-123==>***REMOVED***\nliteral:tok==>en==>TOKEN\n");
    CHECK(built->files[1].sensitive);

    const auto keep = HistoryRewritePlanBuilder::build(RewritePlan{{KeepOnlyPaths{{{PathMatchKind::Literal, "src/"}}}}}, dir);
    REQUIRE(keep.has_value());
    CHECK(keep->arguments == std::vector<std::string>{"--force", "--paths-from-file", pathOf("paths-keep.txt")});

    CHECK_FALSE(HistoryRewritePlanBuilder::build(RewritePlan{}, dir).has_value());

    // Descriptions never include the replaced secrets.
    const auto text = HistoryRewritePlanBuilder::describe(plan.operations[3]);
    CHECK(text.find("supersecret") == std::string::npos);
    CHECK(HistoryRewritePlanBuilder::describe(plan.operations[1]) == "Remove paths: #notes.txt, *.zip");
}
