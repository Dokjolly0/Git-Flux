#pragma once

#include <QAbstractListModel>
#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace gf::desktop
{
    class DiffLineListModel;

    enum class SplitCellKind : std::uint8_t
    {
        Empty = 0,
        Context,
        Addition,
        Deletion,
        NoNewline
    };

    /// Ultra-compact 12-byte index row for side-by-side diff view.
    /// References `DiffLineListModel::flatLines()` by index — zero string duplication
    /// and shared on-demand syntax highlighting cache across Inline, Split, and Hunk views.
    struct SplitDiffRow
    {
        bool isHunkHeader = false;
        SplitCellKind leftKind = SplitCellKind::Empty;
        SplitCellKind rightKind = SplitCellKind::Empty;
        int leftFlatIndex = -1;
        int rightFlatIndex = -1;
    };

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
            LeftStyledContentRole,
            RightStyledContentRole,
            LeftKindRole,
            RightKindRole,
            LeftBgColorRole,
            RightBgColorRole,
            LeftFgColorRole,
            RightFgColorRole
        };

        Q_ENUM(Roles)

        explicit SplitDiffListModel(const DiffLineListModel* source, QObject* parent = nullptr);
        ~SplitDiffListModel() override = default;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        void setRows(std::vector<SplitDiffRow> rows);
        void clear();

        [[nodiscard]] const std::vector<SplitDiffRow>& rows() const noexcept { return m_rows; }
        [[nodiscard]] std::optional<QString> extractCellText(int row, bool isLeft) const;

    private:
        const DiffLineListModel* m_source = nullptr;
        std::vector<SplitDiffRow> m_rows;
    };
} // namespace gf::desktop
