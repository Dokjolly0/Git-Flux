#pragma once

#include "core/modules/groups/bo/group.hpp"
#include "core/modules/repositories/bo/repository.hpp"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <vector>

namespace gf::groups::bl
{
    class GroupService;
}

namespace gf::repositories::bl
{
    class RepositoryService;
}

namespace gf::desktop
{
    /// Builds a volatile multi-repo session from any mix of catalog groups and individual repositories.
    class QuickOpenViewModel : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QStringList selectedGroupIds READ selectedGroupIds NOTIFY selectionChanged)
        Q_PROPERTY(QStringList selectedRepositoryIds READ selectedRepositoryIds NOTIFY selectionChanged)
        Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)

        // Catalog shown in the selection column, filtered by `filterText`
        Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
        Q_PROPERTY(QVariantList availableGroups READ availableGroups NOTIFY catalogChanged)
        Q_PROPERTY(QVariantList availableRepositories READ availableRepositories NOTIFY catalogChanged)
        Q_PROPERTY(int totalGroupsCount READ totalGroupsCount NOTIFY catalogChanged)
        Q_PROPERTY(int totalRepositoriesCount READ totalRepositoriesCount NOTIFY catalogChanged)

        Q_PROPERTY(QVariantList resolvedRepositories READ resolvedRepositories NOTIFY resolvedRepositoriesChanged)
        Q_PROPERTY(int resolvedRepositoriesCount READ resolvedRepositoriesCount NOTIFY resolvedRepositoriesChanged)
        Q_PROPERTY(int deduplicatedCount READ deduplicatedCount NOTIFY resolvedRepositoriesChanged)
        // Repository id -> names of the selected groups that already include it
        Q_PROPERTY(QVariantMap groupCoverage READ groupCoverage NOTIFY resolvedRepositoriesChanged)

    public:
        explicit QuickOpenViewModel(gf::groups::bl::GroupService& groupService,
                                    gf::repositories::bl::RepositoryService& repoService,
                                    QObject* parent = nullptr);
        ~QuickOpenViewModel() override = default;

        [[nodiscard]] QStringList selectedGroupIds() const;
        [[nodiscard]] QStringList selectedRepositoryIds() const;
        [[nodiscard]] bool hasSelection() const noexcept;

        [[nodiscard]] QString filterText() const;
        void setFilterText(const QString& text);
        [[nodiscard]] QVariantList availableGroups() const;
        [[nodiscard]] QVariantList availableRepositories() const;
        [[nodiscard]] int totalGroupsCount() const noexcept;
        [[nodiscard]] int totalRepositoriesCount() const noexcept;

        [[nodiscard]] QVariantList resolvedRepositories() const noexcept;
        [[nodiscard]] int resolvedRepositoriesCount() const noexcept;
        [[nodiscard]] int deduplicatedCount() const noexcept;
        [[nodiscard]] QVariantMap groupCoverage() const;

        /// Reloads groups and repositories from the catalog and drops selections that no longer exist.
        Q_INVOKABLE void refreshCatalog();

        Q_INVOKABLE void toggleGroup(const QString& groupId);
        Q_INVOKABLE void toggleRepository(const QString& repositoryId);
        Q_INVOKABLE void clearSelection();
        Q_INVOKABLE void selectAllGroups();

        Q_INVOKABLE void recalculateContext();
        Q_INVOKABLE bool openQuickSession();

    signals:
        void selectionChanged();
        void filterTextChanged();
        void catalogChanged();
        void resolvedRepositoriesChanged();
        void quickSessionStarted(const QStringList& repoIds);
        void errorOccurred(const QString& message);

    private:
        void rebuildAvailableLists();
        [[nodiscard]] QString groupNameFor(const gf::groups::bo::GroupId& groupId) const;

        gf::groups::bl::GroupService& m_groupService;
        gf::repositories::bl::RepositoryService& m_repoService;

        std::vector<gf::groups::bo::Group> m_allGroups;
        std::vector<gf::repositories::bo::Repository> m_allRepositories;
        QString m_filterText;
        QVariantList m_availableGroups;
        QVariantList m_availableRepositories;

        QStringList m_selectedGroupIds;
        QStringList m_selectedRepositoryIds;
        QVariantList m_resolvedRepositories;
        QVariantMap m_groupCoverage;
        int m_deduplicatedCount{0};
    };
} // namespace gf::desktop
