#include "desktop/viewmodels/split_diff_list_model.hpp"

namespace gf::desktop
{
    namespace
    {
        constexpr std::size_t kMaxCachedSplitRichCells = 512;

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

    SplitDiffListModel::SplitDiffListModel(QObject* parent)
        : QAbstractListModel(parent)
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

    QString SplitDiffListModel::highlightCell(const std::size_t rowIdx, const bool isLeft) const
    {
        const auto& row = m_rows[rowIdx];
        const SplitCellKind kind = isLeft ? row.leftKind : row.rightKind;
        if (row.isHunkHeader || kind == SplitCellKind::Empty)
        {
            return {};
        }

        const bool sharedContext = (row.leftKind == SplitCellKind::Context && row.rightKind == SplitCellKind::Context);
        const std::size_t cacheKey = (rowIdx << 1U) | (sharedContext || isLeft ? 0U : 1U);
        if (const auto it = m_richCache.find(cacheKey); it != m_richCache.end())
        {
            return it->second;
        }

        const std::string& content = (sharedContext || isLeft) ? row.leftContent : row.rightContent;
        std::string html;
        if (m_language == gf::core::syntax::Language::Markdown && rowIdx < m_mdStates.size())
        {
            auto state = (sharedContext || isLeft) ? m_mdStates[rowIdx].leftState : m_mdStates[rowIdx].rightState;
            html = gf::core::syntax::SyntaxHighlighter::highlightLine(content, m_language, state);
        }
        else
        {
            html = gf::core::syntax::SyntaxHighlighter::highlightLine(content, m_language);
        }

        if (m_richCache.size() >= kMaxCachedSplitRichCells)
        {
            m_richCache.clear();
        }
        QString result = QString::fromStdString(html);
        m_richCache.emplace(cacheKey, result);
        return result;
    }

    QVariant SplitDiffListModel::data(const QModelIndex& index, int role) const
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_rows.size()))
        {
            return {};
        }

        const std::size_t rowIdx = static_cast<std::size_t>(index.row());
        const auto& row = m_rows[rowIdx];

        switch (role)
        {
        case IsHunkHeaderRole:
            return row.isHunkHeader;

        case HunkHeaderRole:
            return row.isHunkHeader ? QString::fromStdString(row.leftContent) : QString{};

        case LeftLineRole:
            return (!row.isHunkHeader && row.leftLine > 0) ? QString::number(row.leftLine) : QString{};

        case RightLineRole:
            return (!row.isHunkHeader && row.rightLine > 0) ? QString::number(row.rightLine) : QString{};

        case LeftContentRole:
            if (row.isHunkHeader || row.leftKind == SplitCellKind::Empty) return QString{};
            return QString::fromStdString(row.leftContent);

        case RightContentRole:
            if (row.isHunkHeader || row.rightKind == SplitCellKind::Empty) return QString{};
            if (row.leftKind == SplitCellKind::Context && row.rightKind == SplitCellKind::Context)
            {
                return QString::fromStdString(row.leftContent);
            }
            return QString::fromStdString(row.rightContent);

        case LeftRichContentRole:
            return highlightCell(rowIdx, true);

        case RightRichContentRole:
            return highlightCell(rowIdx, false);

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
            {LeftKindRole, "leftKind"},
            {RightKindRole, "rightKind"},
            {LeftBgColorRole, "leftBgColor"},
            {RightBgColorRole, "rightBgColor"},
            {LeftFgColorRole, "leftFgColor"},
            {RightFgColorRole, "rightFgColor"}
        };
    }

    void SplitDiffListModel::setRows(std::vector<SplitDiffRow> rows,
                                     gf::core::syntax::Language language,
                                     std::vector<SplitMarkdownRowState> mdStates)
    {
        beginResetModel();
        m_richCache.clear();
        m_rows = std::move(rows);
        m_language = language;
        m_mdStates = std::move(mdStates);
        endResetModel();
    }

    void SplitDiffListModel::clear()
    {
        beginResetModel();
        m_richCache.clear();
        m_rows.clear();
        m_rows.shrink_to_fit();
        m_mdStates.clear();
        m_mdStates.shrink_to_fit();
        m_language = gf::core::syntax::Language::Unknown;
        endResetModel();
    }

    std::optional<QString> SplitDiffListModel::extractCellText(const int row, const bool isLeft) const
    {
        if (row < 0 || row >= static_cast<int>(m_rows.size()))
        {
            return std::nullopt;
        }
        const auto& r = m_rows[static_cast<std::size_t>(row)];
        if (r.isHunkHeader)
        {
            return std::nullopt;
        }
        const SplitCellKind kind = isLeft ? r.leftKind : r.rightKind;
        if (kind == SplitCellKind::Empty)
        {
            return std::nullopt;
        }
        if (isLeft || (r.leftKind == SplitCellKind::Context && r.rightKind == SplitCellKind::Context))
        {
            return QString::fromStdString(r.leftContent);
        }
        return QString::fromStdString(r.rightContent);
    }
} // namespace gf::desktop
