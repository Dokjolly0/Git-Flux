#pragma once

#include <QObject>
#include <QRect>
#include <QTimer>

#include <optional>

#ifndef Q_MOC_RUN
#include "core/modules/session/bo/session_layout.hpp"
#else
namespace gf::session::bo
{
    struct WindowGeometry;
    struct SessionLayout;
}
#endif

namespace gf::session::bl
{
    class SessionStateService;
}

namespace gf::desktop
{
    /// Window and panel sizes kept between runs: main window geometry (and whether it was maximized), width of
    /// the commit inspector and height of the terminal dock. The QML reads the saved values once at startup
    /// and reports every change; changes are written shortly after they stop (a drag is one write).
    class SessionLayoutViewModel final : public QObject
    {
        Q_OBJECT

        // Startup geometry of the main window: the saved one when it still fits the current screens (else a
        // default size centered on the primary screen), never larger than the screen
        Q_PROPERTY(int windowX READ windowX CONSTANT)
        Q_PROPERTY(int windowY READ windowY CONSTANT)
        Q_PROPERTY(int windowWidth READ windowWidth CONSTANT)
        Q_PROPERTY(int windowHeight READ windowHeight CONSTANT)
        Q_PROPERTY(bool windowMaximized READ windowMaximized CONSTANT)
        Q_PROPERTY(int inspectorWidth READ inspectorWidth NOTIFY inspectorWidthChanged)
        Q_PROPERTY(int terminalHeight READ terminalHeight NOTIFY terminalHeightChanged)
        // Sidebar next to an open diff: width (0 = one third of the view) and commit list share in thousandths
        Q_PROPERTY(int diffSidebarWidth READ diffSidebarWidth NOTIFY diffSidebarChanged)
        Q_PROPERTY(int diffSidebarListPermille READ diffSidebarListPermille NOTIFY diffSidebarChanged)

    public:
        static constexpr int kDefaultWindowWidth = 1560;
        static constexpr int kDefaultWindowHeight = 900;
        static constexpr int kMinWindowWidth = 1120;
        static constexpr int kMinWindowHeight = 640;

        /// `service` may be null (tests): the defaults are used and nothing is saved.
        explicit SessionLayoutViewModel(session::bl::SessionStateService* service, QObject* parent = nullptr);
        ~SessionLayoutViewModel() override;

        [[nodiscard]] int windowX() const noexcept { return m_initialWindow.x(); }
        [[nodiscard]] int windowY() const noexcept { return m_initialWindow.y(); }
        [[nodiscard]] int windowWidth() const noexcept { return m_initialWindow.width(); }
        [[nodiscard]] int windowHeight() const noexcept { return m_initialWindow.height(); }
        [[nodiscard]] bool windowMaximized() const noexcept { return m_layout.window.maximized; }
        [[nodiscard]] int inspectorWidth() const noexcept { return m_layout.inspectorWidth; }
        [[nodiscard]] int terminalHeight() const noexcept { return m_layout.terminalHeight; }
        /// Whether the terminal dock was open (and maximized) when last saved.
        [[nodiscard]] bool terminalVisible() const noexcept { return m_layout.terminalVisible; }
        [[nodiscard]] bool terminalMaximized() const noexcept { return m_layout.terminalMaximized; }
        [[nodiscard]] int diffSidebarWidth() const noexcept { return m_layout.diffSidebarWidth; }
        [[nodiscard]] int diffSidebarListPermille() const noexcept { return m_layout.diffSidebarListPermille; }

        /// Geometry of the window while it is in its normal (not maximized) state.
        Q_INVOKABLE void setWindowGeometry(int x, int y, int width, int height);
        /// Maximizing also drops a geometry reported in the same instant, which is the maximized one.
        Q_INVOKABLE void setWindowMaximized(bool maximized);
        Q_INVOKABLE void setInspectorWidth(qreal width);
        Q_INVOKABLE void setTerminalHeight(qreal height);
        /// Records whether the terminal dock is open and maximized, for the "as at the last exit" startup.
        void setTerminalState(bool visible, bool maximized);
        Q_INVOKABLE void setDiffSidebarWidth(qreal width);
        /// `listHeight` out of `totalHeight` (the sidebar): stored as a clamped share.
        Q_INVOKABLE void setDiffSidebarListHeight(qreal listHeight, qreal totalHeight);

        /// Writes the pending changes now (also done at destruction).
        void flush();

        /// Where a saved window goes back: `saved` when its top edge (where the title bar is) is well inside one
        /// of `screens`, resized to fit that screen; otherwise the default size centered on `screens.front()`.
        /// Exposed for the tests, which cannot choose the screens.
        [[nodiscard]] static QRect placeWindow(const session::bo::WindowGeometry& saved, const QList<QRect>& screens);

    signals:
        void inspectorWidthChanged();
        void terminalHeightChanged();
        void diffSidebarChanged();

    private:
        void scheduleSave();

        session::bl::SessionStateService* m_service{nullptr};
        session::bo::SessionLayout m_layout{};
        std::optional<QRect> m_pendingWindow; // normal geometry not yet committed to m_layout
        QRect m_initialWindow;
        QTimer m_saveTimer;
        bool m_dirty = false;
    };
} // namespace gf::desktop
