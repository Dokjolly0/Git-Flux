#include "desktop/viewmodels/dock_layout_viewmodel.hpp"

#include "core/modules/layouts/bl/dock_layout_engine.hpp"

#include "core/modules/session/bo/session_layout.hpp"

#include <algorithm>
#include <array>

namespace gf::desktop
{
    namespace
    {
        QString toolPosition(layouts::bo::ToolPosition position)
        {
            using layouts::bo::ToolPosition;
            if (position == ToolPosition::WithInspector) return QStringLiteral("tabs");
            if (position == ToolPosition::Opposite) return QStringLiteral("opposite");
            return QStringLiteral("default");
        }

        QRect rect(const layouts::bo::DockRect& frame)
        {
            return {frame.x, frame.y, frame.width, frame.height};
        }
    }

    layouts::bo::DockViewport DockLayoutViewModel::view() const
    {
        return {m_viewport.width(), m_viewport.height(), m_diffSidebar || m_layout.inspectorWidth == 0 ? m_inspectorWidth : m_layout.inspectorWidth,
                m_layout.terminalHeight == 0 ? m_terminalHeight : m_layout.terminalHeight, m_terminalVisible,
                m_terminalMaximized, m_diffSidebar, m_diffSidebarRight, m_diffOpen};
    }

    QVariantMap DockLayoutViewModel::frames() const
    {
        const auto result = layouts::bl::arrange(m_layout, view());
        return {{QStringLiteral("main"), rect(result.main)},
                {QStringLiteral("diff"), rect(result.diff)},
                {QStringLiteral("reviewHandle"), rect(result.reviewHandle)},
                {QStringLiteral("reviewStacked"), result.reviewStacked},
                {QStringLiteral("auxiliary"), rect(result.auxiliary)},
                {QStringLiteral("auxiliaryHandle"), rect(result.auxiliaryHandle)},
                {QStringLiteral("staging"), rect(result.staging)},
                {QStringLiteral("operations"), rect(result.operations)},
                {QStringLiteral("inspector"), rect(result.inspector)},
                {QStringLiteral("terminal"), rect(result.terminal)},
                {QStringLiteral("inspectorHandle"), rect(result.inspectorHandle)},
                {QStringLiteral("terminalHandle"), rect(result.terminalHandle)}};
    }

    QString DockLayoutViewModel::terminalPosition() const
    {
        using layouts::bo::TerminalPosition;
        switch (m_layout.terminal)
        {
        case TerminalPosition::Top: return QStringLiteral("top");
        case TerminalPosition::Bottom: return QStringLiteral("bottom");
        case TerminalPosition::Tabbed: return QStringLiteral("tabs");
        case TerminalPosition::UnderMain: return QStringLiteral("under");
        }
        return {};
    }

    QString DockLayoutViewModel::diffPosition() const
    {
        using layouts::bo::DiffPosition;
        switch (m_layout.diff)
        {
        case DiffPosition::Left: return QStringLiteral("left");
        case DiffPosition::Right: return QStringLiteral("right");
        case DiffPosition::Top: return QStringLiteral("top");
        case DiffPosition::Bottom: return QStringLiteral("bottom");
        case DiffPosition::Tabbed: return QStringLiteral("tabs");
        case DiffPosition::Replace: return QStringLiteral("replace");
        }
        return {};
    }

    QString DockLayoutViewModel::stagingPosition() const { return toolPosition(m_layout.staging); }
    QString DockLayoutViewModel::operationsPosition() const { return toolPosition(m_layout.operations); }

    bool DockLayoutViewModel::movePanel(const QString& panel, const QString& destination)
    {
        if (m_diffSidebar) return false;
        auto next = m_layout;
        if (!layouts::bl::movePanel(next, panel.toStdString(), destination.toStdString())) return false;
        if (m_layout != next)
        {
            m_layout = next;
            edited();
        }
        emit panelPlaced(panel, destination);
        return true;
    }

    QRect DockLayoutViewModel::preview(const QString& panel, const QString& destination) const
    {
        auto next = m_layout;
        if (m_diffSidebar || !layouts::bl::movePanel(next, panel.toStdString(), destination.toStdString())) return {};
        const auto result = layouts::bl::arrange(next, view());
        if (panel == QLatin1String("terminal")) return rect(result.terminal);
        if (panel == QLatin1String("graph")) return rect(result.main);
        if (panel == QLatin1String("diff")) return rect(result.diff);
        if (panel == QLatin1String("staging")) return rect(result.staging);
        if (panel == QLatin1String("operations")) return rect(result.operations);
        return rect(result.inspector);
    }

    QVariantList DockLayoutViewModel::layoutDiagram(const QString& presetId, const QString& panel,
                                                   const QString& destination) const
    {
        using layouts::bo::DockRect;
        using layouts::bo::ToolPosition;
        const auto preset = presetId.isEmpty() || !m_presetResolver ? std::nullopt : m_presetResolver(presetId);
        auto layout = preset.value_or(m_layout);
        // Show where panels will appear once opened. The chosen placements are independent of
        // the transient file history, and the diagram has a reference size across windows.
        layout.locked = false;
        if (panel == QLatin1String("inspector") && destination == QLatin1String("hide"))
        {
            if (!layout.inspectorHasTabs()) layout.inspectorHidden = true;
        }
        else if (!destination.isEmpty())
        {
            const bool moved = layouts::bl::movePanel(layout, panel.toStdString(), destination.toStdString());
            (void)moved;
        }

        constexpr int width = 1560;
        constexpr int height = 880;
        const auto frames = layouts::bl::arrange(layout, {width, height,
            layout.inspectorWidth > 0 ? layout.inspectorWidth : session::bo::kDefaultInspectorWidth,
            layout.terminalHeight > 0 ? layout.terminalHeight : session::bo::kDefaultTerminalHeight,
            true, false, false, false, true});
        const auto staging = panel == QLatin1String("staging") && layout.staging == ToolPosition::Default
            ? frames.inspector : frames.staging;
        const std::array positions{
            std::pair{"graph", frames.main}, std::pair{"diff", frames.diff},
            std::pair{"inspector", frames.inspector}, std::pair{"terminal", frames.terminal},
            std::pair{"staging", staging}, std::pair{"operations", frames.operations}
        };
        struct Cell
        {
            DockRect rect;
            QStringList panels;
        };
        std::vector<Cell> cells;
        for (const auto& [id, frame] : positions)
        {
            if (frame.width <= 0 || frame.height <= 0) continue;
            const auto group = std::ranges::find(cells, frame, &Cell::rect);
            if (group == cells.end()) cells.push_back({frame, {QString::fromLatin1(id)}});
            else group->panels.push_back(QString::fromLatin1(id));
        }
        QVariantList result;
        for (const auto& cell : cells)
        {
            const QRectF normalized(static_cast<qreal>(cell.rect.x) / width, static_cast<qreal>(cell.rect.y) / height,
                                    static_cast<qreal>(cell.rect.width) / width,
                                    static_cast<qreal>(cell.rect.height) / height);
            result.push_back(QVariantMap{{QStringLiteral("frame"), normalized},
                                         {QStringLiteral("panels"), cell.panels}});
        }
        return result;
    }

    int DockLayoutViewModel::fittedInspectorWidth(const int requested) const
    {
        auto sizing = view();
        // Zero normally means automatic width, whereas dragging past the edge means minimum width.
        sizing.inspectorWidth = requested > 0 ? requested : 1;
        return layouts::bl::arrange(m_layout, sizing).inspector.width;
    }

    int DockLayoutViewModel::fittedTerminalHeight(const int requested) const
    {
        auto sizing = view();
        sizing.terminalMaximized = false;
        sizing.terminalHeight = requested;
        return layouts::bl::arrange(m_layout, sizing).terminal.height;
    }

    void DockLayoutViewModel::resizeInspector(const int requested)
    {
        if (m_diffSidebar || m_layout.locked) return;
        const int width = session::bo::clampInspectorWidth(requested);
        if (m_layout.inspectorWidth == width) return;
        m_layout.inspectorWidth = width;
        edited();
    }

    void DockLayoutViewModel::resizeTerminal(const int requested)
    {
        if (m_diffSidebar || m_layout.locked) return;
        const int height = session::bo::clampTerminalHeight(requested);
        if (m_layout.terminalHeight == height) return;
        m_layout.terminalHeight = height;
        edited();
    }

    void DockLayoutViewModel::resizeReview(const int requested)
    {
        if (m_diffSidebar || m_layout.locked) return;
        const auto current = layouts::bl::arrange(m_layout, view());
        if (rect(current.reviewHandle).isEmpty()) return;
        auto& preferred = current.reviewStacked ? m_layout.diffHeight : m_layout.diffWidth;
        preferred = std::max(1, requested);
        const auto fitted = layouts::bl::arrange(m_layout, view()).diff;
        preferred = std::max(1, current.reviewStacked ? fitted.height : fitted.width);
        edited();
    }

    void DockLayoutViewModel::resizeAuxiliary(const int requested)
    {
        if (m_diffSidebar || m_layout.locked) return;
        auto next = m_layout;
        next.auxiliaryWidth = requested;
        const int width = layouts::bl::arrange(next, view()).auxiliary.width;
        if (width <= 0 || width == m_layout.auxiliaryWidth) return;
        m_layout.auxiliaryWidth = width;
        edited();
    }

    void DockLayoutViewModel::setLocked(const bool value)
    {
        if (m_layout.locked == value) return;
        m_layout.locked = value;
        edited();
    }

    void DockLayoutViewModel::toggleInspector()
    {
        if (m_diffSidebar || m_layout.locked || m_layout.inspectorHasTabs()) return;
        m_layout.inspectorHidden = !m_layout.inspectorHidden;
        edited();
    }

    void DockLayoutViewModel::resetLayout()
    {
        if (m_diffSidebar || m_layout.locked) return;
        auto classic = layouts::bo::DockLayout{};
        classic.inspectorWidth = m_layout.inspectorWidth;
        classic.terminalHeight = m_layout.terminalHeight;
        replaceLayout(classic);
        edited();
    }
} // namespace gf::desktop
