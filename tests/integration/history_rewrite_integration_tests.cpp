#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/utf8_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"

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
