#pragma once

#include "core/modules/layouts/bo/dock_layout.hpp"

#include <QObject>
#include <QRect>
#include <QSize>
#include <QVariantMap>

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
        Q_PROPERTY(bool locked READ locked WRITE setLocked NOTIFY framesChanged)

    public:
        using QObject::QObject;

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
        Q_INVOKABLE QRect preview(const QString& panel, const QString& destination) const;
        Q_INVOKABLE int fittedInspectorWidth(int requested) const;
        Q_INVOKABLE int fittedTerminalHeight(int requested) const;
        Q_INVOKABLE void resizeReview(int requested);
        Q_INVOKABLE void resizeAuxiliary(int requested);
        Q_INVOKABLE void toggleInspector();
        Q_INVOKABLE void resetLayout();

    signals:
        void framesChanged();
        void layoutReset();
        void panelPlaced(const QString& panel, const QString& destination);

    private:
        [[nodiscard]] layouts::bo::DockViewport view() const;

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
