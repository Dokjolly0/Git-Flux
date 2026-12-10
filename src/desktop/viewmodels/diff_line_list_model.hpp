#pragma once

#include <QAbstractListModel>
#include <QString>

#include <cstddef>
#include <unordered_map>
#include <vector>

#ifndef Q_MOC_RUN
#include "core/modules/git/bo/diff_models.hpp"
#include "core/modules/syntax/language_detector.hpp"
#include "core/modules/syntax/syntax_highlighter.hpp"
#else
namespace gf::git::bo
{
    struct DiffLine;
}
namespace gf::core::syntax
{
    enum class Language;
    struct MarkdownLineState;
}
#endif

namespace gf::desktop
{
    class DiffLineListModel final : public QAbstractListModel
    {
        Q_OBJECT

    public:
        enum Roles
        {
            LineKindRole = Qt::UserRole + 1,
            OldLineNumberRole,
            NewLineNumberRole,
            ContentRole,
            RichContentRole,
            StyledContentRole,
            BgColorRole,
            FgColorRole
        };

        Q_ENUM(Roles)

        explicit DiffLineListModel(QObject* parent = nullptr);
        ~DiffLineListModel() override = default;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

#ifndef Q_MOC_RUN
        /// Rows prepared off the GUI thread (headers included); syntax highlighting is computed
        /// on demand and cached for visible rows so large diffs stay compact in RAM.
        void setRows(std::vector<gf::git::bo::DiffLine> lines,
                     gf::core::syntax::Language language = gf::core::syntax::Language::Unknown,
                     std::vector<gf::core::syntax::MarkdownLineState> mdStates = {});
        [[nodiscard]] gf::core::syntax::Language language() const noexcept { return m_language; }
        [[nodiscard]] const std::vector<gf::core::syntax::MarkdownLineState>& markdownStates() const noexcept
        {
            return m_mdStates;
        }
#endif
        void clear();

        [[nodiscard]] const std::vector<gf::git::bo::DiffLine>& flatLines() const noexcept
        {
            return m_lines;
        }

        [[nodiscard]] QString highlightedLineAt(std::size_t rowIdx) const;
        [[nodiscard]] QString styledLineAt(std::size_t rowIdx) const;

    private:
        std::vector<gf::git::bo::DiffLine> m_lines;
#ifndef Q_MOC_RUN
        gf::core::syntax::Language m_language = gf::core::syntax::Language::Unknown;
        std::vector<gf::core::syntax::MarkdownLineState> m_mdStates;
#endif
        mutable std::unordered_map<std::size_t, QString> m_richCache;
        mutable std::unordered_map<std::size_t, QString> m_styledCache;
    };
} // namespace gf::desktop
