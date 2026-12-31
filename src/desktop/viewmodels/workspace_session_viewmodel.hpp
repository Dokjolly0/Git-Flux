#pragma once

#include <QHash>
#include <QJsonValue>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <string>
#include <vector>

#include "desktop/services/serial_git_executor.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/commit_box_viewmodel.hpp"
#include "desktop/viewmodels/conflict_resolver_viewmodel.hpp"
#include "desktop/viewmodels/diff_viewmodel.hpp"
#include "desktop/viewmodels/dock_layout_viewmodel.hpp"
#include "desktop/viewmodels/layout_coordinator.hpp"
#include "desktop/viewmodels/stash_manager_viewmodel.hpp"
#include "desktop/viewmodels/terminal_session_viewmodel.hpp"
#include "desktop/viewmodels/working_tree_viewmodel.hpp"

namespace gf::repositories::bl
{
    class RepositoryService;
}

namespace gf::groups::bl
{
    class GroupService;
}

namespace gf::workspaces::bl
{
    class WorkspaceService;
}

namespace gf::session::bl
{
    class SessionStateService;
}

namespace gf::git::bo
{
    struct FsDebouncedBatch;
}

namespace gf::git::bl
{
    class GitConflictService;
    class GitRepositoryWatcherService;
    class GitRebaseService;
    class GitStashService;
    class GitWorkingTreeService;
    class GitStagingService;
    class GitDiffService;
    class GitBranchService;
    class GitHistoryService;
    class GitRemoteMergeService;
}

namespace gf::desktop
{
    class SettingsViewModel;

    class WorkspaceSessionViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
        Q_PROPERTY(QVariantList tabClusters READ tabClusters NOTIFY tabsChanged)
        Q_PROPERTY(int activeTabIndex READ activeTabIndex WRITE setActiveTabIndex NOTIFY activeTabChanged)
        Q_PROPERTY(QString activeRepoName READ activeRepoName NOTIFY activeTabChanged)
        Q_PROPERTY(QString activeRepoPath READ activeRepoPath NOTIFY activeTabChanged)
        Q_PROPERTY(QString activeRepoId READ activeRepoId NOTIFY activeTabChanged)
        Q_PROPERTY(bool hasOpenTabs READ hasOpenTabs NOTIFY tabsChanged)
        Q_PROPERTY(bool canReopenClosedTabs READ canReopenClosedTabs NOTIFY closedTabsChanged)
        // Settings > General > Tabs: Ctrl+digits read multi-digit tab numbers
        Q_PROPERTY(bool multiDigitTabNumbers READ multiDigitTabNumbers NOTIFY tabNumberModeChanged)
        Q_PROPERTY(QString currentGroupName READ currentGroupName NOTIFY currentGroupNameChanged)
        Q_PROPERTY(QString currentGroupColor READ currentGroupColor NOTIFY currentGroupNameChanged)
        Q_PROPERTY(QString sessionKind READ sessionKind NOTIFY currentGroupNameChanged)

        Q_PROPERTY(DockLayoutViewModel* dockLayout READ dockLayout CONSTANT)
        Q_PROPERTY(gf::desktop::LayoutCoordinator* layoutCoordinator READ layoutCoordinator CONSTANT)
        Q_PROPERTY(WorkingTreeViewModel* workingTree READ workingTree CONSTANT)
        Q_PROPERTY(CommitBoxViewModel* commitBox READ commitBox CONSTANT)
        Q_PROPERTY(DiffViewModel* diffViewer READ diffViewer CONSTANT)
        Q_PROPERTY(DiffViewModel* commitDiffViewer READ commitDiffViewer CONSTANT)
        Q_PROPERTY(BranchManagerViewModel* branchManager READ branchManager CONSTANT)
        Q_PROPERTY(StashManagerViewModel* stashManager READ stashManager CONSTANT)
        Q_PROPERTY(ConflictResolverViewModel* conflictResolver READ conflictResolver CONSTANT)
        Q_PROPERTY(TerminalSessionViewModel* terminal READ terminal NOTIFY terminalChanged)
        Q_PROPERTY(bool isRebaseInProgress READ isRebaseInProgress NOTIFY rebaseStatusChanged)

    public:
        struct TabGroupBadge
        {
            QString id{};
            QString name{};
            QString color{};
        };

        struct SessionTabItem
        {
            QString repoId{};
            QString name{};
            QString path{};
            bool isDirty = false;
            QString branch{};
            std::vector<TabGroupBadge> groups{};
            QString primaryGroupId{};
            QString primaryGroupName{};
            QString primaryGroupColor{};
        };

        explicit WorkspaceSessionViewModel(repositories::bl::RepositoryService& repoService,
                                           workspaces::bl::WorkspaceService& workspaceService,
                                           gf::git::bl::GitWorkingTreeService& statusService,
                                           gf::git::bl::GitStagingService& stagingService,
                                           gf::git::bl::GitDiffService& diffService,
                                           gf::git::bl::GitBranchService& branchService,
                                           gf::git::bl::GitHistoryService& historyService,
                                           gf::git::bl::GitRemoteMergeService& remoteMergeService,
                                           gf::git::bl::GitStashService& stashService,
                                           gf::git::bl::GitRebaseService& rebaseService,
                                           gf::git::bl::GitConflictService& conflictService,
                                           gf::git::bl::GitRepositoryWatcherService* watcherService = nullptr,
                                           QObject* parent = nullptr);
        ~WorkspaceSessionViewModel() override;

        void setGroupService(groups::bl::GroupService* groupService) noexcept { m_groupService = groupService; }
        /// Source of the tab number mode (multi-digit numbers and the wait for the second digit) and of the
        /// "restore last session" option.
        void setSettingsViewModel(SettingsViewModel* settings);
        /// Where the open tabs are saved for the next startup; without it nothing is saved or restored.
        void setSessionStateService(session::bl::SessionStateService* service) noexcept { m_sessionState = service; }
        [[nodiscard]] bool multiDigitTabNumbers() const;
        void setTerminalViewModel(TerminalSessionViewModel* terminalVm);

        [[nodiscard]] TerminalSessionViewModel* terminal() const noexcept { return m_terminalVm; }

        [[nodiscard]] QVariantList tabs() const;
        [[nodiscard]] QVariantList tabClusters() const;
        [[nodiscard]] int activeTabIndex() const noexcept { return m_activeTabIndex; }
        void setActiveTabIndex(int index);

        [[nodiscard]] QString activeRepoName() const;
        [[nodiscard]] QString activeRepoPath() const;
        /// Local paths of every open tab, active tab first.
        [[nodiscard]] std::vector<std::filesystem::path> openTabPaths() const;
        [[nodiscard]] bool hasOpenTabs() const noexcept { return !m_tabs.empty(); }
        [[nodiscard]] bool canReopenClosedTabs() const noexcept { return !m_closedTabs.empty(); }
        [[nodiscard]] QString currentGroupName() const noexcept { return m_currentGroupName; }
        [[nodiscard]] QString currentGroupColor() const noexcept { return m_currentGroupColor; }
        [[nodiscard]] QString sessionKind() const noexcept { return m_sessionKind; }
        [[nodiscard]] bool isRebaseInProgress() const noexcept { return m_isRebaseInProgress; }

        [[nodiscard]] DockLayoutViewModel* dockLayout() noexcept { return &m_dockLayout; }
        [[nodiscard]] LayoutCoordinator* layoutCoordinator() noexcept { return &m_layoutCoordinator; }
        [[nodiscard]] WorkingTreeViewModel* workingTree() noexcept { return &m_workingTree; }
        [[nodiscard]] CommitBoxViewModel* commitBox() noexcept { return &m_commitBox; }
        [[nodiscard]] DiffViewModel* diffViewer() noexcept { return &m_diffViewer; }
        [[nodiscard]] DiffViewModel* commitDiffViewer() noexcept { return &m_commitDiffViewer; }
        [[nodiscard]] BranchManagerViewModel* branchManager() noexcept { return &m_branchManager; }
        [[nodiscard]] StashManagerViewModel* stashManager() noexcept { return &m_stashManager; }
        [[nodiscard]] ConflictResolverViewModel* conflictResolver() noexcept { return &m_conflictResolver; }

    Q_INVOKABLE void openRepository(const QString& repoId, const QString& name, const QString& path);
    Q_INVOKABLE void openRepositories(const QStringList& repoIds);
    Q_INVOKABLE void openGroup(const QString& groupName,
                               const QStringList& repoIds,
                               const QString& groupId = QString());
    Q_INVOKABLE void openWorkspace(const QString& workspaceId);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void closeAllTabs();
        /// Closes every tab clustered under groupId (tabs whose primary group is groupId).
        Q_INVOKABLE void closeTabsInGroup(const QString& groupId);
        /// Closes the group cluster of the active tab; false when the active tab is ungrouped.
        Q_INVOKABLE bool closeActiveGroupTabs();
        /// Opens, as extra tabs, the members of groupId that are not open yet (in the group's order).
        Q_INVOKABLE void openMissingGroupMembers(const QString& groupId);
        /// Opens one repository as an extra tab (a missing member picked from the group chip menu).
        Q_INVOKABLE void openGroupMember(const QString& repoId);
        /// Reopens what the user closed last: a tab, a whole group, or all tabs. Several calls go back in time.
        /// False when there is nothing to reopen.
        Q_INVOKABLE bool reopenClosedTabs();
        /// Activates the tab `step` places after the active one (-1: previous), in the order shown by the tab bar
        /// (grouped by cluster), wrapping around.
        Q_INVOKABLE void activateAdjacentTab(int step);
        /// Activates the tab at `position` (0-based) in the tab bar's order; -1 is the last one. False if out of range.
        Q_INVOKABLE bool activateTabAtPosition(int position);
        /// Tab indexes in the order the tab bar shows them.
        [[nodiscard]] std::vector<int> visualTabOrder() const;
        /// Ctrl+<digit> pressed (0-9). Default mode: 1-8 = tab at that position, 9 = last tab, 0 = nothing.
        /// Multi-digit mode: positions with any number of tabs. A digit that can start a valid two-digit number
        /// (e.g. 1 with 12 tabs) waits for a second Ctrl+<digit> (Settings delay); otherwise it jumps at once.
        Q_INVOKABLE void typeTabNumberDigit(int digit);
        /// Startup: reopens the tabs open at the last exit (workspace, group or single tabs), unless the setting
        /// is off or tabs are already open. Repositories no longer registered or whose folder is gone are
        /// skipped. True when at least one tab was reopened.
        Q_INVOKABLE bool restoreLastSession();
        /// Saves the open tabs now. Changes are otherwise saved shortly after they happen; call before exiting.
        void flushSessionState();
    Q_INVOKABLE void refreshActiveTab();
        void refreshTabGroups();
    Q_INVOKABLE void checkWorkingTreeUpdates();

        /// Test helper: processes events until this session and its viewmodels have no git work
        /// queued or running.
        bool waitForIdle(int timeoutMs = 10000);

        // Rebase (asynchronous: outcome via rebaseSucceeded)
        bool startRebase(const QString& upstream, const QString& onto = {});
    Q_INVOKABLE bool continueRebase();
    Q_INVOKABLE bool skipRebase();
    Q_INVOKABLE bool abortRebase();

        // Conflict Resolver
    Q_INVOKABLE bool openConflictResolver(const QString& relativePath);

        signals :

        void tabsChanged();
        /// Files of the working tree of an open repository changed (from the watcher; changes inside `.git` only,
        /// such as HEAD, refs or the index, do not count). `changedPaths` are absolute, possibly empty.
        void repositoryFilesChanged(const QString& repoPath, const QStringList& changedPaths);
        void closedTabsChanged();
        void tabNumberModeChanged();
        void activeTabChanged();
        void currentGroupNameChanged();
        void terminalChanged();
        void rebaseStatusChanged();
        void rebaseSucceeded(const QString& message);
        /// A rebase step failed before git could run it or with an error (not a conflict); translated.
        void rebaseFailed(const QString& message);

    public:
        [[nodiscard]] QString activeRepoId() const;

    private:
        void checkRebaseStatus();
        [[nodiscard]] QVariantMap buildTabVariantMap(const SessionTabItem& item, int tabIndex) const;
        void populateTabGroups(SessionTabItem& item) const;
        void rebuildAllTabGroups();
        /// Saves the tabs of the workspace session in that workspace's own memory (reopening the workspace
        /// brings them back), with the members it had then (see workspaceTabsToRestore).
        void persistWorkspaceSession();
        void persistPendingLayouts();
        /// Saves the open tabs as the session to restore at the next startup.
        void persistLastSession();
        /// Saves the session state shortly after a tab change (several changes, one write).
        void scheduleSessionSave();
        /// The tabs to open for a workspace: the ones open when it was last left (members removed since are
        /// dropped, members added since are added), or all its members the first time.
        [[nodiscard]] QStringList workspaceTabsToRestore(const QString& workspaceId,
                                                         const QStringList& memberIds) const;
        /// Registered repository whose folder still exists.
        [[nodiscard]] bool isRestorableRepository(const QString& repoId) const;
        /// Activates the tab of repoId, if open.
        void activateRepository(const QString& repoId);
        void addTabInternal(const QString& repoId, const QString& name, const QString& path);
        /// After an open: shows the terminal when a tab was added and the terminal settings ask for it.
        void revealTerminalForNewTabs();
        /// Stops the watcher and the terminals of a tab that is about to be removed.
        void releaseTabResources(const SessionTabItem& tab);
        /// Records repositories the user closed, as one entry of the reopen history.
        void rememberClosedTabs(const QStringList& repoIds);
        /// Empties the session without recording anything (closeAllTabs is the user action that records).
        void clearAllTabs();
        void appendGroupMembership(QVariantMap& cluster, const QString& groupId) const;
        void onCommitSucceeded(const QString& sha, const QString& summary);
        void onFsDebouncedBatch(const gf::git::bo::FsDebouncedBatch& batch);
        void onWorkingTreeRefreshed(const QString& repoPath);
        // Runs a rebase step (`work(repoPath)`) on the git executor, then refreshes the tab and
        // reports the outcome (rebaseSucceeded when `reportOutcome`).
        template <typename Work>
        bool runRebaseStep(Work work, bool reportOutcome);

        repositories::bl::RepositoryService& m_repoService;
        workspaces::bl::WorkspaceService& m_workspaceService;
        groups::bl::GroupService* m_groupService{nullptr};
        TerminalSessionViewModel* m_terminalVm{nullptr};
        gf::git::bl::GitRebaseService& m_rebaseService;
        gf::git::bl::GitRepositoryWatcherService* m_watcherService{nullptr};

        WorkingTreeViewModel m_workingTree;
        CommitBoxViewModel m_commitBox;
        DiffViewModel m_diffViewer;
        DiffViewModel m_commitDiffViewer;
        BranchManagerViewModel m_branchManager;
        StashManagerViewModel m_stashManager;
        ConflictResolverViewModel m_conflictResolver;

        std::vector<SessionTabItem> m_tabs;
        std::vector<QString> m_preferredGroupOrder;
        // Repositories closed by the user, one entry per close action (latest last), for reopenClosedTabs()
        std::vector<QStringList> m_closedTabs;
        QPointer<SettingsViewModel> m_settings;
        int m_pendingTabDigit = 0; // first digit of a tab number waiting for the second one, 0 = none
        QTimer m_tabNumberTimer;
        session::bl::SessionStateService* m_sessionState{nullptr};
        QTimer m_sessionSaveTimer;
        DockLayoutViewModel m_dockLayout;
        LayoutCoordinator m_layoutCoordinator{m_dockLayout, m_diffViewer, m_commitDiffViewer};
        // One queued layout per workspace, already merged with the earlier queued changes; null removes it.
        QHash<QString, QJsonValue> m_pendingLayouts;
        std::string m_lastSavedSession; // encoded last session already written, to skip identical writes
        QString m_lastSavedWorkspaceTabs; // same for the workspace's own memory (workspace, tabs, active tab)
        int m_activeTabIndex = -1;
        bool m_isRebaseInProgress{false};
        // A repository was opened in a new tab: the terminal follows the "open on repository open" preference
        // once the tab is active. Not set while the last session is restored at startup.
        bool m_tabAddedSinceReveal{false};
        bool m_restoringSession{false};
        QString m_currentGroupName;
        QString m_currentGroupColor;
        QString m_currentWorkspaceId;
        QString m_sessionKind{QStringLiteral("single")};

        // HEAD/branch seen by the last working tree refresh of the active tab: a change means a
        // commit, checkout, reset... (from the app or an external git) and reloads the history.
        int m_pendingOperations = 0; // rebase steps not yet completed
        QString m_observedHeadOid;
        QString m_observedBranch;

        // Serial git queue shared by the working tree and the commit box (stage-then-commit
        // ordering). Declared last: destroyed first, waiting for its tasks while they are alive.
        SerialGitExecutor m_gitExecutor;
    };
} // namespace gf::desktop
