#include "desktop/viewmodels/quick_open_viewmodel.hpp"

#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"

#include <QCoreApplication>
#include <QHash>
#include <QSet>

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] QString toQString(const std::string& value)
        {
            return QString::fromStdString(value);
        }
    } // namespace

    QuickOpenViewModel::QuickOpenViewModel(gf::groups::bl::GroupService& groupService,
                                           gf::repositories::bl::RepositoryService& repoService,
                                           QObject* parent)
        : QObject(parent),
          m_groupService(groupService),
          m_repoService(repoService)
    {
    }

    QStringList QuickOpenViewModel::selectedGroupIds() const
    {
        return m_selectedGroupIds;
    }

    QStringList QuickOpenViewModel::selectedRepositoryIds() const
    {
        return m_selectedRepositoryIds;
    }

    bool QuickOpenViewModel::hasSelection() const noexcept
    {
        return !m_selectedGroupIds.isEmpty() || !m_selectedRepositoryIds.isEmpty();
    }

    QString QuickOpenViewModel::filterText() const
    {
        return m_filterText;
    }

    void QuickOpenViewModel::setFilterText(const QString& text)
    {
        if (m_filterText == text)
        {
            return;
        }
        m_filterText = text;
        emit filterTextChanged();
        rebuildAvailableLists();
    }

    QVariantList QuickOpenViewModel::availableGroups() const
    {
        return m_availableGroups;
    }

    QVariantList QuickOpenViewModel::availableRepositories() const
    {
        return m_availableRepositories;
    }

    int QuickOpenViewModel::totalGroupsCount() const noexcept
    {
        return static_cast<int>(m_allGroups.size());
    }

    int QuickOpenViewModel::totalRepositoriesCount() const noexcept
    {
        return static_cast<int>(m_allRepositories.size());
    }

    QVariantList QuickOpenViewModel::resolvedRepositories() const noexcept
    {
        return m_resolvedRepositories;
    }

    int QuickOpenViewModel::resolvedRepositoriesCount() const noexcept
    {
        return static_cast<int>(m_resolvedRepositories.size());
    }

    int QuickOpenViewModel::deduplicatedCount() const noexcept
    {
        return m_deduplicatedCount;
    }

    QVariantMap QuickOpenViewModel::groupCoverage() const
    {
        return m_groupCoverage;
    }

    void QuickOpenViewModel::refreshCatalog()
    {
        m_allGroups.clear();
        m_allRepositories.clear();

        if (auto groupsResult = m_groupService.getAllGroups())
        {
            m_allGroups = std::move(*groupsResult);
        }
        if (auto reposResult = m_repoService.getAllRepositories())
        {
            m_allRepositories = std::move(*reposResult);
        }

        // Drop selections pointing to entities removed since the last opening
        QSet<QString> existingGroupIds;
        for (const auto& grp : m_allGroups)
        {
            existingGroupIds.insert(toQString(grp.id.value()));
        }
        QSet<QString> existingRepoIds;
        for (const auto& repo : m_allRepositories)
        {
            existingRepoIds.insert(toQString(repo.id.value()));
        }

        const auto removedGroups = m_selectedGroupIds.removeIf(
            [&](const QString& id) { return !existingGroupIds.contains(id); });
        const auto removedRepos = m_selectedRepositoryIds.removeIf(
            [&](const QString& id) { return !existingRepoIds.contains(id); });
        if (removedGroups > 0 || removedRepos > 0)
        {
            emit selectionChanged();
        }

        rebuildAvailableLists();
        recalculateContext();
    }

    void QuickOpenViewModel::rebuildAvailableLists()
    {
        m_availableGroups.clear();
        m_availableRepositories.clear();

        const QString filter = m_filterText.trimmed();

        for (const auto& grp : m_allGroups)
        {
            const QString name = toQString(grp.name);
            if (!filter.isEmpty() && !name.contains(filter, Qt::CaseInsensitive))
            {
                continue;
            }

            QVariantMap map;
            map[QStringLiteral("id")] = toQString(grp.id.value());
            map[QStringLiteral("name")] = name;
            map[QStringLiteral("groupColor")] = QString::fromUtf8(grp.resolvedColor().data(),
                                                                  static_cast<qsizetype>(grp.resolvedColor().size()));
            map[QStringLiteral("repositoryCount")] = static_cast<int>(grp.repositoryIds.size());
            m_availableGroups.append(map);
        }

        for (const auto& repo : m_allRepositories)
        {
            const QString name = toQString(repo.displayName);
            const QString path = QString::fromStdString(repo.localPath.string());
            if (!filter.isEmpty() && !name.contains(filter, Qt::CaseInsensitive) &&
                !path.contains(filter, Qt::CaseInsensitive))
            {
                continue;
            }

            QVariantMap map;
            map[QStringLiteral("id")] = toQString(repo.id.value());
            map[QStringLiteral("displayName")] = name;
            map[QStringLiteral("localPath")] = path;
            map[QStringLiteral("isMissing")] = (repo.pathStatus ==
                gf::repositories::bo::RepositoryPathStatus::Missing);
            m_availableRepositories.append(map);
        }

        emit catalogChanged();
    }

    QString QuickOpenViewModel::groupNameFor(const gf::groups::bo::GroupId& groupId) const
    {
        if (auto grp = m_groupService.getGroup(groupId); grp && grp->has_value())
        {
            return toQString((*grp)->name);
        }
        return {};
    }

    void QuickOpenViewModel::toggleGroup(const QString& groupId)
    {
        if (m_selectedGroupIds.contains(groupId))
        {
            m_selectedGroupIds.removeAll(groupId);
        }
        else
        {
            m_selectedGroupIds.append(groupId);
        }
        emit selectionChanged();
        recalculateContext();
    }

    void QuickOpenViewModel::toggleRepository(const QString& repositoryId)
    {
        if (m_selectedRepositoryIds.contains(repositoryId))
        {
            m_selectedRepositoryIds.removeAll(repositoryId);
        }
        else
        {
            m_selectedRepositoryIds.append(repositoryId);
        }
        emit selectionChanged();
        recalculateContext();
    }

    void QuickOpenViewModel::clearSelection()
    {
        if (hasSelection())
        {
            m_selectedGroupIds.clear();
            m_selectedRepositoryIds.clear();
            emit selectionChanged();
            recalculateContext();
        }
    }

    void QuickOpenViewModel::selectAllGroups()
    {
        // Selects every group currently visible (all of them when no filter is active)
        if (m_allGroups.empty())
        {
            refreshCatalog();
        }

        m_selectedGroupIds.clear();
        for (const auto& item : m_availableGroups)
        {
            m_selectedGroupIds.append(item.toMap().value(QStringLiteral("id")).toString());
        }
        emit selectionChanged();
        recalculateContext();
    }

    void QuickOpenViewModel::recalculateContext()
    {
        m_resolvedRepositories.clear();
        m_groupCoverage.clear();
        m_deduplicatedCount = 0;

        if (!hasSelection())
        {
            emit resolvedRepositoriesChanged();
            return;
        }

        std::vector<gf::groups::bo::GroupId> groupIds;
        groupIds.reserve(static_cast<size_t>(m_selectedGroupIds.size()));
        for (const auto& gidStr : m_selectedGroupIds)
        {
            groupIds.push_back(gf::groups::bo::GroupId{gidStr.toStdString()});
        }

        std::vector<gf::repositories::bo::RepositoryId> repoIds;
        repoIds.reserve(static_cast<size_t>(m_selectedRepositoryIds.size()));
        for (const auto& ridStr : m_selectedRepositoryIds)
        {
            repoIds.push_back(gf::repositories::bo::RepositoryId{ridStr.toStdString()});
        }

        auto resolved = m_groupService.resolveQuickOpenContext(groupIds, repoIds);
        if (resolved)
        {
            QHash<QString, QString> groupNames;
            for (const auto& gid : groupIds)
            {
                groupNames.insert(toQString(gid.value()), groupNameFor(gid));
            }

            for (std::size_t i = 0; i < resolved->repositories.size(); ++i)
            {
                const auto& repo = resolved->repositories[i];
                const QString repoId = toQString(repo.id.value());

                QStringList sourceGroups;
                for (const auto& gid : resolved->repositorySourceGroupIds[i])
                {
                    sourceGroups.append(groupNames.value(toQString(gid.value())));
                }

                QVariantMap map;
                map[QStringLiteral("id")] = repoId;
                map[QStringLiteral("displayName")] = toQString(repo.displayName);
                map[QStringLiteral("localPath")] = QString::fromStdString(repo.localPath.string());
                map[QStringLiteral("isMissing")] = (repo.pathStatus ==
                    gf::repositories::bo::RepositoryPathStatus::Missing);
                map[QStringLiteral("sourceGroups")] = sourceGroups;
                map[QStringLiteral("isExplicit")] = static_cast<bool>(resolved->repositoryExplicitlySelected[i]);
                m_resolvedRepositories.append(map);

                if (!sourceGroups.isEmpty())
                {
                    m_groupCoverage.insert(repoId, sourceGroups);
                }
            }

            if (resolved->totalRepositoryReferences > resolved->repositories.size())
            {
                m_deduplicatedCount = static_cast<int>(resolved->totalRepositoryReferences -
                    resolved->repositories.size());
            }
        }

        emit resolvedRepositoriesChanged();
    }

    bool QuickOpenViewModel::openQuickSession()
    {
        if (m_resolvedRepositories.isEmpty())
        {
            emit errorOccurred(
                QCoreApplication::translate("QuickOpenViewModel",
                                            "Select at least one group or repository to open a quick session"));
            return false;
        }

        QStringList repoIds;
        repoIds.reserve(m_resolvedRepositories.size());
        for (const auto& itemVar : m_resolvedRepositories)
        {
            const auto map = itemVar.toMap();
            repoIds.append(map.value(QStringLiteral("id")).toString());
        }

        emit quickSessionStarted(repoIds);
        return true;
    }
} // namespace gf::desktop
