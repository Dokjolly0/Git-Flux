#include "desktop/viewmodels/dock_layout_viewmodel.hpp"

#include "core/modules/layouts/bl/dock_layout_engine.hpp"

namespace gf::desktop
{
    namespace
    {
        QRect rect(const layouts::bo::DockRect& frame)
        {
            return {frame.x, frame.y, frame.width, frame.height};
        }
    }

    layouts::bo::DockViewport DockLayoutViewModel::view() const
    {
        return {m_viewport.width(), m_viewport.height(), m_inspectorWidth, m_terminalHeight, m_terminalVisible,
                m_terminalMaximized, m_diffSidebar, m_diffSidebarRight};
    }

    QVariantMap DockLayoutViewModel::frames() const
    {
        const auto result = layouts::bl::arrange(m_layout, view());
        return {{QStringLiteral("main"), rect(result.main)},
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

    bool DockLayoutViewModel::movePanel(const QString& panel, const QString& destination)
    {
        if (m_diffSidebar) return false;
        auto next = m_layout;
        if (!layouts::bl::movePanel(next, panel.toStdString(), destination.toStdString())) return false;
        if (m_layout != next)
        {
            m_layout = next;
            emit framesChanged();
        }
        return true;
    }

    QRect DockLayoutViewModel::preview(const QString& panel, const QString& destination) const
    {
        auto next = m_layout;
        if (m_diffSidebar || !layouts::bl::movePanel(next, panel.toStdString(), destination.toStdString())) return {};
        const auto result = layouts::bl::arrange(next, view());
        return rect(panel == QLatin1String("terminal") ? result.terminal : result.inspector);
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

    void DockLayoutViewModel::setLocked(const bool value)
    {
        if (m_layout.locked == value) return;
        m_layout.locked = value;
        emit framesChanged();
    }

    void DockLayoutViewModel::toggleInspector()
    {
        if (m_diffSidebar || m_layout.locked || m_layout.terminal == layouts::bo::TerminalPosition::Tabbed) return;
        m_layout.inspectorHidden = !m_layout.inspectorHidden;
        emit framesChanged();
    }

    void DockLayoutViewModel::resetLayout()
    {
        if (m_diffSidebar || m_layout.locked) return;
        m_layout = {};
        emit framesChanged();
    }
} // namespace gf::desktop
