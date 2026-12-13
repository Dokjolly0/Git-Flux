#pragma once

#include "core/modules/plugins/bo/history_rewrite.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <vector>

namespace gf::desktop
{
    /// Every path of the history (HistoryInventory) as a flat list or a tree, with search and selection.
    /// Selecting a folder selects everything below it; unchecking one entry of a selected folder keeps the rest
    /// of the folder selected; a click on a partly selected folder clears it, and a folder whose whole content gets
    /// selected becomes the folder itself. selectedPaths() gives what the rewrite plan needs ("dir/" for folders).
    class HistoryPathListModel final : public QAbstractListModel
    {
        Q_OBJECT

        Q_PROPERTY(int count READ rowCount NOTIFY layoutRefreshed)
        Q_PROPERTY(int totalFiles READ totalFiles NOTIFY inventoryChanged)
        Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY inventoryChanged)
        /// "flat" | "tree"
        Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewChanged)
        /// "name" | "size" (flat list only)
        Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY viewChanged)
        Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY viewChanged)
        /// "multi" | "single" | "none"
        Q_PROPERTY(QString selectionMode READ selectionMode WRITE setSelectionMode NOTIFY viewChanged)
        Q_PROPERTY(bool directoriesOnly READ directoriesOnly WRITE setDirectoriesOnly NOTIFY viewChanged)
        /// Only files with a version bigger than this (0 = all), sorted by that size.
        Q_PROPERTY(qint64 minBlobBytes READ minBlobBytes WRITE setMinBlobBytes NOTIFY viewChanged)

        Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
        Q_PROPERTY(int selectedFileCount READ selectedFileCount NOTIFY selectionChanged)
        Q_PROPERTY(QString selectedSizeText READ selectedSizeText NOTIFY selectionChanged)
        /// Selected files the current search leaves out of the list.
        Q_PROPERTY(int hiddenSelectedFileCount READ hiddenSelectedFileCount NOTIFY selectionChanged)
        /// The single selected path (selectionMode "single"); folders end with '/'.
        Q_PROPERTY(QString selectedPath READ selectedPath NOTIFY selectionChanged)

    public:
        enum Role
        {
            PathRole = Qt::UserRole + 1,
            NameRole,
            DepthRole,
            IsDirectoryRole,
            InHeadRole,
            SizeTextRole,
            DiskBytesRole,
            MaxBlobTextRole,
            FileCountRole,
            VersionsRole,
            ExpandedRole,
            HasChildrenRole,
            /// 0 = unchecked, 1 = checked (itself or a folder above), 2 = something below is checked
            CheckStateRole,
        };
        Q_ENUM(Role)

        explicit HistoryPathListModel(QObject* parent = nullptr);

        [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        void setInventory(const std::vector<plugins::bo::HistoryPathEntry>& paths);
        void clear();

        [[nodiscard]] int totalFiles() const noexcept { return m_totalFiles; }
        [[nodiscard]] bool isEmpty() const noexcept { return m_nodes.empty(); }
        [[nodiscard]] QString viewMode() const { return m_viewMode; }
        [[nodiscard]] QString sortMode() const { return m_sortMode; }
        [[nodiscard]] QString filterText() const { return m_filterText; }
        [[nodiscard]] QString selectionMode() const { return m_selectionMode; }
        [[nodiscard]] bool directoriesOnly() const noexcept { return m_directoriesOnly; }
        [[nodiscard]] qint64 minBlobBytes() const noexcept { return static_cast<qint64>(m_minBlobBytes); }
        void setViewMode(const QString& mode);
        void setSortMode(const QString& mode);
        void setFilterText(const QString& text);
        void setSelectionMode(const QString& mode);
        void setDirectoriesOnly(bool only);
        void setMinBlobBytes(qint64 bytes);

        [[nodiscard]] int selectedCount() const;
        [[nodiscard]] int selectedFileCount() const;
        [[nodiscard]] QString selectedSizeText() const;
        [[nodiscard]] int hiddenSelectedFileCount() const;
        [[nodiscard]] QString selectedPath() const;

        /// Checks or unchecks the entry at `row` (a folder covers everything below it).
        Q_INVOKABLE void toggleChecked(int row);
        /// Puts back the selection as it was before the last toggleChecked (a double click that opens a folder
        /// must not change what is selected).
        Q_INVOKABLE void revertLastToggle();
        Q_INVOKABLE void toggleExpanded(int row);
        Q_INVOKABLE void expandAll();
        Q_INVOKABLE void collapseAll();
        Q_INVOKABLE void clearSelection();
        /// Selected paths, in path order; folders end with '/'.
        Q_INVOKABLE QStringList selectedPaths() const;
        /// Selects exactly these paths (folders may end with '/'); unknown paths are ignored.
        void selectPaths(const QStringList& paths);
        [[nodiscard]] bool contains(const QString& path) const;
        /// Files a path stands for: a folder ("dir/") its whole content, a file 1, a path not in the inventory 1.
        [[nodiscard]] int fileCountOf(const QString& path) const;

        [[nodiscard]] static QString formatBytes(std::uint64_t bytes);

    signals:
        void inventoryChanged();
        void viewChanged();
        void layoutRefreshed();
        void selectionChanged();

    private:
        struct Node
        {
            QString path;
            QString name;
            QString lowerPath;
            int parent = -1;
            std::vector<int> children;
            int depth = 0;
            bool isDirectory = false;
            bool inHead = false;
            std::uint32_t versions = 0;
            std::uint32_t fileCount = 0;
            std::uint64_t diskBytes = 0;
            std::uint64_t maxBlobBytes = 0;
        };

        void rebuildRows();
        void appendTree(int node, const std::vector<char>* keep, bool forceExpand);
        void selectionUpdated();
        [[nodiscard]] bool coveredByAncestor(int node) const;
        /// Search and size filters (not directoriesOnly); `needle` is the trimmed, lower-case search text.
        [[nodiscard]] bool matchesFilters(const Node& n, const QString& needle) const;
        /// Node of the folder `path` (without '/'), or -1.
        [[nodiscard]] int dirs(const QString& path) const;
        [[nodiscard]] int checkState(int node) const;
        void unselectBelow(int node);
        /// Turns the folders above `node` whose whole content is selected into one selected folder.
        void mergeIntoFolders(int node);

        std::vector<Node> m_nodes;
        std::vector<int> m_roots;
        /// Flat list order: case-insensitive, folders right before their content.
        std::vector<int> m_flatOrder;
        std::vector<int> m_rows;
        std::vector<char> m_expanded;
        std::vector<char> m_selected;
        /// Selection before the last toggleChecked (empty when there is nothing to revert).
        std::vector<char> m_beforeToggle;
        std::vector<int> m_selectedBelow;
        QHash<QString, int> m_index;
        int m_totalFiles = 0;

        QString m_viewMode = QStringLiteral("flat");
        QString m_sortMode = QStringLiteral("name");
        QString m_filterText;
        QString m_selectionMode = QStringLiteral("multi");
        bool m_directoriesOnly = false;
        std::uint64_t m_minBlobBytes = 0;
    };
} // namespace gf::desktop
