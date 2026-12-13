#include "desktop/viewmodels/history_path_list_model.hpp"

#include "core/modules/plugins/bl/gitignore_matcher.hpp"
#include "core/modules/plugins/bl/history_cleanup_presets.hpp"

#include <QHash>
#include <QLocale>
#include <QVariantMap>

#include <algorithm>
#include <map>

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

    QString HistoryPathListModel::typeLabel(const QString& key)
    {
        static const QHash<QString, const char*> labels{
            {QStringLiteral("python"), QT_TR_NOOP("Python")},
            {QStringLiteral("dotnet"), QT_TR_NOOP("C# / .NET")},
            {QStringLiteral("javascript"), QT_TR_NOOP("JavaScript / TypeScript")},
            {QStringLiteral("web"), QT_TR_NOOP("HTML / CSS")},
            {QStringLiteral("java"), QT_TR_NOOP("Java / Kotlin")},
            {QStringLiteral("cpp"), QT_TR_NOOP("C / C++")},
            {QStringLiteral("rust"), QT_TR_NOOP("Rust")},
            {QStringLiteral("go"), QT_TR_NOOP("Go")},
            {QStringLiteral("swift"), QT_TR_NOOP("Swift")},
            {QStringLiteral("ruby"), QT_TR_NOOP("Ruby")},
            {QStringLiteral("php"), QT_TR_NOOP("PHP")},
            {QStringLiteral("shell"), QT_TR_NOOP("Scripts")},
            {QStringLiteral("config"), QT_TR_NOOP("Configuration and data")},
            {QStringLiteral("docs"), QT_TR_NOOP("Documents and text")},
            {QStringLiteral("images"), QT_TR_NOOP("Images")},
            {QStringLiteral("media"), QT_TR_NOOP("Audio and video")},
            {QStringLiteral("archives"), QT_TR_NOOP("Archives and packages")},
            {QStringLiteral("compiled"), QT_TR_NOOP("Compiled files")},
            {QStringLiteral("fonts"), QT_TR_NOOP("Fonts")},
            {QStringLiteral("other"), QT_TR_NOOP("Other")},
        };
        const auto it = labels.constFind(key);
        return it == labels.constEnd() ? key : tr(it.value());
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
            {TypeRole, "fileType"},
            {DeletedFileCountRole, "deletedFileCount"},
            {DeletedSizeTextRole, "deletedSizeText"},
            {MatchCountRole, "matchCount"},
            {PresetReviewRole, "presetReview"},
        };
    }

    QVariant HistoryPathListModel::data(const QModelIndex& index, const int role) const
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_rows.size())) return {};
        const int id = m_rows[static_cast<std::size_t>(index.row())];
        const auto uid = static_cast<std::size_t>(id);
        const Node& n = m_nodes[uid];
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
        case ExpandedRole: return m_expanded[uid] != 0;
        case HasChildrenRole: return !n.children.empty();
        case CheckStateRole: return checkState(id);
        case TypeRole: return n.type;
        case DeletedFileCountRole: return static_cast<int>(n.deletedFiles);
        case DeletedSizeTextRole: return formatBytes(n.deletedBytes);
        case MatchCountRole: return m_matchBelow.size() == m_nodes.size() ? m_matchBelow[uid] : -1;
        case PresetReviewRole: return m_preset.nodes.size() == m_nodes.size() && m_preset.nodes[uid] == 2;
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
            if (!n.isDirectory)
            {
                n.type = QString::fromLatin1(plugins::bl::fileTypeOf(p.path));
                n.authors = p.authors;
                if (!n.inHead)
                {
                    n.deletedFiles = 1;
                    n.deletedBytes = n.diskBytes;
                }
            }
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
        // Deleted files of each folder: children come after their parent, so a backward pass sums them up.
        for (std::size_t i = m_nodes.size(); i-- > 0;)
        {
            const int parent = m_nodes[i].parent;
            if (parent < 0) continue;
            m_nodes[static_cast<std::size_t>(parent)].deletedFiles += m_nodes[i].deletedFiles;
            m_nodes[static_cast<std::size_t>(parent)].deletedBytes += m_nodes[i].deletedBytes;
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

        // Filters tied to the previous inventory (preset matches, author indexes) do not apply any more.
        m_preset = {};
        m_presetLabel.clear();
        m_authorFilter.clear();
        m_expanded.assign(m_nodes.size(), 0);
        m_selected.assign(m_nodes.size(), 0);
        m_beforeToggle.clear();
        m_selectedBelow.assign(m_nodes.size(), 0);
        rebuildRows();
        emit inventoryChanged();
        emit viewChanged();
        emit selectionChanged();
    }

    // --- Filters -------------------------------------------------------------------------------------------

    QVariantList HistoryPathListModel::authorFilter() const
    {
        QVariantList out;
        for (const auto id : m_authorFilter) out << static_cast<int>(id);
        return out;
    }

    int HistoryPathListModel::activeFilterCount() const
    {
        int count = 0;
        if (m_statusFilter != QStringLiteral("all")) ++count;
        if (!m_typeFilter.isEmpty()) ++count;
        if (m_minBlobBytes > 0) ++count;
        if (!m_authorFilter.empty()) ++count;
        if (!m_preset.nodes.empty()) ++count;
        return count;
    }

    bool HistoryPathListModel::filtersActive() const
    {
        return !m_filterText.trimmed().isEmpty() || activeFilterCount() > 0;
    }

    QVariantList HistoryPathListModel::availableTypes() const
    {
        struct Totals
        {
            int files = 0;
            std::uint64_t bytes = 0;
        };
        std::map<QString, Totals> totals;
        for (const auto& n : m_nodes)
        {
            if (n.isDirectory) continue;
            auto& t = totals[n.type];
            ++t.files;
            t.bytes += n.diskBytes;
        }
        std::vector<std::pair<QString, Totals>> sorted(totals.begin(), totals.end());
        std::ranges::stable_sort(sorted, [](const auto& a, const auto& b) { return a.second.bytes > b.second.bytes; });
        QVariantList out;
        for (const auto& [key, t] : sorted)
        {
            QVariantMap item;
            item[QStringLiteral("key")] = key;
            item[QStringLiteral("label")] = typeLabel(key);
            item[QStringLiteral("fileCount")] = t.files;
            item[QStringLiteral("sizeText")] = formatBytes(t.bytes);
            out << item;
        }
        return out;
    }

    void HistoryPathListModel::filtersChanged()
    {
        rebuildRows();
        emit viewChanged();
        emit selectionChanged(); // what the filters hide of the selection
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
        static const QStringList kModes{QStringLiteral("name"), QStringLiteral("size"), QStringLiteral("blob")};
        if (!kModes.contains(mode) || m_sortMode == mode) return;
        m_sortMode = mode;
        rebuildRows();
        emit viewChanged();
    }

    void HistoryPathListModel::setFilterText(const QString& text)
    {
        if (m_filterText == text) return;
        m_filterText = text;
        filtersChanged();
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
        filtersChanged();
    }

    void HistoryPathListModel::setStatusFilter(const QString& status)
    {
        static const QStringList kStatuses{QStringLiteral("all"), QStringLiteral("inHead"), QStringLiteral("historyOnly")};
        if (!kStatuses.contains(status) || m_statusFilter == status) return;
        m_statusFilter = status;
        filtersChanged();
    }

    void HistoryPathListModel::setTypeFilter(const QStringList& types)
    {
        QStringList sorted = types;
        sorted.removeDuplicates();
        sorted.sort();
        if (m_typeFilter == sorted) return;
        m_typeFilter = sorted;
        filtersChanged();
    }

    void HistoryPathListModel::toggleType(const QString& key)
    {
        QStringList types = m_typeFilter;
        if (!types.removeAll(key)) types << key;
        setTypeFilter(types);
    }

    void HistoryPathListModel::setAuthorFilter(const QVariantList& authors)
    {
        std::vector<std::uint32_t> ids;
        for (const auto& a : authors)
        {
            bool ok = false;
            const int id = a.toInt(&ok);
            if (ok && id >= 0) ids.push_back(static_cast<std::uint32_t>(id));
        }
        std::ranges::sort(ids);
        ids.erase(std::ranges::unique(ids).begin(), ids.end());
        if (ids == m_authorFilter) return;
        m_authorFilter = std::move(ids);
        filtersChanged();
    }

    void HistoryPathListModel::toggleAuthor(const int identity)
    {
        if (identity < 0) return;
        QVariantList authors = authorFilter();
        if (!authors.removeAll(identity)) authors << identity;
        setAuthorFilter(authors);
    }

    void HistoryPathListModel::setPresetFilter(PresetMatch match, const QString& label)
    {
        if (match.nodes.size() != m_nodes.size()) return;
        m_preset = std::move(match);
        m_presetLabel = label;
        filtersChanged();
    }

    void HistoryPathListModel::clearPresetFilter()
    {
        if (m_preset.nodes.empty()) return;
        m_preset = {};
        m_presetLabel.clear();
        filtersChanged();
    }

    void HistoryPathListModel::clearFilters()
    {
        if (activeFilterCount() == 0) return;
        m_statusFilter = QStringLiteral("all");
        m_typeFilter.clear();
        m_minBlobBytes = 0;
        m_authorFilter.clear();
        m_preset = {};
        m_presetLabel.clear();
        filtersChanged();
    }

    bool HistoryPathListModel::matchesFilters(const int node, const QString& needle) const
    {
        const auto id = static_cast<std::size_t>(node);
        const Node& n = m_nodes[id];
        if (m_minBlobBytes > 0 && (n.isDirectory || n.maxBlobBytes <= m_minBlobBytes)) return false;
        if (m_statusFilter == QStringLiteral("inHead") && !n.inHead) return false;
        if (m_statusFilter == QStringLiteral("historyOnly") && n.inHead) return false;
        if (!m_typeFilter.isEmpty() && (n.isDirectory || !m_typeFilter.contains(n.type))) return false;
        if (!m_authorFilter.empty())
        {
            if (n.isDirectory) return false;
            // Both sorted: any author in common.
            auto a = n.authors.begin();
            auto b = m_authorFilter.begin();
            bool common = false;
            while (a != n.authors.end() && b != m_authorFilter.end() && !common)
            {
                if (*a == *b) common = true;
                else if (*a < *b) ++a;
                else ++b;
            }
            if (!common) return false;
        }
        if (!m_preset.nodes.empty() && (m_preset.nodes.size() != m_nodes.size() || m_preset.nodes[id] == 0)) return false;
        return needle.isEmpty() || n.lowerPath.contains(needle);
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
        const bool filtering = filtersActive();

        std::vector<char> matches;
        m_matchBelow.clear();
        if (filtering)
        {
            matches.assign(m_nodes.size(), 0);
            m_matchBelow.assign(m_nodes.size(), 0);
            m_visibleFiles = 0;
            for (std::size_t i = 0; i < m_nodes.size(); ++i)
            {
                if (!matchesFilters(static_cast<int>(i), needle)) continue;
                matches[i] = 1;
                if (m_nodes[i].isDirectory) continue;
                ++m_visibleFiles;
                for (int p = static_cast<int>(i); p >= 0; p = m_nodes[static_cast<std::size_t>(p)].parent)
                {
                    ++m_matchBelow[static_cast<std::size_t>(p)];
                }
            }
        }
        else
        {
            m_visibleFiles = m_totalFiles;
        }
        const auto shown = [&](const std::size_t i)
        {
            if (m_directoriesOnly && !m_nodes[i].isDirectory) return false;
            return !filtering || matches[i] != 0;
        };

        if (m_viewMode == QStringLiteral("tree"))
        {
            if (!filtering)
            {
                for (const int root : m_roots) appendTree(root, nullptr, false);
            }
            else
            {
                // Matching entries with the folders leading to them. The search opens them; the other filters
                // keep the folders as they are, with the number of matches below.
                std::vector<char> keep(m_nodes.size(), 0);
                for (std::size_t i = 0; i < m_nodes.size(); ++i)
                {
                    if (!shown(i)) continue;
                    for (int p = static_cast<int>(i); p >= 0 && keep[static_cast<std::size_t>(p)] == 0;
                         p = m_nodes[static_cast<std::size_t>(p)].parent)
                    {
                        keep[static_cast<std::size_t>(p)] = 1;
                    }
                }
                for (const int root : m_roots) appendTree(root, &keep, !needle.isEmpty());
            }
        }
        else
        {
            for (const int i : m_flatOrder)
            {
                if (shown(static_cast<std::size_t>(i))) m_rows.push_back(i);
            }
            const auto byKey = [this](auto key)
            {
                std::ranges::stable_sort(m_rows, [this, key](const int a, const int b)
                {
                    return key(m_nodes[static_cast<std::size_t>(a)]) > key(m_nodes[static_cast<std::size_t>(b)]);
                });
            };
            if (m_sortMode == QStringLiteral("size")) byKey([](const Node& n) { return n.diskBytes; });
            else if (m_sortMode == QStringLiteral("blob")) byKey([](const Node& n) { return n.maxBlobBytes; });
        }
        endResetModel();
        emit layoutRefreshed();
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

    // --- Selection -----------------------------------------------------------------------------------------

    HistoryPathListModel& HistoryPathListModel::owner() noexcept
    {
        return m_owner && m_owner->m_nodes.size() == m_nodes.size() ? *m_owner : *this;
    }

    const HistoryPathListModel& HistoryPathListModel::owner() const noexcept
    {
        return m_owner && m_owner->m_nodes.size() == m_nodes.size() ? *m_owner : *this;
    }

    bool HistoryPathListModel::sharesWith(const HistoryPathListModel& other) const noexcept
    {
        return &other != this;
    }

    void HistoryPathListModel::shareSelectionWith(HistoryPathListModel* owner)
    {
        if (owner == this) owner = nullptr;
        if (m_ownerConnection) disconnect(m_ownerConnection);
        m_owner = owner;
        if (owner != nullptr)
        {
            m_ownerConnection = connect(owner, &HistoryPathListModel::selectionChanged, this, [this]()
            {
                if (!m_rows.empty()) emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1), {CheckStateRole});
                emit selectionChanged();
            });
        }
        if (!m_rows.empty()) emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1), {CheckStateRole});
        emit selectionChanged();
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
        if (const auto& o = owner(); sharesWith(o)) return o.checkState(node);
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
        owner().toggleNode(m_rows[static_cast<std::size_t>(row)]);
    }

    void HistoryPathListModel::toggleNode(const int node)
    {
        if (node < 0 || static_cast<std::size_t>(node) >= m_nodes.size()) return;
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
        if (auto& o = owner(); sharesWith(o)) return o.revertLastToggle();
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

    std::vector<char> HistoryPathListModel::coveredNodes() const
    {
        if (const auto& o = owner(); sharesWith(o)) return o.coveredNodes();
        std::vector<char> covered(m_nodes.size(), 0);
        for (std::size_t i = 0; i < m_nodes.size(); ++i) // parents come before their content
        {
            const int parent = m_nodes[i].parent;
            covered[i] = m_selected[i] != 0 || (parent >= 0 && covered[static_cast<std::size_t>(parent)] != 0) ? 1 : 0;
        }
        return covered;
    }

    void HistoryPathListModel::setFileSelection(const std::vector<char>& files)
    {
        if (auto& o = owner(); sharesWith(o)) return o.setFileSelection(files);
        if (files.size() != m_nodes.size()) return;
        // Whole folders (every file below selected) become the folder: a backward pass, children before parents.
        std::vector<char> full(m_nodes.size(), 0);
        for (std::size_t i = m_nodes.size(); i-- > 0;)
        {
            const Node& n = m_nodes[i];
            if (!n.isDirectory) full[i] = files[i];
            else full[i] = !n.children.empty() && std::ranges::all_of(n.children, [&full](const int c) { return full[static_cast<std::size_t>(c)] != 0; }) ? 1 : 0;
        }
        std::vector<char> selected(m_nodes.size(), 0);
        std::vector<char> covered(m_nodes.size(), 0);
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            const int parent = m_nodes[i].parent;
            const bool parentCovered = parent >= 0 && covered[static_cast<std::size_t>(parent)] != 0;
            covered[i] = parentCovered || full[i] != 0 ? 1 : 0;
            selected[i] = full[i] != 0 && !parentCovered ? 1 : 0;
        }
        if (selected == m_selected) return;
        m_beforeToggle.clear();
        m_selected = std::move(selected);
        selectionUpdated();
    }

    void HistoryPathListModel::selectVisible()
    {
        const QString needle = m_filterText.trimmed().toLower();
        auto files = coveredNodes();
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (!m_nodes[i].isDirectory && matchesFilters(static_cast<int>(i), needle)) files[i] = 1;
        }
        setFileSelection(files);
    }

    void HistoryPathListModel::unselectVisible()
    {
        const QString needle = m_filterText.trimmed().toLower();
        auto files = coveredNodes();
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (!m_nodes[i].isDirectory && files[i] != 0 && matchesFilters(static_cast<int>(i), needle)) files[i] = 0;
        }
        setFileSelection(files);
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

    void HistoryPathListModel::clearSelection()
    {
        if (auto& o = owner(); sharesWith(o)) return o.clearSelection();
        m_beforeToggle.clear();
        std::ranges::fill(m_selected, 0);
        selectionUpdated();
    }

    QStringList HistoryPathListModel::selectedPaths() const
    {
        if (const auto& o = owner(); sharesWith(o)) return o.selectedPaths();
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
        if (auto& o = owner(); sharesWith(o)) return o.selectPaths(paths);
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
        if (const auto& o = owner(); sharesWith(o)) return o.selectedCount();
        return static_cast<int>(std::ranges::count(m_selected, 1));
    }

    int HistoryPathListModel::selectedFileCount() const
    {
        if (const auto& o = owner(); sharesWith(o)) return o.selectedFileCount();
        int files = 0;
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_selected[i] != 0) files += static_cast<int>(m_nodes[i].fileCount);
        }
        return files;
    }

    QString HistoryPathListModel::selectedSizeText() const
    {
        if (const auto& o = owner(); sharesWith(o)) return o.selectedSizeText();
        std::uint64_t bytes = 0;
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_selected[i] != 0) bytes += m_nodes[i].diskBytes;
        }
        return formatBytes(bytes);
    }

    int HistoryPathListModel::hiddenSelectedFileCount() const
    {
        if (!filtersActive()) return 0;
        // Selected files (themselves or through a folder) the filters leave out.
        const QString needle = m_filterText.trimmed().toLower();
        const auto covered = coveredNodes();
        int hidden = 0;
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (covered[i] != 0 && !m_nodes[i].isDirectory && !matchesFilters(static_cast<int>(i), needle)) ++hidden;
        }
        return hidden;
    }

    QString HistoryPathListModel::selectedPath() const
    {
        const auto paths = selectedPaths();
        return paths.isEmpty() ? QString() : paths.front();
    }

    // --- Presets -------------------------------------------------------------------------------------------

    HistoryPathListModel::PresetMatch HistoryPathListModel::matchPreset(const plugins::bl::GitignoreMatcher& matcher) const
    {
        PresetMatch match;
        match.nodes.assign(m_nodes.size(), 0);
        if (matcher.empty()) return match;
        const auto& rules = matcher.rules();
        for (std::size_t i = 0; i < m_nodes.size(); ++i) // parents first: what is inside an ignored folder is ignored
        {
            const Node& n = m_nodes[i];
            if (n.parent >= 0 && match.nodes[static_cast<std::size_t>(n.parent)] != 0)
            {
                match.nodes[i] = match.nodes[static_cast<std::size_t>(n.parent)];
            }
            else
            {
                const int rule = matcher.lastMatch(n.path.toStdString(), n.isDirectory);
                if (rule >= 0 && !rules[static_cast<std::size_t>(rule)].negated)
                    match.nodes[i] = rules[static_cast<std::size_t>(rule)].tag == 1 ? 2 : 1;
            }
            if (n.isDirectory || match.nodes[i] == 0) continue;
            if (match.nodes[i] == 1)
            {
                ++match.safeFiles;
                match.safeBytes += n.diskBytes;
            }
            else
            {
                ++match.reviewFiles;
                match.reviewBytes += n.diskBytes;
            }
        }
        return match;
    }

    void HistoryPathListModel::selectPresetMatch(const PresetMatch& match, const bool includeReview)
    {
        if (match.nodes.size() != m_nodes.size()) return;
        auto files = coveredNodes();
        for (std::size_t i = 0; i < m_nodes.size(); ++i)
        {
            if (m_nodes[i].isDirectory) continue;
            if (match.nodes[i] == 1 || (includeReview && match.nodes[i] == 2)) files[i] = 1;
        }
        setFileSelection(files);
    }
} // namespace gf::desktop
