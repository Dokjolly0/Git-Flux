#include "desktop/viewmodels/session_layout_viewmodel.hpp"

#include "core/modules/session/bl/session_state_service.hpp"

#include <QGuiApplication>
#include <QScreen>

#include <algorithm>
#include <cmath>

namespace gf::desktop
{
    namespace
    {
        // Part of the window's top edge that must be on a screen to grab and move it
        constexpr int kMinVisibleTitleWidth = 120;
        constexpr int kTitleBarHeight = 32;

        [[nodiscard]] QList<QRect> currentScreens()
        {
            QList<QRect> screens;
            if (const auto* primary = QGuiApplication::primaryScreen())
            {
                screens << primary->availableGeometry();
            }
            for (const auto* screen : QGuiApplication::screens())
            {
                if (screen != QGuiApplication::primaryScreen())
                {
                    screens << screen->availableGeometry();
                }
            }
            return screens;
        }

        [[nodiscard]] QRect fitInside(QRect rect, const QRect& screen)
        {
            rect.setWidth(std::min(rect.width(), screen.width()));
            rect.setHeight(std::min(rect.height(), screen.height()));
            // Keep the whole window on the screen it belongs to
            rect.moveLeft(std::clamp(rect.left(), screen.left(), screen.right() - rect.width() + 1));
            rect.moveTop(std::clamp(rect.top(), screen.top(), screen.bottom() - rect.height() + 1));
            return rect;
        }
    } // namespace

    SessionLayoutViewModel::SessionLayoutViewModel(session::bl::SessionStateService* service, QObject* parent)
        : QObject(parent),
          m_service(service)
    {
        if (m_service)
        {
            if (const auto loaded = m_service->loadLayout())
            {
                m_layout = *loaded;
            }
        }
        m_initialWindow = placeWindow(m_layout.window, currentScreens());

        m_saveTimer.setSingleShot(true);
        m_saveTimer.setInterval(500);
        connect(&m_saveTimer, &QTimer::timeout, this, &SessionLayoutViewModel::flush);
    }

    SessionLayoutViewModel::~SessionLayoutViewModel()
    {
        flush();
    }

    QRect SessionLayoutViewModel::placeWindow(const session::bo::WindowGeometry& saved, const QList<QRect>& screens)
    {
        const QRect primary = screens.isEmpty() ? QRect(0, 0, kDefaultWindowWidth, kDefaultWindowHeight)
                                                : screens.front();
        if (saved.hasSize())
        {
            const QRect window(saved.x, saved.y, std::max(saved.width, kMinWindowWidth),
                               std::max(saved.height, kMinWindowHeight));
            const QRect titleBar(window.left(), window.top(), window.width(), kTitleBarHeight);
            for (const auto& screen : screens)
            {
                const QRect visible = titleBar.intersected(screen);
                if (visible.width() >= kMinVisibleTitleWidth && visible.height() >= kTitleBarHeight / 2)
                {
                    return fitInside(window, screen);
                }
            }
        }

        QRect window(0, 0, kDefaultWindowWidth, kDefaultWindowHeight);
        window.moveCenter(primary.center());
        return fitInside(window, primary);
    }

    void SessionLayoutViewModel::setWindowGeometry(const int x, const int y, const int width, const int height)
    {
        if (width <= 0 || height <= 0)
        {
            return;
        }
        m_pendingWindow = QRect(x, y, width, height);
        scheduleSave();
    }

    void SessionLayoutViewModel::setWindowMaximized(const bool maximized)
    {
        if (maximized)
        {
            m_pendingWindow.reset();
        }
        if (maximized == m_layout.window.maximized)
        {
            return;
        }
        m_layout.window.maximized = maximized;
        m_dirty = true;
        scheduleSave();
    }

    void SessionLayoutViewModel::setInspectorWidth(const qreal width)
    {
        const int value = session::bo::clampInspectorWidth(static_cast<int>(std::lround(width)));
        if (value == m_layout.inspectorWidth)
        {
            return;
        }
        m_layout.inspectorWidth = value;
        m_dirty = true;
        emit inspectorWidthChanged();
        scheduleSave();
    }

    void SessionLayoutViewModel::setDiffSidebarWidth(const qreal width)
    {
        const int value = session::bo::clampDiffSidebarWidth(static_cast<int>(std::lround(width)));
        if (value == m_layout.diffSidebarWidth)
        {
            return;
        }
        m_layout.diffSidebarWidth = value;
        m_dirty = true;
        emit diffSidebarChanged();
        scheduleSave();
    }

    void SessionLayoutViewModel::setDiffSidebarListHeight(const qreal listHeight, const qreal totalHeight)
    {
        if (totalHeight <= 0)
        {
            return;
        }
        const int value = session::bo::clampDiffSidebarListPermille(
            static_cast<int>(std::lround(listHeight * 1000.0 / totalHeight)));
        if (value == m_layout.diffSidebarListPermille)
        {
            return;
        }
        m_layout.diffSidebarListPermille = value;
        m_dirty = true;
        emit diffSidebarChanged();
        scheduleSave();
    }

    void SessionLayoutViewModel::setTerminalHeight(const qreal height)
    {
        const int value = session::bo::clampTerminalHeight(static_cast<int>(std::lround(height)));
        if (value == m_layout.terminalHeight)
        {
            return;
        }
        m_layout.terminalHeight = value;
        m_dirty = true;
        emit terminalHeightChanged();
        scheduleSave();
    }

    void SessionLayoutViewModel::setTerminalState(const bool visible, const bool maximized)
    {
        if (visible == m_layout.terminalVisible && maximized == m_layout.terminalMaximized)
        {
            return;
        }
        m_layout.terminalVisible = visible;
        m_layout.terminalMaximized = maximized;
        m_dirty = true;
        scheduleSave();
    }

    void SessionLayoutViewModel::scheduleSave()
    {
        // Restarted on each change: a drag or a resize is written once, when it stops
        m_saveTimer.start();
    }

    void SessionLayoutViewModel::flush()
    {
        m_saveTimer.stop();
        if (m_pendingWindow)
        {
            const session::bo::WindowGeometry window{
                .x = m_pendingWindow->x(),
                .y = m_pendingWindow->y(),
                .width = m_pendingWindow->width(),
                .height = m_pendingWindow->height(),
                .maximized = m_layout.window.maximized
            };
            m_pendingWindow.reset();
            if (window != m_layout.window)
            {
                m_layout.window = window;
                m_dirty = true;
            }
        }
        if (!m_dirty || !m_service)
        {
            return;
        }
        if (m_service->saveLayout(m_layout))
        {
            m_dirty = false;
        }
    }
} // namespace gf::desktop
