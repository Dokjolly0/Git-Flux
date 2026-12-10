#include <catch2/catch_test_macros.hpp>

#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "infrastructure/watcher/native_polling_fs_watcher.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
// std::system() runs through cmd.exe on Windows, where /dev/null does not exist.
#ifdef _WIN32
static constexpr auto kQuietRedirect = " > NUL 2>&1";
#else
static constexpr auto kQuietRedirect = " > /dev/null 2>&1";
#endif

using namespace gf::git::bl;
using namespace gf::git::bo;
using namespace gf::infra::watcher;

namespace
{
    struct IntegrationTestRepo
    {
        std::filesystem::path path;

        IntegrationTestRepo()
        {
            path = std::filesystem::temp_directory_path() / ("gf_fs_watcher_test_" + std::to_string(
                std::chrono::system_clock::now().time_since_epoch().count()));
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);

            // Initialize git repo
            std::string initCmd = "git -C \"" + path.string() + "\" init -b main" + kQuietRedirect;
            [[maybe_unused]] int r1 = std::system(initCmd.c_str());

            std::string configUser = "git -C \"" + path.string() + R"(" config user.name "Watcher Tester")";
            [[maybe_unused]] int r2 = std::system(configUser.c_str());
            std::string configEmail = "git -C \"" + path.string() + R"(" config user.email "watcher@test.com")";
            [[maybe_unused]] int r3 = std::system(configEmail.c_str());

            // Initial commit
            std::ofstream ofs(path / "initial.txt");
            ofs << "Initial commit\n";
            ofs.close();

            std::string addCmd = "git -C \"" + path.string() + "\" add initial.txt" + kQuietRedirect;
            [[maybe_unused]] int r4 = std::system(addCmd.c_str());
            std::string commitCmd = "git -C \"" + path.string() + R"(" commit -m "Initial")" + kQuietRedirect;
            [[maybe_unused]] int r5 = std::system(commitCmd.c_str());
        }

        ~IntegrationTestRepo()
        {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    };
} // namespace

TEST_CASE (
"NativePollingFsWatcher and GitRepositoryWatcherService on real Git repo"
,
"[watcher][integration]"
)
 {
    using namespace std::chrono_literals;

    IntegrationTestRepo repo;
    NativePollingFsWatcher watcher(50ms);
    GitRepositoryWatcherService watcherService(watcher, 50ms, 200ms);

    std::vector<FsDebouncedBatch> batches;
    std::atomic<int> batchCount{0}; // readable while the auto-flush thread appends to batches
    watcherService.setBatchCallback([&](const FsDebouncedBatch& b) {
        batches.push_back(b);
        batchCount.fetch_add(1, std::memory_order_release);
    });

    auto watchRes = watcherService.startWatching(repo.path);
    REQUIRE(watchRes.has_value());
    CHECK(watcherService.isWatching(repo.path));

    SECTION("Detects working tree file modification") {
        // Sleep a short moment to ensure distinct mtime
        std::this_thread::sleep_for(20ms);

        // Modify a file in working tree
        {
            std::ofstream ofs(repo.path / "code.cpp", std::ios::app);
            ofs << "// New code\n";
            ofs.close();
        }

        // Trigger polling
        watcher.pollOnce();
        watcherService.flushAll();

        REQUIRE_FALSE(batches.empty());
        CHECK(batches.back().workingTreeChanged);
        CHECK(batches.back().requiresWorkingTreeRefresh());
    }

    SECTION("Detects HEAD and branch change from external git branch switch") {
        std::this_thread::sleep_for(20ms);

        // Create and switch branch via CLI
        std::string switchCmd = "git -C \"" + repo.path.string() + "\" switch -c feature/reactive" + kQuietRedirect;
        int res = std::system(switchCmd.c_str());
        REQUIRE(res == 0);

        watcher.pollOnce();
        watcherService.flushAll();

        REQUIRE_FALSE(batches.empty());
        CHECK(batches.back().headChanged);
        CHECK(batches.back().requiresBranchRefresh());
    }

    SECTION("Detects index changes from external git add") {
        std::this_thread::sleep_for(20ms);

        // Create new file and stage it
        {
            std::ofstream ofs(repo.path / "staged.txt");
            ofs << "hello\n";
            ofs.close();
        }
        std::string addCmd = "git -C \"" + repo.path.string() + "\" add staged.txt" + kQuietRedirect;
        int res = std::system(addCmd.c_str());
        REQUIRE(res == 0);

        watcher.pollOnce();
        watcherService.flushAll();

        REQUIRE_FALSE(batches.empty());
        CHECK(batches.back().indexChanged);
        CHECK(batches.back().requiresWorkingTreeRefresh());
    }

    SECTION("Background worker thread runs continuously without race conditions") {
        watcher.start();
        watcherService.startAutoFlush(20ms);

        CHECK(watcher.isRunning());
        CHECK(watcherService.isAutoFlushRunning());

        // External file write
        {
            std::ofstream ofs(repo.path / "threaded_test.txt");
            ofs << "async test\n";
            ofs.close();
        }

        // Wait for the worker to pick it up (poll 50 ms + debounce): a fixed 150 ms was too short on slow
        // CI runners (macOS), so wait for the first batch with a generous deadline instead.
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (batchCount.load(std::memory_order_acquire) == 0 && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(10ms);
        }

        watcherService.stopAutoFlush();
        watcher.stop();

        CHECK_FALSE(watcher.isRunning());
        CHECK_FALSE(watcherService.isAutoFlushRunning());

        CHECK_FALSE(batches.empty());
    }
}

TEST_CASE("NativePollingFsWatcher sees a deleted branch", "[watcher][integration]")
{
    using namespace std::chrono_literals;
    IntegrationTestRepo repo;
    const std::string git = "git -C \"" + repo.path.string() + "\" ";
    REQUIRE(std::system((git + "branch feature/gone" + kQuietRedirect).c_str()) == 0);

    NativePollingFsWatcher watcher(50ms);
    std::vector<FsRawEvent> events;
    watcher.setEventCallback([&](const FsRawEvent& e) { events.push_back(e); });
    REQUIRE(watcher.watchRepository(repo.path).has_value());
    watcher.pollOnce(); // baseline
    events.clear();

    std::this_thread::sleep_for(20ms);
    // A loose ref removed: no file in refs/ gets newer, only its folder does
    REQUIRE(std::system((git + "branch -D feature/gone" + kQuietRedirect).c_str()) == 0);
    watcher.pollOnce();

    const bool refsEvent = std::ranges::any_of(events, [](const FsRawEvent& e)
    {
        return e.changedPath.filename() == "refs";
    });
    CHECK(refsEvent);
    watcher.setEventCallback(nullptr);
}

TEST_CASE("NativePollingFsWatcher handles concurrent start/stop and re-entrant callback removal", "[watcher][integration][lifetime]")
{
    using namespace std::chrono_literals;
    IntegrationTestRepo repo;
    NativePollingFsWatcher watcher(10ms);
    REQUIRE(watcher.watchRepository(repo.path).has_value());

    // Re-entrant setEventCallback(nullptr) from inside the callback itself must not deadlock
    watcher.pollOnce(); // baseline
    int calls = 0;
    watcher.setEventCallback([&](const FsRawEvent&)
    {
        ++calls;
        watcher.setEventCallback(nullptr);
    });
    std::this_thread::sleep_for(20ms);
    {
        std::ofstream ofs(repo.path / "reentrant.txt");
        ofs << "hello\n";
    }
    watcher.pollOnce();
    CHECK(calls == 1);

    // Concurrent start()/stop() across threads must not race on m_workerThread
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
    {
        threads.emplace_back([&watcher]()
        {
            for (int i = 0; i < 15; ++i)
            {
                watcher.start();
                std::this_thread::yield();
                watcher.stop();
            }
        });
    }
    for (auto& th : threads) th.join();
    watcher.stop();
    CHECK_FALSE(watcher.isRunning());

    // Re-entrant stop() called from inside the callback on the worker thread must not self-join/throw
    std::atomic<bool> stoppedFromWorker{false};
    watcher.setEventCallback([&](const FsRawEvent&)
    {
        watcher.stop();
        stoppedFromWorker.store(true);
    });
    watcher.start();
    std::this_thread::sleep_for(25ms);
    {
        std::ofstream ofs(repo.path / "reentrant_stop.txt");
        ofs << "trigger\n";
    }
    for (int i = 0; i < 100 && !stoppedFromWorker.load(); ++i)
    {
        std::this_thread::sleep_for(10ms);
    }
    CHECK(stoppedFromWorker.load());
    CHECK_FALSE(watcher.isRunning());
    watcher.setEventCallback(nullptr);
}
