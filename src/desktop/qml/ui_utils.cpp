#include "desktop/qml/ui_utils.hpp"

#include <QGuiApplication>
#include <QPixmapCache>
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
                return QUrl(url).toLocalFile();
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
#ifdef _WIN32
            (void)_heapmin();
            (void)HeapCompact(GetProcessHeap(), 0);
#elif defined(__GLIBC__)
            (void)malloc_trim(0);
#endif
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
} // namespace gf::desktop
