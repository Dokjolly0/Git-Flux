#include "desktop/viewmodels/history_path_list_model.hpp"

#include <QHash>
#include <QLocale>

#include <algorithm>

namespace gf::desktop
{
    HistoryPathListModel::HistoryPathListModel(QObject* parent)
        : QAbstractListModel(parent)
    {
    }

    QString HistoryPathListModel::formatBytes(const std::uint64_t bytes)
    {
        return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeTraditionalFormat);
    }

    int HistoryPathListModel::rowCount(const QModelIndex& parent) const
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    QHash<int, QByteArray> HistoryPathListModel::roleNames() const
    {
        return {
            {PathRole, "path"},
            {NameRole, "name"},
            {DepthRole, "depth"},
            {IsDirectoryRole, "isDirectory"},
            {InHeadRole, "inHead"},
            {SizeTextRole, "sizeText"},
            {DiskBytesRole, "diskBytes"},
            {MaxBlobTextRole, "maxBlobText"},
            {FileCountRole, "fileCount"},
            {VersionsRole, "versions"},
            {ExpandedRole, "expanded"},
            {HasChildrenRole, "hasChildren"},
            {CheckStateRole, "checkState"},
        };
    }

    QVariant HistoryPathListModel::data(const QModelIndex& index, const int role) const
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_rows.size())) return {};
        const int id = m_rows[static_cast<std::size_t>(index.row())];
        const Node& n = m_nodes[static_cast<std::size_t>(id)];
        const bool tree = m_viewMode == QStringLiteral("tree");
        switch (role)
        {
        case PathRole: return n.path;
        case NameRole: return tree ? n.name : n.path;
        case DepthRole: return tree ? n.depth : 0;
        case IsDirectoryRole: return n.isDirectory;
        case InHeadRole: return n.inHead;
        case SizeTextRole: return formatBytes(n.diskBytes);
        case DiskBytesRole: return static_cast<qint64>(n.diskBytes);
        case MaxBlobTextRole: return formatBytes(n.maxBlobBytes);
        case FileCountRole: return static_cast<int>(n.fileCount);
        case VersionsRole: return static_cast<int>(n.versions);
        case ExpandedRole: return m_expanded[static_cast<std::size_t>(id)] != 0;
        case HasChildrenRole: return !n.children.empty();
        case CheckStateRole: return checkState(id);
        default: return {};
        }
    }

    int HistoryPathListModel::dirs(const QString& path) const
    {
        // A folder and a file never share a path in one commit, but may across the history: prefer the folder.
        const int id = m_index.value(path, -1);
        if (id < 0) return -1;
        if (m_nodes[static_cast<std::size_t>(id)].isDirectory) return id;
        if (id > 0 && m_nodes[static_cast<std::size_t>(id - 1)].path == path && m_nodes[static_cast<std::size_t>(id - 1)].isDirectory)
            return id - 1;
        return -1;
    }

    void HistoryPathListModel::clear()
    {
        setInventory({});
    }

    void HistoryPathListModel::setInventory(const std::vector<plugins::bo::HistoryPathEntry>& paths)
    {
        m_nodes.clear();
        m_roots.clear();
        m_index.clear();
        m_totalFiles = 0;
        m_nodes.reserve(paths.size());

        // Parents come right before their content (HistoryInventory order).
        QHash<QString, int> dirs;
        for (const auto& p : paths)
        {
            Node n;
            n.path = QString::fromStdString(p.path);
            n.lowerPath = n.path.toLower();
            const auto slash = n.path.lastIndexOf(QLatin1Char('/'));
            n.name = slash < 0 ? n.path : n.path.mid(slash + 1);
            n.isDirectory = p.isDirectory;
            n.inHead = p.inHead;
            n.versions = p.versions;
            n.fileCount = p.fileCount;
            n.diskBytes = p.diskBytes;
            n.maxBlobBytes = p.maxBlobBytes;
            if (slash >= 0) n.parent = dirs.value(n.path.left(slash), -1);
            const int id = static_cast<int>(m_nodes.size());
            if (n.parent >= 0)
            {
                n.depth = m_nodes[static_cast<std::size_t>(n.parent)].depth + 1;
                m_nodes[static_cast<std::size_t>(n.parent)].children.push_back(id);
            }
            else
            {
                m_roots.push_back(id);
            }
            if (n.isDirectory) dirs.insert(n.path, id);
            else ++m_totalFiles;
            if (!m_index.contains(n.path) || !n.isDirectory) m_index.insert(n.path, id);
            m_nodes.push_back(std::move(n));
        }

        // Tree order: folders first, then names (case-insensitive).
        const auto byKindThenName = [this](const int a, const int b)
        {
            const Node& x = m_nodes[static_cast<std::size_t>(a)];
            const Node& y = m_nodes[static_cast<std::size_t>(b)];
            if (x.isDirectory != y.isDirectory) return x.isDirectory;
            const int c = x.name.compare(y.name, Qt::CaseInsensitive);
            return c != 0 ? c < 0 : x.name < y.name;
        };
        m_flatOrder.resize(m_nodes.size());
        for (std::size_t i = 0; i < m_nodes.size(); ++i) m_flatOrder[i] = static_cast<int>(i);
        std::ranges::stable_sort(m_flatOrder, [this](const int a, const int b)
        {
            const Node& x = m_nodes[static_cast<std::size_t>(a)];
            const Node& y = m_nodes[static_cast<std::size_t>(b)];
            const auto n = std::min(x.lowerPath.size(), y.lowerPath.size());
            for (qsizetype i = 0; i < n; ++i)
            {
                const QChar cx = x.lowerPath.at(i);
                const QChar cy = y.lowerPath.at(i);
                if (cx == cy) continue;
                if (cx == QLatin1Char('/')) return true;
                if (cy == QLatin1Char('/')) return false;
                return cx < cy;
            }
            return x.lowerPath.size() < y.lowerPath.size();
        });
        std::ranges::sort(m_roots, byKindThenName);
        for (auto& n : m_nodes) std::ranges::sort(n.children, byKindThenName);

        m_expanded.assign(m_nodes.size(), 0);
        m_selected.assign(m_nodes.size(), 0);
        m_beforeToggle.clear();
        m_selectedBelow.assign(m_nodes.size(), 0);
        rebuildRows();
        emit inventoryChanged();
        emit selectionChanged();
    }

    void HistoryPathListModel::setViewMode(const QString& mode)
    {
        if ((mode != QStringLiteral("flat") && mode != QStringLiteral("tree")) || m_viewMode == mode) return;
        m_viewMode = mode;
        rebuildRows();
        emit viewChanged();
    }

    void HistoryPathListModel::setSortMode(const QString& mode)
    {
        if ((mode != QStringLiteral("name") && mode != QStringLiteral("size")) || m_sortMode == mode) return;
        m_sortMode = mode;
        rebuildRows();
        emit viewChanged();
    }

    void HistoryPathListModel::setFilterText(const QString& text)
    {
        if (m_filterText == text) return;
        m_filterText = text;
        rebuildRows();
        emit viewChanged();
        emit selectionChanged(); // what the search hides of the selection
    }

    void HistoryPathListModel::setSelectionMode(const QString& mode)
    {
        static const QStringList kModes{QStringLiteral("multi"), QStringLiteral("single"), QStringLiteral("none")};
        if (!kModes.contains(mode) || m_selectionMode == mode) return;
        m_selectionMode = mode;
        clearSelection();
        emit viewChanged();
    }

    void HistoryPathListModel::setDirectoriesOnly(const bool only)
    {
        if (m_directoriesOnly == only) return;
        m_directoriesOnly = only;
        rebuildRows();
        emit viewChanged();
    }

    void HistoryPathListModel::setMinBlobBytes(const qint64 bytes)
    {
        const auto value = static_cast<std::uint64_t>(std::max<qint64>(0, bytes));
        if (m_minBlobBytes == value) return;
        m_minBlobBytes = value;
        rebuildRows();
        emit viewChanged();
    }

    void HistoryPathListModel::appendTree(const int node, const std::vector<char>* keep, const bool forceExpand)
    {
        const Node& n = m_nodes[static_cast<std::size_t>(node)];
        if (m_directoriesOnly && !n.isDirectory) return;
        if (keep != nullptr && (*keep)[static_cast<std::size_t>(node)] == 0) return;
        m_rows.push_back(node);
        if (!forceExpand && m_expanded[static_cast<std::size_t>(node)] == 0) return;
        for (const int child : n.children) appendTree(child, keep, forceExpand);
    }

    void HistoryPathListModel::rebuildRows()
    {
        beginResetModel();
        m_rows.clear();
        const QString needle = m_filterText.trimmed().toLower();
        const auto matches = [&](const Node& n)
        {
            if (m_directoriesOnly && !n.isDirectory) return false;
            return matchesFilters(n, needle);
        };

        if (m_viewMode == QStringLiteral("tree") && m_minBlobBytes == 0)
        {
            if (needle.isEmpty())
            {
                for (const int root : m_roots) appendTree(root, nullptr, false);
            }
            else
            {
                // Matching entries with the folders leading to them, all open.
                std::vector<char> keep(m_nodes.size(), 0);
                for (std::size_t i = 0; i < m_nodes.size(); ++i)
                {
                    if (!matches(m_nodes[i])) continue;
                    for (int p = static_cast<int>(i); p >= 0 && keep[static_cast<std::size_t>(p)] == 0;
                         p = m_nodes[static_cast<std::size_t>(p)].parent)
                    {
                        keep[static_cast<std::size_t>(p)] = 1;
                    }
                }
                for (const int root : m_roots) appendTree(root, &keep, true);
            }
        }
        else
        {
            for (const int i : m_flatOrder)
            {
                if (matches(m_nodes[static_cast<std::size_t>(i)])) m_rows.push_back(i);
            }
            if (m_minBlobBytes > 0)
            {
                std::ranges::stable_sort(m_rows, [this](const int a, const int b)
                {
                    return m_nodes[static_cast<std::size_t>(a)].maxBlobBytes > m_nodes[static_cast<std::size_t>(b)].maxBlobBytes;
                });
            }
            else if (m_sortMode == QStringLiteral("size"))
            {
                std::ranges::stable_sort(m_rows, [this](const int a, const int b)
                {
                    return m_nodes[static_cast<std::size_t>(a)].diskBytes > m_nodes[static_cast<std::size_t>(b)].diskBytes;
                });
            }
        }
        endResetModel();
        emit layoutRefreshed();
    }

    bool HistoryPathListModel::matchesFilters(const Node& n, const QString& needle) const
    {
        if (m_minBlobBytes > 0 && (n.isDirectory || n.maxBlobBytes <= m_minBlobBytes)) return false;
        return needle.isEmpty() || n.lowerPath.contains(needle);
    }

    int HistoryPathListModel::hiddenSelectedFileCount() const
    {
        const QString needle = m_filterText.trimmed().toLower();
        if (needle.isEmpty() && m_minBlobBytes == 0) return 0;
        // Selected files (themselves or through a folder) the search leaves out.
        int hidden = 0;
        std::vector<char> covered(m_nodes.size(), 0);
        for (std::size_t i = 0; i < m_nodes.size(); ++i) // parents come before their content
        {
            const int parent = m_nodes[i].parent;
            covered[i] = m_selected[i] != 0 || (parent >= 0 && covered[static_cast<std::size_t>(parent)] != 0) ? 1 : 0;
            if (covered[i] != 0 && !m_nodes[i].isDirectory && !matchesFilters(m_nodes[i], needle)) ++hidden;
        }
        return hidden;
    }

    bool HistoryPathListModel::coveredByAncestor(const int node) const
    {
        for (int p = m_nodes[static_cast<std::size_t>(node)].parent; p >= 0; p = m_nodes[static_cast<std::size_t>(p)].parent)
        {
            if (m_selected[static_cast<std::size_t>(p)] != 0) return true;
        }
        return false;
    }

    int HistoryPathListModel::checkState(const int node) const
    {
        if (m_selected[static_cast<std::size_t>(node)] != 0 || coveredByAncestor(node)) return 1;
        return m_selectedBelow[static_cast<std::size_t>(node)] > 0 ? 2 : 0;
    }

    void HistoryPathListModel::unselectBelow(const int node)
    {
        for (const int child : m_nodes[static_cast<std::size_t>(node)].children)
        {
            m_selected[static_cast<std::size_t>(child)] = 0;
            unselectBelow(child);
        }
    }

    void HistoryPathListModel::toggleChecked(const int row)
    {
        if (row < 0 || row >= static_cast<int>(m_rows.size()) || m_selectionMode == QStringLiteral("none")) return;
        const int node = m_rows[static_cast<std::size_t>(row)];
        m_beforeToggle = m_selected;

        if (m_selectionMode == QStringLiteral("single"))
        {
            const bool wasSelected = m_selected[static_cast<std::size_t>(node)] != 0;
            std::ranges::fill(m_selected, 0);
            if (!wasSelected) m_selected[static_cast<std::size_t>(node)] = 1;
            selectionUpdated();
            return;
        }

        const int state = checkState(node);
        if (state == 2)
        {
            // Partly selected folder: a click takes it out of the selection as a whole.
            unselectBelow(node);
        }
        else if (state == 1)
        {
            if (m_selected[static_cast<std::size_t>(node)] != 0)
            {
                m_selected[static_cast<std::size_t>(node)] = 0;
            }
            else
            {
                // Inside a selected folder: keep the rest of the folder, i.e. the siblings along the way.
                std::vector<int> chain;
                int top = node;
                while (m_selected[static_cast<std::size_t>(top)] == 0)
                {
                    chain.push_back(top);
                    top = m_nodes[static_cast<std::size_t>(top)].parent;
                }
                m_selected[static_cast<std::size_t>(top)] = 0;
                int current = top;
                for (auto it = chain.rbegin(); it != chain.rend(); ++it)
                {
                    for (const int sibling : m_nodes[static_cast<std::size_t>(current)].children)
                    {
                        if (sibling != *it) m_selected[static_cast<std::size_t>(sibling)] = 1;
                    }
                    current = *it;
                }
            }
        }
        else
        {
            m_selected[static_cast<std::size_t>(node)] = 1;
            unselectBelow(node);
            mergeIntoFolders(node);
        }
        selectionUpdated();
    }

    void HistoryPathListModel::revertLastToggle()
    {
        if (m_beforeToggle.size() != m_selected.size()) return;
        m_selected = std::move(m_beforeToggle);
        m_beforeToggle.clear();
        selectionUpdated();
    }

    void HistoryPathListModel::mergeIntoFolders(const int node)
    {
        // A folder whose every entry is selected is the folder itself: "dir/" in the plan, one entry in the counts,
        // and unchecking an entry twice gives back the selection as it was.
        for (int p = m_nodes[static_cast<std::size_t>(node)].parent; p >= 0; p = m_nodes[static_cast<std::size_t>(p)].parent)
        {
            const auto& children = m_nodes[static_cast<std::size_t>(p)].children;
            const bool all = std::ranges::all_of(children, [this](const int c) { return m_selected[static_cast<std::size_t>(c)] != 0; });
            if (!all) return;
            m_selected[static_cast<std::size_t>(p)] = 1;
            unselectBelow(p);
        }
    }

    void HistoryPathListModel::selectionUpdated()
    {
        std::ranges::fill(m_selectedBelow, 0);
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_selected[i] == 0) continue;
            for (int p = m_nodes[i].parent; p >= 0; p = m_nodes[static_cast<std::size_t>(p)].parent)
            {
                ++m_selectedBelow[static_cast<std::size_t>(p)];
            }
        }
        if (!m_rows.empty()) emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1), {CheckStateRole});
        emit selectionChanged();
    }

    void HistoryPathListModel::toggleExpanded(const int row)
    {
        if (row < 0 || row >= static_cast<int>(m_rows.size())) return;
        const int node = m_rows[static_cast<std::size_t>(row)];
        if (m_nodes[static_cast<std::size_t>(node)].children.empty() || !m_filterText.trimmed().isEmpty()) return;
        m_expanded[static_cast<std::size_t>(node)] = m_expanded[static_cast<std::size_t>(node)] != 0 ? 0 : 1;
        rebuildRows();
    }

    void HistoryPathListModel::expandAll()
    {
        std::ranges::fill(m_expanded, 1);
        rebuildRows();
    }

    void HistoryPathListModel::collapseAll()
    {
        std::ranges::fill(m_expanded, 0);
        rebuildRows();
    }

    void HistoryPathListModel::clearSelection()
    {
        m_beforeToggle.clear();
        std::ranges::fill(m_selected, 0);
        selectionUpdated();
    }

    QStringList HistoryPathListModel::selectedPaths() const
    {
        QStringList paths;
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_selected[i] == 0) continue;
            paths << (m_nodes[i].isDirectory ? m_nodes[i].path + QLatin1Char('/') : m_nodes[i].path);
        }
        return paths;
    }

    void HistoryPathListModel::selectPaths(const QStringList& paths)
    {
        std::vector<char> wanted(m_nodes.size(), 0);
        for (const QString& raw : paths)
        {
            const bool dir = raw.endsWith(QLatin1Char('/'));
            const QString path = dir ? raw.chopped(1) : raw;
            int id = dir ? dirs(path) : m_index.value(path, -1);
            if (id >= 0) wanted[static_cast<std::size_t>(id)] = 1;
        }
        if (wanted == m_selected) return;
        m_selected = std::move(wanted);
        m_beforeToggle.clear();
        selectionUpdated();
    }

    bool HistoryPathListModel::contains(const QString& path) const
    {
        if (path.endsWith(QLatin1Char('/'))) return dirs(path.chopped(1)) >= 0;
        return m_index.contains(path);
    }

    int HistoryPathListModel::fileCountOf(const QString& path) const
    {
        if (!path.endsWith(QLatin1Char('/'))) return 1;
        const int id = dirs(path.chopped(1));
        return id < 0 ? 1 : static_cast<int>(m_nodes[static_cast<std::size_t>(id)].fileCount);
    }

    int HistoryPathListModel::selectedCount() const
    {
        return static_cast<int>(std::ranges::count(m_selected, 1));
    }

    int HistoryPathListModel::selectedFileCount() const
    {
        int files = 0;
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_selected[i] != 0) files += static_cast<int>(m_nodes[i].fileCount);
        }
        return files;
    }

    QString HistoryPathListModel::selectedSizeText() const
    {
        std::uint64_t bytes = 0;
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_selected[i] != 0) bytes += m_nodes[i].diskBytes;
        }
        return formatBytes(bytes);
    }

    QString HistoryPathListModel::selectedPath() const
    {
        const auto paths = selectedPaths();
        return paths.isEmpty() ? QString() : paths.front();
    }
} // namespace gf::desktop
