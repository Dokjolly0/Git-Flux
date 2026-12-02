#pragma once

#include <QAbstractListModel>
#include <QString>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef Q_MOC_RUN
#include "core/modules/syntax/language_detector.hpp"
#include "core/modules/syntax/syntax_highlighter.hpp"
#else
namespace gf::core::syntax
{
    enum class Language;
    struct MarkdownLineState;
}
#endif

namespace gf::desktop
{
    /// Deduplicated per-commit metadata stored once per unique commit SHA in a blamed file.
    struct BlameCommitMeta
    {
        QString commitSha;
        QString shortSha;
        QString author;
        QString authorEmail;
        QString date;
        QString avatarUrl;
        QString initials;
        QString color;
    };

    struct BlameLineEntry
    {
        std::uint32_t commitIndex = 0;
        int lineNumber = 0;
        std::string content;
    };

    /// Compact, virtualized C++ list model for the Blame view:
    /// - Interns commit/author/avatar metadata once per commit SHA (saving ~98% metadata RAM)
    /// - Computes syntax highlighting on demand with a bounded 512-row cache
    class BlameLineListModel final : public QAbstractListModel
    {
        Q_OBJECT

    public:
        enum Roles
        {
            CommitShaRole = Qt::UserRole + 1,
            ShortShaRole,
            AuthorRole,
            AuthorEmailRole,
            DateRole,
            LineNumberRole,
            ContentRole,
            RichContentRole,
            StyledContentRole,
            AvatarUrlRole,
            InitialsRole,
            ColorRole
        };

        Q_ENUM(Roles)

        explicit BlameLineListModel(QObject* parent = nullptr);
        ~BlameLineListModel() override = default;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

#ifndef Q_MOC_RUN
        void setRows(std::vector<BlameCommitMeta> commits,
                     std::vector<BlameLineEntry> lines,
                     gf::core::syntax::Language language = gf::core::syntax::Language::Unknown,
                     std::vector<gf::core::syntax::MarkdownLineState> mdStates = {});
#endif
        void clear();

        [[nodiscard]] std::optional<QString> extractLineText(int row) const;

    private:
        [[nodiscard]] QString highlightedLineAt(std::size_t rowIdx) const;
        [[nodiscard]] QString styledLineAt(std::size_t rowIdx) const;

        std::vector<BlameCommitMeta> m_commits;
        std::vector<BlameLineEntry> m_lines;
#ifndef Q_MOC_RUN
        gf::core::syntax::Language m_language = gf::core::syntax::Language::Unknown;
        std::vector<gf::core::syntax::MarkdownLineState> m_mdStates;
#endif
        mutable std::unordered_map<std::size_t, QString> m_richCache;
        mutable std::unordered_map<std::size_t, QString> m_styledCache;
    };
} // namespace gf::desktop
