#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "core/modules/git/bl/fs_event_classifier.hpp"

#include <algorithm>
#include <ranges>

namespace gf::git::bl
{
    GitRepositoryWatcherService::GitRepositoryWatcherService(ports::IFsWatcherPort& watcherPort,
                                                             const FsEventDebouncer::Milliseconds quietPeriod,
                                                             const FsEventDebouncer::Milliseconds maxWindow)
        : m_watcherPort(watcherPort)
          , m_debouncer(quietPeriod, maxWindow)
    {
        m_watcherPort.setEventCallback([this](const bo::FsRawEvent& event)
        {
            onRawEvent(event);
        });
    }

    GitRepositoryWatcherService::~GitRepositoryWatcherService()
    {
        // The port outlives this service: stop its events first (waits for a call in flight)
        m_watcherPort.setEventCallback(nullptr);
        stopAutoFlush();
    }

    std::expected<void, ports::FsWatcherError>
    GitRepositoryWatcherService::startWatching(const std::filesystem::path& repoPath) const
    {
        return m_watcherPort.watchRepository(repoPath);
    }

    std::expected<void, ports::FsWatcherError>
    GitRepositoryWatcherService::stopWatching(const std::filesystem::path& repoPath) const
    {
        return m_watcherPort.unwatchRepository(repoPath);
    }

    bool GitRepositoryWatcherService::isWatching(const std::filesystem::path& repoPath) const
    {
        return m_watcherPort.isWatching(repoPath);
    }

    void GitRepositoryWatcherService::setBatchCallback(DebouncedBatchCallback callback)
    {
        std::unique_lock lock(m_callbackMutex);
        m_batchCallback = std::move(callback);
        const auto self = std::this_thread::get_id();
        m_callbackIdleCv.wait(lock, [this, self]
        {
            return std::ranges::all_of(m_activeCallbackThreads, [self](const std::thread::id id) { return id == self; });
        });
    }

    void GitRepositoryWatcherService::onRawEvent(const bo::FsRawEvent& event)
    {
        const auto classification = FsEventClassifier::classify(event.repositoryPath, event.changedPath);
        if (classification == bo::FsChangeClassification::Ignored)
        {
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        m_debouncer.pushEvent(event, classification, now);
    }

    void GitRepositoryWatcherService::flushPending()
    {
        const auto now = std::chrono::steady_clock::now();
        const auto batches = m_debouncer.flushReadyBatches(now);

        if (batches.empty())
        {
            return;
        }

        // Track active invocation without holding m_callbackMutex across the callback: setBatchCallback(nullptr)
        // from another thread waits for this call to finish, while re-entrant calls never deadlock.
        DebouncedBatchCallback cbCopy;
        const auto self = std::this_thread::get_id();
        {
            std::lock_guard lock(m_callbackMutex);
            cbCopy = m_batchCallback;
            if (cbCopy)
            {
                m_activeCallbackThreads.push_back(self);
            }
        }

        if (cbCopy)
        {
            struct CallbackScope
            {
                GitRepositoryWatcherService* service;
                std::thread::id tid;
                ~CallbackScope()
                {
                    {
                        std::lock_guard lock(service->m_callbackMutex);
                        if (const auto it = std::ranges::find(service->m_activeCallbackThreads, tid);
                            it != service->m_activeCallbackThreads.end())
                        {
                            service->m_activeCallbackThreads.erase(it);
                        }
                    }
                    service->m_callbackIdleCv.notify_all();
                }
            } scope{this, self};

            for (const auto& batch : batches)
            {
                cbCopy(batch);
            }
        }
    }

    void GitRepositoryWatcherService::flushAll()
    {
        const auto batches = m_debouncer.flushAll();

        if (batches.empty())
        {
            return;
        }

        DebouncedBatchCallback cbCopy;
        const auto self = std::this_thread::get_id();
        {
            std::lock_guard lock(m_callbackMutex);
            cbCopy = m_batchCallback;
            if (cbCopy)
            {
                m_activeCallbackThreads.push_back(self);
            }
        }

        if (cbCopy)
        {
            struct CallbackScope
            {
                GitRepositoryWatcherService* service;
                std::thread::id tid;
                ~CallbackScope()
                {
                    {
                        std::lock_guard lock(service->m_callbackMutex);
                        if (const auto it = std::ranges::find(service->m_activeCallbackThreads, tid);
                            it != service->m_activeCallbackThreads.end())
                        {
                            service->m_activeCallbackThreads.erase(it);
                        }
                    }
                    service->m_callbackIdleCv.notify_all();
                }
            } scope{this, self};

            for (const auto& batch : batches)
            {
                cbCopy(batch);
            }
        }
    }

    void GitRepositoryWatcherService::startAutoFlush(const std::chrono::milliseconds checkInterval)
    {
        std::lock_guard lock(m_autoFlushMutex);
        if (m_autoFlushRunning.exchange(true))
        {
            return;
        }

        m_autoFlushThread = std::jthread([this, checkInterval](std::stop_token stopToken)
        {
            autoFlushWorkerLoop(std::move(stopToken), checkInterval);
        });
    }

    void GitRepositoryWatcherService::stopAutoFlush()
    {
        std::jthread worker;
        {
            // Per-worker stop_token prevents deadlock if startAutoFlush() races concurrently after unlock.
            std::lock_guard lock(m_autoFlushMutex);
            if (!m_autoFlushRunning.exchange(false))
            {
                return;
            }
            worker = std::move(m_autoFlushThread);
            worker.request_stop();
        }

        m_autoFlushCv.notify_all();
        if (worker.joinable())
        {
            if (worker.get_id() == std::this_thread::get_id())
            {
                // Never self-join when stopAutoFlush() is called re-entrantly from the batch callback.
                worker.detach();
            }
            else
            {
                worker.join();
            }
        }
    }

    void GitRepositoryWatcherService::autoFlushWorkerLoop(std::stop_token stopToken,
                                                          const std::chrono::milliseconds checkInterval)
    {
        std::unique_lock lock(m_autoFlushMutex);

        while (!stopToken.stop_requested())
        {
            m_autoFlushCv.wait_for(lock, stopToken, checkInterval, [&stopToken]
            {
                return stopToken.stop_requested();
            });

            if (stopToken.stop_requested())
            {
                break;
            }

            // Not under m_autoFlushMutex: the callback must not block stop/start
            lock.unlock();
            flushPending();
            lock.lock();
        }
    }
} // namespace gf::git::bl
