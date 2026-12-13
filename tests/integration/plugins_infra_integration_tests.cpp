#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/tokei_code_stats_adapter.hpp"
#include "core/shared/utf8_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"
#include "infrastructure/process/native_process_utils.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stop_token>
#include <thread>

using namespace gf::plugins::ports;
using namespace gf::infra::process;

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
} // namespace

TEST_CASE("findExecutableInPathValue ignores empty/relative PATH entries and directories (CWE-427)",
          "[integration][plugins][process][security]")
{
    TempDirGuard tmp("gf_path_lookup_caf\xc3\xa9");
    const auto fakeDirWithBinName = tmp.root / "dir_only";
    const auto realBinDir = tmp.root / "bin_dir";
    std::filesystem::create_directories(fakeDirWithBinName / "mytool.exe");
    std::filesystem::create_directories(realBinDir);

    const auto binFile = realBinDir / "mytool.exe";
    {
        std::ofstream ofs(binFile, std::ios::binary);
        ofs << "binary";
    }
#ifndef _WIN32
    std::filesystem::permissions(binFile, std::filesystem::perms::owner_all);
#endif

#ifdef _WIN32
    const std::wstring sep = L";";
    const std::wstring pathValue =
        sep + L"." + sep + L"relative\\dir" + sep + fakeDirWithBinName.wstring() + sep + L"\"" + realBinDir.wstring()
        + L"\"";
    const auto found = findExecutableInPathValue(pathValue, L"mytool.exe");
#else
    const std::string sep = ":";
    const std::string pathValue =
        sep + "." + sep + "relative/dir" + sep + fakeDirWithBinName.string() + sep + realBinDir.string();
    const auto found = findExecutableInPathValue(pathValue, "mytool.exe");
#endif

    REQUIRE(found.has_value());
    CHECK(*found == binFile.lexically_normal());

    // Path traversal or subdirectories in fileName are refused
    NativeExternalProcessRunner runner;
    CHECK_FALSE(runner.findExecutableInPath("../tokei").has_value());
    CHECK_FALSE(runner.findExecutableInPath("sub/tokei").has_value());
    CHECK_FALSE(runner.findExecutableInPath("").has_value());
}

TEST_CASE("NativeExternalProcessRunner executes real binaries and enforces limits/cancellation",
          "[integration][plugins][process]")
{
    NativeExternalProcessRunner runner;

    // 1. Non-existent executable returns NotFound
    {
        ExternalProcessRequest req;
        req.executable = std::filesystem::temp_directory_path() / "gf_nonexistent_plugin_binary_99999.exe";
        const auto res = runner.run(req);
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().kind == ExternalProcessErrorKind::NotFound);
    }

    // 2. Real binary execution via discovered git executable
    const auto gitInfo = gf::infra::git::GitDiscovery::discover();
    REQUIRE(gitInfo.has_value());
    const std::filesystem::path gitExe =
        gitInfo->directBinaryPath.empty() ? gitInfo->discoveredInPath : gitInfo->directBinaryPath;

    {
        std::vector<std::string> streamedLines;
        ExternalProcessRequest req;
        req.executable = gitExe;
        req.arguments = {"--version"};
        req.extraEnvironment = {{"GF_TEST_ENV_VAR", "hello_flux"}};
        req.onOutputLine = [&](const bool isStdErr, const std::string_view line)
        {
            if (!isStdErr && !line.empty()) streamedLines.emplace_back(line);
        };
        const auto res = runner.run(req);
        REQUIRE(res.has_value());
        CHECK(res->exitCode == 0);
        CHECK(res->stdOut.find("git version") != std::string::npos);
        CHECK(res->elapsedMs >= 0);
        REQUIRE_FALSE(streamedLines.empty());
        CHECK(streamedLines[0].find("git version") != std::string::npos);
    }

    // 2b. extraEnvironment overrides reach the child process cleanly on all platforms
    {
        ExternalProcessRequest req;
        req.executable = gitExe;
        req.arguments = {"var", "GIT_AUTHOR_IDENT"};
        req.extraEnvironment = {
            {"GIT_AUTHOR_NAME", "GitFluxEnvTest"},
            {"GIT_AUTHOR_EMAIL", "env@gitflux.local"},
        };
        const auto res = runner.run(req);
        REQUIRE(res.has_value());
        CHECK(res->exitCode == 0);
        CHECK(res->stdOut.find("GitFluxEnvTest <env@gitflux.local>") != std::string::npos);
    }

    // 3. Non-zero exit code & stderr capture
    {
        ExternalProcessRequest req;
        req.executable = gitExe;
        req.arguments = {"--definitely-not-a-valid-git-flag-xyz"};
        const auto res = runner.run(req);
        REQUIRE(res.has_value());
        CHECK(res->exitCode != 0);
        CHECK_FALSE(res->stdErr.empty());
    }

    // 4. Safety output cap triggers OutputLimitExceeded
    {
        ExternalProcessRequest req;
        req.executable = gitExe;
        req.arguments = {"--help"};
        req.maxOutputBytes = 16; // tiny cap
        const auto res = runner.run(req);
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().kind == ExternalProcessErrorKind::OutputLimitExceeded);
    }

    // 5. Pre-cancelled stop_token fails immediately without launching
    {
        std::stop_source src;
        src.request_stop();
        ExternalProcessRequest req;
        req.executable = gitExe;
        req.arguments = {"--version"};
        const auto res = runner.run(req, src.get_token());
        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().kind == ExternalProcessErrorKind::Cancelled);
    }

    // 6. Live cancellation terminates a long-running child quickly
    {
#ifdef _WIN32
        const auto sleepExe = runner.findExecutableInPath("ping");
        REQUIRE(sleepExe.has_value());
        ExternalProcessRequest req;
        req.executable = *sleepExe;
        req.arguments = {"-n", "20", "127.0.0.1"};
#else
        const auto sleepExe = runner.findExecutableInPath("sleep");
        REQUIRE(sleepExe.has_value());
        ExternalProcessRequest req;
        req.executable = *sleepExe;
        req.arguments = {"20"};
#endif
        req.timeout = std::chrono::seconds(15);

        std::stop_source src;
        std::jthread canceller([&src]()
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            src.request_stop();
        });

        const auto t0 = std::chrono::steady_clock::now();
        const auto res = runner.run(req, src.get_token());
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - t0)
                                   .count();

        REQUIRE_FALSE(res.has_value());
        CHECK(res.error().kind == ExternalProcessErrorKind::Cancelled);
        CHECK(elapsedMs < 4000);
    }
}

TEST_CASE("TokeiCodeStatsAdapter runs the real Tokei with repository-anchored exclusions",
          "[integration][plugins][tokei]")
{
    NativeExternalProcessRunner runner;
    std::filesystem::path tokei;
    if (const char* fromEnv = std::getenv("GF_TEST_TOKEI"); fromEnv != nullptr && *fromEnv != '\0')
    {
        tokei = gf::core::utf8ToPath(fromEnv);
    }
    else if (const auto found = runner.findExecutableInPath("tokei"))
    {
        tokei = *found;
    }
    if (tokei.empty())
    {
        SKIP("tokei not available (put it in PATH or set GF_TEST_TOKEI)");
    }

    TempDirGuard tmp("gf_tokei_real_r\xc3\xa9po");
    const auto write = [&tmp](const std::string& relative, const std::string& text)
    {
        const auto file = tmp.root / gf::core::utf8ToPath(relative);
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    };
    write("src/core/a.cpp", "int a() {\n    return 1;\n}\n");
    write("src/ui/b.cpp", "int b() { return 2; }\n");
    write("vendor/src/core/c.cpp", "int c() { return 3; }\n");
    write("docs/guide.md", "# Guide\n\n```bash\necho hi\n```\n");

    gf::plugins::bl::TokeiCodeStatsAdapter adapter(runner);
    const auto filePaths = [](const gf::plugins::bo::CodeStatsReport& report)
    {
        std::vector<std::string> paths;
        for (const auto& file : report.files) paths.push_back(file.path);
        std::ranges::sort(paths);
        return paths;
    };

    const auto all = adapter.analyzeRepository(tokei, tmp.root, {});
    REQUIRE(all.has_value());
    CHECK(filePaths(*all) == std::vector<std::string>{"docs/guide.md", "src/core/a.cpp", "src/ui/b.cpp",
                                                      "vendor/src/core/c.cpp"});
    // The Bash block of the Markdown file is counted as embedded code.
    CHECK(std::ranges::any_of(all->embeddedLanguages, [](const auto& lang) { return lang.code > 0; }));

    // "/src/core/" leaves out the top folder only, not vendor/src/core.
    gf::plugins::bo::CodeStatsOptions options;
    options.repositoryExcludePatterns = {"/src/core/", "docs/guide.md"};
    const auto excluded = adapter.analyzeRepository(tokei, tmp.root, options);
    REQUIRE(excluded.has_value());
    CHECK(filePaths(*excluded) == std::vector<std::string>{"src/ui/b.cpp", "vendor/src/core/c.cpp"});
    CHECK(excluded->embeddedLanguages.empty());
}
