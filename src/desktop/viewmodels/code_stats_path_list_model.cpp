#include "desktop/viewmodels/code_stats_path_list_model.hpp"
#include "desktop/viewmodels/code_stats_language_colors.hpp"

#include <QHash>

#include <algorithm>

namespace gf::desktop
{
    CodeStatsPathListModel::CodeStatsPathListModel(QObject* parent)
        : QAbstractListModel(parent)
    {
    }

    int CodeStatsPathListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid()) return 0;
        return static_cast<int>(m_rows.size());
    }

    QVariant CodeStatsPathListModel::data(const QModelIndex& index, const int role) const
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_rows.size())) return {};
        const Node& node = m_nodes[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(index.row())])];
        const bool flat = m_mode == QLatin1String("files");

        switch (role)
        {
        case NameRole: return node.name;
        case PathRole: return node.path;
        case DepthRole: return flat ? 0 : node.depth;
        case IsDirectoryRole: return node.isDirectory;
        case ExpandedRole:
            return node.isDirectory
                   && (m_expanded.contains(node.path) || !m_filterText.trimmed().isEmpty() || !m_languageFilter.isEmpty());
        case FilesRole: return static_cast<qint64>(node.files);
        case CodeRole: return static_cast<qint64>(node.code);
        case CommentsRole: return static_cast<qint64>(node.comments);
        case BlanksRole: return static_cast<qint64>(node.blanks);
        case LinesRole: return static_cast<qint64>(node.lines());
        case SharePercentRole:
            return m_totalCode > 0 ? (static_cast<double>(node.code) * 100.0) / static_cast<double>(m_totalCode) : 0.0;
        case LanguageRole: return node.language;
        case ColorRole: return node.isDirectory ? QString() : codeStatsLanguageColor(node.language.toStdString());
        default: return {};
        }
    }

    QHash<int, QByteArray> CodeStatsPathListModel::roleNames() const
    {
        return {
            {NameRole, "name"},
            {PathRole, "path"},
            {DepthRole, "depth"},
            {IsDirectoryRole, "isDirectory"},
            {ExpandedRole, "expanded"},
            {FilesRole, "files"},
            {CodeRole, "code"},
            {CommentsRole, "comments"},
            {BlanksRole, "blanks"},
            {LinesRole, "lines"},
            {SharePercentRole, "sharePercent"},
            {LanguageRole, "language"},
            {ColorRole, "languageColor"},
        };
    }

    void CodeStatsPathListModel::clear()
    {
        m_nodes.clear();
        m_rootChildren.clear();
        m_totalCode = 0;
        rebuildRows();
    }

    void CodeStatsPathListModel::setReport(const plugins::bo::CodeStatsReport& report, const bool withEmbedded)
    {
        m_nodes.clear();
        m_rootChildren.clear();
        m_totalCode = 0;
        m_nodes.reserve(report.files.size() + report.files.size() / 4);

        QHash<QString, int> folderIndex;
        for (const auto& file : report.files)
        {
            const QString path = QString::fromStdString(file.path);
            const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            if (parts.isEmpty()) continue;

            const std::uint64_t code = file.code + (withEmbedded ? file.embeddedCode : 0);
            const std::uint64_t comments = file.comments + (withEmbedded ? file.embeddedComments : 0);
            const std::uint64_t blanks = file.blanks + (withEmbedded ? file.embeddedBlanks : 0);
            m_totalCode += code;

            // Parents are created before their children: a child always has a bigger index.
            int parent = -1;
            QString prefix;
            for (qsizetype i = 0; i < parts.size(); ++i)
            {
                const bool isLeaf = i + 1 == parts.size();
                prefix = prefix.isEmpty() ? parts[i] : prefix + QLatin1Char('/') + parts[i];
                int index = -1;
                if (!isLeaf)
                {
                    if (const auto it = folderIndex.constFind(prefix); it != folderIndex.constEnd()) index = it.value();
                }
                if (index < 0)
                {
                    Node node;
                    node.name = parts[i];
                    node.path = prefix;
                    node.parent = parent;
                    node.depth = static_cast<int>(i);
                    node.isDirectory = !isLeaf;
                    if (isLeaf) node.language = QString::fromStdString(file.language);
                    index = static_cast<int>(m_nodes.size());
                    m_nodes.push_back(std::move(node));
                    if (!isLeaf) folderIndex.insert(prefix, index);
                    (parent < 0 ? m_rootChildren : m_nodes[static_cast<std::size_t>(parent)].children).push_back(index);
                }
                Node& node = m_nodes[static_cast<std::size_t>(index)];
                node.files += 1;
                node.code += code;
                node.comments += comments;
                node.blanks += blanks;
                parent = index;
            }
        }

        // Forget folders that no longer exist.
        for (auto it = m_expanded.begin(); it != m_expanded.end();)
        {
            it = folderIndex.contains(*it) ? std::next(it) : m_expanded.erase(it);
        }

        sortChildren();
        rebuildRows();
    }

    void CodeStatsPathListModel::setMode(const QString& mode)
    {
        const QString normalized = mode == QLatin1String("files") ? mode : QStringLiteral("folders");
        if (m_mode == normalized) return;
        m_mode = normalized;
        rebuildRows();
    }

    void CodeStatsPathListModel::setSortBy(const plugins::bo::CodeStatsSortBy sortBy)
    {
        if (m_sortBy == sortBy) return;
        m_sortBy = sortBy;
        sortChildren();
        rebuildRows();
    }

    void CodeStatsPathListModel::setFilterText(const QString& text)
    {
        if (m_filterText == text) return;
        m_filterText = text;
        rebuildRows();
    }

    void CodeStatsPathListModel::setLanguageFilter(const QString& language)
    {
        if (m_languageFilter == language) return;
        m_languageFilter = language;
        rebuildRows();
    }

    void CodeStatsPathListModel::toggleExpanded(const int row)
    {
        if (row < 0 || row >= static_cast<int>(m_rows.size())) return;
        const Node& node = m_nodes[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(row)])];
        if (!node.isDirectory) return;
        if (m_expanded.contains(node.path)) m_expanded.remove(node.path);
        else m_expanded.insert(node.path);
        rebuildRows();
    }

    void CodeStatsPathListModel::expandAll()
    {
        for (const auto& node : m_nodes)
        {
            if (node.isDirectory) m_expanded.insert(node.path);
        }
        rebuildRows();
    }

    void CodeStatsPathListModel::collapseAll()
    {
        if (m_expanded.isEmpty()) return;
        m_expanded.clear();
        rebuildRows();
    }

    bool CodeStatsPathListModel::lessThan(const Node& a, const Node& b) const
    {
        switch (m_sortBy)
        {
        case plugins::bo::CodeStatsSortBy::Code:
            if (a.code != b.code) return a.code > b.code;
            if (a.lines() != b.lines()) return a.lines() > b.lines();
            break;
        case plugins::bo::CodeStatsSortBy::Lines:
            if (a.lines() != b.lines()) return a.lines() > b.lines();
            if (a.code != b.code) return a.code > b.code;
            break;
        case plugins::bo::CodeStatsSortBy::Files:
            if (a.files != b.files) return a.files > b.files;
            if (a.code != b.code) return a.code > b.code;
            break;
        case plugins::bo::CodeStatsSortBy::Name:
            break;
        }
        const int byName = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        if (byName != 0) return byName < 0;
        return a.path < b.path;
    }

    void CodeStatsPathListModel::sortChildren()
    {
        const auto order = [this](const int left, const int right)
        {
            const Node& a = m_nodes[static_cast<std::size_t>(left)];
            const Node& b = m_nodes[static_cast<std::size_t>(right)];
            if (a.isDirectory != b.isDirectory) return a.isDirectory;
            return lessThan(a, b);
        };
        std::ranges::sort(m_rootChildren, order);
        for (auto& node : m_nodes)
        {
            if (node.isDirectory) std::ranges::sort(node.children, order);
        }
    }

    void CodeStatsPathListModel::rebuildRows()
    {
        beginResetModel();
        m_rows.clear();
        m_hiddenFileCount = 0;

        const QString needle = m_filterText.trimmed().toLower();
        const auto fileMatches = [&](const Node& node)
        {
            if (!m_languageFilter.isEmpty() && node.language != m_languageFilter) return false;
            return needle.isEmpty() || node.path.toLower().contains(needle);
        };

        if (m_mode == QLatin1String("files"))
        {
            std::vector<int> matches;
            for (std::size_t i = 0; i < m_nodes.size(); ++i)
            {
                if (!m_nodes[i].isDirectory && fileMatches(m_nodes[i])) matches.push_back(static_cast<int>(i));
            }
            const auto order = [this](const int left, const int right)
            {
                const Node& a = m_nodes[static_cast<std::size_t>(left)];
                const Node& b = m_nodes[static_cast<std::size_t>(right)];
                if (m_sortBy == plugins::bo::CodeStatsSortBy::Name)
                {
                    const int byPath = QString::compare(a.path, b.path, Qt::CaseInsensitive);
                    if (byPath != 0) return byPath < 0;
                }
                return lessThan(a, b);
            };
            const auto kept = std::min<std::size_t>(matches.size(), kMaxFileRows);
            std::ranges::partial_sort(matches, matches.begin() + static_cast<std::ptrdiff_t>(kept), order);
            m_rows.assign(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(kept));
            m_hiddenFileCount = static_cast<int>(matches.size() - kept);
        }
        else
        {
            const bool filtering = !needle.isEmpty() || !m_languageFilter.isEmpty();
            // Bottom-up: a child always comes after its parent in m_nodes.
            std::vector<char> visible(m_nodes.size(), filtering ? 0 : 1);
            if (filtering)
            {
                for (std::size_t i = m_nodes.size(); i-- > 0;)
                {
                    const Node& node = m_nodes[i];
                    if (!node.isDirectory && fileMatches(node)) visible[i] = 1;
                    if (visible[i] != 0 && node.parent >= 0) visible[static_cast<std::size_t>(node.parent)] = 1;
                }
            }

            // Depth-first, children pushed in reverse so they come out in order.
            std::vector<int> stack(m_rootChildren.rbegin(), m_rootChildren.rend());
            while (!stack.empty())
            {
                const int index = stack.back();
                stack.pop_back();
                if (visible[static_cast<std::size_t>(index)] == 0) continue;
                const Node& node = m_nodes[static_cast<std::size_t>(index)];
                m_rows.push_back(index);
                if (node.isDirectory && (filtering || m_expanded.contains(node.path)))
                {
                    for (auto child = node.children.rbegin(); child != node.children.rend(); ++child)
                    {
                        stack.push_back(*child);
                    }
                }
            }
        }

        endResetModel();
        emit layoutRefreshed();
    }
} // namespace gf::desktop
