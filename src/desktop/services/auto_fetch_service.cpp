#include "desktop/services/auto_fetch_service.hpp"
#include "desktop/services/qt_path.hpp"

#include "core/shared/utf8_path.hpp"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>

#include <algorithm>
#include <system_error>
#include <unordered_set>

namespace gf::desktop::services
{
    AutoFetchService::AutoFetchService(git::bl::GitRemoteMergeService& remoteMergeService,
                                       tasks::bl::BackgroundTaskRunner& taskRunner,
                                       Options options,
                                       QObject* parent)
        : QObject(parent)
          , m_remoteMergeService(remoteMergeService)
          , m_taskRunner(taskRunner)
          , m_options(std::move(options))
    {
        if (!m_options.clock)
        {
            m_options.clock = [] { return Clock::now(); };
        }

        m_startupTimer.setSingleShot(true);
        connect(&m_startupTimer, &QTimer::timeout, this, [this]
        {
            updateHeartbeatTimer();
            if (m_scope != settings::bo::AutoFetchScope::Off &&
                (m_applicationActive || m_scope != settings::bo::AutoFetchScope::ActiveRepository))
            {
                runCheck(false);
            }
        });

        m_heartbeatTimer.setSingleShot(false);
        connect(&m_heartbeatTimer, &QTimer::timeout, this, [this]
        {
            runCheck(false);
        });

        m_tabSwitchDebounceTimer.setSingleShot(true);
        connect(&m_tabSwitchDebounceTimer, &QTimer::timeout, this, [this]
        {
            if (m_scope != settings::bo::AutoFetchScope::Off)
            {
                runCheck(true);
            }
        });
    }

    AutoFetchService::~AutoFetchService()
    {
        m_startupTimer.stop();
        m_heartbeatTimer.stop();
        m_tabSwitchDebounceTimer.stop();

        {
            std::lock_guard lock(m_lifetime->mutex);
            m_lifetime->alive = false;
        }
        cancelActiveTask();

        std::unique_lock lock(m_lifetime->mutex);
        m_lifetime->cv.wait(lock, [this] { return m_lifetime->running == 0; });
    }

    void AutoFetchService::setActiveRepositoryProvider(ActiveRepositoryProvider provider)
    {
        m_activeRepoProvider = std::move(provider);
    }

    void AutoFetchService::setOpenTabsProvider(RepositoryListProvider provider)
    {
        m_openTabsProvider = std::move(provider);
    }

    void AutoFetchService::setManagedRepositoriesProvider(RepositoryListProvider provider)
    {
        m_managedReposProvider = std::move(provider);
    }

    void AutoFetchService::setHttpsCredentialSnapshotProvider(HttpsCredentialSnapshotProvider provider)
    {
        m_credentialSnapshotProvider = std::move(provider);
    }

    std::string AutoFetchService::normalizeRepoKey(const std::filesystem::path& repoPath)
    {
        std::error_code ec;
        const auto canonical = std::filesystem::weakly_canonical(repoPath, ec);
        return core::pathToUtf8(ec ? repoPath.lexically_normal() : canonical);
    }

    std::chrono::milliseconds AutoFetchService::intervalDuration() const noexcept
    {
        return std::chrono::minutes{m_intervalMinutes};
    }

    std::chrono::milliseconds AutoFetchService::backoffDuration(const int consecutiveFailures) const noexcept
    {
        const auto base = intervalDuration();
        const int shift = std::clamp(consecutiveFailures, 0, 3);
        const auto factor = 1 << shift; // 1, 2, 4, 8
        const auto maxBackoff = std::max(base, std::chrono::milliseconds{std::chrono::minutes{60}});
        return std::min(base * factor, maxBackoff);
    }

    void AutoFetchService::applySettings(const settings::bo::AutoFetchScope scope,
                                         const int intervalMinutes,
                                         const bool isStartup)
    {
        const int clampedMinutes = settings::bo::clampAutoFetchIntervalMinutes(intervalMinutes);
        const bool scopeChanged = (scope != m_scope);
        const bool intervalChanged = (clampedMinutes != m_intervalMinutes);

        m_scope = scope;
        m_intervalMinutes = clampedMinutes;

        if (intervalChanged)
        {
            const auto nextInterval = intervalDuration();
            std::lock_guard lock(m_stateMutex);
            for (auto& [key, state] : m_repoStates)
            {
                if (state.consecutiveFailures == 0 && state.lastFetchAt.has_value())
                {
                    state.nextEligibleAt = *state.lastFetchAt + nextInterval;
                }
            }
        }

        if (m_scope == settings::bo::AutoFetchScope::Off)
        {
            m_startupTimer.stop();
            m_heartbeatTimer.stop();
            m_tabSwitchDebounceTimer.stop();
            cancelActiveTask();
            return;
        }

        if (isStartup && m_options.startupDelay.count() > 0)
        {
            m_heartbeatTimer.stop();
            m_startupTimer.start(static_cast<int>(m_options.startupDelay.count()));
            return;
        }

        m_startupTimer.stop();
        updateHeartbeatTimer();

        if (scopeChanged || intervalChanged)
        {
            if (m_applicationActive || m_scope != settings::bo::AutoFetchScope::ActiveRepository)
            {
                if (m_options.tabSwitchDebounce.count() > 0)
                {
                    m_tabSwitchDebounceTimer.start(static_cast<int>(m_options.tabSwitchDebounce.count()));
                }
                else
                {
                    runCheck(false);
                }
            }
        }
    }

    void AutoFetchService::onActiveRepositoryChanged(const QString& repoPath)
    {
        if (m_scope == settings::bo::AutoFetchScope::Off || repoPath.isEmpty())
        {
            return;
        }
        if (!m_applicationActive && m_scope == settings::bo::AutoFetchScope::ActiveRepository)
        {
            return;
        }
        if (m_startupTimer.isActive())
        {
            return;
        }

        if (m_options.tabSwitchDebounce.count() > 0)
        {
            m_tabSwitchDebounceTimer.start(static_cast<int>(m_options.tabSwitchDebounce.count()));
        }
        else
        {
            runCheck(true);
        }
    }

    void AutoFetchService::recordManualFetch(const QString& repoPath)
    {
        if (repoPath.isEmpty())
        {
            return;
        }

        const auto path = qStringToPath(repoPath);
        const auto key = normalizeRepoKey(path);
        const auto now = m_options.clock();
        const auto interval = intervalDuration();

        std::lock_guard lock(m_stateMutex);
        auto& state = m_repoStates[key];
        state.lastFetchAt = now;
        state.consecutiveFailures = 0;
        state.nextEligibleAt = now + interval;
    }

    void AutoFetchService::onApplicationActiveChanged(const bool active)
    {
        if (m_applicationActive == active)
        {
            return;
        }
        m_applicationActive = active;

        if (m_scope == settings::bo::AutoFetchScope::Off)
        {
            return;
        }

        if (!m_applicationActive)
        {
            if (m_scope == settings::bo::AutoFetchScope::ActiveRepository)
            {
                m_heartbeatTimer.stop();
                m_tabSwitchDebounceTimer.stop();
            }
            return;
        }

        if (!m_startupTimer.isActive())
        {
            updateHeartbeatTimer();
            runCheck(false);
        }
    }

    void AutoFetchService::triggerCheckNow()
    {
        if (m_scope == settings::bo::AutoFetchScope::Off)
        {
            return;
        }
        runCheck(false);
    }

    bool AutoFetchService::isInFlight() const noexcept
    {
        std::lock_guard lock(m_stateMutex);
        return m_inFlight;
    }

    bool AutoFetchService::waitForIdle(const int timeoutMs)
    {
        const auto deadline = Clock::now() + std::chrono::milliseconds{timeoutMs};
        while (Clock::now() < deadline)
        {
            {
                std::unique_lock lock(m_stateMutex);
                if (!m_inFlight)
                {
                    break;
                }
                m_idleCv.wait_for(lock, std::chrono::milliseconds{10});
            }
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        std::lock_guard lock(m_stateMutex);
        return !m_inFlight;
    }

    void AutoFetchService::updateHeartbeatTimer()
    {
        if (m_scope == settings::bo::AutoFetchScope::Off)
        {
            m_heartbeatTimer.stop();
            return;
        }
        if (!m_applicationActive && m_scope == settings::bo::AutoFetchScope::ActiveRepository)
        {
            m_heartbeatTimer.stop();
            return;
        }

        const auto intervalMs = std::max<int>(
            10, static_cast<int>(std::min(m_options.heartbeatInterval, intervalDuration()).count()));
        if (!m_heartbeatTimer.isActive() || m_heartbeatTimer.interval() != intervalMs)
        {
            m_heartbeatTimer.start(intervalMs);
        }
    }

    std::vector<std::filesystem::path> AutoFetchService::collectCandidates(const bool activeOnly) const
    {
        std::vector<std::filesystem::path> ordered;
        std::unordered_set<std::string> seen;

        auto appendPath = [&](const std::filesystem::path& path)
        {
            if (path.empty()) return;
            std::error_code ec;
            if (!std::filesystem::exists(path, ec) || !std::filesystem::is_directory(path, ec)) return;
            const auto key = normalizeRepoKey(path);
            if (seen.insert(key).second)
            {
                ordered.push_back(path);
            }
        };

        if (m_activeRepoProvider)
        {
            if (const auto active = m_activeRepoProvider(); active.has_value())
            {
                appendPath(*active);
            }
        }

        if (activeOnly || m_scope == settings::bo::AutoFetchScope::ActiveRepository)
        {
            return ordered;
        }

        if (m_openTabsProvider)
        {
            for (const auto& tabPath : m_openTabsProvider())
            {
                appendPath(tabPath);
            }
        }

        if (m_scope == settings::bo::AutoFetchScope::OpenTabs)
        {
            return ordered;
        }

        if (m_scope == settings::bo::AutoFetchScope::AllManaged && m_managedReposProvider)
        {
            for (const auto& managedPath : m_managedReposProvider())
            {
                appendPath(managedPath);
            }
        }

        return ordered;
    }

    void AutoFetchService::runCheck(const bool activeOnly)
    {
        if (m_scope == settings::bo::AutoFetchScope::Off)
        {
            return;
        }

        const auto now = m_options.clock();
        const auto candidates = collectCandidates(activeOnly);
        if (candidates.empty())
        {
            return;
        }

        std::vector<std::pair<std::string, std::filesystem::path>> dueRepos;
        {
            std::lock_guard lock(m_stateMutex);
            if (m_inFlight)
            {
                return;
            }
            for (const auto& path : candidates)
            {
                const auto key = normalizeRepoKey(path);
                const auto it = m_repoStates.find(key);
                if (it == m_repoStates.end() || now >= it->second.nextEligibleAt)
                {
                    dueRepos.emplace_back(key, path);
                }
            }
            if (dueRepos.empty())
            {
                return;
            }
            m_inFlight = true;
        }

        HttpsCredentialResolver credentialResolver;
        if (m_credentialSnapshotProvider)
        {
            credentialResolver = m_credentialSnapshotProvider();
        }

        const auto interval = intervalDuration();
        const auto busyRetryDelay = m_options.busyRetryDelay;
        const int fetchTimeoutMs = m_options.fetchTimeoutMs;
        const QPointer<AutoFetchService> self(this);

        auto taskBody = [this, self, state = m_lifetime, dueRepos = std::move(dueRepos),
                         credentialResolver = std::move(credentialResolver), interval, busyRetryDelay, fetchTimeoutMs](
                            tasks::ports::ITaskProgressSink& sink) -> std::expected<void, std::string>
        {
            {
                std::lock_guard lock(state->mutex);
                if (!state->alive)
                {
                    return std::unexpected(std::string("AutoFetchService destroyed"));
                }
                ++state->running;
            }

            struct ScopeGuard
            {
                std::shared_ptr<LifetimeState> life;
                ~ScopeGuard()
                {
                    {
                        std::lock_guard lock(life->mutex);
                        --life->running;
                    }
                    life->cv.notify_all();
                }
            } guard{state};

            for (const auto& [key, repoPath] : dueRepos)
            {
                if (sink.isCancelled())
                {
                    break;
                }

                const auto remotesRes = m_remoteMergeService.listRemotes(repoPath);
                if (!remotesRes)
                {
                    const auto finishNow = m_options.clock();
                    {
                        std::lock_guard lock(m_stateMutex);
                        auto& entry = m_repoStates[key];
                        ++entry.consecutiveFailures;
                        entry.nextEligibleAt = finishNow + backoffDuration(entry.consecutiveFailures);
                    }
                    if (self)
                    {
                        const QString qPath = pathToQString(repoPath);
                        QMetaObject::invokeMethod(self, [self, qPath]
                        {
                            if (self) emit self->repositoryAutoFetched(qPath, false);
                        }, Qt::QueuedConnection);
                    }
                    continue;
                }

                if (remotesRes->empty())
                {
                    // Local-only repository without remotes: schedule after a normal interval without failing.
                    const auto finishNow = m_options.clock();
                    std::lock_guard lock(m_stateMutex);
                    auto& entry = m_repoStates[key];
                    entry.lastFetchAt = finishNow;
                    entry.consecutiveFailures = 0;
                    entry.nextEligibleAt = finishNow + interval;
                    continue;
                }

                bool anyFailed = false;
                bool skippedBusy = false;
                bool cancelled = false;

                for (const auto& remote : *remotesRes)
                {
                    if (sink.isCancelled())
                    {
                        cancelled = true;
                        break;
                    }

                    git::bo::RemoteOperationOptions opts{
                        .remoteName = remote.name,
                        .prune = true,
                        .noWriteFetchHead = true,
                        .timeoutMs = fetchTimeoutMs,
                        .httpsCredential = credentialResolver ? credentialResolver(remote.fetchUrl)
                                                              : git::bo::HttpsCredentialLoader{}
                    };

                    const auto res = m_remoteMergeService.tryFetchRemote(repoPath, opts);
                    if (!res)
                    {
                        anyFailed = true;
                        break;
                    }
                    if (!res->has_value())
                    {
                        skippedBusy = true;
                        break;
                    }
                }

                if (cancelled)
                {
                    break;
                }

                const auto finishNow = m_options.clock();
                if (skippedBusy)
                {
                    std::lock_guard lock(m_stateMutex);
                    auto& entry = m_repoStates[key];
                    entry.nextEligibleAt = finishNow + busyRetryDelay;
                    continue;
                }

                {
                    std::lock_guard lock(m_stateMutex);
                    auto& entry = m_repoStates[key];
                    if (anyFailed)
                    {
                        ++entry.consecutiveFailures;
                        entry.nextEligibleAt = finishNow + backoffDuration(entry.consecutiveFailures);
                    }
                    else
                    {
                        entry.lastFetchAt = finishNow;
                        entry.consecutiveFailures = 0;
                        entry.nextEligibleAt = finishNow + interval;
                    }
                }

                if (self)
                {
                    const QString qPath = pathToQString(repoPath);
                    const bool ok = !anyFailed;
                    QMetaObject::invokeMethod(self, [self, qPath, ok]
                    {
                        if (self) emit self->repositoryAutoFetched(qPath, ok);
                    }, Qt::QueuedConnection);
                }
            }

            return {};
        };

        auto onCompleted = [this, state = m_lifetime](const tasks::bo::TaskReport&)
        {
            {
                std::lock_guard lock(state->mutex);
                if (!state->alive)
                {
                    return;
                }
                ++state->running;
            }
            struct CompleteGuard
            {
                std::shared_ptr<LifetimeState> life;
                ~CompleteGuard()
                {
                    {
                        std::lock_guard lock(life->mutex);
                        --life->running;
                    }
                    life->cv.notify_all();
                }
            } guard{state};

            {
                std::lock_guard lock(m_stateMutex);
                m_inFlight = false;
                m_activeTaskId.clear();
            }
            m_idleCv.notify_all();
        };

        std::lock_guard lock(m_stateMutex);
        m_activeTaskId = m_taskRunner.postTask(
            "auto-fetch",
            std::move(taskBody),
            tasks::bo::TaskPriority::Low,
            nullptr,
            std::move(onCompleted));
        if (m_activeTaskId.empty())
        {
            m_inFlight = false;
            m_idleCv.notify_all();
        }
    }

    void AutoFetchService::cancelActiveTask()
    {
        std::string taskId;
        {
            std::lock_guard lock(m_stateMutex);
            taskId = m_activeTaskId;
        }
        if (!taskId.empty())
        {
            (void)m_taskRunner.cancelTask(taskId);
        }
    }
} // namespace gf::desktop::services
