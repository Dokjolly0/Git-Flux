#include <catch2/catch_test_macros.hpp>

#include "core/modules/tasks/bl/background_task_runner.hpp"

#include <atomic>
#include <chrono>
#include <latch>
#include <string>
#include <thread>
#include <vector>

using namespace gf::tasks::bo;
using namespace gf::tasks::bl;
using namespace gf::tasks::ports;

TEST_CASE (
"BackgroundTaskRunner basic lifecycle and task execution"
,
"[tasks][runner]"
)
 {
    BackgroundTaskRunner runner(2);

    SECTION("Executes successful task and reports completion") {
        std::atomic executed{false};
        std::latch done(1);
        TaskReport finalReport;

        std::string taskId = runner.postTask(
            "Test Success Task",
            [&](ITaskProgressSink& /*sink*/) -> std::expected<void, std::string> {
                executed.store(true);
                return {};
            },
            TaskPriority::Normal,
            nullptr,
            [&](const TaskReport& report) {
                finalReport = report;
                done.count_down();
            }
        );

        REQUIRE_FALSE(taskId.empty());
        done.wait();

        CHECK(executed.load());
        CHECK(finalReport.taskId == taskId);
        CHECK(finalReport.taskName == "Test Success Task");
        CHECK(finalReport.isSuccess());
        CHECK_FALSE(finalReport.isFailed());
        CHECK_FALSE(finalReport.isCancelled());
    }

    SECTION("Executes failing task and captures error message") {
        std::latch done(1);
        TaskReport finalReport;

        std::string taskId = runner.postTask(
            "Failing Task",
            [](ITaskProgressSink& /*sink*/) -> std::expected<void, std::string> {
                return std::unexpected("Disk IO failure simulation");
            },
            TaskPriority::Normal,
            nullptr,
            [&](const TaskReport& report) {
                finalReport = report;
                done.count_down();
            }
        );

        done.wait();

        CHECK(finalReport.isFailed());
        CHECK(finalReport.errorMessage == "Disk IO failure simulation");
    }

    SECTION("Streams progress updates through ITaskProgressSink") {
        std::vector<int> progressValues;
        std::vector<std::string> progressMessages;
        std::latch done(1);

        std::string taskId = runner.postTask(
            "Progress Task",
            [](ITaskProgressSink& sink) -> std::expected<void, std::string> {
                sink.reportProgress(20, "Step 1");
                sink.reportProgress(60, "Step 2");
                sink.reportProgress(100, "Done");
                return {};
            },
            TaskPriority::Normal,
            [&](const TaskProgress& p) {
                if (p.percentage.has_value()) {
                    progressValues.push_back(*p.percentage);
                }
                progressMessages.push_back(p.message);
            },
            [&](const TaskReport& /*report*/) {
                done.count_down();
            }
        );

        done.wait();

        REQUIRE(progressValues.size() == 3);
        CHECK(progressValues[0] == 20);
        CHECK(progressValues[1] == 60);
        CHECK(progressValues[2] == 100);

        REQUIRE(progressMessages.size() == 3);
        CHECK(progressMessages[0] == "Step 1");
        CHECK(progressMessages[2] == "Done");
    }
}

TEST_CASE (
"BackgroundTaskRunner cancellation and priorities"
,
"[tasks][cancellation]"
)
 {
    using namespace std::chrono_literals;

    BackgroundTaskRunner runner(2);

    SECTION("Cancels running task via stop_token") {
        std::atomic started{false};
        std::atomic cancelledObserved{false};
        std::latch done(1);
        TaskReport finalReport;

        std::string taskId = runner.postTask(
            "Long running task",
            [&](const ITaskProgressSink& sink) -> std::expected<void, std::string> {
                started.store(true);
                while (!sink.isCancelled()) {
                    std::this_thread::sleep_for(5ms);
                }
                cancelledObserved.store(true);
                return {};
            },
            TaskPriority::Normal,
            nullptr,
            [&](const TaskReport& report) {
                finalReport = report;
                done.count_down();
            }
        );

        while (!started.load()) {
            std::this_thread::sleep_for(1ms);
        }

        bool cancelled = runner.cancelTask(taskId);
        CHECK(cancelled);

        done.wait();

        CHECK(cancelledObserved.load());
        CHECK(finalReport.isCancelled());
    }

    SECTION("Cancels queued task before it starts") {
        // Saturate the runner with 2 long tasks
        std::atomic blockWorkers{true};
        std::latch allDone(3);
        runner.postTask("Blocker 1", [&](ITaskProgressSink&) -> std::expected<void, std::string> {
            while (blockWorkers.load()) std::this_thread::sleep_for(5ms);
            return {};
        }, TaskPriority::Normal, nullptr, [&](const TaskReport&) { allDone.count_down(); });
        runner.postTask("Blocker 2", [&](ITaskProgressSink&) -> std::expected<void, std::string> {
            while (blockWorkers.load()) std::this_thread::sleep_for(5ms);
            return {};
        }, TaskPriority::Normal, nullptr, [&](const TaskReport&) { allDone.count_down(); });

        // Post queued task
        std::atomic queuedExecuted{false};
        TaskReport queuedReport;
        std::string queuedId = runner.postTask(
            "Queued Task",
            [&](ITaskProgressSink&) -> std::expected<void, std::string> {
                queuedExecuted.store(true);
                return {};
            },
            TaskPriority::Normal,
            nullptr,
            [&](const TaskReport& r) {
                queuedReport = r;
                allDone.count_down();
            }
        );

        // Cancel while in queue
        bool cancelReq = runner.cancelTask(queuedId);
        CHECK(cancelReq);

        // Release workers
        blockWorkers.store(false);
        allDone.wait();

        CHECK_FALSE(queuedExecuted.load());
        CHECK(queuedReport.isCancelled());
    }

    SECTION("Stress test with 50 concurrent fast tasks") {
        std::atomic completedCount{0};
        std::latch allDone(50);

        for (int i = 0; i < 50; ++i) {
            runner.postTask(
                "Fast task " + std::to_string(i),
                [&](ITaskProgressSink&) -> std::expected<void, std::string> {
                    completedCount.fetch_add(1);
                    return {};
                },
                TaskPriority::Normal,
                nullptr,
                [&](const TaskReport&) {
                    allDone.count_down();
                }
            );
        }

        allDone.wait();
        CHECK(completedCount.load() == 50);
        CHECK(runner.queuedCount() == 0);
    }
}

TEST_CASE("BackgroundTaskRunner survives throwing tasks and drains its queue on shutdown", "[unit][tasks][lifetime]")
{
    using namespace std::chrono_literals;
    std::atomic<int> failed{0};
    std::atomic<int> cancelled{0};
    std::atomic<int> ran{0};
    {
        BackgroundTaskRunner runner(1);
        // A task that throws is a failure, and the worker keeps going
        runner.postTask("throws", [](ITaskProgressSink&) -> std::expected<void, std::string>
        {
            throw std::runtime_error("boom");
        }, TaskPriority::Normal, {}, [&](const TaskReport& r)
        {
            if (r.state == TaskState::Failed && r.errorMessage.find("boom") != std::string::npos) ++failed;
        });

        // One slow task occupies the single worker; the ones queued behind it are cancelled at shutdown
        std::latch started(1);
        runner.postTask("slow", [&](ITaskProgressSink&) -> std::expected<void, std::string>
        {
            started.count_down();
            std::this_thread::sleep_for(100ms);
            return {};
        }, TaskPriority::Normal, {}, {});
        started.wait();
        for (int i = 0; i < 5; ++i)
        {
            runner.postTask("queued", [&](ITaskProgressSink&) -> std::expected<void, std::string>
            {
                ++ran;
                return {};
            }, TaskPriority::Normal, {}, [&](const TaskReport& r)
            {
                if (r.state == TaskState::Cancelled) ++cancelled;
            });
        }
    } // destructor: shutdown while the queued tasks wait
    CHECK(failed == 1);
    CHECK(cancelled == 5); // every queued task got its completion
    CHECK(ran == 0);       // ...without running
}
