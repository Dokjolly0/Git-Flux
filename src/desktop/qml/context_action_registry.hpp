#pragma once

#include <QObject>
#include <QUrl>
#include <optional>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace gf::settings::ports { class ISettingsStore; }

namespace gf::desktop
{
    /// Catalog of actions that may appear in context menus. UI callbacks keep using the existing ViewModels.
    class ContextActionRegistry : public QObject
    {
        Q_OBJECT
        Q_PROPERTY(QStringList contexts READ contexts CONSTANT)

    public:
        using QObject::QObject;

        void setStore(settings::ports::ISettingsStore* store);

        [[nodiscard]] QStringList contexts() const;
        Q_INVOKABLE QVariantList actions(const QString& context) const;
        Q_INVOKABLE QVariantMap action(const QString& id) const;
        Q_INVOKABLE QVariantList layout(const QString& context) const;
        Q_INVOKABLE QVariantList editorLayout(const QString& context) const;
        Q_INVOKABLE QVariantList normalize(const QString& context, const QVariantList& rows, bool showHidden) const;
        Q_INVOKABLE bool saveLayout(const QString& context, const QVariantList& rows);
        Q_INVOKABLE bool resetLayout(const QString& context);
        Q_INVOKABLE bool resetAll();
        Q_INVOKABLE QString exportJson() const;
        Q_INVOKABLE bool exportFile(const QUrl& path) const;
        Q_INVOKABLE bool importFile(const QUrl& path);
        Q_INVOKABLE void requestEditor(const QString& context);
        Q_INVOKABLE bool canDispatch(const QString& context, const QString& id, const QString& captured,
                                     const QString& current, bool available) const;

    signals:
        void layoutsChanged();
        void editorRequested(const QString& context);

    private:
        [[nodiscard]] QVariantList defaultLayout(const QString& context) const;
        [[nodiscard]] std::optional<QVariantMap> parse(const QByteArray& data, bool& newer) const;
        bool persist(const QVariantMap& profiles, bool replaceNewer = false);

        settings::ports::ISettingsStore* m_store = nullptr;
        QVariantMap m_profiles;
        bool m_writable = true;
    };
} // namespace gf::desktop
