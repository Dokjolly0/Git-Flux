#include "desktop/viewmodels/home_hub_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"

#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/repositories/bo/repository.hpp"
#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/groups/bo/group.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "core/modules/workspaces/bo/workspace.hpp"

#include <QUrl>
#include <QCoreApplication>

namespace gf::desktop
{
    HomeHubViewModel::HomeHubViewModel(gf::repositories::bl::RepositoryService& repoService,
                                       gf::groups::bl::GroupService& groupService,
                                       gf::workspaces::bl::WorkspaceService& workspaceService,
                                       gf::git::bl::GitCloneService* cloneService,
                                       QObject* parent)
        : QObject(parent),
          m_repoService(repoService),
          m_groupService(groupService),
          m_workspaceService(workspaceService),
          m_cloneService(cloneService),
          m_repoModel(std::make_unique<RepositoryListModel>(this)),
          m_groupModel(std::make_unique<GroupListModel>(this)),
          m_workspaceModel(std::make_unique<WorkspaceListModel>(this))
    {
        // Fallback suggestion until a persisted default arrives via setSettingsViewModel().
        auto allRepos = m_repoService.getAllRepositories();
        if (allRepos.has_value() && !allRepos->empty())
        {
            m_lastCloneDestinationPath = normalizeCloneParentPath(
                QString::fromStdString(allRepos->front().localPath.parent_path().string()));
        }
        refreshAll();
    }

    RepositoryListModel* HomeHubViewModel::repositoryModel() noexcept
    {
        return m_repoModel.get();
    }

    GroupListModel* HomeHubViewModel::groupModel() noexcept
    {
        return m_groupModel.get();
    }

    WorkspaceListModel* HomeHubViewModel::workspaceModel() noexcept
    {
        return m_workspaceModel.get();
    }

    QString HomeHubViewModel::searchFilter() const noexcept
    {
        return m_searchFilter;
    }

    void HomeHubViewModel::setSearchFilter(const QString& filter)
    {
        if (m_searchFilter != filter)
        {
            m_searchFilter = filter;
            emit searchFilterChanged(m_searchFilter);
            refreshAll();
        }
    }

    int HomeHubViewModel::repositoriesCount() const noexcept
    {
        return m_repoModel->rowCount();
    }

    int HomeHubViewModel::groupsCount() const noexcept
    {
        return m_groupModel->rowCount();
    }

    int HomeHubViewModel::workspacesCount() const noexcept
    {
        return m_workspaceModel->rowCount();
    }

    QString HomeHubViewModel::statusMessage() const noexcept
    {
        return m_statusMessage;
    }

    QString HomeHubViewModel::lastError() const noexcept
    {
        return m_lastError;
    }

    void HomeHubViewModel::clearFeedback()
    {
        setLastError(QString());
        setStatus(QString());
    }

    void HomeHubViewModel::setStatus(const QString& msg)
    {
        m_statusMessage = msg;
        emit statusMessageChanged(m_statusMessage);
    }

    void HomeHubViewModel::setLastError(const QString& error)
    {
        if (m_lastError != error)
        {
            m_lastError = error;
            emit lastErrorChanged(m_lastError);
        }
    }

    void HomeHubViewModel::refreshAll()
    {
        // 1. Repositories
        auto allReposResult = m_repoService.getAllRepositories();
        std::vector<gf::repositories::bo::Repository> filteredRepos;

        if (allReposResult)
        {
            auto allRepos = std::move(*allReposResult);
            filteredRepos.reserve(allRepos.size());

            for (auto& repo : allRepos)
            {
                auto statusResult = m_repoService.checkRepositoryStatus(repo.id);
                if (statusResult)
                {
                    repo.pathStatus = statusResult->pathStatus;
                }

                if (m_searchFilter.isEmpty())
                {
                    filteredRepos.push_back(std::move(repo));
                }
                else
                {
                    const QString name = QString::fromStdString(repo.displayName);
                    const QString path = QString::fromStdString(repo.localPath.string());
                    if (name.contains(m_searchFilter, Qt::CaseInsensitive) ||
                        path.contains(m_searchFilter, Qt::CaseInsensitive))
                    {
                        filteredRepos.push_back(std::move(repo));
                    }
                }
            }
        }
        m_repoModel->setRepositories(filteredRepos);
        emit repositoriesChanged();

        // 2. Groups
        auto allGroupsResult = m_groupService.getAllGroups();
        std::vector<gf::groups::bo::Group> filteredGroups;

        if (allGroupsResult)
        {
            auto allGroups = std::move(*allGroupsResult);
            filteredGroups.reserve(allGroups.size());

            for (auto& grp : allGroups)
            {
                if (m_searchFilter.isEmpty())
                {
                    filteredGroups.push_back(std::move(grp));
                }
                else
                {
                    const QString name = QString::fromStdString(grp.name);
                    if (name.contains(m_searchFilter, Qt::CaseInsensitive))
                    {
                        filteredGroups.push_back(std::move(grp));
                    }
                }
            }
        }
        m_groupModel->setGroups(filteredGroups, &m_repoService);
        emit groupsChanged();

        // 3. Workspaces
        auto allWorkspacesResult = m_workspaceService.getAllWorkspaces();
        std::vector<gf::workspaces::bo::Workspace> filteredWorkspaces;

        if (allWorkspacesResult)
        {
            auto allWorkspaces = std::move(*allWorkspacesResult);
            filteredWorkspaces.reserve(allWorkspaces.size());

            for (auto& ws : allWorkspaces)
            {
                if (m_searchFilter.isEmpty())
                {
                    filteredWorkspaces.push_back(std::move(ws));
                }
                else
                {
                    const QString name = QString::fromStdString(ws.name);
                    if (name.contains(m_searchFilter, Qt::CaseInsensitive))
                    {
                        filteredWorkspaces.push_back(std::move(ws));
                    }
                }
            }
        }
        m_workspaceModel->setWorkspaces(filteredWorkspaces, m_workspaceService, &m_groupService);
        emit workspacesChanged();
    }

    bool HomeHubViewModel::addRepository(const QString& path, const QString& displayName)
    {
        QString cleanPath = path.trimmed();
        if (cleanPath.isEmpty())
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "The repository path cannot be empty");
            setLastError(err);
            setStatus(err);
            emit errorOccurred(err);
            return false;
        }

        // Convert QUrl if needed (e.g. from QML FolderDialog file:///path)
        if (cleanPath.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
        {
            const QUrl url(cleanPath);
            if (url.isValid() && url.isLocalFile() && !url.toLocalFile().startsWith(QLatin1String("//")))
            {
                cleanPath = url.toLocalFile();
            }
            else
            {
                if (cleanPath.startsWith(QLatin1String("file:///"), Qt::CaseInsensitive))
                {
                    cleanPath = cleanPath.sliced(8);
                }
                else if (cleanPath.startsWith(QLatin1String("file://"), Qt::CaseInsensitive))
                {
                    cleanPath = cleanPath.sliced(7);
                }
#ifndef _WIN32
                if (!cleanPath.startsWith(QLatin1Char('/')))
                {
                    cleanPath.prepend(QLatin1Char('/'));
                }
#endif
            }
        }

        while (cleanPath.length() > 1 && (cleanPath.endsWith(QLatin1Char('/')) || cleanPath.
            endsWith(QLatin1Char('\\'))))
        {
            cleanPath.chop(1);
        }

        gf::repositories::bl::RegisterRepositoryRequest req;
        req.localPath = std::filesystem::path(cleanPath.toStdString());
        if (!displayName.trimmed().isEmpty())
        {
            req.displayName = displayName.trimmed().toStdString();
        }

        auto result = m_repoService.registerRepository(req);
        if (!result)
        {
            QString errStr;
            switch (result.error().kind)
            {
            case gf::repositories::bl::RepositoryServiceError::Kind::PathNotFound:
                errStr = QCoreApplication::translate("HomeHubViewModel", "Path not found: %1\nCheck that the folder exists on disk.")
                    .arg(cleanPath);
                break;
            case gf::repositories::bl::RepositoryServiceError::Kind::NotAGitRepository:
                errStr = QCoreApplication::translate("HomeHubViewModel", "The specified folder does not contain a valid Git repository: %1\nNo '.git' directory found.")
                    .arg(cleanPath);
                break;
            case gf::repositories::bl::RepositoryServiceError::Kind::AlreadyRegistered:
                errStr = QCoreApplication::translate("HomeHubViewModel", "This repository is already registered in the Git Flux catalog.");
                break;
            default:
                errStr = QCoreApplication::translate("HomeHubViewModel", "Error while registering the repository: ") +
                    translateCoreMessage(result.error().message);
                break;
            }
            setLastError(errStr);
            setStatus(errStr);
            emit errorOccurred(errStr);
            return false;
        }

        const QString repoName = QString::fromStdString(result->displayName);
        const QString repoSavedPath = QString::fromStdString(result->localPath.string());
        const QString successMsg = QCoreApplication::translate("HomeHubViewModel", "Repository '%1' added successfully!").arg(repoName);

        setStatus(successMsg);
        setLastError(QString());

        emit repositoryAdded(repoName, repoSavedPath);
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::reconnectRepository(const QString& repoId, const QString& newPath)
    {
        if (repoId.trimmed().isEmpty() || newPath.trimmed().isEmpty())
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Invalid parameters for reconnection");
            setLastError(err);
            setStatus(err);
            emit errorOccurred(err);
            return false;
        }

        QString cleanPath = newPath.trimmed();
        const QUrl url(cleanPath);
        if (url.isLocalFile())
        {
            cleanPath = url.toLocalFile();
        }
        else if (cleanPath.startsWith(QLatin1String("file://")))
        {
            cleanPath = cleanPath.sliced(7);
        }
        while (cleanPath.length() > 1 && (cleanPath.endsWith(QLatin1Char('/')) || cleanPath.
            endsWith(QLatin1Char('\\'))))
        {
            cleanPath.chop(1);
        }

        auto result = m_repoService.reconnectRepositoryPath(
            gf::repositories::bo::RepositoryId{repoId.toStdString()},
            std::filesystem::path(cleanPath.toStdString())
        );

        if (!result)
        {
            QString errStr;
            switch (result.error().kind)
            {
            case gf::repositories::bl::RepositoryServiceError::Kind::PathNotFound:
                errStr = QCoreApplication::translate("HomeHubViewModel", "New path not found on the filesystem: %1").arg(cleanPath);
                break;
            case gf::repositories::bl::RepositoryServiceError::Kind::NotAGitRepository:
                errStr = QCoreApplication::translate("HomeHubViewModel", "The new path does not contain a valid Git repository: %1").arg(cleanPath);
                break;
            default:
                errStr = QCoreApplication::translate("HomeHubViewModel", "Unable to reconnect the repository: ") +
                    translateCoreMessage(result.error().message);
                break;
            }
            setLastError(errStr);
            setStatus(errStr);
            emit errorOccurred(errStr);
            return false;
        }

        const QString successMsg = QCoreApplication::translate("HomeHubViewModel", "Repository '%1' reconnected successfully!").arg(
            QString::fromStdString(result->displayName));
        setStatus(successMsg);
        setLastError(QString());
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::removeRepository(const QString& repoId)
    {
        auto result = m_repoService.unregisterRepository(gf::repositories::bo::RepositoryId{repoId.toStdString()});
        if (!result)
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Unable to remove the repository from the catalog"));
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Repository removed from the catalog"));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::renameRepository(const QString& repoId, const QString& newDisplayName)
    {
        if (repoId.trimmed().isEmpty())
        {
            return false;
        }
        auto res = m_repoService.updateDisplayName(
            gf::repositories::bo::RepositoryId{repoId.toStdString()},
            newDisplayName.trimmed().toStdString()
        );
        if (!res)
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Repository rename error: ") + QString::fromStdString(
                res.error().message);
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        const QString successMsg = QCoreApplication::translate("HomeHubViewModel", "Repository renamed to: %1").arg(
            QString::fromStdString(res->displayName));
        setStatus(successMsg);
        refreshAll();
        return true;
    }

    void HomeHubViewModel::openRepository(const QString& repoId)
    {
        auto repoResult = m_repoService.getRepository(gf::repositories::bo::RepositoryId{repoId.toStdString()});
        if (!repoResult || !repoResult->has_value())
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Repository not found"));
            return;
        }

        const auto& repo = **repoResult;
        (void)m_repoService.touchLastAccessed(repo.id);
        emit repositoryOpened(repoId, QString::fromStdString(repo.displayName),
                              QString::fromStdString(repo.localPath.string()));
    }
} // namespace gf::desktop
