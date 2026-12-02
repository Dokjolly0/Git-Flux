#include "desktop/viewmodels/split_diff_list_model.hpp"
#include "desktop/viewmodels/diff_line_list_model.hpp"

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] QString cellKindToString(const SplitCellKind kind)
        {
            switch (kind)
            {
            case SplitCellKind::Context: return QStringLiteral("context");
            case SplitCellKind::Addition: return QStringLiteral("addition");
            case SplitCellKind::Deletion: return QStringLiteral("deletion");
            case SplitCellKind::NoNewline: return QStringLiteral("noNewline");
            case SplitCellKind::Empty:
            default:
                return QStringLiteral("empty");
            }
        }

        [[nodiscard]] QString cellBgColor(const SplitCellKind kind)
        {
            switch (kind)
            {
            case SplitCellKind::Deletion: return QStringLiteral("#3B181E");
            case SplitCellKind::Addition: return QStringLiteral("#143220");
            case SplitCellKind::Empty: return QStringLiteral("#0D1117");
            case SplitCellKind::Context:
            case SplitCellKind::NoNewline:
            default:
                return QStringLiteral("transparent");
            }
        }

        [[nodiscard]] QString cellFgColor(const SplitCellKind kind)
        {
            switch (kind)
            {
            case SplitCellKind::Deletion: return QStringLiteral("#FFA198");
            case SplitCellKind::Addition: return QStringLiteral("#7EE787");
            case SplitCellKind::Empty: return QStringLiteral("#484F58");
            case SplitCellKind::Context:
            case SplitCellKind::NoNewline:
            default:
                return QStringLiteral("#E6EDF3");
            }
        }
    } // namespace

    SplitDiffListModel::SplitDiffListModel(const DiffLineListModel* source, QObject* parent)
        : QAbstractListModel(parent)
          , m_source(source)
    {
    }

    int SplitDiffListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid())
        {
            return 0;
        }
        return static_cast<int>(m_rows.size());
    }

    QVariant SplitDiffListModel::data(const QModelIndex& index, int role) const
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
        case IsHunkHeaderRole:
            return row.isHunkHeader;

        case HunkHeaderRole:
            if (!row.isHunkHeader) return QString{};
            if (const auto* l = lineAt(row.leftFlatIndex)) return QString::fromStdString(l->content);
            return QString{};

        case LeftLineRole:
            if (row.isHunkHeader || row.leftKind == SplitCellKind::Empty) return QString{};
            if (const auto* l = lineAt(row.leftFlatIndex); l && l->oldLineNumber.has_value())
            {
                return QString::number(*l->oldLineNumber);
            }
            return QString{};

        case RightLineRole:
            if (row.isHunkHeader || row.rightKind == SplitCellKind::Empty) return QString{};
            if (const auto* l = lineAt(row.rightFlatIndex); l && l->newLineNumber.has_value())
            {
                return QString::number(*l->newLineNumber);
            }
            return QString{};

        case LeftContentRole:
            if (row.isHunkHeader || row.leftKind == SplitCellKind::Empty) return QString{};
            if (const auto* l = lineAt(row.leftFlatIndex)) return QString::fromStdString(l->content);
            return QString{};

        case RightContentRole:
            if (row.isHunkHeader || row.rightKind == SplitCellKind::Empty) return QString{};
            if (const auto* l = lineAt(row.rightFlatIndex)) return QString::fromStdString(l->content);
            return QString{};

        case LeftRichContentRole:
            if (row.isHunkHeader || row.leftKind == SplitCellKind::Empty || row.leftFlatIndex < 0) return QString{};
            return m_source->highlightedLineAt(static_cast<std::size_t>(row.leftFlatIndex));

        case RightRichContentRole:
            if (row.isHunkHeader || row.rightKind == SplitCellKind::Empty || row.rightFlatIndex < 0) return QString{};
            return m_source->highlightedLineAt(static_cast<std::size_t>(row.rightFlatIndex));

        case LeftStyledContentRole:
            if (row.isHunkHeader || row.leftKind == SplitCellKind::Empty || row.leftFlatIndex < 0) return QString{};
            return m_source->styledLineAt(static_cast<std::size_t>(row.leftFlatIndex));

        case RightStyledContentRole:
            if (row.isHunkHeader || row.rightKind == SplitCellKind::Empty || row.rightFlatIndex < 0) return QString{};
            return m_source->styledLineAt(static_cast<std::size_t>(row.rightFlatIndex));

        case LeftKindRole:
            return row.isHunkHeader ? QStringLiteral("header") : cellKindToString(row.leftKind);

        case RightKindRole:
            return row.isHunkHeader ? QStringLiteral("header") : cellKindToString(row.rightKind);

        case LeftBgColorRole:
            return row.isHunkHeader ? QStringLiteral("transparent") : cellBgColor(row.leftKind);

        case RightBgColorRole:
            return row.isHunkHeader ? QStringLiteral("transparent") : cellBgColor(row.rightKind);

        case LeftFgColorRole:
            return row.isHunkHeader ? QStringLiteral("#93C5FD") : cellFgColor(row.leftKind);

        case RightFgColorRole:
            return row.isHunkHeader ? QStringLiteral("#93C5FD") : cellFgColor(row.rightKind);

        default:
            return {};
        }
    }

    QHash<int, QByteArray> SplitDiffListModel::roleNames() const
    {
        return {
            {IsHunkHeaderRole, "isHunkHeader"},
            {HunkHeaderRole, "hunkHeader"},
            {LeftLineRole, "leftLine"},
            {RightLineRole, "rightLine"},
            {LeftContentRole, "leftContent"},
            {RightContentRole, "rightContent"},
            {LeftRichContentRole, "leftRichContent"},
            {RightRichContentRole, "rightRichContent"},
            {LeftStyledContentRole, "leftStyledContent"},
            {RightStyledContentRole, "rightStyledContent"},
            {LeftKindRole, "leftKind"},
            {RightKindRole, "rightKind"},
            {LeftBgColorRole, "leftBgColor"},
            {RightBgColorRole, "rightBgColor"},
            {LeftFgColorRole, "leftFgColor"},
            {RightFgColorRole, "rightFgColor"}
        };
    }

    void SplitDiffListModel::setRows(std::vector<SplitDiffRow> rows)
    {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }

    void SplitDiffListModel::clear()
    {
        beginResetModel();
        m_rows.clear();
        m_rows.shrink_to_fit();
        endResetModel();
    }

    std::optional<QString> SplitDiffListModel::extractCellText(const int row, const bool isLeft) const
    {
        if (!m_source || row < 0 || row >= static_cast<int>(m_rows.size()))
        {
            return std::nullopt;
        }
        const auto& r = m_rows[static_cast<std::size_t>(row)];
        if (r.isHunkHeader)
        {
            return std::nullopt;
        }
        const SplitCellKind kind = isLeft ? r.leftKind : r.rightKind;
        const int flatIdx = isLeft ? r.leftFlatIndex : r.rightFlatIndex;
        if (kind == SplitCellKind::Empty || flatIdx < 0)
        {
            return std::nullopt;
        }
        const auto& flat = m_source->flatLines();
        if (static_cast<std::size_t>(flatIdx) >= flat.size())
        {
            return std::nullopt;
        }
        return QString::fromStdString(flat[static_cast<std::size_t>(flatIdx)].content);
    }
} // namespace gf::desktop
