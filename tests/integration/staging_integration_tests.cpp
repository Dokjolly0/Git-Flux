#include "core/modules/git/bl/git_staging_service.hpp"
#include "core/modules/git/bl/git_working_tree_service.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/git/native/native_repository_git_ops.hpp"
#include "core/shared/utf8_path.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace
{
    struct StagingTestSandbox
    {
        std::filesystem::path root;

        StagingTestSandbox()
        {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            root = std::filesystem::temp_directory_path() / ("gf_staging_integ_" + std::to_string(nonce));
            std::filesystem::create_directories(root);
        }

        ~StagingTestSandbox()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        void writeFile(const std::string& relativePath, const std::string& content) const
        {
            const auto filePath = root / relativePath;
            std::filesystem::create_directories(filePath.parent_path());
            std::ofstream ofs(filePath, std::ios::trunc);
            ofs << content;
        }

        [[nodiscard]] std::string readFile(const std::string& relativePath) const
        {
            const auto filePath = root / relativePath;
            std::ifstream ifs(filePath);
            return std::string(std::istreambuf_iterator(ifs),
                               std::istreambuf_iterator<char>());
        }

        void removeFile(const std::string& relativePath) const
        {
            std::filesystem::remove(root / relativePath);
        }
    };
} // namespace

TEST_CASE (
"NativeRepositoryGitOps and GitStagingService real Git integration"
,
"[git][staging][integration]"
)
 {
    auto gitDiscovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(gitDiscovery.has_value());
    const auto gitExe = gitDiscovery->directBinaryPath.empty()
                            ? gitDiscovery->discoveredInPath
                            : gitDiscovery->directBinaryPath;

    gf::infra::git::NativeGitCommandExecutor executor(gitExe);
    gf::infra::git::NativeRepositoryGitOps gitOps(executor);
    gf::git::bl::GitStagingService stagingService(gitOps);
    gf::git::bl::GitWorkingTreeService statusService(gitOps);

    StagingTestSandbox sandbox;

    // Initialize Git repository
    gf::git::bo::GitCommand initCmd{
        .args = {"init", "-b", "main"},
        .workingDirectory = sandbox.root,
        .lockPolicy = gf::git::bo::GitLockPolicy::Standard
    };
    auto initRes = executor.execute(initCmd);
    REQUIRE(initRes.has_value());
    REQUIRE(initRes->exitCode == 0);

    // Configure local test author identity
    gf::git::bo::GitCommand cfgNameCmd{
        .args = {"config", "user.name", "GitFlux TestBot"},
        .workingDirectory = sandbox.root,
        .lockPolicy = gf::git::bo::GitLockPolicy::Standard
    };
    auto cfgNameRes = executor.execute(cfgNameCmd);
    REQUIRE(cfgNameRes.has_value());

    gf::git::bo::GitCommand cfgEmailCmd{
        .args = {"config", "user.email", "testbot@gitflux.local"},
        .workingDirectory = sandbox.root,
        .lockPolicy = gf::git::bo::GitLockPolicy::Standard
    };
    auto cfgEmailRes = executor.execute(cfgEmailCmd);
    REQUIRE(cfgEmailRes.has_value());

    SECTION("Ciclo completo: Stage, Unstage su unborn HEAD, Stage All, Unstage All") {
        sandbox.writeFile("file_a.txt", "Contenuto A");
        sandbox.writeFile("file_b.txt", "Contenuto B");

        // 1. Stage only file_a.txt
        auto stageRes1 = stagingService.stageFiles(sandbox.root, {"file_a.txt"});
        REQUIRE(stageRes1.has_value());

        auto status1 = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(status1.has_value());
        REQUIRE(status1->stagedFiles.size() == 1);
        CHECK(status1->stagedFiles[0].path == "file_a.txt");
        REQUIRE(status1->untrackedFiles.size() == 1);
        CHECK(status1->untrackedFiles[0].path == "file_b.txt");

        // 2. Unstage file_a.txt on unborn HEAD (tests git rm --cached fallback)
        auto unstageRes1 = stagingService.unstageFiles(sandbox.root, {"file_a.txt"});
        REQUIRE(unstageRes1.has_value());

        auto status2 = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(status2.has_value());
        CHECK(status2->stagedFiles.empty());
        CHECK(status2->untrackedFiles.size() == 2);

        // 3. Stage All
        auto stageAllRes = stagingService.stageAll(sandbox.root);
        REQUIRE(stageAllRes.has_value());

        auto status3 = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(status3.has_value());
        CHECK(status3->stagedFiles.size() == 2);
        CHECK(status3->untrackedFiles.empty());

        // 4. Unstage All on unborn HEAD
        auto unstageAllRes = stagingService.unstageAll(sandbox.root);
        REQUIRE(unstageAllRes.has_value());

        auto status4 = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(status4.has_value());
        CHECK(status4->stagedFiles.empty());
        CHECK(status4->untrackedFiles.size() == 2);
    }

    SECTION("Commit e NothingToCommit") {
        sandbox.writeFile("first.txt", "Initial data");

        // Attempt commit with empty staging
        auto emptyCommit = stagingService.createCommit(sandbox.root, gf::git::bo::CommitOptions{
            .message = "Tentativo a vuoto"
        });
        REQUIRE_FALSE(emptyCommit.has_value());
        CHECK(emptyCommit.error().kind == gf::git::ports::GitOpsError::Kind::NothingToCommit);

        // Stage and commit
        auto stageRes = stagingService.stageAll(sandbox.root);
        REQUIRE(stageRes.has_value());

        auto commitRes = stagingService.createCommit(sandbox.root, gf::git::bo::CommitOptions{
            .message = "feat(test): initial commit\n\nCorpo dettagliato del commit",
            .author = gf::git::bo::CommitAuthor{
                .name = "Alice Developer",
                .email = "alice@example.org"
            }
        });
        REQUIRE(commitRes.has_value());
        CHECK(commitRes->commitSha.size() == 40);
        CHECK(commitRes->shortSha.size() >= 7);
        CHECK(commitRes->summary == "feat(test): initial commit");
        CHECK(commitRes->branch == "main");

        // Working tree must now be clean
        auto statusAfterCommit = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(statusAfterCommit.has_value());
        CHECK(statusAfterCommit->isClean());
    }

    SECTION("Discard file tracciato modificato o eliminato") {
        sandbox.writeFile("tracked.txt", "Versione 1.0");
        REQUIRE(stagingService.stageAll(sandbox.root).has_value());
        REQUIRE(stagingService.createCommit(sandbox.root, gf::git::bo::CommitOptions{.message = "c1"}).has_value());

        // Modify tracked file
        sandbox.writeFile("tracked.txt", "Modifica non salvata");
        auto statusModified = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(statusModified.has_value());
        REQUIRE(statusModified->unstagedFiles.size() == 1);

        // Discard
        auto discardRes = stagingService.discardFiles(sandbox.root, {"tracked.txt"});
        REQUIRE(discardRes.has_value());
        CHECK(sandbox.readFile("tracked.txt") == "Versione 1.0");

        auto statusRestored = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(statusRestored.has_value());
        CHECK(statusRestored->isClean());

        // Delete tracked file
        sandbox.removeFile("tracked.txt");
        CHECK_FALSE(std::filesystem::exists(sandbox.root / "tracked.txt"));

        // Discard deleted file -> must reappear with original content!
        auto discardDelRes = stagingService.discardFiles(sandbox.root, {"tracked.txt"});
        REQUIRE(discardDelRes.has_value());
        CHECK(std::filesystem::exists(sandbox.root / "tracked.txt"));
        CHECK(sandbox.readFile("tracked.txt") == "Versione 1.0");
    }

    SECTION("Discard file untracked") {
        sandbox.writeFile("dummy.txt", "dummy");
        REQUIRE(stagingService.stageAll(sandbox.root).has_value());
        REQUIRE(stagingService.createCommit(sandbox.root, gf::git::bo::CommitOptions{.message = "init"}).has_value());

        // Create untracked file
        sandbox.writeFile("untracked_temp.txt", "File da cestinare");
        CHECK(std::filesystem::exists(sandbox.root / "untracked_temp.txt"));

        auto discardUntracked = stagingService.discardFiles(sandbox.root, {"untracked_temp.txt"});
        REQUIRE(discardUntracked.has_value());
        CHECK_FALSE(std::filesystem::exists(sandbox.root / "untracked_temp.txt"));

        auto cleanStatus = statusService.getWorkingTreeStatus(sandbox.root);
        REQUIRE(cleanStatus.has_value());
        CHECK(cleanStatus->isClean());
    }

    SECTION("Amend commit") {
        sandbox.writeFile("file.txt", "v1");
        REQUIRE(stagingService.stageAll(sandbox.root).has_value());
        auto c1 = stagingService.createCommit(sandbox.root, gf::git::bo::CommitOptions{.message = "Commit iniziale errato"});
        REQUIRE(c1.has_value());

        // Modify and amend
        sandbox.writeFile("file.txt", "v1 revisionata");
        REQUIRE(stagingService.stageAll(sandbox.root).has_value());

        auto c2 = stagingService.createCommit(sandbox.root, gf::git::bo::CommitOptions{
            .message = "Commit iniziale corretto",
            .amend = true
        });
        REQUIRE(c2.has_value());
        CHECK(c2->summary == "Commit iniziale corretto");

        // Verify there is only 1 commit in branch history
        gf::git::bo::GitCommand logCmd{
            .args = {"rev-list", "--count", "HEAD"},
            .workingDirectory = sandbox.root,
            .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks
        };
        auto logRes = executor.execute(logCmd);
        REQUIRE(logRes.has_value());
        REQUIRE(logRes->exitCode == 0);
        CHECK(logRes->stdoutBytes.starts_with('1'));
    }
}

TEST_CASE("Discard and conflict writes never fake success nor leave the repository", "[git][staging][security][integration]")
{
    auto gitDiscovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(gitDiscovery.has_value());
    gf::infra::git::NativeGitCommandExecutor executor(gitDiscovery->directBinaryPath.empty()
                                                          ? gitDiscovery->discoveredInPath
                                                          : gitDiscovery->directBinaryPath);
    gf::infra::git::NativeRepositoryGitOps ops(executor);
    gf::git::bl::GitStagingService staging(ops);

    StagingTestSandbox sandbox;
    const auto repo = sandbox.root / "repo";
    std::filesystem::create_directories(repo);
    const auto git = [&](std::vector<std::string> args)
    {
        auto res = executor.execute(gf::git::bo::GitCommand{.args = std::move(args), .workingDirectory = repo});
        REQUIRE(res.has_value());
        REQUIRE(res->exitCode == 0);
    };
    git({"init", "-b", "main"});
    git({"config", "user.name", "GitFlux TestBot"});
    git({"config", "user.email", "testbot@gitflux.local"});
    sandbox.writeFile("repo/tracked.txt", "committed\n");
    sandbox.writeFile("repo/*.txt", "literal star\n");
    git({"add", "--", "tracked.txt"});
    git({"commit", "-m", "init"});
    sandbox.writeFile("outside.txt", "keep me\n");

    SECTION("A tracked file that cannot be restored is reported, not silently kept")
    {
        sandbox.writeFile("repo/tracked.txt", "local edit\n");
        sandbox.writeFile("repo/.git/index.lock", "");
        auto res = ops.discardFiles(repo, {"tracked.txt"});
        CHECK_FALSE(res.has_value());
        CHECK(sandbox.readFile("repo/tracked.txt") == "local edit\n");
        std::filesystem::remove(repo / ".git" / "index.lock");

        REQUIRE(ops.discardFiles(repo, {"tracked.txt"}).has_value());
        CHECK(sandbox.readFile("repo/tracked.txt") == "committed\n");
    }

    SECTION("Untracked files are removed; a name with '*' is not a pattern")
    {
        sandbox.writeFile("repo/scratch.txt", "untracked\n");
        REQUIRE(ops.discardFiles(repo, {"*.txt"}).has_value());
        CHECK_FALSE(std::filesystem::exists(repo / "*.txt"));
        CHECK(std::filesystem::exists(repo / "scratch.txt"));
        CHECK(std::filesystem::exists(repo / "tracked.txt"));
    }

    SECTION("Paths leaving the repository are refused by ops and services")
    {
        const std::vector<std::string> badPaths{"../outside.txt", "sub/../../outside.txt",
                                                gf::core::pathToUtf8(sandbox.root / "outside.txt")};
        for (const auto& bad : badPaths)
        {
            INFO(bad);
            CHECK_FALSE(ops.discardFiles(repo, {bad}).has_value());
            CHECK_FALSE(staging.discardFiles(repo, {bad}).has_value());
            CHECK_FALSE(ops.applyConflictResolution(repo, {.filePath = bad, .resolvedContent = "pwned"}).has_value());
            CHECK_FALSE(ops.getConflictFile(repo, bad).has_value());
            CHECK_FALSE(ops.getFileBlob(repo, "WORKTREE", bad, 1024).has_value());
        }
        CHECK(sandbox.readFile("outside.txt") == "keep me\n");
    }

    SECTION("Fatal ls-files errors do not fall through to clean/remove_all")
    {
        class FailingLsFilesExecutor final : public gf::git::ports::IGitCommandExecutor
        {
        public:
            std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
            execute(const gf::git::bo::GitCommand& cmd, std::stop_token) override
            {
                for (const auto& arg : cmd.args)
                {
                    if (arg == "restore")
                    {
                        return gf::git::bo::GitProcessResult{.exitCode = 128, .stderrBytes = "fatal: index.lock"};
                    }
                    if (arg == "ls-files")
                    {
                        return gf::git::bo::GitProcessResult{.exitCode = 128, .stderrBytes = "fatal: index file corrupt"};
                    }
                    if (arg == "clean")
                    {
                        cleanCalled = true;
                    }
                }
                return gf::git::bo::GitProcessResult{.exitCode = 0};
            }
            bool cleanCalled = false;
        };

        FailingLsFilesExecutor fakeExec;
        gf::infra::git::NativeRepositoryGitOps fakeOps(fakeExec);
        sandbox.writeFile("repo/precious.txt", "keep\n");
        auto res = fakeOps.discardFiles(repo, {"precious.txt"});
        CHECK_FALSE(res.has_value());
        CHECK_FALSE(fakeExec.cleanCalled);
        CHECK(std::filesystem::exists(repo / "precious.txt"));
        CHECK(sandbox.readFile("repo/precious.txt") == "keep\n");
    }

    SECTION("Symlinks cannot delete tracked targets in discardFiles or escape in applyConflictResolution")
    {
        std::filesystem::create_directories(repo / "tracked_dir");
        sandbox.writeFile("repo/tracked_dir/keep.txt", "precious tracked data\n");
        git({"add", "--", "tracked_dir/keep.txt"});
        git({"commit", "-m", "add tracked_dir"});

        std::error_code symEc;
        std::filesystem::create_directory_symlink(repo / "tracked_dir", repo / "untracked_link", symEc);
        if (!symEc)
        {
            REQUIRE(ops.discardFiles(repo, {"untracked_link"}).has_value());
            CHECK(std::filesystem::symlink_status(repo / "untracked_link").type() == std::filesystem::file_type::not_found);
            // Tracked target must remain completely untouched
            CHECK(std::filesystem::exists(repo / "tracked_dir/keep.txt"));
            CHECK(sandbox.readFile("repo/tracked_dir/keep.txt") == "precious tracked data\n");
        }

        // Dangling symlink pointing outside the repository must be rejected by applyConflictResolution
        const auto outsideTarget = sandbox.root / "dangling_pwned.txt";
        std::error_code fileSymEc;
        std::filesystem::create_symlink(outsideTarget, repo / "dangling_link", fileSymEc);
        if (!fileSymEc)
        {
            auto res = ops.applyConflictResolution(repo, {.filePath = "dangling_link", .resolvedContent = "pwned"});
            CHECK_FALSE(res.has_value());
            CHECK_FALSE(std::filesystem::exists(outsideTarget));
        }

#ifdef _WIN32
        // Windows NTFS directory junction pointing to tracked_dir must remove only the junction, never tracked_dir
        {
            const auto junc = repo / "untracked_junction";
            const std::string cmd = "cmd /c mklink /J \"" + junc.string() + "\" \"" + (repo / "tracked_dir").string() + "\" >nul 2>&1";
            if (std::system(cmd.c_str()) == 0)
            {
                REQUIRE(ops.discardFiles(repo, {"untracked_junction"}).has_value());
                std::error_code jEc;
                CHECK(std::filesystem::symlink_status(junc, jEc).type() == std::filesystem::file_type::not_found);
                CHECK(std::filesystem::exists(repo / "tracked_dir/keep.txt"));
                CHECK(sandbox.readFile("repo/tracked_dir/keep.txt") == "precious tracked data\n");
            }
        }
#endif
    }
}
