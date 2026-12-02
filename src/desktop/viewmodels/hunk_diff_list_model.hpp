#pragma once

#include <QAbstractListModel>
#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace gf::desktop
{
    class DiffLineListModel;

    enum class HunkRowType : std::uint8_t
    {
        CardHeader = 0,
        CodeLine,
        CardFooter
    };

    /// Compact 12-byte virtualized row for the Hunk cards view.
    /// References `DiffLineListModel::flatLines()` by index — zero string duplication,
    /// zero per-hunk Repeater, and shared on-demand syntax highlighting cache.
    struct HunkDiffRow
    {
        HunkRowType type = HunkRowType::CodeLine;
        int hunkIndex = 0;
        int flatIndex = -1;
    };

    class HunkDiffListModel final : public QAbstractListModel
    {
        Q_OBJECT

    public:
        enum Roles
        {
            RowTypeRole = Qt::UserRole + 1,
            HunkIndexRole,
            LineKindRole,
            OldLineNumberRole,
            NewLineNumberRole,
            ContentRole,
            RichContentRole,
            StyledContentRole,
            HeaderTextRole,
            BgColorRole,
            FgColorRole
        };

        Q_ENUM(Roles)

        explicit HunkDiffListModel(const DiffLineListModel* source, QObject* parent = nullptr);
        ~HunkDiffListModel() override = default;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        void setRows(std::vector<HunkDiffRow> rows, int hunkCount);
        void clear();

        [[nodiscard]] int hunkCount() const noexcept { return m_hunkCount; }
        [[nodiscard]] const std::vector<HunkDiffRow>& rows() const noexcept { return m_rows; }
        [[nodiscard]] std::optional<QString> extractLineText(int row) const;

    private:
        const DiffLineListModel* m_source = nullptr;
        std::vector<HunkDiffRow> m_rows;
        int m_hunkCount = 0;
    };
} // namespace gf::desktop
