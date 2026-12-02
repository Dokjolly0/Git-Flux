#include "desktop/qml/smooth_scroll_registry.hpp"

namespace gf::desktop
{
    SmoothScrollRegistry::SmoothScrollRegistry(QObject* parent)
        : QObject(parent)
    {
    }

    QObject* SmoothScrollRegistry::activeScroller() const
    {
        return m_active.data();
    }

    void SmoothScrollRegistry::setActiveScroller(QObject* scroller)
    {
        m_active = scroller;
    }

    void SmoothScrollRegistry::registerOwner(QObject* flickable, QObject* scroller)
    {
        if (!flickable)
        {
            return;
        }
        if (!m_owners.contains(flickable))
        {
            // A destroyed Flickable must not leave an entry behind: its address could be reused by another object
            connect(flickable, &QObject::destroyed, this, [this, flickable]() { m_owners.remove(flickable); });
        }
        m_owners.insert(flickable, scroller);
    }

    void SmoothScrollRegistry::unregisterOwner(QObject* flickable, QObject* scroller)
    {
        if (flickable)
        {
            const auto it = m_owners.constFind(flickable);
            if (it != m_owners.constEnd() && it->data() == scroller)
            {
                m_owners.remove(flickable);
                disconnect(flickable, &QObject::destroyed, this, nullptr);
            }
        }
        if (m_active.data() == scroller)
        {
            m_active.clear();
        }
    }

    QObject* SmoothScrollRegistry::ownerOf(QObject* flickable) const
    {
        return flickable ? m_owners.value(flickable).data() : nullptr;
    }
} // namespace gf::desktop
