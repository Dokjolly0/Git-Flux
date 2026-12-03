#include "desktop/viewmodels/home_hub_viewmodel.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/i18n/core_message_translator.hpp"

#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/groups/bo/group.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/repositories/bo/repository.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "core/modules/workspaces/bo/workspace.hpp"

#include <algorithm>
#include <optional>
#include <vector>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
        QVariantMap buildAvailableGroupMap(const gf::groups::bo::Group& grp)
        {
            QVariantMap map;
            map[QStringLiteral("id")] = QString::fromStdString(grp.id.value());
            map[QStringLiteral("name")] = QString::fromStdString(grp.name);
            const auto col = grp.resolvedColor();
            map[QStringLiteral("groupColor")] = QString::fromUtf8(col.data(), static_cast<qsizetype>(col.size()));
            map[QStringLiteral("repositoryCount")] = static_cast<int>(grp.repositoryIds.size());
            return map;
        }
    } // namespace

    QStringList HomeHubViewModel::groupColorPalette() const
    {
        QStringList palette;
        palette.reserve(static_cast<qsizetype>(gf::groups::bo::kDefaultGroupPalette.size()));
        for (const auto hex : gf::groups::bo::kDefaultGroupPalette)
        {
            palette.append(QString::fromUtf8(hex.data(), static_cast<qsizetype>(hex.size())));
        }
        return palette;
    }

    bool HomeHubViewModel::createGroup(const QString& name, const QStringList& repoIds, const QString& color)
    {
        if (name.trimmed().isEmpty())
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "The group name cannot be empty"));
            return false;
        }

        std::vector<gf::repositories::bo::RepositoryId> ids;
        ids.reserve(static_cast<size_t>(repoIds.size()));
        for (const auto& id : repoIds)
        {
            ids.push_back(gf::repositories::bo::RepositoryId{id.toStdString()});
        }

        auto result = m_groupService.createGroup(name.trimmed().toStdString(), ids, color.trimmed().toStdString());
        if (!result)
        {
            if (result.error().kind == gf::groups::bl::GroupServiceError::Kind::DuplicateName)
            {
                emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "A group with this name already exists"));
            }
            else
            {
                emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Error while creating the group: ") +
                    translateCoreMessage(result.error().message));
            }
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Group '%1' created").arg(name));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::removeGroup(const QString& groupId)
    {
        auto result = m_groupService.deleteGroup(gf::groups::bo::GroupId{groupId.toStdString()});
        if (!result)
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Unable to delete the group"));
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Group deleted"));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::createWorkspace(const QString& name,
                                           const QStringList& groupIds,
                                           const QStringList& repoIds,
                                           const QString& color)
    {
        if (name.trimmed().isEmpty())
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "The workspace name cannot be empty"));
            return false;
        }

        std::vector<gf::groups::bo::GroupId> grpVector;
        grpVector.reserve(static_cast<size_t>(groupIds.size()));
        for (const auto& gid : groupIds)
        {
            grpVector.push_back(gf::groups::bo::GroupId{gid.toStdString()});
        }

        std::vector<gf::repositories::bo::RepositoryId> repoVector;
        repoVector.reserve(static_cast<size_t>(repoIds.size()));
        for (const auto& rid : repoIds)
        {
            repoVector.push_back(gf::repositories::bo::RepositoryId{rid.toStdString()});
        }

        auto result = m_workspaceService.createWorkspace(name.trimmed().toStdString(),
                                                         grpVector,
                                                         repoVector,
                                                         color.trimmed().toStdString());
        if (!result)
        {
            if (result.error().kind == gf::workspaces::bl::WorkspaceServiceError::Kind::DuplicateName)
            {
                emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "A workspace with this name already exists"));
            }
            else
            {
                emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Error while creating the workspace: ") +
                    translateCoreMessage(result.error().message));
            }
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Workspace '%1' created").arg(name));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::renameWorkspace(const QString& workspaceId, const QString& newName)
    {
        if (workspaceId.trimmed().isEmpty() || newName.trimmed().isEmpty())
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "The workspace name cannot be empty");
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        auto res = m_workspaceService.renameWorkspace(
            gf::workspaces::bo::WorkspaceId{workspaceId.trimmed().toStdString()},
            newName.trimmed().toStdString()
        );
        if (!res)
        {
            QString err;
            if (res.error().kind == gf::workspaces::bl::WorkspaceServiceError::Kind::DuplicateName)
            {
                err = QCoreApplication::translate("HomeHubViewModel", "A workspace with this name already exists");
            }
            else
            {
                err = QCoreApplication::translate("HomeHubViewModel", "Workspace rename error: ") + translateCoreMessage(res.error().message);
            }
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        const QString successMsg = QCoreApplication::translate("HomeHubViewModel", "Workspace renamed to: %1").arg(QString::fromStdString(res->name));
        setStatus(successMsg);
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::updateWorkspaceColor(const QString& workspaceId, const QString& color)
    {
        if (workspaceId.trimmed().isEmpty())
        {
            return false;
        }

        auto res = m_workspaceService.updateWorkspaceColor(
            gf::workspaces::bo::WorkspaceId{workspaceId.trimmed().toStdString()},
            color.trimmed().toStdString()
        );
        if (!res)
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Workspace color update error: ") +
                translateCoreMessage(res.error().message);
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Color of workspace '%1' updated").arg(QString::fromStdString(res->name)));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::removeWorkspace(const QString& workspaceId)
    {
        auto result = m_workspaceService.deleteWorkspace(gf::workspaces::bo::WorkspaceId{workspaceId.toStdString()});
        if (!result)
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Unable to delete the workspace"));
            return false;
        }

        setStatus(QStringLiteral("Workspace eliminato"));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::renameGroup(const QString& groupId, const QString& newName)
    {
        if (groupId.trimmed().isEmpty() || newName.trimmed().isEmpty())
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "The group name cannot be empty");
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        auto res = m_groupService.renameGroup(
            gf::groups::bo::GroupId{groupId.toStdString()},
            newName.trimmed().toStdString()
        );
        if (!res)
        {
            QString err;
            if (res.error().kind == gf::groups::bl::GroupServiceError::Kind::DuplicateName)
            {
                err = QCoreApplication::translate("HomeHubViewModel", "A group with this name already exists");
            }
            else
            {
                err = QCoreApplication::translate("HomeHubViewModel", "Group rename error: ") + translateCoreMessage(res.error().message);
            }
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        const QString successMsg = QCoreApplication::translate("HomeHubViewModel", "Group renamed to: %1").arg(QString::fromStdString(res->name));
        setStatus(successMsg);
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::updateGroupColor(const QString& groupId, const QString& color)
    {
        if (groupId.trimmed().isEmpty())
        {
            return false;
        }

        auto res = m_groupService.updateGroupColor(
            gf::groups::bo::GroupId{groupId.toStdString()},
            color.trimmed().toStdString()
        );
        if (!res)
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Group color update error: ") +
                translateCoreMessage(res.error().message);
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Color of group '%1' updated").arg(QString::fromStdString(res->name)));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::addRepositoryToGroup(const QString& groupId, const QString& repoId)
    {
        if (groupId.trimmed().isEmpty() || repoId.trimmed().isEmpty())
        {
            return false;
        }

        auto res = m_groupService.addRepositoryToGroup(
            gf::groups::bo::GroupId{groupId.toStdString()},
            gf::repositories::bo::RepositoryId{repoId.toStdString()}
        );
        if (!res)
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Error associating the repository with the group: ") +
                translateCoreMessage(res.error().message);
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Repository added to the group"));
        refreshAll();
        return true;
    }

    bool HomeHubViewModel::removeRepositoryFromGroup(const QString& groupId, const QString& repoId)
    {
        if (groupId.trimmed().isEmpty() || repoId.trimmed().isEmpty())
        {
            return false;
        }

        auto res = m_groupService.removeRepositoryFromGroup(
            gf::groups::bo::GroupId{groupId.toStdString()},
            gf::repositories::bo::RepositoryId{repoId.toStdString()}
        );
        if (!res)
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Error removing the repository from the group: ") +
                translateCoreMessage(res.error().message);
            setLastError(err);
            emit errorOccurred(err);
            return false;
        }

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Repository removed from the group"));
        refreshAll();
        return true;
    }

    void HomeHubViewModel::openGroup(const QString& groupId)
    {
        auto grpResult = m_groupService.getGroup(gf::groups::bo::GroupId{groupId.toStdString()});
        if (!grpResult || !grpResult->has_value())
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Group not found"));
            return;
        }
        const auto& grp = **grpResult;
        const QString groupName = QString::fromStdString(grp.name);
        QStringList repoIds;
        repoIds.reserve(static_cast<qsizetype>(grp.repositoryIds.size()));
        for (const auto& rId : grp.repositoryIds)
        {
            repoIds.append(QString::fromStdString(rId.value()));
        }
        emit groupOpened(groupId, groupName, repoIds);
    }

    void HomeHubViewModel::openWorkspace(const QString& workspaceId)
    {
        auto wsResult = m_workspaceService.getWorkspace(gf::workspaces::bo::WorkspaceId{workspaceId.toStdString()});
        if (!wsResult || !wsResult->has_value())
        {
            emit errorOccurred(QCoreApplication::translate("HomeHubViewModel", "Workspace not found"));
            return;
        }
        emit workspaceOpened(workspaceId);
    }

    bool HomeHubViewModel::isRepositoryInGroup(const QString& groupId, const QString& repoId) const
    {
        const auto gId = groupId.trimmed().toStdString();
        const auto rId = repoId.trimmed().toStdString();
        if (gId.empty() || rId.empty()) return false;

        auto grpOpt = m_groupService.getGroup(gf::groups::bo::GroupId{gId});
        if (!grpOpt || !grpOpt->has_value()) return false;

        const auto& repoIds = (*grpOpt)->repositoryIds;
        return std::find(repoIds.begin(), repoIds.end(), gf::repositories::bo::RepositoryId{rId}) != repoIds.end();
    }

    bool HomeHubViewModel::isRepositoryInWorkspace(const QString& workspaceId, const QString& repoId) const
    {
        const auto wsId = workspaceId.trimmed().toStdString();
        const auto rId = repoId.trimmed().toStdString();
        if (wsId.empty() || rId.empty()) return false;

        auto reposExpected = m_workspaceService.resolveWorkspaceRepositories(gf::workspaces::bo::WorkspaceId{wsId});
        if (!reposExpected) return false;

        for (const auto& r : *reposExpected)
        {
            if (r.id.value() == rId)
            {
                return true;
            }
        }
        return false;
    }

    QVariantList HomeHubViewModel::getAvailableRepositoriesForGroup(const QString& groupId) const
    {
        QVariantList list;
        const auto gId = groupId.trimmed().toStdString();
        if (gId.empty()) return list;

        auto grpOpt = m_groupService.getGroup(gf::groups::bo::GroupId{gId});
        if (!grpOpt || !grpOpt->has_value()) return list;

        const auto& existingRepoIds = (*grpOpt)->repositoryIds;
        auto allRepos = m_repoService.getAllRepositories();
        if (!allRepos) return list;

        for (const auto& repo : *allRepos)
        {
            const bool alreadyInGroup =
                std::find(existingRepoIds.begin(), existingRepoIds.end(), repo.id) != existingRepoIds.end();
            if (!alreadyInGroup)
            {
                list.append(buildAvailableRepoMap(repo));
            }
        }
        return list;
    }

    QVariantMap HomeHubViewModel::buildAvailableRepoMap(const gf::repositories::bo::Repository& repo) const
    {
        QVariantMap map;
        const QString rIdQStr = QString::fromStdString(repo.id.value());
        map[QStringLiteral("id")] = rIdQStr;
        map[QStringLiteral("displayName")] = QString::fromStdString(repo.displayName);
        map[QStringLiteral("localPath")] = pathToQString(repo.localPath);
        const auto cached = m_repoModel ? m_repoModel->findById(rIdQStr) : std::nullopt;
        map[QStringLiteral("branch")] = cached ? cached->branch : QString();
        map[QStringLiteral("isMissing")] = (repo.pathStatus == gf::repositories::bo::RepositoryPathStatus::Missing);
        return map;
    }

    template <typename MemberId, typename VectorMemberFn>
    bool HomeHubViewModel::addMemberToWorkspace(const QString& workspaceId,
                                                const QString& memberIdStr,
                                                VectorMemberFn memberVector,
                                                const QString& invalidParamMsg,
                                                const QString& alreadyPresentMsg,
                                                const QString& addedMsgTemplate)
    {
        const auto wsIdStr = workspaceId.trimmed().toStdString();
        const auto mIdStr = memberIdStr.trimmed().toStdString();
        auto failWith = [this](const QString& err) -> bool
        {
            setLastError(err);
            emit errorOccurred(err);
            return false;
        };

        if (wsIdStr.empty() || mIdStr.empty())
        {
            return failWith(invalidParamMsg);
        }

        auto wsOptExp = m_workspaceService.getWorkspace(gf::workspaces::bo::WorkspaceId{wsIdStr});
        if (!wsOptExp || !wsOptExp->has_value())
        {
            return failWith(QCoreApplication::translate("HomeHubViewModel", "Workspace not found."));
        }

        auto ws = **wsOptExp;
        MemberId targetId{mIdStr};
        auto& vec = memberVector(ws);
        if (std::find(vec.begin(), vec.end(), targetId) != vec.end())
        {
            return failWith(alreadyPresentMsg);
        }

        vec.push_back(std::move(targetId));
        if (auto updateRes = m_workspaceService.updateWorkspaceComposition(ws.id, ws.groupIds, ws.directRepositoryIds);
            !updateRes)
        {
            return failWith(QCoreApplication::translate("HomeHubViewModel", "Unable to update the workspace composition."));
        }

        setStatus(addedMsgTemplate.arg(QString::fromStdString(ws.name)));
        refreshAll();
        emit workspacesChanged();
        return true;
    }

    QVariantList HomeHubViewModel::getAvailableRepositoriesForWorkspace(const QString& workspaceId) const
    {
        QVariantList list;
        const auto wsId = workspaceId.trimmed().toStdString();
        if (wsId.empty()) return list;

        auto resolved = m_workspaceService.resolveWorkspaceRepositories(gf::workspaces::bo::WorkspaceId{wsId});
        std::vector<std::string> existingIds;
        if (resolved)
        {
            for (const auto& r : *resolved)
            {
                existingIds.push_back(r.id.value());
            }
        }

        auto allRepos = m_repoService.getAllRepositories();
        if (!allRepos) return list;

        for (const auto& repo : *allRepos)
        {
            const bool alreadyInWs =
                std::find(existingIds.begin(), existingIds.end(), repo.id.value()) != existingIds.end();
            if (!alreadyInWs)
            {
                list.append(buildAvailableRepoMap(repo));
            }
        }
        return list;
    }

    QVariantList HomeHubViewModel::getAvailableGroupsForRepository(const QString& repoId) const
    {
        QVariantList list;
        const auto rId = repoId.trimmed().toStdString();
        if (rId.empty()) return list;

        auto allGroups = m_groupService.getAllGroups();
        if (!allGroups) return list;

        for (const auto& grp : *allGroups)
        {
            const bool containsRepo = std::find(grp.repositoryIds.begin(), grp.repositoryIds.end(),
                                                gf::repositories::bo::RepositoryId{rId}) != grp.repositoryIds.end();
            if (!containsRepo)
            {
                list.append(buildAvailableGroupMap(grp));
            }
        }
        return list;
    }

    bool HomeHubViewModel::addRepositoryToWorkspace(const QString& workspaceId, const QString& repoId)
    {
        return addMemberToWorkspace<gf::repositories::bo::RepositoryId>(
            workspaceId, repoId,
            [](auto& ws) -> auto& { return ws.directRepositoryIds; },
            QCoreApplication::translate("HomeHubViewModel", "Invalid parameters for adding to the workspace."),
            QCoreApplication::translate("HomeHubViewModel", "The repository is already part of this workspace."),
            QCoreApplication::translate("HomeHubViewModel", "Repository added to workspace '%1'"));
    }

    bool HomeHubViewModel::removeRepositoryFromWorkspace(const QString& workspaceId, const QString& repoId)
    {
        const auto wsIdStr = workspaceId.trimmed().toStdString();
        const auto rIdStr = repoId.trimmed().toStdString();
        if (wsIdStr.empty() || rIdStr.empty()) return false;

        auto wsOptExp = m_workspaceService.getWorkspace(gf::workspaces::bo::WorkspaceId{wsIdStr});
        if (!wsOptExp || !wsOptExp->has_value()) return false;

        auto ws = **wsOptExp;
        gf::repositories::bo::RepositoryId targetRepoId{rIdStr};
        auto it = std::find(ws.directRepositoryIds.begin(), ws.directRepositoryIds.end(), targetRepoId);
        if (it == ws.directRepositoryIds.end()) return false;

        ws.directRepositoryIds.erase(it);
        auto updateRes = m_workspaceService.updateWorkspaceComposition(ws.id, ws.groupIds, ws.directRepositoryIds);
        if (!updateRes) return false;

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Repository removed from the workspace"));
        refreshAll();
        emit workspacesChanged();
        return true;
    }

    bool HomeHubViewModel::addGroupToWorkspace(const QString& workspaceId, const QString& groupId)
    {
        return addMemberToWorkspace<gf::groups::bo::GroupId>(
            workspaceId, groupId,
            [](auto& ws) -> auto& { return ws.groupIds; },
            QCoreApplication::translate("HomeHubViewModel", "Invalid parameters for adding the group to the workspace."),
            QCoreApplication::translate("HomeHubViewModel", "The group is already part of this workspace."),
            QCoreApplication::translate("HomeHubViewModel", "Group added to workspace '%1'"));
    }

    bool HomeHubViewModel::removeGroupFromWorkspace(const QString& workspaceId, const QString& groupId)
    {
        const auto wsIdStr = workspaceId.trimmed().toStdString();
        const auto gIdStr = groupId.trimmed().toStdString();
        if (wsIdStr.empty() || gIdStr.empty()) return false;

        auto wsOptExp = m_workspaceService.getWorkspace(gf::workspaces::bo::WorkspaceId{wsIdStr});
        if (!wsOptExp || !wsOptExp->has_value()) return false;

        auto ws = **wsOptExp;
        gf::groups::bo::GroupId targetGrpId{gIdStr};
        auto it = std::find(ws.groupIds.begin(), ws.groupIds.end(), targetGrpId);
        if (it == ws.groupIds.end()) return false;

        ws.groupIds.erase(it);
        auto updateRes = m_workspaceService.updateWorkspaceComposition(ws.id, ws.groupIds, ws.directRepositoryIds);
        if (!updateRes) return false;

        setStatus(QCoreApplication::translate("HomeHubViewModel", "Group removed from the workspace"));
        refreshAll();
        emit workspacesChanged();
        return true;
    }

    bool HomeHubViewModel::isGroupInWorkspace(const QString& workspaceId, const QString& groupId) const
    {
        const auto wsIdStr = workspaceId.trimmed().toStdString();
        const auto gIdStr = groupId.trimmed().toStdString();
        if (wsIdStr.empty() || gIdStr.empty()) return false;

        auto wsOptExp = m_workspaceService.getWorkspace(gf::workspaces::bo::WorkspaceId{wsIdStr});
        if (!wsOptExp || !wsOptExp->has_value()) return false;

        const auto& grpIds = (*wsOptExp)->groupIds;
        return std::find(grpIds.begin(), grpIds.end(), gf::groups::bo::GroupId{gIdStr}) != grpIds.end();
    }

    QVariantList HomeHubViewModel::getAvailableGroupsForWorkspace(const QString& workspaceId) const
    {
        QVariantList list;
        const auto wsIdStr = workspaceId.trimmed().toStdString();
        if (wsIdStr.empty()) return list;

        auto wsOptExp = m_workspaceService.getWorkspace(gf::workspaces::bo::WorkspaceId{wsIdStr});
        if (!wsOptExp || !wsOptExp->has_value()) return list;

        const auto& existingGrpIds = (*wsOptExp)->groupIds;
        auto allGroups = m_groupService.getAllGroups();
        if (!allGroups) return list;

        for (const auto& grp : *allGroups)
        {
            const bool alreadyInWs = std::find(existingGrpIds.begin(), existingGrpIds.end(), grp.id) != existingGrpIds.end();
            if (!alreadyInWs)
            {
                list.append(buildAvailableGroupMap(grp));
            }
        }
        return list;
    }
} // namespace gf::desktop
