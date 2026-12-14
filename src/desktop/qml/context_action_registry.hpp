#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace gf::desktop
{
    /// Catalog of actions that may appear in context menus. UI callbacks keep using the existing ViewModels.
    class ContextActionRegistry : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QStringList contexts READ contexts CONSTANT)

    public:
        using QObject::QObject;

        [[nodiscard]] QStringList contexts() const;
        Q_INVOKABLE QVariantList actions(const QString& context) const;
        Q_INVOKABLE QVariantMap action(const QString& id) const;
        Q_INVOKABLE QVariantList layout(const QString& context) const;
        Q_INVOKABLE bool canDispatch(const QString& context, const QString& id, const QString& captured,
                                     const QString& current, bool available) const;
    };
} // namespace gf::desktop
