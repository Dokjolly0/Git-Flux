#include "desktop/viewmodels/hunk_diff_list_model.hpp"
#include "desktop/viewmodels/diff_line_list_model.hpp"

namespace gf::desktop
{
    HunkDiffListModel::HunkDiffListModel(const DiffLineListModel* source, QObject* parent)
        : QAbstractListModel(parent)
          , m_source(source)
    {
    }

    int HunkDiffListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid())
        {
            return 0;
        }
        return static_cast<int>(m_rows.size());
    }

    QVariant HunkDiffListModel::data(const QModelIndex& index, int role) const
    {
        if (!m_source || !index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_rows.size()))
        {
            return {};
        }

        const auto& row = m_rows[static_cast<std::size_t>(index.row())];
        const auto& flat = m_source->flatLines();

        auto lineAt = [&](const int flatIdx) -> const gf::git::bo::DiffLine*
        {
            if (flatIdx < 0 || static_cast<std::size_t>(flatIdx) >= flat.size())
            {
                return nullptr;
            }
            return &flat[static_cast<std::size_t>(flatIdx)];
        };

        switch (role)
        {
        case RowTypeRole:
            switch (row.type)
            {
            case HunkRowType::CardHeader: return QStringLiteral("cardHeader");
            case HunkRowType::CardFooter: return QStringLiteral("cardFooter");
            case HunkRowType::CodeLine:
            default:
                return QStringLiteral("codeLine");
            }

        case HunkIndexRole:
            return row.hunkIndex;

        case HeaderTextRole:
            if (row.type != HunkRowType::CardHeader) return QString{};
            if (const auto* l = lineAt(row.flatIndex)) return QString::fromStdString(l->content);
            return QString{};

        case LineKindRole:
            if (row.type != HunkRowType::CodeLine) return QStringLiteral("header");
            if (const auto* l = lineAt(row.flatIndex))
            {
                switch (l->kind)
                {
                case gf::git::bo::DiffLineKind::Addition: return QStringLiteral("addition");
                case gf::git::bo::DiffLineKind::Deletion: return QStringLiteral("deletion");
                case gf::git::bo::DiffLineKind::Header: return QStringLiteral("header");
                case gf::git::bo::DiffLineKind::NoNewline: return QStringLiteral("noNewline");
                case gf::git::bo::DiffLineKind::Context:
                default:
                    return QStringLiteral("context");
                }
            }
            return QStringLiteral("context");

        case OldLineNumberRole:
            if (row.type != HunkRowType::CodeLine) return QString{};
            if (const auto* l = lineAt(row.flatIndex); l && l->oldLineNumber.has_value())
            {
                return QString::number(*l->oldLineNumber);
            }
            return QString{};

        case NewLineNumberRole:
            if (row.type != HunkRowType::CodeLine) return QString{};
            if (const auto* l = lineAt(row.flatIndex); l && l->newLineNumber.has_value())
            {
                return QString::number(*l->newLineNumber);
            }
            return QString{};

        case ContentRole:
        case Qt::DisplayRole:
            if (row.type != HunkRowType::CodeLine) return QString{};
            if (const auto* l = lineAt(row.flatIndex)) return QString::fromStdString(l->content);
            return QString{};

        case RichContentRole:
            if (row.type != HunkRowType::CodeLine || row.flatIndex < 0) return QString{};
            return m_source->highlightedLineAt(static_cast<std::size_t>(row.flatIndex));

        case StyledContentRole:
            if (row.type != HunkRowType::CodeLine || row.flatIndex < 0) return QString{};
            return m_source->styledLineAt(static_cast<std::size_t>(row.flatIndex));

        case BgColorRole:
            if (row.type != HunkRowType::CodeLine) return QStringLiteral("transparent");
            if (const auto* l = lineAt(row.flatIndex))
            {
                if (l->kind == gf::git::bo::DiffLineKind::Addition) return QStringLiteral("#12261E");
                if (l->kind == gf::git::bo::DiffLineKind::Deletion) return QStringLiteral("#291518");
            }
            return QStringLiteral("transparent");

        case FgColorRole:
            if (row.type != HunkRowType::CodeLine) return QStringLiteral("#E6EDF3");
            if (const auto* l = lineAt(row.flatIndex))
            {
                if (l->kind == gf::git::bo::DiffLineKind::Addition) return QStringLiteral("#7EE787");
                if (l->kind == gf::git::bo::DiffLineKind::Deletion) return QStringLiteral("#FFA198");
            }
            return QStringLiteral("#E6EDF3");

        default:
            return {};
        }
    }

    QHash<int, QByteArray> HunkDiffListModel::roleNames() const
    {
        return {
            {RowTypeRole, "rowType"},
            {HunkIndexRole, "hunkIndex"},
            {LineKindRole, "lineKind"},
            {OldLineNumberRole, "oldLineNumber"},
            {NewLineNumberRole, "newLineNumber"},
            {ContentRole, "content"},
            {RichContentRole, "richContent"},
            {StyledContentRole, "styledContent"},
            {HeaderTextRole, "headerText"},
            {BgColorRole, "bgColor"},
            {FgColorRole, "fgColor"}
        };
    }

    void HunkDiffListModel::setRows(std::vector<HunkDiffRow> rows, const int hunkCount)
    {
        beginResetModel();
        m_rows = std::move(rows);
        m_hunkCount = hunkCount;
        endResetModel();
    }

    void HunkDiffListModel::clear()
    {
        beginResetModel();
        m_rows.clear();
        m_rows.shrink_to_fit();
        m_hunkCount = 0;
        endResetModel();
    }

    std::optional<QString> HunkDiffListModel::extractLineText(const int row) const
    {
        if (!m_source || row < 0 || row >= static_cast<int>(m_rows.size()))
        {
            return std::nullopt;
        }
        const auto& r = m_rows[static_cast<std::size_t>(row)];
        if (r.type != HunkRowType::CodeLine || r.flatIndex < 0)
        {
            return std::nullopt;
        }
        const auto& flat = m_source->flatLines();
        if (static_cast<std::size_t>(r.flatIndex) >= flat.size())
        {
            return std::nullopt;
        }
        const auto& line = flat[static_cast<std::size_t>(r.flatIndex)];
        if (line.kind == gf::git::bo::DiffLineKind::Header)
        {
            return std::nullopt;
        }
        return QString::fromStdString(line.content);
    }
} // namespace gf::desktop
