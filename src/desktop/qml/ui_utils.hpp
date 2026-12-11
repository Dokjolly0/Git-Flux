#pragma once

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariant>

class QQuickItem;

namespace gf::desktop
{
    /// Path and ref helpers of the views. The functions are plain C++ (unit-tested directly);
    /// QmlUiUtils exposes them to QML as the `UiUtils` singleton (`import GitFlux.Native`).
    namespace ui_utils
    {
        /// "file:///D:/x" -> "D:/x", "file:///home/x" -> "/home/x" (percent-decoded).
        [[nodiscard]] QString urlToLocalPath(const QString& url);
        /// "D:\\x" -> "file:///D:/x", "/home/x" -> "file:///home/x", "" -> "".
        [[nodiscard]] QString localPathToUrl(const QString& path);
        /// Directory part including the trailing separator ("a/b/c.txt" -> "a/b/"), "" without separator.
        [[nodiscard]] QString getDirectory(const QString& path);
        /// File name part ("a/b/c.txt" -> "c.txt"); the whole string without separator.
        [[nodiscard]] QString getFilename(const QString& path);
        /// "stash@{3}" -> 3; anything else -> 0.
        [[nodiscard]] int resolveStashIndex(const QString& selector);
        /// Same branch, ignoring an "origin/" prefix on either side.
        [[nodiscard]] bool isSameBranchRef(const QString& a, const QString& b);
        /// Configures the OS heap allocator early at startup (on glibc/Linux: caps per-thread arenas
        /// and keeps M_MMAP_THRESHOLD bounded so large temporary buffers are returned to the kernel).
        void configureProcessAllocator() noexcept;
        /// Returns freed heap pages to the OS allocator without flushing GPU/scene-graph resources.
        void trimHeap() noexcept;
        /// Clears Qt's pixmap cache, releases the scene graph caches of every Qt Quick window and
        /// returns freed heap pages to the OS allocator.
        void reclaimMemory();

    } // namespace ui_utils

    /// QML facade of ui_utils (singleton `UiUtils`).
    class QmlUiUtils final : public QObject
    {
        Q_OBJECT

    public:
        explicit QmlUiUtils(QObject* parent = nullptr);

        /// Accepts a url or a string (FolderDialog.selectedFolder is a url).
        Q_INVOKABLE [[nodiscard]] QString urlToLocalPath(const QVariant& url) const;
        Q_INVOKABLE [[nodiscard]] QString localPathToUrl(const QString& path) const;
        Q_INVOKABLE [[nodiscard]] QString getDirectory(const QString& path) const;
        Q_INVOKABLE [[nodiscard]] QString getFilename(const QString& path) const;
        Q_INVOKABLE [[nodiscard]] int resolveStashIndex(const QString& selector) const;
        Q_INVOKABLE [[nodiscard]] bool isSameBranchRef(const QString& a, const QString& b) const;
        Q_INVOKABLE void reclaimMemory() const;
    };

    /// Watches a window's Qt Quick Controls Overlay (`appWindow.Overlay.overlay`) and reactively
    /// reports whether ANY modal Dialog/Popup (at any nesting depth in the QML tree) is open.
    class ModalOverlayWatcher : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QQuickItem* overlay READ overlay WRITE setOverlay NOTIFY overlayChanged)
        Q_PROPERTY(bool hasOpenModal READ hasOpenModal NOTIFY hasOpenModalChanged)

    public:
        explicit ModalOverlayWatcher(QObject* parent = nullptr);

        [[nodiscard]] QQuickItem* overlay() const noexcept;
        void setOverlay(QQuickItem* overlay);

        [[nodiscard]] bool hasOpenModal() const noexcept { return m_hasOpenModal; }

    signals:
        void overlayChanged();
        void hasOpenModalChanged();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private slots:
        void recompute();
        void scanAndRecompute();

    private:
        void scanWindowPopups();
        void trackPopup(QObject* owner);

        QPointer<QQuickItem> m_overlay;
        QSet<QObject*> m_trackedPopups;
        bool m_hasOpenModal = false;
    };
} // namespace gf::desktop
