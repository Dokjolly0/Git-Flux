#pragma once

#include <QObject>
#include <QUrl>
#include <expected>
#include <optional>
#include <string>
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

        /// A layout change ready to be stored together with other settings (ISettingsStore::setMany).
        struct PreparedLayout
        {
            std::string key;
            std::string data;
            QVariantMap profiles;
        };

        /// The application's instance, also returned to QML as the ContextActions singleton when set.
        [[nodiscard]] static ContextActionRegistry* shared() noexcept;
        static void setShared(ContextActionRegistry* registry) noexcept;

        void setStore(settings::ports::ISettingsStore* store);
        /// False when the stored configuration comes from a newer version, or could not be read.
        [[nodiscard]] bool writable() const noexcept { return m_writable; }
        /// Applies the same checks as saveLayout (newer stored version, size) without writing anything.
        [[nodiscard]] std::expected<PreparedLayout, QString> prepareLayout(const QString& context,
                                                                           const QVariantList& rows) const;
        /// Takes profiles stored elsewhere from a PreparedLayout.
        void adopt(const QVariantMap& profiles);

        [[nodiscard]] QStringList contexts() const;
        Q_INVOKABLE QVariantList actions(const QString& context) const;
        Q_INVOKABLE QVariantMap action(const QString& id) const;
        /// Translated title of a submenu of the default layouts (such as "commit.reset"); empty for any other id.
        Q_INVOKABLE QString submenuTitle(const QString& id) const;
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
        [[nodiscard]] std::expected<PreparedLayout, QString> prepare(const QVariantMap& profiles,
                                                                     bool replaceNewer) const;
        bool persist(const QVariantMap& profiles, bool replaceNewer = false);

        settings::ports::ISettingsStore* m_store = nullptr;
        QVariantMap m_profiles;
        bool m_writable = true;
    };
} // namespace gf::desktop
