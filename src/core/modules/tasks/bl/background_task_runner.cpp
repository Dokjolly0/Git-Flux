#include "core/modules/tasks/bl/background_task_runner.hpp"

#include <chrono>
#include <optional>
#include <ranges>

namespace gf::tasks::bl
{
    namespace
    {
        class TaskProgressSinkImpl final : public ports::ITaskProgressSink
        {
        public:
            TaskProgressSinkImpl(std::stop_token token, ProgressCallback callback)
                : m_token(std::move(token))
                  , m_callback(std::move(callback))
            {
            }

            void reportProgress(const int percentage, const std::string& message) override
            {
                if (m_callback)
                {
                    m_callback(bo::TaskProgress{
                        .percentage = percentage,
                        .message = message
                    });
                }
            }

            [[nodiscard]] bool isCancelled() const noexcept override
            {
                return m_token.stop_requested();
            }

        private:
            std::stop_token m_token;
            ProgressCallback m_callback;
        };
    } // namespace

    BackgroundTaskRunner::BackgroundTaskRunner(std::size_t threadCount)
    {
        if (threadCount == 0)
        {
            threadCount = 1;
        }

        m_workers.reserve(threadCount);
        for (std::size_t i = 0; i < threadCount; ++i)
        {
            m_workers.emplace_back(&BackgroundTaskRunner::workerThreadLoop, this);
        }
    }

    BackgroundTaskRunner::~BackgroundTaskRunner()
    {
        shutdown();
    }

    std::string BackgroundTaskRunner::postTask(std::string name,
                                               TaskExecutable executable,
                                               const bo::TaskPriority priority,
                                               ProgressCallback onProgress,
                                               CompletionCallback onCompleted)
    {
        if (!executable)
        {
            return {};
        }

        const uint64_t seq = m_nextSeq.fetch_add(1);
        std::string taskId = "task-" + std::to_string(seq);

        {
            TaskItem item{
                .taskId = taskId,
                .name = std::move(name),
                .priority = priority,
                .sequenceNumber = seq,
                .executable = std::move(executable),
                .onProgress = std::move(onProgress),
                .onCompleted = std::move(onCompleted),
                .stopSource = std::stop_source{}
            };

            std::lock_guard lock(m_mutex);
            // Checked under the lock that shutdown() takes: no task slips in after the workers are gone
            if (m_shutdown.load())
            {
                return {};
            }
            m_runningStopSources.emplace(taskId, item.stopSource);
            m_taskQueue.push(std::move(item));
        }

        m_cv.notify_one();
        return taskId;
    }

    bool BackgroundTaskRunner::cancelTask(const std::string& taskId)
    {
        std::lock_guard lock(m_mutex);
        if (const auto it = m_runningStopSources.find(taskId); it != m_runningStopSources.end())
        {
            return it->second.request_stop();
        }
        return false;
    }

    void BackgroundTaskRunner::cancelAll()
    {
        std::lock_guard lock(m_mutex);
        for (auto& source : m_runningStopSources | std::views::values)
        {
            source.request_stop();
        }
    }

    std::size_t BackgroundTaskRunner::queuedCount() const noexcept
    {
        std::lock_guard lock(m_mutex);
        return m_taskQueue.size();
    }

    void BackgroundTaskRunner::shutdown()
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_shutdown.exchange(true))
            {
                return;
            }
            // Cancel every queued/running task while still holding m_mutex so no worker can pop and start
            // a queued task in the window between setting m_shutdown and requesting stop.
            for (auto& source : m_runningStopSources | std::views::values)
            {
                source.request_stop();
            }
        }

        // Queued tasks are cancelled, not dropped: the workers drain the queue and every task gets its
        // completion callback (state Cancelled) without running
        m_cv.notify_all();

        for (auto& worker : m_workers)
        {
            if (worker.joinable())
            {
                worker.request_stop();
                worker.join();
            }
        }
        m_workers.clear();

        std::lock_guard lock(m_mutex);
        while (!m_taskQueue.empty())
        {
            m_taskQueue.pop();
        }
        m_runningStopSources.clear();
    }

    void BackgroundTaskRunner::workerThreadLoop()
    {
        while (true)
        {
            std::optional<TaskItem> item;
            {
                std::unique_lock lock(m_mutex);
                m_cv.wait(lock, [this]
                {
                    return m_shutdown.load() || !m_taskQueue.empty();
                });

                if (m_shutdown.load() && m_taskQueue.empty())
                {
                    break;
                }

                if (m_taskQueue.empty())
                {
                    continue;
                }

                item.emplace(std::move(const_cast<TaskItem&>(m_taskQueue.top())));
                m_taskQueue.pop();
            }

            const auto startTime = std::chrono::steady_clock::now();
            bo::TaskReport report{
                .taskId = item->taskId,
                .taskName = item->name,
                .state = bo::TaskState::Running,
                .errorMessage = {},
                .durationMs = std::chrono::milliseconds(0)
            };

            if (item->stopSource.stop_requested())
            {
                report.state = bo::TaskState::Cancelled;
            }
            else
            {
                TaskProgressSinkImpl sink(item->stopSource.get_token(), std::move(item->onProgress));
                // A throwing task must not terminate the app from this thread: it becomes a failure
                std::expected<void, std::string> execResult;
                try
                {
                    execResult = item->executable(sink);
                }
                catch (const std::exception& e)
                {
                    execResult = std::unexpected(std::string("Task failed: ") + e.what());
                }
                catch (...)
                {
                    execResult = std::unexpected(std::string("Task failed with an unknown error"));
                }

                const auto endTime = std::chrono::steady_clock::now();
                report.durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime);

                if (item->stopSource.stop_requested() || sink.isCancelled())
                {
                    report.state = bo::TaskState::Cancelled;
                }
                else if (!execResult.has_value())
                {
                    report.state = bo::TaskState::Failed;
                    report.errorMessage = execResult.error();
                }
                else
                {
                    report.state = bo::TaskState::Completed;
                }
            }

            if (const CompletionCallback onCompletedCopy = std::move(item->onCompleted); onCompletedCopy)
            {
                try
                {
                    onCompletedCopy(report);
                }
                catch (...)
                {
                    // the callback's problem: the worker keeps serving the queue
                }
            }

            {
                std::lock_guard lock(m_mutex);
                m_runningStopSources.erase(item->taskId);
            }
        }
    }
} // namespace gf::tasks::bl
