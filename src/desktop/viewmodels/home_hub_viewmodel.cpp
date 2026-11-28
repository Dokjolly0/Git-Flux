#include "desktop/viewmodels/home_hub_viewmodel.hpp"

#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/repositories/bo/repository.hpp"
#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/groups/bo/group.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "core/modules/workspaces/bo/workspace.hpp"

#include <QSettings>
#include <QUrl>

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
        QSettings settings;
        m_lastCloneDestinationPath = settings.value(QStringLiteral("clone/lastDestinationParentFolder"), QString()).
                                              toString();
        if (m_lastCloneDestinationPath.isEmpty())
        {
            auto allRepos = m_repoService.getAllRepositories();
            if (allRepos.has_value() && !allRepos->empty())
            {
                m_lastCloneDestinationPath = QString::fromStdString(allRepos->front().localPath.parent_path().string());
            }
        }
        m_showRepositories = settings.value(QStringLiteral("home/showRepositories"), true).toBool();
        m_showGroups = settings.value(QStringLiteral("home/showGroups"), true).toBool();
        m_showWorkspaces = settings.value(QStringLiteral("home/showWorkspaces"), true).toBool();
        if (!m_showRepositories && !m_showGroups && !m_showWorkspaces)
        {
            m_showRepositories = true;
            m_showGroups = true;
            m_showWorkspaces = true;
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
            const QString err = QStringLiteral("Il percorso del repository non può essere vuoto");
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
                errStr = QStringLiteral("Percorso non trovato: %1\nVerifica che la cartella esista su disco.")
                    .arg(cleanPath);
                break;
            case gf::repositories::bl::RepositoryServiceError::Kind::NotAGitRepository:
                errStr = QStringLiteral(
                        "La cartella specificata non contiene un repository Git valido: %1\nNessuna directory '.git' trovata.")
                    .arg(cleanPath);
                break;
            case gf::repositories::bl::RepositoryServiceError::Kind::AlreadyRegistered:
                errStr = QStringLiteral("Questo repository è già registrato nel catalogo di Git Flux.");
                break;
            default:
                errStr = QStringLiteral("Errore durante la registrazione del repository: ") +
                    QString::fromStdString(result.error().message);
                break;
            }
            setLastError(errStr);
            setStatus(errStr);
            emit errorOccurred(errStr);
            return false;
        }

        const QString repoName = QString::fromStdString(result->displayName);
        const QString repoSavedPath = QString::fromStdString(result->localPath.string());
        const QString successMsg = QStringLiteral("Repository '%1' aggiunto con successo!").arg(repoName);

        setStatus(successMsg);
        setLastError(QString());

        emit repositoryAdded(repoName, repoSavedPath);
        refreshAll();
        return true;
    }

    void HomeHubViewModel::setShowRepositories(bool show)
    {
        if (m_showRepositories == show) return;
        if (!show && !m_showGroups && !m_showWorkspaces) return; // Prevent disabling all 3
        m_showRepositories = show;
        QSettings settings;
        settings.setValue(QStringLiteral("home/showRepositories"), m_showRepositories);
        emit showRepositoriesChanged(m_showRepositories);
    }

    void HomeHubViewModel::setShowGroups(bool show)
    {
        if (m_showGroups == show) return;
        if (!show && !m_showRepositories && !m_showWorkspaces) return; // Prevent disabling all 3
        m_showGroups = show;
        QSettings settings;
        settings.setValue(QStringLiteral("home/showGroups"), m_showGroups);
        emit showGroupsChanged(m_showGroups);
    }

    void HomeHubViewModel::setShowWorkspaces(bool show)
    {
        if (m_showWorkspaces == show) return;
        if (!show && !m_showRepositories && !m_showGroups) return; // Prevent disabling all 3
        m_showWorkspaces = show;
        QSettings settings;
        settings.setValue(QStringLiteral("home/showWorkspaces"), m_showWorkspaces);
        emit showWorkspacesChanged(m_showWorkspaces);
    }

    void HomeHubViewModel::toggleShowRepositories()
    {
        setShowRepositories(!m_showRepositories);
    }

    void HomeHubViewModel::toggleShowGroups()
    {
        setShowGroups(!m_showGroups);
    }

    void HomeHubViewModel::toggleShowWorkspaces()
    {
        setShowWorkspaces(!m_showWorkspaces);
    }

    bool HomeHubViewModel::reconnectRepository(const QString& repoId, const QString& newPath)
    {
        if (repoId.trimmed().isEmpty() || newPath.trimmed().isEmpty())
        {
            const QString err = QStringLiteral("Parametri non validi per la riconnessione");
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
                errStr = QStringLiteral("Nuovo percorso non trovato sul filesystem: %1").arg(cleanPath);
                break;
            case gf::repositories::bl::RepositoryServiceError::Kind::NotAGitRepository:
                errStr = QStringLiteral("Il nuovo percorso non contiene un repository Git valido: %1").arg(cleanPath);
                break;
            default:
                errStr = QStringLiteral("Impossibile ricollegare il repository: ") +
                    QString::fromStdString(result.error().message);
                break;
            }
            setLastError(errStr);
            setStatus(errStr);
            emit errorOccurred(errStr);
            return false;
        }

        const QString successMsg = QStringLiteral("Repository '%1' ricollegato con successo!").arg(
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
            emit errorOccurred(QStringLiteral("Impossibile rimuovere il repository dal catalogo"));
            return false;
        }

        setStatus(QStringLiteral("Repository rimosso dal catalogo"));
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
            const QString err = QStringLiteral("Errore rinomina repository: ") + QString::fromStdString(
                res.error().message);
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        const QString successMsg = QStringLiteral("Repository rinominato in: %1").arg(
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
            emit errorOccurred(QStringLiteral("Repository non trovato"));
            return;
        }

        const auto& repo = **repoResult;
        (void)m_repoService.touchLastAccessed(repo.id);
        emit repositoryOpened(repoId, QString::fromStdString(repo.displayName),
                              QString::fromStdString(repo.localPath.string()));
    }
} // namespace gf::desktop
