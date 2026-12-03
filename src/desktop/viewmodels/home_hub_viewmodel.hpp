#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>
#include <functional>
#include <optional>

#include "core/modules/git/bl/https_credential.hpp"

#include "desktop/viewmodels/group_list_model.hpp"
#include "desktop/viewmodels/repository_list_model.hpp"
#include "desktop/viewmodels/workspace_list_model.hpp"

#include <thread>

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

namespace gf::git::bl
{
    class GitCloneService;
}

namespace gf::settings::bo
{
    enum class HomeColumn;
}

namespace gf::desktop
{
    class SettingsViewModel;

    class HomeHubViewModel : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(gf::desktop::RepositoryListModel* repositories READ repositoryModel CONSTANT)
        Q_PROPERTY(gf::desktop::GroupListModel* groups READ groupModel CONSTANT)
        Q_PROPERTY(gf::desktop::WorkspaceListModel* workspaces READ workspaceModel CONSTANT)

        Q_PROPERTY(QString searchFilter READ searchFilter WRITE setSearchFilter NOTIFY searchFilterChanged)
        Q_PROPERTY(int repositoriesCount READ repositoriesCount NOTIFY repositoriesChanged)
        Q_PROPERTY(int groupsCount READ groupsCount NOTIFY groupsChanged)
        Q_PROPERTY(int workspacesCount READ workspacesCount NOTIFY workspacesChanged)
        Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
        Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

        Q_PROPERTY(bool isCloning READ isCloning NOTIFY isCloningChanged)
        Q_PROPERTY(QString cloneStatusMessage READ cloneStatusMessage NOTIFY cloneStatusMessageChanged)
        Q_PROPERTY(int cloneProgressPercent READ cloneProgressPercent NOTIFY cloneProgressPercentChanged)
        // Last failed clone: problem code (see remoteAccessIssueToString, "" when none), the remote
        // host and the raw git output, for the in-app troubleshooting guide and a copyable log.
        Q_PROPERTY(QString cloneIssue READ cloneIssue NOTIFY cloneDiagnosticsChanged)
        Q_PROPERTY(QString cloneIssueHost READ cloneIssueHost NOTIFY cloneDiagnosticsChanged)
        Q_PROPERTY(QString cloneErrorLog READ cloneErrorLog NOTIFY cloneDiagnosticsChanged)
        Q_PROPERTY(
            QString lastCloneDestinationPath READ lastCloneDestinationPath NOTIFY lastCloneDestinationPathChanged)

        Q_PROPERTY(bool showRepositories READ showRepositories WRITE setShowRepositories NOTIFY showRepositoriesChanged)
        Q_PROPERTY(bool showGroups READ showGroups WRITE setShowGroups NOTIFY showGroupsChanged)
        Q_PROPERTY(bool showWorkspaces READ showWorkspaces WRITE setShowWorkspaces NOTIFY showWorkspacesChanged)
        Q_PROPERTY(QStringList groupColorPalette READ groupColorPalette CONSTANT)

    public:
        explicit HomeHubViewModel(gf::repositories::bl::RepositoryService& repoService,
                                  gf::groups::bl::GroupService& groupService,
                                  gf::workspaces::bl::WorkspaceService& workspaceService,
                                  gf::git::bl::GitCloneService* cloneService = nullptr,
                                  QObject* parent = nullptr);
        /// Stops a running clone (kills git) and waits for its thread.
        ~HomeHubViewModel() override;

        [[nodiscard]] RepositoryListModel* repositoryModel() noexcept;
        [[nodiscard]] GroupListModel* groupModel() noexcept;
        [[nodiscard]] WorkspaceListModel* workspaceModel() noexcept;

        [[nodiscard]] QString searchFilter() const noexcept;
        void setSearchFilter(const QString& filter);

        [[nodiscard]] int repositoriesCount() const noexcept;
        [[nodiscard]] int groupsCount() const noexcept;
        [[nodiscard]] int workspacesCount() const noexcept;
        [[nodiscard]] QString statusMessage() const noexcept;
        [[nodiscard]] QString lastError() const noexcept;

        [[nodiscard]] bool isCloning() const noexcept { return m_isCloning; }
        [[nodiscard]] QString cloneStatusMessage() const noexcept { return m_cloneStatusMessage; }
        [[nodiscard]] int cloneProgressPercent() const noexcept { return m_cloneProgressPercent; }
        [[nodiscard]] QString cloneIssue() const noexcept { return m_cloneIssue; }
        [[nodiscard]] QString cloneIssueHost() const noexcept { return m_cloneIssueHost; }
        [[nodiscard]] QString cloneErrorLog() const noexcept { return m_cloneErrorLog; }

        /// Resolves the HTTPS credential for a clone URL: returns a loader run on the clone
        /// thread (it may decrypt a saved token), or an empty function when there is none.
        using HttpsCredentialLoader = std::function<std::optional<gf::git::bl::HttpsCredential>()>;
        using HttpsCredentialResolver = std::function<HttpsCredentialLoader(const QString& remoteUrl)>;
        void setHttpsCredentialResolver(HttpsCredentialResolver resolver) { m_httpsCredentialResolver = std::move(resolver); }
        /// Links the persisted preferences (Home columns visibility, default clone folder).
        /// Optional: without it the values live in memory only.
        void setSettingsViewModel(SettingsViewModel* settings);

        [[nodiscard]] QString lastCloneDestinationPath() const noexcept { return m_lastCloneDestinationPath; }
    Q_INVOKABLE void setLastCloneDestinationPath(const QString& path);
        /// Clone destination folder as typed or picked (path or file:// URL) -> clean path with '/' separators.
        /// A bare drive ("F:", "F:\\") becomes its root "F:/": on Windows "F:" alone means the current folder
        /// of drive F, so "F:" + "repo" would land in the app's working directory.
        [[nodiscard]] static QString normalizeCloneParentPath(const QString& rawParent);

        [[nodiscard]] bool showRepositories() const noexcept { return m_showRepositories; }
        void setShowRepositories(bool show);
        [[nodiscard]] bool showGroups() const noexcept { return m_showGroups; }
        void setShowGroups(bool show);
        [[nodiscard]] bool showWorkspaces() const noexcept { return m_showWorkspaces; }
        void setShowWorkspaces(bool show);

    Q_INVOKABLE void toggleShowRepositories();
    Q_INVOKABLE void toggleShowGroups();
    Q_INVOKABLE void toggleShowWorkspaces();

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void clearFeedback();

    Q_INVOKABLE void openInFileManager(const QString& path);
    Q_INVOKABLE void openInTerminal(const QString& path);

    Q_INVOKABLE void resetCloneState();
    Q_INVOKABLE bool addRepository(const QString& path, const QString& displayName = QString());
    Q_INVOKABLE void cloneRepositoryAsync(const QString& remoteUrl,
                                          const QString& destinationParentFolder,
                                          const QString& directoryName,
                                          const QString& displayName = QString());
    Q_INVOKABLE QString extractRepoNameFromUrl(const QString& url) const;
    Q_INVOKABLE bool reconnectRepository(const QString& repoId, const QString& newPath);
    Q_INVOKABLE bool renameRepository(const QString& repoId, const QString& newDisplayName);
    Q_INVOKABLE bool removeRepository(const QString& repoId);

        [[nodiscard]] QStringList groupColorPalette() const;

    Q_INVOKABLE bool createGroup(const QString& name,
                                 const QStringList& repoIds = {},
                                 const QString& color = QString());
    Q_INVOKABLE bool renameGroup(const QString& groupId, const QString& newName);
    Q_INVOKABLE bool updateGroupColor(const QString& groupId, const QString& color);
    Q_INVOKABLE bool addRepositoryToGroup(const QString& groupId, const QString& repoId);
    Q_INVOKABLE bool removeRepositoryFromGroup(const QString& groupId, const QString& repoId);
    Q_INVOKABLE bool removeGroup(const QString& groupId);

    Q_INVOKABLE bool createWorkspace(const QString& name,
                                     const QStringList& groupIds = {},
                                     const QStringList& repoIds = {},
                                     const QString& color = QString());
    Q_INVOKABLE bool renameWorkspace(const QString& workspaceId, const QString& newName);
    Q_INVOKABLE bool updateWorkspaceColor(const QString& workspaceId, const QString& color);
    Q_INVOKABLE bool removeWorkspace(const QString& workspaceId);
    Q_INVOKABLE bool addRepositoryToWorkspace(const QString& workspaceId, const QString& repoId);
    Q_INVOKABLE bool removeRepositoryFromWorkspace(const QString& workspaceId, const QString& repoId);
    Q_INVOKABLE bool addGroupToWorkspace(const QString& workspaceId, const QString& groupId);
    Q_INVOKABLE bool removeGroupFromWorkspace(const QString& workspaceId, const QString& groupId);

    Q_INVOKABLE bool isRepositoryInGroup(const QString& groupId, const QString& repoId) const;
    Q_INVOKABLE bool isRepositoryInWorkspace(const QString& workspaceId, const QString& repoId) const;
    Q_INVOKABLE bool isGroupInWorkspace(const QString& workspaceId, const QString& groupId) const;
    Q_INVOKABLE QVariantList getAvailableRepositoriesForGroup(const QString& groupId) const;
    Q_INVOKABLE QVariantList getAvailableRepositoriesForWorkspace(const QString& workspaceId) const;
    Q_INVOKABLE QVariantList getAvailableGroupsForRepository(const QString& repoId) const;
    Q_INVOKABLE QVariantList getAvailableGroupsForWorkspace(const QString& workspaceId) const;

    Q_INVOKABLE void openRepository(const QString& repoId);
    Q_INVOKABLE void openGroup(const QString& groupId);
    Q_INVOKABLE void openWorkspace(const QString& workspaceId);

        signals :

        void searchFilterChanged(const QString& filter);
        void repositoriesChanged();
        void groupsChanged();
        void workspacesChanged();
        void statusMessageChanged(const QString& message);

        void isCloningChanged(bool isCloning);
        void cloneStatusMessageChanged(const QString& message);
        void cloneProgressPercentChanged(int percent);
        void cloneDiagnosticsChanged();
        void cloneCompleted(bool success, const QString& message);
        void lastCloneDestinationPathChanged(const QString& path);

        void showRepositoriesChanged(bool show);
        void showGroupsChanged(bool show);
        void showWorkspacesChanged(bool show);

        void repositoryOpened(const QString& repoId, const QString& name, const QString& path);
        void repositoryAdded(const QString& repoName, const QString& path);
        void groupOpened(const QString& groupId, const QString& groupName, const QStringList& repoIds);
        void workspaceOpened(const QString& workspaceId);
        void errorOccurred(const QString& message);
        void lastErrorChanged(const QString& error);

    private:
        void setStatus(const QString& msg);
        void setLastError(const QString& error);
        [[nodiscard]] QVariantMap buildAvailableRepoMap(const gf::repositories::bo::Repository& repo) const;
        template <typename MemberId, typename VectorMemberFn>
        bool addMemberToWorkspace(const QString& workspaceId,
                                  const QString& memberIdStr,
                                  VectorMemberFn memberVector,
                                  const QString& invalidParamMsg,
                                  const QString& alreadyPresentMsg,
                                  const QString& addedMsgTemplate);

        gf::repositories::bl::RepositoryService& m_repoService;
        gf::groups::bl::GroupService& m_groupService;
        gf::workspaces::bl::WorkspaceService& m_workspaceService;
        gf::git::bl::GitCloneService* m_cloneService{nullptr};

        std::unique_ptr<RepositoryListModel> m_repoModel;
        std::unique_ptr<GroupListModel> m_groupModel;
        std::unique_ptr<WorkspaceListModel> m_workspaceModel;

        QString m_searchFilter;
        QString m_statusMessage;
        QString m_lastError;

        bool m_isCloning{false};
        // The clone runs here (never detached): the destructor stops it and joins, so the thread cannot
        // outlive this object or the services, the vault and the clone service it uses
        std::jthread m_cloneThread;
        QString m_cloneStatusMessage;
        int m_cloneProgressPercent{0};
        QString m_cloneIssue;
        HttpsCredentialResolver m_httpsCredentialResolver;
        QString m_cloneIssueHost;
        QString m_cloneErrorLog;
        void setCloneDiagnostics(const QString& issue, const QString& host, const QString& log);
        QString m_lastCloneDestinationPath;
        SettingsViewModel* m_settings{nullptr};
        void setColumnVisible(gf::settings::bo::HomeColumn column, bool show);
        void applyColumnVisibility(gf::settings::bo::HomeColumn column, bool show);
        bool m_showRepositories{true};
        bool m_showGroups{true};
        bool m_showWorkspaces{true};
    };
} // namespace gf::desktop
