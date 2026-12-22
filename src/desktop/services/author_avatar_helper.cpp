#include "desktop/services/author_avatar_helper.hpp"

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSettings>
#include <atomic>

namespace gf::desktop
{
    namespace
    {
        std::atomic<bool> s_onlineAvatarsEnabled{false};
        std::atomic<bool> s_persistentCache{true};
        const QString kRemoteCacheGroup = QStringLiteral("RemoteAvatarCache"); // key = "host|e-mail"
        // Before avatars were looked up per server: GitHub guesses from author names, no longer used
        const QString kObsoleteCacheGroup = QStringLiteral("AvatarEmailCache");

        struct AvatarState // guarded by avatarMutex()
        {
            QString host;
            QHash<QString, QString> byHostEmail; // "host|e-mail" -> URL
            QHash<QString, QString> byEmail;     // e-mail -> URL found on any server (the latest)
            QString customUrl;
            QList<QRegularExpression> customPatterns;
            bool loaded = false;
        };

        QMutex& avatarMutex()
        {
            static QMutex s_mutex;
            return s_mutex;
        }

        AvatarState& state() // call with avatarMutex() held
        {
            static AvatarState s_state;
            if (!s_state.loaded && s_persistentCache.load(std::memory_order_acquire))
            {
                s_state.loaded = true;
                QSettings settings(QStringLiteral("GitFlux"), QStringLiteral("GitFlux"));
                settings.remove(kObsoleteCacheGroup);
                settings.beginGroup(kRemoteCacheGroup);
                for (const QString& key : settings.childKeys())
                {
                    const QString val = settings.value(key).toString();
                    const int sep = key.indexOf(QLatin1Char('|'));
                    if (val.isEmpty() || sep <= 0) continue;
                    s_state.byHostEmail.insert(key, val);
                    s_state.byEmail.insert(key.mid(sep + 1), val);
                }
                settings.endGroup();
            }
            return s_state;
        }

        QString normalizeEmail(const QString& rawEmail)
        {
            const QString email = rawEmail.trimmed().toLower();
            return email == QLatin1String("noreply@github.com") ? QString() : email;
        }

        QRegularExpression patternToRegex(const QString& pattern)
        {
            QStringList parts = pattern.trimmed().toLower().split(QLatin1Char('*'));
            for (QString& part : parts) part = QRegularExpression::escape(part);
            return QRegularExpression(QRegularExpression::anchoredPattern(parts.join(QStringLiteral(".*"))));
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

        bool isGitHubHandle(const QString& cleanName)
        {
            return !cleanName.isEmpty() && !cleanName.contains(QLatin1Char(' ')) &&
                cleanName.compare(QLatin1String("GitHub"), Qt::CaseInsensitive) != 0 &&
                cleanName.compare(QLatin1String("WIP"), Qt::CaseInsensitive) != 0;
        }

        /// Steps 1-4 of the chain (see the class comment) for one identity.
        QString resolveVerified(const QString& rawEmail, const bool online, const bool githubRemote)
        {
            const QString email = normalizeEmail(rawEmail);
            if (const QString custom = AuthorAvatarHelper::customAvatarFor(email); !custom.isEmpty())
            {
                return custom;
            }
            if (!online || email.isEmpty())
            {
                return {};
            }
            if (githubRemote)
            {
                if (const QString ghUser = extractGitHubNoReplyUser(email); !ghUser.isEmpty())
                {
                    return formatGitHubAvatarUrl(ghUser);
                }
            }
            QMutexLocker locker(&avatarMutex());
            auto& st = state();
            if (!st.host.isEmpty())
            {
                if (const QString url = st.byHostEmail.value(st.host + QLatin1Char('|') + email); !url.isEmpty())
                {
                    return url;
                }
            }
            return st.byEmail.value(email);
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
        QMutexLocker locker(&avatarMutex());
        state().host = host.trimmed().toLower();
    }

    QString AuthorAvatarHelper::avatarHost()
    {
        QMutexLocker locker(&avatarMutex());
        return state().host;
    }

    void AuthorAvatarHelper::setCustomAvatar(const QString& imageUrl, const QStringList& patterns)
    {
        QList<QRegularExpression> regexes;
        for (const QString& pattern : patterns)
        {
            if (!pattern.trimmed().isEmpty()) regexes.append(patternToRegex(pattern));
        }
        QMutexLocker locker(&avatarMutex());
        auto& st = state();
        st.customUrl = imageUrl;
        st.customPatterns = std::move(regexes);
    }

    QString AuthorAvatarHelper::customAvatarFor(const QString& rawEmail)
    {
        const QString email = rawEmail.trimmed().toLower();
        if (email.isEmpty())
        {
            return {};
        }
        QMutexLocker locker(&avatarMutex());
        const auto& st = state();
        if (st.customUrl.isEmpty())
        {
            return {};
        }
        for (const auto& re : st.customPatterns)
        {
            if (re.match(email).hasMatch()) return st.customUrl;
        }
        return {};
    }

    bool AuthorAvatarHelper::emailMatchesPattern(const QString& rawEmail, const QString& pattern)
    {
        return !pattern.trimmed().isEmpty() &&
            patternToRegex(pattern).match(rawEmail.trimmed().toLower()).hasMatch();
    }

    QString AuthorAvatarHelper::cachedAvatarForHost(const QString& host, const QString& rawEmail)
    {
        const QString email = normalizeEmail(rawEmail);
        const QString normHost = host.trimmed().toLower();
        if (email.isEmpty() || normHost.isEmpty())
        {
            return {};
        }
        QMutexLocker locker(&avatarMutex());
        return state().byHostEmail.value(normHost + QLatin1Char('|') + email);
    }

    void AuthorAvatarHelper::cacheAvatarForHost(const QString& host, const QString& rawEmail, const QString& avatarUrl)
    {
        const QString email = normalizeEmail(rawEmail);
        const QString normHost = host.trimmed().toLower();
        if (email.isEmpty() || normHost.isEmpty() || avatarUrl.isEmpty())
        {
            return;
        }
        const QString key = normHost + QLatin1Char('|') + email;
        QMutexLocker locker(&avatarMutex());
        auto& st = state();
        st.byEmail.insert(email, avatarUrl);
        if (st.byHostEmail.value(key) == avatarUrl)
        {
            return;
        }
        st.byHostEmail.insert(key, avatarUrl);
        if (!s_persistentCache.load(std::memory_order_acquire))
        {
            return;
        }
        QSettings settings(QStringLiteral("GitFlux"), QStringLiteral("GitFlux"));
        settings.beginGroup(kRemoteCacheGroup);
        settings.setValue(key, avatarUrl);
        settings.endGroup();
    }

    void AuthorAvatarHelper::setPersistentCacheEnabled(const bool enabled) noexcept
    {
        s_persistentCache.store(enabled, std::memory_order_release);
    }

    QString AuthorAvatarHelper::computeAvatarUrl(const QString& name, const QString& rawEmail, const bool online)
    {
        return computeCommitAvatarUrl(name, rawEmail, QString(), QString(), online);
    }

    QString AuthorAvatarHelper::computeCommitAvatarUrl(const QString& authorName,
                                                         const QString& authorEmail,
                                                         const QString& committerName,
                                                         const QString& committerEmail,
                                                         const bool online)
    {
        const bool githubRemote = online && avatarHost() == QLatin1String("github.com");
        if (QString url = resolveVerified(authorEmail, online, githubRemote); !url.isEmpty())
        {
            return url;
        }
        if (QString url = resolveVerified(committerEmail, online, githubRemote); !url.isEmpty())
        {
            return url;
        }
        // Last resort with a GitHub remote: the account named like the author (or the committer)
        if (githubRemote)
        {
            for (const QString& name : {authorName.trimmed(), committerName.trimmed()})
            {
                if (isGitHubHandle(name)) return formatGitHubAvatarUrl(name);
            }
        }
        return {};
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
