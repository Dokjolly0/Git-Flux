#include <catch2/catch_test_macros.hpp>

#include "core/modules/git/bl/fs_event_classifier.hpp"
#include "core/modules/git/bl/fs_event_debouncer.hpp"
#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "core/modules/git/ports/fs_watcher_port.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>
#include <thread>
#include <atomic>

using namespace gf::git::bl;
using namespace gf::git::bo;
using namespace gf::git::ports;

TEST_CASE (
"FsEventClassifier classifies paths correctly"
,
"[watcher][classifier]"
)
 {
    std::filesystem::path repoRoot = "/workspaces/my-project";

    SECTION("Identifies Git metadata files") {
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "HEAD") == FsChangeClassification::GitHeadChanged);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/refs/heads/main") == FsChangeClassification::GitRefsChanged);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/refs/tags/v1.0.0") == FsChangeClassification::GitRefsChanged);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/packed-refs") == FsChangeClassification::GitRefsChanged);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/FETCH_HEAD") == FsChangeClassification::GitRefsChanged);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "index") == FsChangeClassification::GitIndexChanged);

        // Operation states
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "MERGE_HEAD") == FsChangeClassification::GitOperationState);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/rebase-merge/head-name") == FsChangeClassification::GitOperationState);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "CHERRY_PICK_HEAD") == FsChangeClassification::GitOperationState);
    }

    SECTION("Filters out noisy, lock and temporary files as Ignored") {
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/objects/1a/2b3c4d") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/logs/HEAD") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/hooks/pre-commit") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "COMMIT_EDITMSG") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "index.lock") == FsChangeClassification::Ignored);

        // Temporary / Editor backup files
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "src" / "main.cpp~") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "src" / ".main.cpp.swp") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "test.tmp") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".DS_Store") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "Thumbs.db") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "4913") == FsChangeClassification::Ignored);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git/objects/pack/pack-123.pack") == FsChangeClassification::Ignored);
    }

    SECTION("Classifies user source code files as WorkingTreeModified") {
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "src" / "main.cpp") == FsChangeClassification::WorkingTreeModified);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "CMakeLists.txt") == FsChangeClassification::WorkingTreeModified);
        CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "docs" / "readme.md") == FsChangeClassification::WorkingTreeModified);
    }

    SECTION("Supports relative paths directly") {
        CHECK(FsEventClassifier::classify(repoRoot, ".git/HEAD") == FsChangeClassification::GitHeadChanged);
        CHECK(FsEventClassifier::classify(repoRoot, "src/main.cpp") == FsChangeClassification::WorkingTreeModified);
        CHECK(FsEventClassifier::classify(repoRoot, ".git/objects/abc") == FsChangeClassification::Ignored);
    }
}

TEST_CASE (
"FsEventDebouncer aggregates rapid events deterministically"
,
"[watcher][debouncer]"
)
 {
    using namespace std::chrono_literals;

    FsEventDebouncer debouncer(200ms, 1000ms);
    std::filesystem::path repoA = "/repos/projectA";
    std::filesystem::path repoB = "/repos/projectB";

    auto t0 = std::chrono::steady_clock::time_point{};

    SECTION("Debounces events within quiet period") {
        CHECK_FALSE(debouncer.hasPending());

        // Event 1 at t=0ms
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / "file1.cpp"},
            FsChangeClassification::WorkingTreeModified,
            t0
        );

        CHECK(debouncer.hasPending());

        // At t=100ms (< 200ms quiet period) -> not ready
        auto ready1 = debouncer.flushReadyBatches(t0 + 100ms);
        CHECK(ready1.empty());
        CHECK(debouncer.hasPending());

        // Event 2 at t=120ms resets quiet timer
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / "file2.cpp"},
            FsChangeClassification::WorkingTreeModified,
            t0 + 120ms
        );

        // At t=250ms (only 130ms since event 2) -> still not ready
        auto ready2 = debouncer.flushReadyBatches(t0 + 250ms);
        CHECK(ready2.empty());

        // At t=330ms (210ms since event 2 >= 200ms) -> ready!
        auto ready3 = debouncer.flushReadyBatches(t0 + 330ms);
        REQUIRE(ready3.size() == 1);
        CHECK(ready3[0].repositoryPath == repoA);
        CHECK(ready3[0].workingTreeChanged);
        CHECK_FALSE(ready3[0].headChanged);
        CHECK(ready3[0].affectedPaths.size() == 2);
        CHECK(ready3[0].requiresWorkingTreeRefresh());

        CHECK_FALSE(debouncer.hasPending());
    }

    SECTION("Max window enforces flush despite continuous events") {
        // Events every 50ms for 1100ms
        for (int i = 0; i <= 22; ++i) {
            debouncer.pushEvent(
                FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / ("file" + std::to_string(i) + ".txt")},
                FsChangeClassification::WorkingTreeModified,
                t0 + std::chrono::milliseconds(i * 50)
            );
        }

        // At t=950ms (quiet period never reached, maxWindow 1000ms not reached yet)
        auto readyPre = debouncer.flushReadyBatches(t0 + 950ms);
        CHECK(readyPre.empty());

        // At t=1050ms (maxWindow exceeded!)
        auto readyPost = debouncer.flushReadyBatches(t0 + 1050ms);
        REQUIRE(readyPost.size() == 1);
        CHECK(readyPost[0].workingTreeChanged);
        CHECK(readyPost[0].affectedPaths.size() >= 20);
    }

    SECTION("Combines multiple Git change classifications into one batch") {
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / ".git/HEAD"},
            FsChangeClassification::GitHeadChanged,
            t0
        );
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / ".git/index"},
            FsChangeClassification::GitIndexChanged,
            t0 + 10ms
        );
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / "src/app.cpp"},
            FsChangeClassification::WorkingTreeModified,
            t0 + 20ms
        );

        auto batches = debouncer.flushReadyBatches(t0 + 300ms);
        REQUIRE(batches.size() == 1);
        CHECK(batches[0].headChanged);
        CHECK(batches[0].indexChanged);
        CHECK(batches[0].workingTreeChanged);
        CHECK(batches[0].requiresBranchRefresh());
        CHECK(batches[0].requiresWorkingTreeRefresh());
    }

    SECTION("Keeps separate batches for multiple repositories") {
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoA, .changedPath = repoA / "a.txt"},
            FsChangeClassification::WorkingTreeModified,
            t0
        );
        debouncer.pushEvent(
            FsRawEvent{.repositoryPath = repoB, .changedPath = repoB / "b.txt"},
            FsChangeClassification::WorkingTreeModified,
            t0 + 10ms
        );

        auto batches = debouncer.flushAll();
        CHECK(batches.size() == 2);
        CHECK_FALSE(debouncer.hasPending());
    }
}

namespace
{
    class MockFsWatcherPort final : public IFsWatcherPort
    {
    public:
        std::vector<std::filesystem::path> watchedRepos;
        FsRawEventCallback callback;

        std::expected<void, FsWatcherError> watchRepository(const std::filesystem::path& repoPath) override
        {
            watchedRepos.push_back(repoPath);
            return {};
        }

        std::expected<void, FsWatcherError> unwatchRepository(const std::filesystem::path& repoPath) override
        {
            std::erase(watchedRepos, repoPath);
            return {};
        }

        [[nodiscard]] bool isWatching(const std::filesystem::path& repoPath) const override
        {
            return std::ranges::find(watchedRepos, repoPath) != watchedRepos.end();
        }

        void setEventCallback(FsRawEventCallback cb) override
        {
            callback = std::move(cb);
        }
    };
} // namespace

TEST_CASE (
"GitRepositoryWatcherService orchestrates port, debouncer and notifications"
,
"[watcher][service]"
)
 {
    using namespace std::chrono_literals;

    MockFsWatcherPort mockPort;
    GitRepositoryWatcherService service(mockPort, 100ms, 500ms);

    std::filesystem::path repo = "/repos/service-test";

    // Watch repo
    auto resWatch = service.startWatching(repo);
    REQUIRE(resWatch.has_value());
    CHECK(service.isWatching(repo));
    CHECK(mockPort.isWatching(repo));

    std::vector<FsDebouncedBatch> receivedBatches;
    service.setBatchCallback([&](const FsDebouncedBatch& batch) {
        receivedBatches.push_back(batch);
    });

    // Simulate raw event emitted from watcher port
    mockPort.callback(FsRawEvent{
        .repositoryPath = repo,
        .changedPath = repo / ".git" / "HEAD",
        .changeType = FsChangeType::Modified
    });

    // Ignored event should not enter debouncer
    mockPort.callback(FsRawEvent{
        .repositoryPath = repo,
        .changedPath = repo / ".git/objects/ff/1234",
        .changeType = FsChangeType::Created
    });

    CHECK(service.debouncer().hasPending());

    // Flush immediately
    service.flushAll();
    REQUIRE(receivedBatches.size() == 1);
    CHECK(receivedBatches[0].headChanged);
    CHECK(receivedBatches[0].requiresBranchRefresh());
    CHECK_FALSE(receivedBatches[0].workingTreeChanged);

    // Unwatch repo
    auto resUnwatch = service.stopWatching(repo);
    REQUIRE(resUnwatch.has_value());
    CHECK_FALSE(service.isWatching(repo));
}

TEST_CASE("FsEventClassifier: lock files, names starting with '..', non-ASCII names", "[unit][watcher][utf8]")
{
    using gf::git::bl::FsEventClassifier;
    using gf::git::bo::FsChangeClassification;
    const std::filesystem::path repoRoot = std::filesystem::temp_directory_path() / "gf_classifier_repo";

    // Lock files of package managers are working-tree changes; git's own locks are transient
    CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "Cargo.lock") == FsChangeClassification::WorkingTreeModified);
    CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "web" / "yarn.lock") ==
          FsChangeClassification::WorkingTreeModified);
    CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "index.lock") == FsChangeClassification::Ignored);
    CHECK(FsEventClassifier::classify(repoRoot, repoRoot / ".git" / "refs" / "heads" / "main.lock") ==
          FsChangeClassification::Ignored);

    // "..notes.md" is a file of the repository, not a path outside it
    CHECK(FsEventClassifier::classify(repoRoot, repoRoot / "..notes.md") == FsChangeClassification::WorkingTreeModified);

    // Names outside the ANSI code page (CJK, emoji) must not throw out of these noexcept functions
    const auto cjk = repoRoot / gf::core::utf8ToPath("\xE6\x96\x87\xE6\xA1\xA3 \xF0\x9F\x93\x84.md"); // "文档 📄.md"
    CHECK(FsEventClassifier::classify(repoRoot, cjk) == FsChangeClassification::WorkingTreeModified);
}

TEST_CASE("getEnvVar returns UTF-8 values", "[unit][utf8]")
{
#ifdef _WIN32
    REQUIRE(_wputenv_s(L"GF_TEST_UTF8_ENV", L"C:\\Users\\Jos\u00e9 \u6587") == 0);
    const auto value = gf::core::getEnvVar("GF_TEST_UTF8_ENV");
    REQUIRE(value.has_value());
    CHECK(*value == "C:\\Users\\Jos\xC3\xA9 \xE6\x96\x87");
    (void)_wputenv_s(L"GF_TEST_UTF8_ENV", L"");
#endif
    CHECK_FALSE(gf::core::getEnvVar("GF_TEST_SURELY_NOT_SET_VARIABLE").has_value());
}

TEST_CASE("GitRepositoryWatcherService unregisters and waits for callbacks in flight", "[watcher][service][lifetime]")
{
    using namespace std::chrono_literals;
    MockFsWatcherPort mockPort;
    {
        GitRepositoryWatcherService service(mockPort, 10ms, 50ms);
        REQUIRE(static_cast<bool>(mockPort.callback));
    }
    // Destroyed: the port no longer holds a callback into it
    CHECK_FALSE(static_cast<bool>(mockPort.callback));

    // setBatchCallback(nullptr) returns only after a batch callback in flight has finished
    GitRepositoryWatcherService service(mockPort, 1ms, 5ms);
    const std::filesystem::path repo = "/repos/lifetime";
    std::atomic<bool> inCallback{false};
    std::atomic<bool> callbackDone{false};
    service.setBatchCallback([&](const FsDebouncedBatch&)
    {
        inCallback = true;
        std::this_thread::sleep_for(200ms);
        callbackDone = true;
    });
    mockPort.callback(FsRawEvent{.repositoryPath = repo, .changedPath = repo / "a.txt",
                                 .changeType = FsChangeType::Modified});
    std::thread flusher([&] { service.flushAll(); });
    while (!inCallback) std::this_thread::yield();
    service.setBatchCallback(nullptr);
    CHECK(callbackDone);
    flusher.join();

    // Re-entrant setBatchCallback(nullptr) from inside the callback itself must not deadlock
    int reentrantCalls = 0;
    service.setBatchCallback([&](const FsDebouncedBatch&)
    {
        ++reentrantCalls;
        service.setBatchCallback(nullptr);
    });
    mockPort.callback(FsRawEvent{.repositoryPath = repo, .changedPath = repo / "b.txt",
                                 .changeType = FsChangeType::Modified});
    service.flushAll();
    CHECK(reentrantCalls == 1);

    // Concurrent startAutoFlush()/stopAutoFlush() across threads must never deadlock (per-worker stop_token)
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
    {
        threads.emplace_back([&service]()
        {
            for (int i = 0; i < 15; ++i)
            {
                service.startAutoFlush(5ms);
                std::this_thread::yield();
                service.stopAutoFlush();
            }
        });
    }
    for (auto& th : threads) th.join();
    service.stopAutoFlush();
    CHECK_FALSE(service.isAutoFlushRunning());

    // Re-entrant stopAutoFlush() from inside the batch callback running on the auto-flush thread must not self-join
    std::atomic<bool> reentrantStopDone{false};
    service.setBatchCallback([&](const FsDebouncedBatch&)
    {
        service.stopAutoFlush();
        reentrantStopDone.store(true);
    });
    service.startAutoFlush(5ms);
    mockPort.callback(FsRawEvent{.repositoryPath = repo, .changedPath = repo / "c.txt",
                                 .changeType = FsChangeType::Modified});
    for (int i = 0; i < 100 && !reentrantStopDone.load(); ++i)
    {
        std::this_thread::sleep_for(5ms);
    }
    CHECK(reentrantStopDone.load());
    CHECK_FALSE(service.isAutoFlushRunning());
    service.setBatchCallback(nullptr);
}
