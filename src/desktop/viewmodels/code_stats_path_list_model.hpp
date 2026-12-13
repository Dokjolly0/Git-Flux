#pragma once

#include "core/modules/plugins/bo/code_stats.hpp"

#include <QAbstractListModel>
#include <QSet>
#include <QString>

#include <cstdint>
#include <vector>

namespace gf::desktop
{
    /// The files of a code statistics report as a folder tree ("folders") or as a flat list, biggest first
    /// ("files").
    ///
    /// Folders add up the lines of everything below them. In the tree, folders come before files and each group
    /// follows the sort order; a search keeps the folders leading to the matches and opens them. The flat list
    /// shows at most kMaxFileRows files; `languageFilter` keeps the files of one language.
    class CodeStatsPathListModel final : public QAbstractListModel
    {
        Q_OBJECT

        Q_PROPERTY(int count READ rowCount NOTIFY layoutRefreshed)
        /// "folders" | "files"
        Q_PROPERTY(QString mode READ mode NOTIFY layoutRefreshed)
        Q_PROPERTY(QString languageFilter READ languageFilter NOTIFY layoutRefreshed)
        /// Files the flat list leaves out past kMaxFileRows.
        Q_PROPERTY(int hiddenFileCount READ hiddenFileCount NOTIFY layoutRefreshed)

    public:
        static constexpr int kMaxFileRows = 2000;

        enum Role
        {
            NameRole = Qt::UserRole + 1,
            PathRole,
            DepthRole,
            IsDirectoryRole,
            ExpandedRole,
            FilesRole,
            CodeRole,
            CommentsRole,
            BlanksRole,
            LinesRole,
            SharePercentRole,
            LanguageRole,
            ColorRole
        };

        explicit CodeStatsPathListModel(QObject* parent = nullptr);

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        [[nodiscard]] QString mode() const { return m_mode; }
        [[nodiscard]] QString languageFilter() const { return m_languageFilter; }
        [[nodiscard]] int hiddenFileCount() const noexcept { return m_hiddenFileCount; }

        /// Rebuilds the tree from `report.files`; the embedded lines count when `withEmbedded`.
        /// Open folders stay open when they still exist.
        void setReport(const plugins::bo::CodeStatsReport& report, bool withEmbedded);
        void clear();
        void setMode(const QString& mode);
        void setSortBy(plugins::bo::CodeStatsSortBy sortBy);
        void setFilterText(const QString& text);
        void setLanguageFilter(const QString& language);

        Q_INVOKABLE void toggleExpanded(int row);
        Q_INVOKABLE void expandAll();
        Q_INVOKABLE void collapseAll();

    signals:
        void layoutRefreshed();

    private:
        struct Node
        {
            QString name;
            QString path;
            int parent = -1;
            int depth = 0;
            bool isDirectory = false;
            QString language;
            std::uint64_t files = 0;
            std::uint64_t code = 0;
            std::uint64_t comments = 0;
            std::uint64_t blanks = 0;
            std::vector<int> children;

            [[nodiscard]] std::uint64_t lines() const noexcept { return code + comments + blanks; }
        };

        void rebuildRows();
        [[nodiscard]] bool lessThan(const Node& a, const Node& b) const;
        void sortChildren();

        std::vector<Node> m_nodes;
        std::vector<int> m_rootChildren;
        std::vector<int> m_rows;
        QSet<QString> m_expanded;
        std::uint64_t m_totalCode = 0;
        QString m_mode = QStringLiteral("folders");
        plugins::bo::CodeStatsSortBy m_sortBy = plugins::bo::CodeStatsSortBy::Code;
        QString m_filterText;
        QString m_languageFilter;
        int m_hiddenFileCount = 0;
    };
} // namespace gf::desktop
