#include "desktop/viewmodels/blame_line_list_model.hpp"

namespace gf::desktop
{
    namespace
    {
        constexpr std::size_t kMaxCachedBlameRows = 512;
    }

    BlameLineListModel::BlameLineListModel(QObject* parent)
        : QAbstractListModel(parent)
    {
    }

    int BlameLineListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid())
        {
            return 0;
        }
        return static_cast<int>(m_lines.size());
    }

    QString BlameLineListModel::highlightedLineAt(const std::size_t rowIdx) const
    {
        if (rowIdx >= m_lines.size())
        {
            return {};
        }
        if (const auto it = m_richCache.find(rowIdx); it != m_richCache.end())
        {
            return it->second;
        }

        const auto& content = m_lines[rowIdx].content;
        std::string html;
        if (m_language == gf::core::syntax::Language::Markdown && rowIdx < m_mdStates.size())
        {
            auto state = m_mdStates[rowIdx];
            html = gf::core::syntax::SyntaxHighlighter::highlightLine(content, m_language, state);
        }
        else
        {
            html = gf::core::syntax::SyntaxHighlighter::highlightLine(content, m_language);
        }

        if (m_richCache.size() >= kMaxCachedBlameRows)
        {
            m_richCache.clear();
        }
        QString result = QString::fromStdString(html);
        m_richCache.emplace(rowIdx, result);
        return result;
    }

    QString BlameLineListModel::styledLineAt(const std::size_t rowIdx) const
    {
        if (rowIdx >= m_lines.size())
        {
            return {};
        }
        if (const auto it = m_styledCache.find(rowIdx); it != m_styledCache.end())
        {
            return it->second;
        }

        const auto& content = m_lines[rowIdx].content;
        std::string styled;
        if (m_language == gf::core::syntax::Language::Markdown && rowIdx < m_mdStates.size())
        {
            auto state = m_mdStates[rowIdx];
            styled = gf::core::syntax::SyntaxHighlighter::highlightLineStyled(content, m_language, state);
        }
        else
        {
            styled = gf::core::syntax::SyntaxHighlighter::highlightLineStyled(content, m_language);
        }

        if (m_styledCache.size() >= kMaxCachedBlameRows)
        {
            m_styledCache.clear();
        }
        QString result = QString::fromStdString(styled);
        m_styledCache.emplace(rowIdx, result);
        return result;
    }

    QVariant BlameLineListModel::data(const QModelIndex& index, int role) const
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_lines.size()))
        {
            return {};
        }

        const std::size_t rowIdx = static_cast<std::size_t>(index.row());
        const auto& line = m_lines[rowIdx];
        const BlameCommitMeta* meta = (line.commitIndex < m_commits.size())
            ? &m_commits[line.commitIndex]
            : nullptr;

        switch (role)
        {
        case CommitShaRole: return meta ? meta->commitSha : QString{};
        case ShortShaRole: return meta ? meta->shortSha : QString{};
        case AuthorRole: return meta ? meta->author : QString{};
        case AuthorEmailRole: return meta ? meta->authorEmail : QString{};
        case DateRole: return meta ? meta->date : QString{};
        case LineNumberRole: return line.lineNumber;
        case ContentRole:
        case Qt::DisplayRole:
            return QString::fromStdString(line.content);
        case RichContentRole: return highlightedLineAt(rowIdx);
        case StyledContentRole: return styledLineAt(rowIdx);
        case AvatarUrlRole: return meta ? meta->avatarUrl : QString{};
        case InitialsRole: return meta ? meta->initials : QString{};
        case ColorRole: return meta ? meta->color : QString{};
        default:
            return {};
        }
    }

    QHash<int, QByteArray> BlameLineListModel::roleNames() const
    {
        return {
            {CommitShaRole, "commitSha"},
            {ShortShaRole, "shortSha"},
            {AuthorRole, "author"},
            {AuthorEmailRole, "authorEmail"},
            {DateRole, "date"},
            {LineNumberRole, "lineNumber"},
            {ContentRole, "content"},
            {RichContentRole, "richContent"},
            {StyledContentRole, "styledContent"},
            {AvatarUrlRole, "avatarUrl"},
            {InitialsRole, "initials"},
            {ColorRole, "color"}
        };
    }

    void BlameLineListModel::setRows(std::vector<BlameCommitMeta> commits,
                                     std::vector<BlameLineEntry> lines,
                                     gf::core::syntax::Language language,
                                     std::vector<gf::core::syntax::MarkdownLineState> mdStates)
    {
        beginResetModel();
        m_richCache.clear();
        m_styledCache.clear();
        m_commits = std::move(commits);
        m_lines = std::move(lines);
        m_language = language;
        m_mdStates = std::move(mdStates);
        endResetModel();
    }

    void BlameLineListModel::clear()
    {
        beginResetModel();
        m_richCache.clear();
        m_styledCache.clear();
        m_commits.clear();
        m_commits.shrink_to_fit();
        m_lines.clear();
        m_lines.shrink_to_fit();
        m_mdStates.clear();
        m_mdStates.shrink_to_fit();
        m_language = gf::core::syntax::Language::Unknown;
        endResetModel();
    }

    std::optional<QString> BlameLineListModel::extractLineText(const int row) const
    {
        if (row < 0 || row >= static_cast<int>(m_lines.size()))
        {
            return std::nullopt;
        }
        return QString::fromStdString(m_lines[static_cast<std::size_t>(row)].content);
    }
} // namespace gf::desktop
