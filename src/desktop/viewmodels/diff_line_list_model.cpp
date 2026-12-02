#include "desktop/viewmodels/diff_line_list_model.hpp"

namespace gf::desktop
{
    namespace
    {
        constexpr std::size_t kMaxCachedInlineRows = 512;
    }

    DiffLineListModel::DiffLineListModel(QObject* parent)
        : QAbstractListModel(parent)
    {
    }

    int DiffLineListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid())
        {
            return 0;
        }
        return static_cast<int>(m_lines.size());
    }

    QString DiffLineListModel::highlightedLineAt(const std::size_t rowIdx) const
    {
        if (rowIdx >= m_lines.size())
        {
            return {};
        }
        if (const auto it = m_richCache.find(rowIdx); it != m_richCache.end())
        {
            return it->second;
        }

        const auto& line = m_lines[rowIdx];
        std::string html;
        if (line.kind == gf::git::bo::DiffLineKind::Header)
        {
            html = gf::core::syntax::SyntaxHighlighter::escapeHtml(line.content);
        }
        else if (m_language == gf::core::syntax::Language::Markdown && rowIdx < m_mdStates.size())
        {
            auto state = m_mdStates[rowIdx];
            html = gf::core::syntax::SyntaxHighlighter::highlightLine(line.content, m_language, state);
        }
        else
        {
            html = gf::core::syntax::SyntaxHighlighter::highlightLine(line.content, m_language);
        }

        if (m_richCache.size() >= kMaxCachedInlineRows)
        {
            m_richCache.clear();
        }
        QString result = QString::fromStdString(html);
        m_richCache.emplace(rowIdx, result);
        return result;
    }

    QString DiffLineListModel::styledLineAt(const std::size_t rowIdx) const
    {
        if (rowIdx >= m_lines.size())
        {
            return {};
        }
        if (const auto it = m_styledCache.find(rowIdx); it != m_styledCache.end())
        {
            return it->second;
        }

        const auto& line = m_lines[rowIdx];
        std::string styled;
        if (line.kind == gf::git::bo::DiffLineKind::Header)
        {
            styled = gf::core::syntax::SyntaxHighlighter::escapeHtml(line.content);
        }
        else if (m_language == gf::core::syntax::Language::Markdown && rowIdx < m_mdStates.size())
        {
            auto state = m_mdStates[rowIdx];
            styled = gf::core::syntax::SyntaxHighlighter::highlightLineStyled(line.content, m_language, state);
        }
        else
        {
            styled = gf::core::syntax::SyntaxHighlighter::highlightLineStyled(line.content, m_language);
        }

        if (m_styledCache.size() >= kMaxCachedInlineRows)
        {
            m_styledCache.clear();
        }
        QString result = QString::fromStdString(styled);
        m_styledCache.emplace(rowIdx, result);
        return result;
    }

    QVariant DiffLineListModel::data(const QModelIndex& index, int role) const
    {
        if (!index.isValid() || index.row() < 0 ||
            index.row() >= static_cast<int>(m_lines.size()))
        {
            return {};
        }

        const std::size_t rowIdx = static_cast<std::size_t>(index.row());
        const auto& line = m_lines[rowIdx];

        switch (role)
        {
        case LineKindRole:
            switch (line.kind)
            {
            case gf::git::bo::DiffLineKind::Context: return QStringLiteral("context");
            case gf::git::bo::DiffLineKind::Addition: return QStringLiteral("addition");
            case gf::git::bo::DiffLineKind::Deletion: return QStringLiteral("deletion");
            case gf::git::bo::DiffLineKind::Header: return QStringLiteral("header");
            case gf::git::bo::DiffLineKind::NoNewline: return QStringLiteral("noNewline");
            }
            return QStringLiteral("context");

        case OldLineNumberRole:
            return line.oldLineNumber.has_value()
                       ? QString::number(*line.oldLineNumber)
                       : QString{};

        case NewLineNumberRole:
            return line.newLineNumber.has_value()
                       ? QString::number(*line.newLineNumber)
                       : QString{};

        case ContentRole:
        case Qt::DisplayRole:
            return QString::fromStdString(line.content);

        case RichContentRole:
            return highlightedLineAt(rowIdx);

        case StyledContentRole:
            return styledLineAt(rowIdx);

        case BgColorRole:
            switch (line.kind)
            {
            case gf::git::bo::DiffLineKind::Addition:
                return QStringLiteral("#143525"); // Subtle dark green
            case gf::git::bo::DiffLineKind::Deletion:
                return QStringLiteral("#3E181C"); // Subtle dark red
            case gf::git::bo::DiffLineKind::Header:
                return QStringLiteral("#1E293B"); // Dark slate blue
            case gf::git::bo::DiffLineKind::Context:
            case gf::git::bo::DiffLineKind::NoNewline:
            default:
                return QStringLiteral("transparent");
            }

        case FgColorRole:
            switch (line.kind)
            {
            case gf::git::bo::DiffLineKind::Addition:
                return QStringLiteral("#4ADE80"); // Bright green
            case gf::git::bo::DiffLineKind::Deletion:
                return QStringLiteral("#F87171"); // Salmon red
            case gf::git::bo::DiffLineKind::Header:
                return QStringLiteral("#93C5FD"); // Sky blue
            case gf::git::bo::DiffLineKind::NoNewline:
                return QStringLiteral("#64748B"); // Slate grey
            case gf::git::bo::DiffLineKind::Context:
            default:
                return QStringLiteral("#E2E8F0"); // Standard light text
            }

        default:
            return {};
        }
    }

    QHash<int, QByteArray> DiffLineListModel::roleNames() const
    {
        return {
            {LineKindRole, "lineKind"},
            {OldLineNumberRole, "oldLineNumber"},
            {NewLineNumberRole, "newLineNumber"},
            {ContentRole, "content"},
            {RichContentRole, "richContent"},
            {StyledContentRole, "styledContent"},
            {BgColorRole, "bgColor"},
            {FgColorRole, "fgColor"}
        };
    }

    void DiffLineListModel::setRows(std::vector<gf::git::bo::DiffLine> lines,
                                    gf::core::syntax::Language language,
                                    std::vector<gf::core::syntax::MarkdownLineState> mdStates)
    {
        beginResetModel();
        m_richCache.clear();
        m_styledCache.clear();
        m_lines = std::move(lines);
        m_language = language;
        m_mdStates = std::move(mdStates);
        endResetModel();
    }

    void DiffLineListModel::clear()
    {
        beginResetModel();
        m_richCache.clear();
        m_styledCache.clear();
        m_lines.clear();
        m_lines.shrink_to_fit();
        m_mdStates.clear();
        m_mdStates.shrink_to_fit();
        m_language = gf::core::syntax::Language::Unknown;
        endResetModel();
    }
} // namespace gf::desktop
