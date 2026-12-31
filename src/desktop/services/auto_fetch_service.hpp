#pragma once

#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/settings/bo/app_settings.hpp"
#include "core/modules/settings/bo/auto_fetch_scope.hpp"
#include "core/modules/tasks/bl/background_task_runner.hpp"

#include <QObject>
#include <QString>
#include <QTimer>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace gf::desktop::services
{
    struct AutoFetchOptions
    {
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;
        using ClockFn = std::function<TimePoint()>;

        std::chrono::milliseconds startupDelay{10'000};
        std::chrono::milliseconds heartbeatInterval{15'000};
        std::chrono::milliseconds tabSwitchDebounce{1'500};
        std::chrono::milliseconds busyRetryDelay{30'000};
        int fetchTimeoutMs{20'000};
        ClockFn clock{[] { return Clock::now(); }};
    };

    /// Silent background scheduler that periodically runs `git fetch --prune --no-write-fetch-head`
    /// on Low priority according to the user's AutoFetchScope and interval settings.
    class AutoFetchService : public QObject
    {
        Q_OBJECT

    public:
        using Clock = AutoFetchOptions::Clock;
        using TimePoint = AutoFetchOptions::TimePoint;
        using ClockFn = AutoFetchOptions::ClockFn;
        using Options = AutoFetchOptions;
        using ActiveRepositoryProvider = std::function<std::optional<std::filesystem::path>()>;
        using RepositoryListProvider = std::function<std::vector<std::filesystem::path>()>;
        using HttpsCredentialResolver = std::function<git::bo::HttpsCredentialLoader(const std::string& remoteUrl)>;
        using HttpsCredentialSnapshotProvider = std::function<HttpsCredentialResolver()>;

        explicit AutoFetchService(git::bl::GitRemoteMergeService& remoteMergeService,
                                  tasks::bl::BackgroundTaskRunner& taskRunner,
                                  Options options = Options{},
                                  QObject* parent = nullptr);
        /// Cancels any running auto-fetch task and waits for it to finish before returning.
        ~AutoFetchService() override;

        AutoFetchService(const AutoFetchService&) = delete;
        AutoFetchService& operator=(const AutoFetchService&) = delete;

        void setActiveRepositoryProvider(ActiveRepositoryProvider provider);
        void setOpenTabsProvider(RepositoryListProvider provider);
        void setManagedRepositoriesProvider(RepositoryListProvider provider);
        void setHttpsCredentialSnapshotProvider(HttpsCredentialSnapshotProvider provider);

        /// Applies scope and interval settings. Pass `isStartup = true` on initial bootstrap to honor startupDelay.
        void applySettings(settings::bo::AutoFetchScope scope, int intervalMinutes, bool isStartup = false);

        /// Schedules a debounced eligibility check for the newly activated repository.
        void onActiveRepositoryChanged(const QString& repoPath);

        /// Resets the cooldown for a repository after a manual fetch or pull succeeded.
        void recordManualFetch(const QString& repoPath);

        /// Pauses ActiveRepository polling while unfocused and checks for overdue repos when refocused.
        void onApplicationActiveChanged(bool active);

        /// Immediately evaluates candidate repositories for the current scope and dispatches due ones.
        void triggerCheckNow();

        /// Waits until no background auto-fetch task is running (for deterministic tests).
        bool waitForIdle(int timeoutMs = 10'000);

        [[nodiscard]] settings::bo::AutoFetchScope scope() const noexcept { return m_scope; }
        [[nodiscard]] int intervalMinutes() const noexcept { return m_intervalMinutes; }
        [[nodiscard]] bool isInFlight() const noexcept;

    signals:
        void repositoryAutoFetched(const QString& repoPath, bool succeeded);

    private:
        struct RepoState
        {
            std::optional<TimePoint> lastFetchAt;
            TimePoint nextEligibleAt{};
            int consecutiveFailures{0};
        };

        struct LifetimeState
        {
            std::mutex mutex;
            std::condition_variable cv;
            bool alive{true};
            int running{0};
        };

        [[nodiscard]] static std::string normalizeRepoKey(const std::filesystem::path& repoPath);
        [[nodiscard]] std::chrono::milliseconds intervalDuration() const noexcept;
        [[nodiscard]] std::chrono::milliseconds backoffDuration(int consecutiveFailures) const noexcept;
        [[nodiscard]] std::vector<std::filesystem::path> collectCandidates(bool activeOnly) const;

        void runCheck(bool activeOnly);
        void cancelActiveTask();
        void updateHeartbeatTimer();

        git::bl::GitRemoteMergeService& m_remoteMergeService;
        tasks::bl::BackgroundTaskRunner& m_taskRunner;
        Options m_options;

        ActiveRepositoryProvider m_activeRepoProvider;
        RepositoryListProvider m_openTabsProvider;
        RepositoryListProvider m_managedReposProvider;
        HttpsCredentialSnapshotProvider m_credentialSnapshotProvider;

        settings::bo::AutoFetchScope m_scope{settings::bo::kDefaultAutoFetchScope};
        int m_intervalMinutes{settings::bo::kDefaultAutoFetchIntervalMinutes};
        bool m_applicationActive{true};

        QTimer m_startupTimer;
        QTimer m_heartbeatTimer;
        QTimer m_tabSwitchDebounceTimer;

        mutable std::mutex m_stateMutex;
        std::condition_variable m_idleCv;
        std::unordered_map<std::string, RepoState> m_repoStates;
        bool m_inFlight{false};
        std::string m_activeTaskId;

        std::shared_ptr<LifetimeState> m_lifetime{std::make_shared<LifetimeState>()};
    };
} // namespace gf::desktop::services
