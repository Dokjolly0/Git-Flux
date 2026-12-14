#include "desktop/viewmodels/dock_layout_viewmodel.hpp"

#include "core/modules/settings/ports/settings_store.hpp"
#include "desktop/viewmodels/layout_sections.hpp"

#include <QJsonDocument>

namespace gf::desktop
{
    namespace
    {
        constexpr auto layoutKey = "layout.dock.global";
    }

    void DockLayoutViewModel::setStore(settings::ports::ISettingsStore* store, const layouts::bo::DockLayout& global)
    {
        m_store = store;
        m_global = global;
        m_globalDirty = false;
        if (!m_workspaceScoped) replaceLayout(m_global);
    }

    void DockLayoutViewModel::setPresetResolver(
        std::function<std::optional<layouts::bo::DockLayout>(const QString&)> resolver)
    {
        m_presetResolver = std::move(resolver);
    }

    void DockLayoutViewModel::setScope(const bool workspace, const layouts::bo::DockLayout& layout)
    {
        m_workspaceScoped = workspace;
        replaceLayout(layout);
        emit scopeChanged();
    }

    void DockLayoutViewModel::showLayout(const layouts::bo::DockLayout& layout)
    {
        if (!m_workspaceScoped)
        {
            m_global = layout;
            m_globalDirty = true;
        }
        replaceLayout(layout);
    }

    void DockLayoutViewModel::adoptGlobal(const layouts::bo::DockLayout& layout)
    {
        m_global = layout;
        m_globalDirty = false;
        if (!m_workspaceScoped) replaceLayout(layout);
    }

    QJsonObject DockLayoutViewModel::snapshot() const { return encodeDock(m_layout); }

    layouts::bo::DockLayout DockLayoutViewModel::captured() const
    {
        auto layout = m_layout;
        layout.locked = false;
        if (layout.inspectorWidth == 0) layout.inspectorWidth = m_inspectorWidth;
        if (layout.terminalHeight == 0) layout.terminalHeight = m_terminalHeight;
        return layout;
    }

    void DockLayoutViewModel::replaceLayout(const layouts::bo::DockLayout& layout)
    {
        m_layout = layout;
        emit framesChanged();
        emit layoutReset();
    }

    void DockLayoutViewModel::edited()
    {
        if (!m_workspaceScoped)
        {
            m_global = m_layout;
            m_globalDirty = true;
        }
        emit framesChanged();
        emit layoutEdited();
    }

    bool DockLayoutViewModel::flushGlobal()
    {
        if (!m_globalDirty || !m_store) return true;
        const auto data = QJsonDocument(encodeDock(m_global)).toJson(QJsonDocument::Compact);
        if (!m_store->set(layoutKey, data.toStdString())) return false;
        m_globalDirty = false;
        return true;
    }
} // namespace gf::desktop
