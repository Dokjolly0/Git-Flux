#include "desktop/qml/context_action_registry.hpp"

#include "core/modules/settings/ports/settings_store.hpp"

#include <QFile>
#include <QCoreApplication>
#include <QJsonObject>

#include <algorithm>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>

namespace gf::desktop
{
    namespace
    {
        constexpr auto storageKey = "ui.contextMenus";
        constexpr int schemaVersion = 1;
        constexpr qsizetype maxBytes = 256 * 1024;
        constexpr qsizetype maxRows = 128;

        QVariantList sanitize(const QVariantList& rows, const QSet<QString>& allowed, QSet<QString>& visited,
                              const bool allowSubmenus, const bool showHidden,
                              const ContextActionRegistry& registry, const bool toolbar = false)
        {
            bool spacer = false;
            QVariantList result;
            for (qsizetype i = 0; i < std::min(maxRows, rows.size()); ++i)
            {
                const auto row = rows.at(i).toMap();
                const QString kind = row.value("kind").toString();
                if (kind == QLatin1String("action"))
                {
                    const QString id = row.value("id").toString();
                    if (!allowed.contains(id) || visited.contains(id)) continue;
                    visited.insert(id);
                    const bool hidden = row.value("hidden").toBool();
                    if (!hidden || showHidden)
                        result.push_back(QVariantMap{{"kind", kind}, {"id", id}, {"hidden", hidden}});
                }
                else if (kind == QLatin1String("separator"))
                {
                    if (!result.isEmpty() && result.last().toMap().value("kind") != QLatin1String("separator"))
                        result.push_back(QVariantMap{{"kind", kind}});
                }
                else if (toolbar && kind == QLatin1String("spacer"))
                {
                    // Splits the centered buttons from those on the right: exactly one, never hidden.
                    if (spacer) continue;
                    spacer = true;
                    if (!result.isEmpty() && result.last().toMap().value("kind") == QLatin1String("separator"))
                        result.removeLast();
                    result.push_back(QVariantMap{{"kind", kind}});
                }
                else if (allowSubmenus && kind == QLatin1String("submenu"))
                {
                    const auto id = row.value("id").toString();
                    const auto title = row.value("title").toString().trimmed().left(64);
                    const auto children = sanitize(row.value("children").toList(), allowed, visited, false,
                                                   showHidden, registry);
                    // A built-in submenu keeps its id while unnamed, so its title follows the language.
                    const auto builtInTitle = title.isEmpty() ? registry.submenuTitle(id) : QString();
                    if (children.isEmpty() || (title.isEmpty() && builtInTitle.isEmpty())) continue;
                    QVariantMap group{{"kind", kind}, {"title", title}, {"children", children}};
                    if (!builtInTitle.isEmpty())
                    {
                        group["id"] = id;
                        if (!showHidden) group["title"] = builtInTitle;
                    }
                    result.push_back(group);
                }
            }
            if (!result.isEmpty() && result.last().toMap().value("kind") == QLatin1String("separator"))
                result.removeLast();
            if (toolbar && !spacer) result.push_back(QVariantMap{{"kind", QStringLiteral("spacer")}});
            return result;
        }
    }

    QVariantList ContextActionRegistry::normalize(const QString& context, const QVariantList& rows,
                                                  const bool showHidden) const
    {
        QSet<QString> allowed;
        for (const auto& a : actions(context)) allowed.insert(a.toMap().value("id").toString());
        if (allowed.isEmpty()) return {};
        QSet<QString> visited;
        const bool toolbar = context == QLatin1String("toolbar");
        return sanitize(rows, allowed, visited, !toolbar, showHidden, *this, toolbar);
    }

    QVariantList ContextActionRegistry::editorLayout(const QString& context) const
    {
        if (m_profiles.contains(context)) return m_profiles.value(context).toList();
        // The default submenus have no title: they show the translated one until the user names them.
        return normalize(context, defaultLayout(context), true);
    }

    QVariantList ContextActionRegistry::layout(const QString& context) const
    {
        return normalize(context, editorLayout(context), false);
    }

    void ContextActionRegistry::setStore(settings::ports::ISettingsStore* store)
    {
        m_store = store;
        if (!store) return;
        const auto saved = store->get(storageKey);
        if (!saved)
        {
            m_writable = false;
            return;
        }
        if (*saved)
        {
            bool newer = false;
            if (auto parsed = parse(QByteArray::fromStdString(**saved), newer)) m_profiles = *parsed;
            m_writable = !newer;
        }
    }

    std::optional<QVariantMap> ContextActionRegistry::parse(const QByteArray& data, bool& newer) const
    {
        if (data.size() > maxBytes) return std::nullopt;
        const auto doc = QJsonDocument::fromJson(data).object();
        const auto version = doc.value(QStringLiteral("version")).toInt(-1);
        newer = version > schemaVersion;
        const auto menus = doc.value(QStringLiteral("menus"));
        if (version != schemaVersion || !menus.isObject()) return std::nullopt;
        QVariantMap result;
        const auto keys = contexts();
        const auto map = menus.toObject();
        for (const auto& key : keys)
        {
            const auto v = map.value(key);
            if (v.isArray()) result.insert(key, normalize(key, v.toVariant().toList(), true));
        }
        return result;
    }

    std::expected<ContextActionRegistry::PreparedLayout, QString>
    ContextActionRegistry::prepare(const QVariantMap& profiles, const bool replaceNewer) const
    {
        if (!m_writable && !replaceNewer)
            return std::unexpected(tr("The menu configuration was saved by a newer version of GitFlux."));
        const auto doc = QJsonDocument(QJsonObject{{QStringLiteral("version"), schemaVersion},
                                                  {QStringLiteral("menus"), QJsonObject::fromVariantMap(profiles)}});
        const auto data = doc.toJson(QJsonDocument::Compact);
        if (data.size() > maxBytes) return std::unexpected(tr("The menu configuration is too large."));
        return PreparedLayout{std::string(storageKey), data.toStdString(), profiles};
    }

    std::expected<ContextActionRegistry::PreparedLayout, QString>
    ContextActionRegistry::prepareLayout(const QString& context, const QVariantList& rows) const
    {
        if (!contexts().contains(context)) return std::unexpected(QString());
        auto profiles = m_profiles;
        profiles.insert(context, normalize(context, rows, true));
        return prepare(profiles, false);
    }

    void ContextActionRegistry::adopt(const QVariantMap& profiles)
    {
        m_profiles = profiles;
        m_writable = true;
        emit layoutsChanged();
    }

    bool ContextActionRegistry::persist(const QVariantMap& profiles, const bool replaceNewer)
    {
        const auto prepared = prepare(profiles, replaceNewer);
        if (!prepared || (m_store && !m_store->set(prepared->key, prepared->data))) return false;
        adopt(profiles);
        return true;
    }

    bool ContextActionRegistry::saveLayout(const QString& context, const QVariantList& rows)
    {
        if (!contexts().contains(context)) return false;
        auto profiles = m_profiles;
        profiles.insert(context, normalize(context, rows, true));
        return persist(profiles);
    }

    bool ContextActionRegistry::resetLayout(const QString& context)
    {
        if (!contexts().contains(context)) return false;
        auto profiles = m_profiles;
        profiles.remove(context);
        return persist(profiles);
    }

    bool ContextActionRegistry::resetAll()
    {
        return persist({}, true);
    }

    QString ContextActionRegistry::exportJson() const
    {
        const QJsonObject doc{{QStringLiteral("version"), schemaVersion},
                              {QStringLiteral("menus"), QJsonObject::fromVariantMap(m_profiles)}};
        return QString::fromUtf8(QJsonDocument(doc).toJson());
    }

    bool ContextActionRegistry::exportFile(const QUrl& path) const
    {
        if (!path.isLocalFile()) return false;
        QSaveFile file(path.toLocalFile());
        const auto data = exportJson().toUtf8();
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
    }

    bool ContextActionRegistry::importFile(const QUrl& path)
    {
        if (!path.isLocalFile()) return false;
        QFile file(path.toLocalFile());
        if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return false;
        bool newer = false;
        if (const auto parsed = parse(file.read(maxBytes + 1), newer)) return persist(*parsed, true);
        return false;
    }
} // namespace gf::desktop
