#pragma once

#include "core/modules/layouts/bo/dock_layout.hpp"

#include <QJsonObject>
#include <QObject>
#include <QVariantList>

#include <QRect>
#include <QSize>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace gf::settings::ports { class ISettingsStore; }

namespace gf::desktop
{
    /// One instance per dock host. The menu and pointer interactions use the same validated placements.
    class DockLayoutViewModel : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QSize viewport MEMBER m_viewport NOTIFY framesChanged)
        Q_PROPERTY(int inspectorWidth MEMBER m_inspectorWidth NOTIFY framesChanged)
        Q_PROPERTY(int terminalHeight MEMBER m_terminalHeight NOTIFY framesChanged)
        Q_PROPERTY(bool terminalVisible MEMBER m_terminalVisible NOTIFY framesChanged)
        Q_PROPERTY(bool terminalMaximized MEMBER m_terminalMaximized NOTIFY framesChanged)
        Q_PROPERTY(bool diffOpen MEMBER m_diffOpen NOTIFY framesChanged)
        Q_PROPERTY(bool diffSidebar MEMBER m_diffSidebar NOTIFY framesChanged)
        Q_PROPERTY(bool diffSidebarRight MEMBER m_diffSidebarRight NOTIFY framesChanged)
        Q_PROPERTY(QVariantMap frames READ frames NOTIFY framesChanged)
        Q_PROPERTY(bool inspectorLeft READ inspectorLeft NOTIFY framesChanged)
        Q_PROPERTY(bool inspectorHidden READ inspectorHidden NOTIFY framesChanged)
        Q_PROPERTY(QString terminalPosition READ terminalPosition NOTIFY framesChanged)
        Q_PROPERTY(QString diffPosition READ diffPosition NOTIFY framesChanged)
        Q_PROPERTY(QString stagingPosition READ stagingPosition NOTIFY framesChanged)
        Q_PROPERTY(QString operationsPosition READ operationsPosition NOTIFY framesChanged)
        Q_PROPERTY(bool inspectorHasTabs READ inspectorHasTabs NOTIFY framesChanged)
        Q_PROPERTY(bool workspaceScoped READ workspaceScoped NOTIFY scopeChanged)
        Q_PROPERTY(bool locked READ locked WRITE setLocked NOTIFY framesChanged)

    public:
        using QObject::QObject;
        /// `global` is the shared layout to start from (LayoutCoordinator resolves the default preset).
        void setStore(settings::ports::ISettingsStore* store, const layouts::bo::DockLayout& global);
        /// Shows `layout` for a workspace (scoped) or the shared layout. Not an edit: nothing is saved.
        void setScope(bool workspace, const layouts::bo::DockLayout& layout);
        /// Shows `layout` without saving it: the caller records the change (LayoutCoordinator).
        void showLayout(const layouts::bo::DockLayout& layout);
        /// The shared layout was stored by the caller: adopt it without another write.
        void adoptGlobal(const layouts::bo::DockLayout& layout);
        /// Writes a pending change of the shared layout. False when the write failed.
        bool flushGlobal();
        /// Resolves the dock section of a preset for layoutDiagram.
        void setPresetResolver(std::function<std::optional<layouts::bo::DockLayout>(const QString&)> resolver);
        [[nodiscard]] bool workspaceScoped() const { return m_workspaceScoped; }
        [[nodiscard]] QJsonObject snapshot() const;
        [[nodiscard]] const layouts::bo::DockLayout& layout() const noexcept { return m_layout; }
        [[nodiscard]] const layouts::bo::DockLayout& global() const noexcept { return m_global; }
        [[nodiscard]] bool diffSidebar() const noexcept { return m_diffSidebar; }
        /// The dock as a preset captures it: unlocked, with the current sizes when they follow the preferences.
        [[nodiscard]] layouts::bo::DockLayout captured() const;

        [[nodiscard]] QVariantMap frames() const;
        [[nodiscard]] bool inspectorLeft() const { return m_layout.inspectorLeft; }
        [[nodiscard]] bool inspectorHidden() const { return m_layout.inspectorHidden; }
        [[nodiscard]] QString terminalPosition() const;
        [[nodiscard]] QString diffPosition() const;
        [[nodiscard]] QString stagingPosition() const;
        [[nodiscard]] QString operationsPosition() const;
        [[nodiscard]] bool inspectorHasTabs() const { return m_layout.inspectorHasTabs(); }
        [[nodiscard]] bool locked() const { return m_layout.locked; }
        void setLocked(bool value);

        Q_INVOKABLE bool movePanel(const QString& panel, const QString& destination);
        Q_INVOKABLE QVariantList layoutDiagram(const QString& preset, const QString& panel,
                                               const QString& destination) const;
        Q_INVOKABLE QRect preview(const QString& panel, const QString& destination) const;
        Q_INVOKABLE int fittedInspectorWidth(int requested) const;
        Q_INVOKABLE int fittedTerminalHeight(int requested) const;
        Q_INVOKABLE void resizeInspector(int requested);
        Q_INVOKABLE void resizeTerminal(int requested);
        Q_INVOKABLE void resizeReview(int requested);
        Q_INVOKABLE void resizeAuxiliary(int requested);
        Q_INVOKABLE void toggleInspector();
        Q_INVOKABLE void resetLayout();

    signals:
        void framesChanged();
        /// A user change of the dock (move, resize, lock, Classic).
        void layoutEdited();
        void scopeChanged();
        void layoutReset();
        void panelPlaced(const QString& panel, const QString& destination);

    private:
        [[nodiscard]] layouts::bo::DockViewport view() const;

        void replaceLayout(const layouts::bo::DockLayout& layout);
        void edited();

        settings::ports::ISettingsStore* m_store = nullptr;
        std::function<std::optional<layouts::bo::DockLayout>(const QString&)> m_presetResolver;
        bool m_workspaceScoped = false;
        bool m_globalDirty = false;
        layouts::bo::DockLayout m_global;
        layouts::bo::DockLayout m_layout;
        QSize m_viewport;
        int m_inspectorWidth = 0;
        int m_terminalHeight = 0;
        bool m_terminalVisible = false;
        bool m_terminalMaximized = false;
        bool m_diffOpen = false;
        bool m_diffSidebar = false;
        bool m_diffSidebarRight = false;
    };
} // namespace gf::desktop
