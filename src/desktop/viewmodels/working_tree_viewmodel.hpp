#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <string>

#ifndef Q_MOC_RUN
#include "core/modules/git/bo/repo_working_tree_status.hpp"
#endif

namespace gf::git::bl
{
    class GitWorkingTreeService;
    class GitStagingService;
}

namespace gf::desktop
{
    class SerialGitExecutor;

    /// Working tree status and staging operations.
    ///
    /// Every git call runs on a SerialGitExecutor (shared with the commit box in a session, so
    /// stage-then-commit stays ordered): the GUI thread never waits for `git status`. Refresh
    /// requests are coalesced, and only the result for the most recently requested repository
    /// is applied. `refreshed(path)` is emitted after every completed refresh, changed or not.
    class WorkingTreeViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QString statusRepoPath READ statusRepoPath NOTIFY statusChanged)
        Q_PROPERTY(QVariantList workingFiles READ getAllWorkingFiles NOTIFY statusChanged)
        Q_PROPERTY(int stagedCount READ stagedCount NOTIFY statusChanged)
        Q_PROPERTY(int untrackedCount READ untrackedCount NOTIFY statusChanged)
        Q_PROPERTY(bool isClean READ isClean NOTIFY statusChanged)

        Q_PROPERTY(QString branchName READ branchName NOTIFY statusChanged)
        Q_PROPERTY(bool isDetached READ isDetached NOTIFY statusChanged)
        Q_PROPERTY(bool isBusy READ isBusy NOTIFY isBusyChanged)

    public:
        /// Standalone: owns a private executor.
        explicit WorkingTreeViewModel(gf::git::bl::GitWorkingTreeService& statusService,
                                      gf::git::bl::GitStagingService& stagingService,
                                      QObject* parent = nullptr);
        /// Shares `executor` (which must be destroyed before this viewmodel).
        WorkingTreeViewModel(gf::git::bl::GitWorkingTreeService& statusService,
                             gf::git::bl::GitStagingService& stagingService,
                             SerialGitExecutor& executor,
                             QObject* parent = nullptr);
        ~WorkingTreeViewModel() override;

        [[nodiscard]] QString statusRepoPath() const { return m_lastRepoPath; }
        [[nodiscard]] int stagedCount() const noexcept { return m_stagedCount; }
        [[nodiscard]] int unstagedCount() const noexcept { return m_unstagedCount; }
        [[nodiscard]] int untrackedCount() const noexcept { return m_untrackedCount; }
        [[nodiscard]] bool isClean() const noexcept { return m_isClean; }

        [[nodiscard]] QString branchName() const noexcept { return m_branchName; }
        [[nodiscard]] QString headOid() const noexcept { return m_headOid; }
        [[nodiscard]] bool isDetached() const noexcept { return m_isDetached; }
        [[nodiscard]] bool isBusy() const noexcept { return m_isBusy; }

        // Asynchronous: these return whether the request was accepted. The new state arrives
        // with statusChanged()/refreshed(); failures with operationFailed(). An empty path
        // clears the state immediately.
        Q_INVOKABLE bool refresh(const QString& repoPath);
        Q_INVOKABLE bool stageFile(const QString& repoPath, const QString& filePath);
        Q_INVOKABLE bool stageAll(const QString& repoPath);
        Q_INVOKABLE bool unstageFile(const QString& repoPath, const QString& filePath);
        Q_INVOKABLE bool unstageAll(const QString& repoPath);
        Q_INVOKABLE bool discardFile(const QString& repoPath, const QString& filePath);
        Q_INVOKABLE bool discardAll(const QString& repoPath);
        Q_INVOKABLE bool stageLines(const QString& repoPath, const QString& filePath, const QString& scope,
                                    const QVariantList& oldLines, const QVariantList& newLines);
        Q_INVOKABLE bool unstageLines(const QString& repoPath, const QString& filePath,
                                      const QVariantList& oldLines, const QVariantList& newLines);
        Q_INVOKABLE bool discardLines(const QString& repoPath, const QString& filePath, const QString& scope,
                                      const QVariantList& oldLines, const QVariantList& newLines);

        /// Test helper: processes events until no refresh or operation is pending.
        bool waitForIdle(int timeoutMs = 10000);

        [[nodiscard]] Q_INVOKABLE QVariantList getAllWorkingFiles() const;

        signals :

        void statusChanged();
        // A refresh of `repoPath` completed and its state is now exposed (emitted even when
        // nothing changed, after statusChanged() when something did).
        void refreshed(const QString& repoPath);
        void isBusyChanged();
        void operationFailed(const QString& errorMessage);

    private:
        using Mutation = std::function<std::string()>; // returns an error message, empty on success

        [[nodiscard]] QVariantList getStagedFiles() const;
        [[nodiscard]] QVariantList getUnstagedFiles() const;
        void clearState();
        void startRefresh();
        void applyStatus(const QString& repoPath, const gf::git::bo::RepoWorkingTreeStatus& status);
        bool runMutation(const QString& repoPath, Mutation mutation);
        void setPendingOperations(int count);

        gf::git::bl::GitWorkingTreeService& m_statusService;
        gf::git::bl::GitStagingService& m_stagingService;

        int m_stagedCount = 0;
        int m_unstagedCount = 0;
        int m_untrackedCount = 0;
        bool m_isClean = true;

        QString m_branchName;
        QString m_headOid;
        bool m_isDetached = false;
        bool m_isBusy = false;

        QString m_lastRepoPath;
        gf::git::bo::RepoWorkingTreeStatus m_lastStatus;
        bool m_hasLastStatus = false;

        QString m_requestedPath;        // repository whose status the view wants (latest request)
        bool m_refreshInFlight = false; // a status read is running on the executor
        bool m_refreshQueued = false;   // another refresh was requested meanwhile: run once more
        int m_pendingOperations = 0;    // staging operations not yet completed
        quint64 m_generation = 0;       // bumped on clear: results still in flight are dropped

        SerialGitExecutor* m_executor = nullptr;
        // Declared last: destroyed first, waiting for its tasks while this object is alive.
        std::unique_ptr<SerialGitExecutor> m_ownedExecutor;
    };
} // namespace gf::desktop
