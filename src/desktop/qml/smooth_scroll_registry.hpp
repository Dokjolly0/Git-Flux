#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>

namespace gf::desktop
{
    /// Shared state of the SmoothWheelScroller instances of one QML engine (singleton `SmoothScrollRegistry`,
    /// `import GitFlux.Native`).
    ///
    /// A touchpad gesture must keep driving the same Flickable even when the item under the pointer changes
    /// mid-gesture (e.g. a list scrolls a delegate that contains its own horizontal Flickable under the fingers).
    /// The scroller that owns the running gesture is therefore tracked here, together with the scroller attached
    /// to each Flickable. Entries disappear when their Flickable or scroller is destroyed.
    class SmoothScrollRegistry final : public QObject
    {
        Q_OBJECT

    public:
        explicit SmoothScrollRegistry(QObject* parent = nullptr);

        /// Scroller owning the gesture in progress (null when none).
        Q_INVOKABLE [[nodiscard]] QObject* activeScroller() const;
        Q_INVOKABLE void setActiveScroller(QObject* scroller);

        /// Attaches `scroller` to `flickable` (replaces a previous owner).
        Q_INVOKABLE void registerOwner(QObject* flickable, QObject* scroller);
        /// Detaches `scroller` from `flickable` if it is its owner; clears it as active scroller.
        Q_INVOKABLE void unregisterOwner(QObject* flickable, QObject* scroller);
        /// Scroller attached to `flickable`, or null.
        Q_INVOKABLE [[nodiscard]] QObject* ownerOf(QObject* flickable) const;

    private:
        QHash<QObject*, QPointer<QObject>> m_owners; // Flickable -> scroller
        QPointer<QObject> m_active;
    };
} // namespace gf::desktop
