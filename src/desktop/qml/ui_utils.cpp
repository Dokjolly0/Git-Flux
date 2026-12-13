#include "desktop/qml/ui_utils.hpp"

#include <QEvent>
#include <QGuiApplication>
#include <QMetaMethod>
#include <QPixmapCache>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <malloc.h>
#include <windows.h>
#elif defined(__GLIBC__)
#include <malloc.h>
#endif

namespace gf::desktop
{
    namespace ui_utils
    {
        namespace
        {
            [[nodiscard]] qsizetype lastSeparator(const QString& path)
            {
                return std::max(path.lastIndexOf(QLatin1Char('/')), path.lastIndexOf(QLatin1Char('\\')));
            }
        } // namespace

        QString urlToLocalPath(const QString& url)
        {
            // QUrl handles drives ("file:///D:/x" -> "D:/x"), POSIX roots, UNC hosts
            // ("file://server/share" -> "//server/share") and percent-encoding.
            if (url.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
            {
                // Tolerate the malformed "file://D:/x" (drive taken as host by QUrl)
                static const QRegularExpression driveAfterTwoSlashes(QStringLiteral(R"(^file://[A-Za-z]:[/\\])"),
                                                                     QRegularExpression::CaseInsensitiveOption);
                if (driveAfterTwoSlashes.match(url).hasMatch())
                {
                    return QUrl::fromPercentEncoding(url.mid(7).toUtf8());
                }
                QString local = QUrl(url).toLocalFile();
                // Qt strips the leading '/' before a Windows drive ("/D:/x" -> "D:/x") only on Windows.
                if (local.size() >= 3 && local.at(0) == QLatin1Char('/')
                    && ((local.at(1) >= QLatin1Char('A') && local.at(1) <= QLatin1Char('Z'))
                        || (local.at(1) >= QLatin1Char('a') && local.at(1) <= QLatin1Char('z')))
                    && local.at(2) == QLatin1Char(':')
                    && (local.size() == 3 || local.at(3) == QLatin1Char('/') || local.at(3) == QLatin1Char('\\')))
                {
                    local.remove(0, 1);
                }
                return local;
            }
            return QUrl::fromPercentEncoding(url.toUtf8());
        }

        QString localPathToUrl(const QString& path)
        {
            if (path.isEmpty())
            {
                return {};
            }
            QString p = path;
            p.replace(QLatin1Char('\\'), QLatin1Char('/'));
            // Percent-encodes '#', '%', spaces... so the URL round-trips through urlToLocalPath
            return QUrl::fromLocalFile(p).toString(QUrl::FullyEncoded);
        }

        QString getDirectory(const QString& path)
        {
            const qsizetype slash = lastSeparator(path);
            return slash < 0 ? QString() : path.left(slash + 1);
        }

        QString getFilename(const QString& path)
        {
            const qsizetype slash = lastSeparator(path);
            return slash < 0 ? path : path.mid(slash + 1);
        }

        int resolveStashIndex(const QString& selector)
        {
            static const QRegularExpression stash(QStringLiteral(R"(^stash@\{(\d+)\}$)"));
            const auto m = stash.match(selector);
            return m.hasMatch() ? m.captured(1).toInt() : 0;
        }

        bool isSameBranchRef(const QString& a, const QString& b)
        {
            if (a.isEmpty() || b.isEmpty())
            {
                return false;
            }
            if (a == b)
            {
                return true;
            }
            const auto clean = [](const QString& s)
            {
                return s.startsWith(QLatin1String("origin/")) ? s.mid(7) : s;
            };
            return clean(a) == clean(b);
        }

        void configureProcessAllocator() noexcept
        {
#if defined(__GLIBC__)
            // Limit glibc per-thread malloc arenas (default is 8 * CPU cores, creating dozens of
            // 64 MB arena slabs across worker threads) and disable unbounded dynamic M_MMAP_THRESHOLD
            // growth so large temporary buffers (git diffs, plugin JSON) return to the OS via munmap.
            (void)::mallopt(M_ARENA_MAX, 2);
            (void)::mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif
        }

        void trimHeap() noexcept
        {
#ifdef _WIN32
            (void)_heapmin();
            (void)HeapCompact(GetProcessHeap(), 0);
#elif defined(__GLIBC__)
            (void)::malloc_trim(0);
#endif
        }

        void reclaimMemory()
        {
            QPixmapCache::clear();
            // Scene graph caches (glyph atlases, batch renderer buffers, pipelines) sized for the
            // last huge diff: measured ~40 MB of live heap kept after closing a 20k-line diff on
            // D3D11. Releasing them is synchronous and they are rebuilt lazily on the next frame.
            if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr)
            {
                for (QWindow* window : QGuiApplication::topLevelWindows())
                {
                    if (auto* quickWindow = qobject_cast<QQuickWindow*>(window))
                    {
                        quickWindow->releaseResources();
                    }
                }
            }
            trimHeap();
        }

    } // namespace ui_utils

    QmlUiUtils::QmlUiUtils(QObject* parent)
        : QObject(parent)
    {
    }

    QString QmlUiUtils::urlToLocalPath(const QVariant& url) const
    {
        return ui_utils::urlToLocalPath(url.typeId() == QMetaType::QUrl ? url.toUrl().toString() : url.toString());
    }

    QString QmlUiUtils::localPathToUrl(const QString& path) const { return ui_utils::localPathToUrl(path); }
    QString QmlUiUtils::getDirectory(const QString& path) const { return ui_utils::getDirectory(path); }
    QString QmlUiUtils::getFilename(const QString& path) const { return ui_utils::getFilename(path); }
    int QmlUiUtils::resolveStashIndex(const QString& selector) const { return ui_utils::resolveStashIndex(selector); }
    bool QmlUiUtils::isSameBranchRef(const QString& a, const QString& b) const { return ui_utils::isSameBranchRef(a, b); }
    void QmlUiUtils::reclaimMemory() const { ui_utils::reclaimMemory(); }

    ModalOverlayWatcher::ModalOverlayWatcher(QObject* parent)
        : QObject(parent)
    {
    }

    QQuickItem* ModalOverlayWatcher::overlay() const noexcept
    {
        return m_overlay.data();
    }

    void ModalOverlayWatcher::setOverlay(QQuickItem* overlay)
    {
        if (m_overlay == overlay) return;
        if (m_overlay)
        {
            m_overlay->removeEventFilter(this);
            disconnect(m_overlay, nullptr, this, nullptr);
        }
        m_overlay = overlay;
        if (m_overlay)
        {
            m_overlay->installEventFilter(this);
            connect(m_overlay, &QQuickItem::childrenChanged, this, &ModalOverlayWatcher::recompute);
            connect(m_overlay, &QQuickItem::windowChanged, this, &ModalOverlayWatcher::scanAndRecompute);
        }
        emit overlayChanged();
        scanAndRecompute();
    }

    bool ModalOverlayWatcher::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == m_overlay &&
            (event->type() == QEvent::ChildAdded || event->type() == QEvent::ChildRemoved))
        {
            recompute();
        }
        return QObject::eventFilter(watched, event);
    }

    void ModalOverlayWatcher::scanWindowPopups()
    {
        if (!m_overlay) return;
        // On Qt 6.4, nested Dialog/Popup items without an explicit `parent: Overlay.overlay` keep their
        // popupItem under their visual parent rather than under Overlay.overlay->childItems(), so scanning
        // the owning QQuickWindow ensures every modal popup at any nesting depth is tracked reactively.
        // This walks the whole object tree: run it only when the overlay/window changes, never on the
        // overlay's children changes (every tooltip and menu), where recompute() picks up opened popups.
        if (QQuickWindow* win = m_overlay->window())
        {
            const auto descendants = win->findChildren<QObject*>();
            for (QObject* obj : descendants)
            {
                trackPopup(obj);
            }
        }
    }

    void ModalOverlayWatcher::scanAndRecompute()
    {
        scanWindowPopups();
        recompute();
    }

    void ModalOverlayWatcher::trackPopup(QObject* owner)
    {
        if (!owner || m_trackedPopups.contains(owner)) return;
        const QMetaObject* mo = owner->metaObject();
        if (mo->indexOfProperty("modal") < 0 || mo->indexOfProperty("opened") < 0) return;

        m_trackedPopups.insert(owner);
        if (mo->indexOfSignal("openedChanged()") >= 0)
        {
            connect(owner, SIGNAL(openedChanged()), this, SLOT(recompute()), Qt::UniqueConnection);
        }
        if (mo->indexOfSignal("visibleChanged()") >= 0)
        {
            connect(owner, SIGNAL(visibleChanged()), this, SLOT(recompute()), Qt::UniqueConnection);
        }
        if (mo->indexOfSignal("modalChanged()") >= 0)
        {
            connect(owner, SIGNAL(modalChanged()), this, SLOT(recompute()), Qt::UniqueConnection);
        }
        connect(owner, &QObject::destroyed, this, [this](QObject* dead)
        {
            m_trackedPopups.remove(dead);
            recompute();
        });
    }

    void ModalOverlayWatcher::recompute()
    {
        bool anyOpen = false;
        if (m_overlay)
        {
            for (QQuickItem* child : m_overlay->childItems())
            {
                if (!child) continue;
                QObject* owner = child->parent();
                if (!owner) continue;
                trackPopup(owner);
                if (owner->property("modal").toBool() && owner->property("opened").toBool())
                {
                    anyOpen = true;
                }
            }
        }
        if (!anyOpen)
        {
            for (QObject* owner : std::as_const(m_trackedPopups))
            {
                if (owner && owner->property("modal").toBool() && owner->property("opened").toBool())
                {
                    anyOpen = true;
                    break;
                }
            }
        }
        if (m_hasOpenModal != anyOpen)
        {
            m_hasOpenModal = anyOpen;
            emit hasOpenModalChanged();
        }
    }
} // namespace gf::desktop
