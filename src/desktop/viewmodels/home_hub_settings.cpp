// HomeHubViewModel: glue between the Home hub and the persisted application settings.

#include "desktop/viewmodels/home_hub_viewmodel.hpp"

#include "core/modules/settings/bo/home_column.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

namespace gf::desktop
{
    using gf::settings::bo::HomeColumn;

    void HomeHubViewModel::setSettingsViewModel(SettingsViewModel* settings)
    {
        if (m_settings == settings) return;
        m_settings = settings;
        if (!m_settings) return;

        applyColumnVisibility(HomeColumn::Repositories, m_settings->showRepositories());
        applyColumnVisibility(HomeColumn::Groups, m_settings->showGroups());
        applyColumnVisibility(HomeColumn::Workspaces, m_settings->showWorkspaces());

        const auto applyCloneFolder = [this](const QString& rawFolder)
        {
            // Also repairs a folder saved before the normalization (e.g. a bare "F:")
            const QString folder = normalizeCloneParentPath(rawFolder);
            if (folder.isEmpty() || folder == m_lastCloneDestinationPath) return;
            m_lastCloneDestinationPath = folder;
            emit lastCloneDestinationPathChanged(m_lastCloneDestinationPath);
        };
        applyCloneFolder(m_settings->cloneDefaultParentFolder());

        connect(m_settings, &SettingsViewModel::showRepositoriesChanged, this,
                [this](const bool v) { applyColumnVisibility(HomeColumn::Repositories, v); });
        connect(m_settings, &SettingsViewModel::showGroupsChanged, this,
                [this](const bool v) { applyColumnVisibility(HomeColumn::Groups, v); });
        connect(m_settings, &SettingsViewModel::showWorkspacesChanged, this,
                [this](const bool v) { applyColumnVisibility(HomeColumn::Workspaces, v); });
        connect(m_settings, &SettingsViewModel::cloneDefaultParentFolderChanged, this, applyCloneFolder);
    }

    /// Updates the local cache and notifies the UI.
    void HomeHubViewModel::applyColumnVisibility(const HomeColumn column, const bool show)
    {
        switch (column)
        {
        case HomeColumn::Repositories:
            if (m_showRepositories == show) return;
            m_showRepositories = show;
            emit showRepositoriesChanged(show);
            break;
        case HomeColumn::Groups:
            if (m_showGroups == show) return;
            m_showGroups = show;
            emit showGroupsChanged(show);
            break;
        case HomeColumn::Workspaces:
            if (m_showWorkspaces == show) return;
            m_showWorkspaces = show;
            emit showWorkspacesChanged(show);
            break;
        }
    }

    void HomeHubViewModel::setColumnVisible(const HomeColumn column, const bool show)
    {
        if (m_settings)
        {
            // Validation (keep one column visible) and persistence live in SettingsService; the
            // cache is updated by the SettingsViewModel signal handled above.
            switch (column)
            {
            case HomeColumn::Repositories: m_settings->setShowRepositories(show); break;
            case HomeColumn::Groups: m_settings->setShowGroups(show); break;
            case HomeColumn::Workspaces: m_settings->setShowWorkspaces(show); break;
            }
            return;
        }

        // In-memory fallback (no settings linked): still keep at least one column visible.
        if (!show)
        {
            const int visible = (m_showRepositories ? 1 : 0) + (m_showGroups ? 1 : 0) + (m_showWorkspaces ? 1 : 0);
            if (visible <= 1) return;
        }
        applyColumnVisibility(column, show);
    }

    void HomeHubViewModel::setShowRepositories(const bool show) { setColumnVisible(HomeColumn::Repositories, show); }
    void HomeHubViewModel::setShowGroups(const bool show) { setColumnVisible(HomeColumn::Groups, show); }
    void HomeHubViewModel::setShowWorkspaces(const bool show) { setColumnVisible(HomeColumn::Workspaces, show); }

    void HomeHubViewModel::toggleShowRepositories() { setShowRepositories(!m_showRepositories); }
    void HomeHubViewModel::toggleShowGroups() { setShowGroups(!m_showGroups); }
    void HomeHubViewModel::toggleShowWorkspaces() { setShowWorkspaces(!m_showWorkspaces); }
} // namespace gf::desktop
