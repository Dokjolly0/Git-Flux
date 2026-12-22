#include "desktop/services/author_avatar_helper.hpp"

#include <QCryptographicHash>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSettings>
#include <atomic>

namespace gf::desktop
{
    namespace
    {
        std::atomic<bool> s_onlineAvatarsEnabled{false};
        const QString kLegacyCacheGroup = QStringLiteral("AvatarEmailCache"); // no remote: key = e-mail
        const QString kRemoteCacheGroup = QStringLiteral("RemoteAvatarCache"); // key = "host|e-mail"

        QMutex& avatarCacheMutex()
        {
            static QMutex s_mutex;
            return s_mutex;
        }

        QString& activeAvatarHost() // guarded by avatarCacheMutex()
        {
            static QString s_host;
            return s_host;
        }

        QString cacheKey(const QString& host, const QString& email)
        {
            return host.isEmpty() ? email : host + QLatin1Char('|') + email;
        }

        QHash<QString, QString>& avatarMemoryCache() // guarded by avatarCacheMutex()
        {
            static QHash<QString, QString> s_cache;
            static bool s_loaded = false;
            if (!s_loaded)
            {
                s_loaded = true;
                QSettings settings(QStringLiteral("GitFlux"), QStringLiteral("GitFlux"));
                for (const QString& group : {kLegacyCacheGroup, kRemoteCacheGroup})
                {
                    settings.beginGroup(group);
                    for (const QString& key : settings.childKeys())
                    {
                        if (const QString val = settings.value(key).toString(); !val.isEmpty())
                        {
                            s_cache.insert(key, val);
                        }
                    }
                    settings.endGroup();
                }
            }
            return s_cache;
        }

        QString normalizeEmail(const QString& rawEmail)
        {
            const QString email = rawEmail.trimmed().toLower();
            return email == QLatin1String("noreply@github.com") ? QString() : email;
        }

        enum class AvatarMode
        {
            NoRemote,     // GitHub heuristics, the e-mail cache, then Gravatar
            GitHubRemote, // GitHub heuristics and the avatars found through the GitHub API, then Gravatar
            ServerOnly    // only the avatars found on the remote's server
        };

        AvatarMode currentMode(const QString& host)
        {
            if (host.isEmpty()) return AvatarMode::NoRemote;
            return host == QLatin1String("github.com") ? AvatarMode::GitHubRemote : AvatarMode::ServerOnly;
        }

        QString extractGitHubNoReplyUser(const QString& normalizedEmail)
        {
            if (!normalizedEmail.endsWith(QLatin1String("users.noreply.github.com")))
            {
                return {};
            }
            const int atIdx = normalizedEmail.indexOf(QLatin1Char('@'));
            if (atIdx <= 0)
            {
                return {};
            }
            QString userPart = normalizedEmail.left(atIdx);
            if (const int plusIdx = userPart.indexOf(QLatin1Char('+')); plusIdx >= 0)
            {
                userPart = userPart.mid(plusIdx + 1);
            }
            return userPart;
        }

        QString formatGitHubAvatarUrl(const QString& username)
        {
            return QStringLiteral("https://github.com/%1.png?size=64").arg(username);
        }

        QString formatGravatarUrl(const QString& normalizedEmail)
        {
            if (normalizedEmail.isEmpty())
            {
                return QStringLiteral("https://www.gravatar.com/avatar/?d=mp");
            }
            const QByteArray hash = QCryptographicHash::hash(
                normalizedEmail.toUtf8(), QCryptographicHash::Md5).toHex();
            return QStringLiteral("https://www.gravatar.com/avatar/%1?s=64&d=identicon")
                .arg(QString::fromLatin1(hash));
        }

        bool isGitHubHandle(const QString& cleanName)
        {
            return !cleanName.isEmpty() && !cleanName.contains(QLatin1Char(' ')) &&
                cleanName.compare(QLatin1String("GitHub"), Qt::CaseInsensitive) != 0;
        }

        QString resolveSingleIdentityAvatar(const QString& cleanName, const QString& normalizedEmail,
                                            const QString& host)
        {
            const AvatarMode mode = currentMode(host);
            if (mode == AvatarMode::ServerOnly)
            {
                return AuthorAvatarHelper::cachedAvatarForHost(host, normalizedEmail);
            }
            if (const QString ghUser = extractGitHubNoReplyUser(normalizedEmail); !ghUser.isEmpty())
            {
                return formatGitHubAvatarUrl(ghUser);
            }
            // With a GitHub remote, the account GitHub links to the e-mail beats a guess from the name
            if (mode == AvatarMode::GitHubRemote)
            {
                if (const QString found = AuthorAvatarHelper::cachedAvatarForHost(host, normalizedEmail);
                    !found.isEmpty())
                {
                    return found;
                }
            }
            if (isGitHubHandle(cleanName))
            {
                return formatGitHubAvatarUrl(cleanName);
            }
            return AuthorAvatarHelper::cachedAvatarForHost(QString(), normalizedEmail);
        }
    } // namespace

    const QStringList& AuthorAvatarHelper::palette()
    {
        static const QStringList kPalette = {
            QStringLiteral("#6366F1"), // Indigo
            QStringLiteral("#06B6D4"), // Cyan
            QStringLiteral("#10B981"), // Emerald
            QStringLiteral("#F59E0B"), // Amber
            QStringLiteral("#EC4899"), // Pink
            QStringLiteral("#8B5CF6"), // Purple
            QStringLiteral("#14B8A6"), // Teal
            QStringLiteral("#3B82F6"), // Blue
            QStringLiteral("#E11D48"), // Rose
            QStringLiteral("#84CC16")  // Lime
        };
        return kPalette;
    }

    void AuthorAvatarHelper::setOnlineAvatarsEnabled(const bool enabled) noexcept
    {
        s_onlineAvatarsEnabled.store(enabled, std::memory_order_release);
    }

    bool AuthorAvatarHelper::isOnlineAvatarsEnabled() noexcept
    {
        return s_onlineAvatarsEnabled.load(std::memory_order_acquire);
    }

    void AuthorAvatarHelper::setAvatarHost(const QString& host)
    {
        QMutexLocker locker(&avatarCacheMutex());
        activeAvatarHost() = host.trimmed().toLower();
    }

    QString AuthorAvatarHelper::avatarHost()
    {
        QMutexLocker locker(&avatarCacheMutex());
        return activeAvatarHost();
    }

    QString AuthorAvatarHelper::cachedAvatarForEmail(const QString& rawEmail)
    {
        return cachedAvatarForHost(avatarHost(), rawEmail);
    }

    void AuthorAvatarHelper::cacheAvatarForEmail(const QString& rawEmail, const QString& avatarUrl)
    {
        cacheAvatarForHost(avatarHost(), rawEmail, avatarUrl);
    }

    QString AuthorAvatarHelper::cachedAvatarForHost(const QString& host, const QString& rawEmail)
    {
        const QString email = normalizeEmail(rawEmail);
        if (email.isEmpty())
        {
            return {};
        }
        QMutexLocker locker(&avatarCacheMutex());
        return avatarMemoryCache().value(cacheKey(host.trimmed().toLower(), email));
    }

    void AuthorAvatarHelper::cacheAvatarForHost(const QString& host, const QString& rawEmail, const QString& avatarUrl)
    {
        const QString email = normalizeEmail(rawEmail);
        if (email.isEmpty() || avatarUrl.isEmpty())
        {
            return;
        }
        const QString normHost = host.trimmed().toLower();
        const QString key = cacheKey(normHost, email);
        QMutexLocker locker(&avatarCacheMutex());
        auto& cache = avatarMemoryCache();
        if (cache.value(key) == avatarUrl)
        {
            return;
        }
        cache.insert(key, avatarUrl);
        QSettings settings(QStringLiteral("GitFlux"), QStringLiteral("GitFlux"));
        settings.beginGroup(normHost.isEmpty() ? kLegacyCacheGroup : kRemoteCacheGroup);
        settings.setValue(key, avatarUrl);
        settings.endGroup();
    }

    QString AuthorAvatarHelper::computeAvatarUrl(const QString& name, const QString& rawEmail)
    {
        const QString host = avatarHost();
        const QString email = rawEmail.trimmed().toLower();
        if (const QString url = resolveSingleIdentityAvatar(name.trimmed(), email, host); !url.isEmpty())
        {
            return url;
        }
        return currentMode(host) == AvatarMode::ServerOnly ? QString() : formatGravatarUrl(email);
    }

    QString AuthorAvatarHelper::computeCommitAvatarUrl(const QString& authorName,
                                                         const QString& authorEmail,
                                                         const QString& committerName,
                                                         const QString& committerEmail)
    {
        const QString host = avatarHost();
        const QString normAuthorEmail = authorEmail.trimmed().toLower();
        if (const QString url = resolveSingleIdentityAvatar(authorName.trimmed(), normAuthorEmail, host);
            !url.isEmpty())
        {
            return url;
        }

        const QString normCommitterEmail = committerEmail.trimmed().toLower();
        if (const QString url = resolveSingleIdentityAvatar(committerName.trimmed(), normCommitterEmail, host);
            !url.isEmpty())
        {
            return url;
        }

        if (currentMode(host) == AvatarMode::ServerOnly)
        {
            return {};
        }
        const QString emailForGravatar = !normAuthorEmail.isEmpty() ? normAuthorEmail : normCommitterEmail;
        return formatGravatarUrl(emailForGravatar);
    }

    QString AuthorAvatarHelper::computeInitials(const QString& name)
    {
        const QString clean = name.trimmed();
        if (clean.isEmpty())
        {
            return QStringLiteral("??");
        }
        const QStringList parts = clean.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2)
        {
            return QString(parts[0].front().toUpper()) + QString(parts[1].front().toUpper());
        }
        if (clean.length() >= 2)
        {
            return clean.left(2).toUpper();
        }
        return clean.toUpper();
    }

    QString AuthorAvatarHelper::computeColorForKey(const QString& key)
    {
        const auto& colors = palette();
        const std::size_t hash = qHash(key);
        const int idx = static_cast<int>(hash % static_cast<std::size_t>(colors.size()));
        return colors[idx];
    }

    QString AuthorAvatarHelper::computeAuthorColor(const QString& name, const QString& email)
    {
        return computeColorForKey(email.isEmpty() ? name : email);
    }
} // namespace gf::desktop
