#pragma once

#include "core/modules/plugins/bo/history_rewrite.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <cstdint>
#include <vector>

namespace gf::plugins::bl
{
    class GitignoreMatcher;
}

namespace gf::desktop
{
    /// Every path of the history (HistoryInventory) as a flat list or a tree, with filters and selection.
    ///
    /// Filters (all together): search text, status (in HEAD / only in the history), file types, minimum size,
    /// authors and the matches of a preset. In the tree a filter keeps the folders leading to the matches; the
    /// search also opens them.
    ///
    /// Selection: selecting a folder selects everything below it; unchecking one entry of a selected folder keeps
    /// the rest of the folder selected; a click on a partly selected folder clears it, and a folder whose whole
    /// content gets selected becomes the folder itself. selectedPaths() gives what the rewrite plan needs ("dir/"
    /// for folders). A model can show the selection of another one built on the same inventory
    /// (shareSelectionWith): the large-file list and the file picker select the same paths.
    class HistoryPathListModel final : public QAbstractListModel
    {
        Q_OBJECT

        Q_PROPERTY(int count READ rowCount NOTIFY layoutRefreshed)
        Q_PROPERTY(int totalFiles READ totalFiles NOTIFY inventoryChanged)
        Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY inventoryChanged)
        /// "flat" | "tree"
        Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewChanged)
        /// "name" | "size" (space of every version) | "blob" (biggest version); flat list only
        Q_PROPERTY(QString sortMode READ sortMode WRITE setSortMode NOTIFY viewChanged)
        Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY viewChanged)
        /// "multi" | "single" | "none"
        Q_PROPERTY(QString selectionMode READ selectionMode WRITE setSelectionMode NOTIFY viewChanged)
        Q_PROPERTY(bool directoriesOnly READ directoriesOnly WRITE setDirectoriesOnly NOTIFY viewChanged)
        /// Only files with a version bigger than this (0 = all).
        Q_PROPERTY(qint64 minBlobBytes READ minBlobBytes WRITE setMinBlobBytes NOTIFY viewChanged)
        /// "all" | "inHead" | "historyOnly"
        Q_PROPERTY(QString statusFilter READ statusFilter WRITE setStatusFilter NOTIFY viewChanged)
        /// fileTypeOf keys; empty = every type.
        Q_PROPERTY(QStringList typeFilter READ typeFilter WRITE setTypeFilter NOTIFY viewChanged)
        /// Indexes into the inventory's identities; empty = every author.
        Q_PROPERTY(QVariantList authorFilter READ authorFilter WRITE setAuthorFilter NOTIFY viewChanged)
        /// Name of the preset whose matches are shown ("" = none).
        Q_PROPERTY(QString presetFilter READ presetFilter NOTIFY viewChanged)
        /// Any filter, the search included.
        Q_PROPERTY(bool filtersActive READ filtersActive NOTIFY viewChanged)
        /// Filters other than the search (status, types, size, authors, preset).
        Q_PROPERTY(int activeFilterCount READ activeFilterCount NOTIFY viewChanged)
        /// Files the filters let through.
        Q_PROPERTY(int visibleFileCount READ visibleFileCount NOTIFY layoutRefreshed)
        /// File types present in the inventory: {key, label, fileCount, sizeText}, biggest first.
        Q_PROPERTY(QVariantList availableTypes READ availableTypes NOTIFY inventoryChanged)

        Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
        Q_PROPERTY(int selectedFileCount READ selectedFileCount NOTIFY selectionChanged)
        Q_PROPERTY(QString selectedSizeText READ selectedSizeText NOTIFY selectionChanged)
        /// Selected files the filters leave out of the list.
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
            /// fileTypeOf key (files), "" for folders
            TypeRole,
            /// Files below (a file: itself) no longer in HEAD, and the space they take
            DeletedFileCountRole,
            DeletedSizeTextRole,
            /// Files below (a file: itself) the filters let through; -1 without filters
            MatchCountRole,
            /// The preset shown matches it through a rule to check before removing
            PresetReviewRole,
        };
        Q_ENUM(Role)

        /// What a preset matches in the inventory.
        struct PresetMatch
        {
            /// Per node: 1 = matched (itself or a folder above) by a safe rule, 2 = by a rule to review.
            std::vector<char> nodes;
            int safeFiles = 0;
            int reviewFiles = 0;
            std::uint64_t safeBytes = 0;
            std::uint64_t reviewBytes = 0;
        };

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
        [[nodiscard]] QString statusFilter() const { return m_statusFilter; }
        [[nodiscard]] QStringList typeFilter() const { return m_typeFilter; }
        [[nodiscard]] QVariantList authorFilter() const;
        [[nodiscard]] QString presetFilter() const { return m_presetLabel; }
        [[nodiscard]] bool filtersActive() const;
        [[nodiscard]] int activeFilterCount() const;
        [[nodiscard]] int visibleFileCount() const noexcept { return m_visibleFiles; }
        [[nodiscard]] QVariantList availableTypes() const;
        void setViewMode(const QString& mode);
        void setSortMode(const QString& mode);
        void setFilterText(const QString& text);
        void setSelectionMode(const QString& mode);
        void setDirectoriesOnly(bool only);
        void setMinBlobBytes(qint64 bytes);
        void setStatusFilter(const QString& status);
        void setTypeFilter(const QStringList& types);
        void setAuthorFilter(const QVariantList& authors);

        /// Shows only what `match` covers (see matchPreset); `label` names it in the filter bar.
        void setPresetFilter(PresetMatch match, const QString& label);
        Q_INVOKABLE void clearPresetFilter();
        /// Every filter off but the search.
        Q_INVOKABLE void clearFilters();
        Q_INVOKABLE void toggleType(const QString& key);
        Q_INVOKABLE void toggleAuthor(int identity);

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
        /// Adds / removes every file the filters let through.
        Q_INVOKABLE void selectVisible();
        Q_INVOKABLE void unselectVisible();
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

        /// What `matcher` covers in the inventory: a path is covered when it or a folder above is ignored. A rule
        /// with tag 1 is a rule to review.
        [[nodiscard]] PresetMatch matchPreset(const plugins::bl::GitignoreMatcher& matcher) const;
        /// Adds the files of `match` to the selection: those of the safe rules, and of the rules to review when
        /// `includeReview`.
        void selectPresetMatch(const PresetMatch& match, bool includeReview);

        /// Shows and edits the selection of `owner` (same inventory) instead of its own; nullptr = its own.
        void shareSelectionWith(HistoryPathListModel* owner);

        [[nodiscard]] static QString formatBytes(std::uint64_t bytes);
        [[nodiscard]] static QString typeLabel(const QString& key);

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
            QString type;
            int parent = -1;
            std::vector<int> children;
            int depth = 0;
            bool isDirectory = false;
            bool inHead = false;
            std::uint32_t versions = 0;
            std::uint32_t fileCount = 0;
            std::uint32_t deletedFiles = 0;
            std::uint64_t diskBytes = 0;
            std::uint64_t deletedBytes = 0;
            std::uint64_t maxBlobBytes = 0;
            std::vector<std::uint32_t> authors;
        };

        /// The model whose selection is shown and edited.
        [[nodiscard]] HistoryPathListModel& owner() noexcept;
        [[nodiscard]] const HistoryPathListModel& owner() const noexcept;
        [[nodiscard]] bool sharesWith(const HistoryPathListModel& other) const noexcept;

        void rebuildRows();
        void appendTree(int node, const std::vector<char>* keep, bool forceExpand);
        void filtersChanged();
        void selectionUpdated();
        void toggleNode(int node);
        [[nodiscard]] bool coveredByAncestor(int node) const;
        /// Node of the folder `path` (without '/'), or -1.
        [[nodiscard]] int dirs(const QString& path) const;
        [[nodiscard]] int checkState(int node) const;
        void unselectBelow(int node);
        /// Turns the folders above `node` whose whole content is selected into one selected folder.
        void mergeIntoFolders(int node);
        /// Per node: selected itself or through a folder above.
        [[nodiscard]] std::vector<char> coveredNodes() const;
        /// Selects exactly the files marked in `files` (per node), as folders where a folder is whole.
        void setFileSelection(const std::vector<char>& files);
        /// Every filter but directoriesOnly. `needle` is the trimmed, lower-case search text.
        [[nodiscard]] bool matchesFilters(int node, const QString& needle) const;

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
        /// Files below each node the filters let through (filters active only).
        std::vector<int> m_matchBelow;
        QHash<QString, int> m_index;
        int m_totalFiles = 0;
        int m_visibleFiles = 0;

        QString m_viewMode = QStringLiteral("flat");
        QString m_sortMode = QStringLiteral("name");
        QString m_filterText;
        QString m_selectionMode = QStringLiteral("multi");
        bool m_directoriesOnly = false;
        std::uint64_t m_minBlobBytes = 0;
        QString m_statusFilter = QStringLiteral("all");
        QStringList m_typeFilter;
        std::vector<std::uint32_t> m_authorFilter;
        PresetMatch m_preset;
        QString m_presetLabel;

        QPointer<HistoryPathListModel> m_owner;
        QMetaObject::Connection m_ownerConnection;
    };
} // namespace gf::desktop
