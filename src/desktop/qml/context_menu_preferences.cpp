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
                              const bool allowSubmenus, const bool showHidden, const QString& resetTitle)
        {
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
                else if (allowSubmenus && kind == QLatin1String("submenu"))
                {
                    const auto id = row.value("id").toString();
                    const auto title = row.value("title").toString().trimmed().left(64);
                    const auto children = sanitize(row.value("children").toList(), allowed, visited, false,
                                                   showHidden, resetTitle);
                    if (children.isEmpty() || (title.isEmpty() && id != QLatin1String("commit.reset"))) continue;
                    QVariantMap group{{"kind", kind}, {"title", title}, {"children", children}};
                    if (id == QLatin1String("commit.reset") && title.isEmpty())
                    {
                        group["id"] = id;
                        if (!showHidden) group["title"] = resetTitle;
                    }
                    result.push_back(group);
                }
            }
            if (!result.isEmpty() && result.last().toMap().value("kind") == QLatin1String("separator"))
                result.removeLast();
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
        const auto title = QCoreApplication::translate("ContextActionRegistry", "Reset current branch to this commit");
        return sanitize(rows, allowed, visited, true, showHidden, title);
    }

    QVariantList ContextActionRegistry::editorLayout(const QString& context) const
    {
        if (m_profiles.contains(context)) return m_profiles.value(context).toList();
        auto rows = defaultLayout(context);
        // Keep the built-in submenu name translatable until the user supplies a title.
        for (auto& obj : rows)
        {
            auto row = obj.toMap();
            if (row.value("id") != QLatin1String("commit.reset")) continue;
            row.remove("title");
            obj = row;
        }
        return normalize(context, rows, true);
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

    bool ContextActionRegistry::persist(const QVariantMap& profiles, const bool replaceNewer)
    {
        if (!m_writable && !replaceNewer) return false;
        const auto doc = QJsonDocument(QJsonObject{{QStringLiteral("version"), schemaVersion},
                                                  {QStringLiteral("menus"), QJsonObject::fromVariantMap(profiles)}});
        const auto data = doc.toJson(QJsonDocument::Compact);
        if (data.size() > maxBytes || (m_store && !m_store->set(storageKey, data.toStdString()))) return false;
        m_profiles = profiles;
        m_writable = true;
        emit layoutsChanged();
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
