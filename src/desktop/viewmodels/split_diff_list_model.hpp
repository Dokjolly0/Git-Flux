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
    enum class SplitCellKind : std::uint8_t
    {
        Empty = 0,
        Context,
        Addition,
        Deletion,
        NoNewline
    };

    /// Compact representation of a single row in the side-by-side diff view.
    /// For hunk headers, `leftContent` holds the header string.
    /// For context lines (both sides identical), only `leftContent` is populated;
    /// `rightContent` stays empty and `data()` serves `leftContent` for both sides.
    struct SplitDiffRow
    {
        bool isHunkHeader = false;
        SplitCellKind leftKind = SplitCellKind::Empty;
        SplitCellKind rightKind = SplitCellKind::Empty;
        int leftLine = 0;
        int rightLine = 0;
        std::string leftContent;
        std::string rightContent;
    };

#ifndef Q_MOC_RUN
    struct SplitMarkdownRowState
    {
        gf::core::syntax::MarkdownLineState leftState{};
        gf::core::syntax::MarkdownLineState rightState{};
    };
#endif

    class SplitDiffListModel final : public QAbstractListModel
    {
        Q_OBJECT

    public:
        enum Roles
        {
            IsHunkHeaderRole = Qt::UserRole + 1,
            HunkHeaderRole,
            LeftLineRole,
            RightLineRole,
            LeftContentRole,
            RightContentRole,
            LeftRichContentRole,
            RightRichContentRole,
            LeftKindRole,
            RightKindRole,
            LeftBgColorRole,
            RightBgColorRole,
            LeftFgColorRole,
            RightFgColorRole
        };

        Q_ENUM(Roles)

        explicit SplitDiffListModel(QObject* parent = nullptr);
        ~SplitDiffListModel() override = default;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

#ifndef Q_MOC_RUN
        void setRows(std::vector<SplitDiffRow> rows,
                     gf::core::syntax::Language language,
                     std::vector<SplitMarkdownRowState> mdStates = {});
#endif
        void clear();

        [[nodiscard]] const std::vector<SplitDiffRow>& rows() const noexcept { return m_rows; }
        [[nodiscard]] std::optional<QString> extractCellText(int row, bool isLeft) const;

    private:
        [[nodiscard]] QString highlightCell(std::size_t rowIdx, bool isLeft) const;

        std::vector<SplitDiffRow> m_rows;
#ifndef Q_MOC_RUN
        gf::core::syntax::Language m_language = gf::core::syntax::Language::Unknown;
        std::vector<SplitMarkdownRowState> m_mdStates;
#endif
        // Bounded on-demand HTML cache keyed by (rowIdx << 1) | (isRight ? 1 : 0).
        // Context rows always share the left key so each context line is highlighted once.
        mutable std::unordered_map<std::size_t, QString> m_richCache;
    };
} // namespace gf::desktop
