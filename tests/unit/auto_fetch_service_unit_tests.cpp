#include <catch2/catch_test_macros.hpp>

#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"
#include "core/modules/tasks/bl/background_task_runner.hpp"
#include "desktop/services/auto_fetch_service.hpp"
#include "desktop/services/qt_path.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/git/native/native_repository_git_ops.hpp"
#include "support/mock_full_git_ops.hpp"
#include "support/qt_test_app.hpp"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using gf::desktop::services::AutoFetchService;
using gf::git::bl::GitRemoteMergeService;
using gf::git::bl::RepositoryLockCoordinator;
using gf::git::bo::GitRemote;
using gf::git::bo::RemoteOperationOptions;
using gf::git::bo::RemoteOperationResult;
using gf::git::ports::GitOpsError;
using gf::settings::bo::AutoFetchScope;
using gf::tasks::bl::BackgroundTaskRunner;

namespace
{
    struct RecordedFetch
    {
        std::filesystem::path repoPath;
        std::string remoteName;
        bool prune{false};
        bool noWriteFetchHead{false};
        int timeoutMs{0};
        bool hadHttpsCredential{false};
    };

    class RecordingGitOps final : public MockFullGitOps
    {
    public:
        std::expected<std::vector<GitRemote>, GitOpsError>
        listRemotes(const std::filesystem::path& repoPath) override
        {
            std::lock_guard lock(m_mutex);
            const auto key = repoPath.lexically_normal().string();
            if (const auto it = remotesByRepo.find(key); it != remotesByRepo.end())
            {
                return it->second;
            }
            return std::vector<GitRemote>{{.name = "origin", .fetchUrl = "https://github.com/org/repo.git"}};
        }

        std::expected<RemoteOperationResult, GitOpsError>
        fetchRemote(const std::filesystem::path& repoPath, const RemoteOperationOptions& options) override
        {
            std::lock_guard lock(m_mutex);
            const auto key = repoPath.lexically_normal().string();
            fetches.push_back(RecordedFetch{
                .repoPath = repoPath.lexically_normal(),
                .remoteName = options.remoteName,
                .prune = options.prune,
                .noWriteFetchHead = options.noWriteFetchHead,
                .timeoutMs = options.timeoutMs,
                .hadHttpsCredential = static_cast<bool>(options.httpsCredential),
            });
            if (failingRepos.contains(key))
            {
                return std::unexpected(GitOpsError{
                    .kind = GitOpsError::Kind::ExecutionFailed,
                    .exitCode = 128,
                    .message = "Simulated network timeout",
                    .command = "git fetch",
                });
            }
            return RemoteOperationResult{.success = true, .output = {}};
        }

        [[nodiscard]] std::vector<RecordedFetch> snapshotFetches() const
        {
            std::lock_guard lock(m_mutex);
            return fetches;
        }

        void clearFetches()
        {
            std::lock_guard lock(m_mutex);
            fetches.clear();
        }

        mutable std::mutex m_mutex;
        std::unordered_map<std::string, std::vector<GitRemote>> remotesByRepo;
        std::unordered_set<std::string> failingRepos;
        std::vector<RecordedFetch> fetches;
    };

    struct FakeClock
    {
        AutoFetchService::TimePoint now{std::chrono::hours{100}};

        [[nodiscard]] AutoFetchService::ClockFn fn()
        {
            return [this] { return now; };
        }

        void advance(const std::chrono::milliseconds delta)
        {
            now += delta;
        }
    };

    std::filesystem::path makeDir(const QTemporaryDir& root, const char* name)
    {
        const auto p = std::filesystem::path(root.path().toStdString()) / name;
        std::filesystem::create_directories(p);
        return p;
    }

    AutoFetchService::Options testOptions(FakeClock& clock)
    {
        AutoFetchService::Options opts;
        opts.startupDelay = std::chrono::milliseconds{0};
        opts.heartbeatInterval = std::chrono::milliseconds{60'000};
        opts.tabSwitchDebounce = std::chrono::milliseconds{0};
        opts.busyRetryDelay = std::chrono::milliseconds{30'000};
        opts.fetchTimeoutMs = 15'000;
        opts.clock = clock.fn();
        return opts;
    }
} // namespace

TEST_CASE("AutoFetchService respects Off, ActiveRepository, OpenTabs and AllManaged scopes",
          "[unit][autofetch][scope]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const auto repoA = makeDir(tempDir, "repo_a");
    const auto repoB = makeDir(tempDir, "repo_b");
    const auto repoC = makeDir(tempDir, "repo_c");
    const auto missingRepo = std::filesystem::path(tempDir.path().toStdString()) / "does_not_exist";

    RecordingGitOps gitOps;
    GitRemoteMergeService remoteService(gitOps);
    BackgroundTaskRunner runner(2);
    FakeClock clock;

    AutoFetchService service(remoteService, runner, testOptions(clock));
    service.setActiveRepositoryProvider([&] { return std::optional<std::filesystem::path>{repoA}; });
    service.setOpenTabsProvider([&] { return std::vector<std::filesystem::path>{repoA, repoB}; });
    service.setManagedRepositoriesProvider([&] { return std::vector<std::filesystem::path>{repoA, repoB, repoC, missingRepo}; });
    service.setHttpsCredentialSnapshotProvider([]
    {
        return [](const std::string& url) -> gf::git::bo::HttpsCredentialLoader
        {
            if (url.starts_with("https://"))
            {
                return []() -> std::optional<gf::git::bl::HttpsCredential>
                {
                    return gf::git::bl::HttpsCredential{.username = "u", .password = "p", .host = "github.com"};
                };
            }
            return {};
        };
    });

    // Off: never fetches
    service.applySettings(AutoFetchScope::Off, 5);
    service.triggerCheckNow();
    REQUIRE(service.waitForIdle());
    CHECK(gitOps.snapshotFetches().empty());

    // ActiveRepository: only repoA, with --prune, --no-write-fetch-head, custom timeout & HTTPS credential
    service.applySettings(AutoFetchScope::ActiveRepository, 5);
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 1);
        CHECK(log[0].repoPath == repoA.lexically_normal());
        CHECK(log[0].prune);
        CHECK(log[0].noWriteFetchHead);
        CHECK(log[0].timeoutMs == 15'000);
        CHECK(log[0].hadHttpsCredential);
    }

    // OpenTabs: repoA is still fresh (just fetched), so only repoB is fetched
    gitOps.clearFetches();
    service.applySettings(AutoFetchScope::OpenTabs, 5);
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 1);
        CHECK(log[0].repoPath == repoB.lexically_normal());
    }

    // AllManaged: repoA & repoB are fresh, missingRepo is skipped, only repoC is fetched
    gitOps.clearFetches();
    service.applySettings(AutoFetchScope::AllManaged, 5);
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 1);
        CHECK(log[0].repoPath == repoC.lexically_normal());
    }

    // Advance past interval -> all three existing repos are fetched again, active first
    gitOps.clearFetches();
    clock.advance(std::chrono::minutes{5});
    service.triggerCheckNow();
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 3);
        CHECK(log[0].repoPath == repoA.lexically_normal());
        CHECK(log[1].repoPath == repoB.lexically_normal());
        CHECK(log[2].repoPath == repoC.lexically_normal());
    }
}

TEST_CASE("AutoFetchService tracks tab switches, manual fetches, focus and custom interval changes",
          "[unit][autofetch][cooldown]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const auto repoA = makeDir(tempDir, "repo_a");
    const auto repoB = makeDir(tempDir, "repo_b");
    std::filesystem::path currentActive = repoA;

    RecordingGitOps gitOps;
    GitRemoteMergeService remoteService(gitOps);
    BackgroundTaskRunner runner(2);
    FakeClock clock;

    AutoFetchService service(remoteService, runner, testOptions(clock));
    service.setActiveRepositoryProvider([&] { return std::optional<std::filesystem::path>{currentActive}; });

    // Start with ActiveRepository every 10 minutes -> repoA fetched once
    service.applySettings(AutoFetchScope::ActiveRepository, 10);
    REQUIRE(service.waitForIdle());
    REQUIRE(gitOps.snapshotFetches().size() == 1);

    // Switch to repoB -> immediately eligible and fetched
    gitOps.clearFetches();
    currentActive = repoB;
    service.onActiveRepositoryChanged(gf::desktop::pathToQString(repoB));
    REQUIRE(service.waitForIdle());
    REQUIRE(gitOps.snapshotFetches().size() == 1);
    CHECK(gitOps.snapshotFetches()[0].repoPath == repoB.lexically_normal());

    // Switch back to repoA after 2 minutes -> still within 10-minute cooldown, not fetched
    gitOps.clearFetches();
    clock.advance(std::chrono::minutes{2});
    currentActive = repoA;
    service.onActiveRepositoryChanged(gf::desktop::pathToQString(repoA));
    REQUIRE(service.waitForIdle());
    CHECK(gitOps.snapshotFetches().empty());

    // Lower custom interval from 10 minutes to 2 minutes -> repoA becomes overdue immediately
    service.applySettings(AutoFetchScope::ActiveRepository, 2);
    REQUIRE(service.waitForIdle());
    REQUIRE(gitOps.snapshotFetches().size() == 1);
    CHECK(gitOps.snapshotFetches()[0].repoPath == repoA.lexically_normal());

    // Manual fetch resets cooldown for repoA
    gitOps.clearFetches();
    clock.advance(std::chrono::minutes{1});
    service.recordManualFetch(gf::desktop::pathToQString(repoA));
    clock.advance(std::chrono::minutes{1}); // 1 min after manual fetch (< 2 min interval)
    service.triggerCheckNow();
    REQUIRE(service.waitForIdle());
    CHECK(gitOps.snapshotFetches().empty());

    // After another minute (2 min after manual fetch), refocusing triggers fetch
    service.onApplicationActiveChanged(false);
    clock.advance(std::chrono::minutes{1});
    service.onApplicationActiveChanged(true);
    REQUIRE(service.waitForIdle());
    REQUIRE(gitOps.snapshotFetches().size() == 1);
    CHECK(gitOps.snapshotFetches()[0].repoPath == repoA.lexically_normal());
}

TEST_CASE("AutoFetchService skips busy repositories without penalty and backs off on failures",
          "[unit][autofetch][resilience]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const auto repoBusy = makeDir(tempDir, "repo_busy");
    const auto repoFail = makeDir(tempDir, "repo_fail");

    RecordingGitOps gitOps;
    gitOps.failingRepos.insert(repoFail.lexically_normal().string());
    GitRemoteMergeService remoteService(gitOps);
    BackgroundTaskRunner runner(2);
    FakeClock clock;

    AutoFetchService service(remoteService, runner, testOptions(clock));
    QSignalSpy fetchedSpy(&service, &AutoFetchService::repositoryAutoFetched);
    service.setOpenTabsProvider([&] { return std::vector<std::filesystem::path>{repoBusy, repoFail}; });

    // Hold per-repository lock on repoBusy while auto-fetch runs
    {
        auto heldLock = RepositoryLockCoordinator::instance().acquire(repoBusy);
        service.applySettings(AutoFetchScope::OpenTabs, 5);
        REQUIRE(service.waitForIdle());
    }

    // repoBusy was skipped (not fetched), repoFail was attempted once and failed
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 1);
        CHECK(log[0].repoPath == repoFail.lexically_normal());
        REQUIRE(fetchedSpy.count() == 1);
        CHECK(fetchedSpy.at(0).at(1).toBool() == false);
    }

    // After 30s (busyRetryDelay), repoBusy is retried and succeeds; repoFail is still in 2x (10 min) backoff
    gitOps.clearFetches();
    clock.advance(std::chrono::seconds{30});
    service.triggerCheckNow();
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 1);
        CHECK(log[0].repoPath == repoBusy.lexically_normal());
    }

    // At +5 min (total 5m30s), repoFail is STILL backed off (10 min backoff for 1st failure)
    gitOps.clearFetches();
    clock.advance(std::chrono::minutes{5});
    service.triggerCheckNow();
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 1);
        CHECK(log[0].repoPath == repoBusy.lexically_normal());
    }

    // At +5 min more (total 10m30s >= 10m), repoFail is retried
    gitOps.clearFetches();
    clock.advance(std::chrono::minutes{5});
    service.triggerCheckNow();
    REQUIRE(service.waitForIdle());
    {
        const auto log = gitOps.snapshotFetches();
        REQUIRE(log.size() == 2);
        CHECK(log[1].repoPath == repoFail.lexically_normal());
    }
}

TEST_CASE("AutoFetchService fetches real remote commits without writing FETCH_HEAD",
          "[unit][autofetch][git]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const auto gitDiscovery = gf::infra::git::GitDiscovery::discover();
    const std::filesystem::path gitExe = gitDiscovery
                                             ? (gitDiscovery->directBinaryPath.empty()
                                                    ? gitDiscovery->discoveredInPath
                                                    : gitDiscovery->directBinaryPath)
                                             : "git";

    gf::infra::git::NativeGitCommandExecutor executor(gitExe);
    gf::infra::git::NativeRepositoryGitOps gitOps(executor);
    GitRemoteMergeService remoteService(gitOps);

    auto runGit = [&](const std::filesystem::path& cwd, std::vector<std::string> args)
    {
        const auto res = executor.execute(gf::git::bo::GitCommand{
            .args = std::move(args),
            .workingDirectory = cwd,
            .timeout = std::chrono::milliseconds{15'000},
        });
        REQUIRE(res.has_value());
        REQUIRE(res->exitCode == 0);
        return res->stdoutBytes;
    };

    const auto root = std::filesystem::path(tempDir.path().toStdString());
    const auto bareRepo = root / "remote.git";
    const auto cloneA = root / "clone_a";
    const auto cloneB = root / "clone_b";
    std::filesystem::create_directories(bareRepo);

    runGit(bareRepo, {"init", "--bare"});
    runGit(root, {"clone", bareRepo.string(), cloneA.string()});
    runGit(cloneA, {"config", "user.name", "Test User"});
    runGit(cloneA, {"config", "user.email", "test@example.com"});
    {
        std::ofstream(cloneA / "file.txt") << "v1\n";
    }
    runGit(cloneA, {"add", "file.txt"});
    runGit(cloneA, {"commit", "-m", "initial"});
    runGit(cloneA, {"push", "-u", "origin", "HEAD"});

    runGit(root, {"clone", bareRepo.string(), cloneB.string()});

    // Ensure cloneB has no FETCH_HEAD before background fetch
    const auto fetchHead = cloneB / ".git" / "FETCH_HEAD";
    std::error_code ec;
    std::filesystem::remove(fetchHead, ec);
    REQUIRE_FALSE(std::filesystem::exists(fetchHead));

    // Push a second commit from cloneA
    {
        std::ofstream(cloneA / "file.txt") << "v2\n";
    }
    runGit(cloneA, {"add", "file.txt"});
    runGit(cloneA, {"commit", "-m", "second"});
    runGit(cloneA, {"push"});
    const auto remoteHead = runGit(cloneA, {"rev-parse", "HEAD"});

    // Run AutoFetchService on cloneB
    BackgroundTaskRunner runner(2);
    FakeClock clock;
    AutoFetchService service(remoteService, runner, testOptions(clock));
    QSignalSpy fetchedSpy(&service, &AutoFetchService::repositoryAutoFetched);
    service.setActiveRepositoryProvider([&] { return std::optional<std::filesystem::path>{cloneB}; });

    service.applySettings(AutoFetchScope::ActiveRepository, 5);
    REQUIRE(service.waitForIdle());

    REQUIRE(fetchedSpy.count() == 1);
    CHECK(fetchedSpy.at(0).at(1).toBool() == true);

    // Remote-tracking ref was updated, and FETCH_HEAD was NOT written
    const auto fetchedRef = runGit(cloneB, {"rev-parse", "origin/HEAD"});
    CHECK(fetchedRef == remoteHead);
    CHECK_FALSE(std::filesystem::exists(fetchHead));
}
