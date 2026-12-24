#include "desktop/services/remote_avatar_source.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

Q_LOGGING_CATEGORY(lcAvatars, "gitflux.avatars")

namespace gf::desktop::services
{
    namespace
    {
        using core::git::bo::GitProviderType;

        QString trimTrailingSlash(QString url)
        {
            while (url.endsWith(QLatin1Char('/'))) url.chop(1);
            return url;
        }

        /// "https://host[:port]" of the server: the scheme and port of an HTTP(S) remote, else HTTPS
        /// on the profile's (or the URL's) host, since an SSH port says nothing about the web one.
        QString webBase(const core::git::bo::ParsedRemoteUrl& parsed, const QString& host)
        {
            const QString scheme = QString::fromStdString(parsed.scheme).toLower();
            if (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
            {
                const QString port = parsed.port.empty() ? QString() : QStringLiteral(":%1").arg(
                    QString::fromStdString(parsed.port));
                return QStringLiteral("%1://%2%3").arg(scheme, host, port);
            }
            return QStringLiteral("https://%1").arg(host);
        }

        QString encodeSegment(const QString& segment)
        {
            return QString::fromLatin1(QUrl::toPercentEncoding(segment));
        }

        QNetworkRequest jsonRequest(const QUrl& url, const QByteArray& accept)
        {
            QNetworkRequest request(url);
            request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("GitFlux-Desktop"));
            request.setRawHeader("Accept", accept);
            request.setTransferTimeout(5000);
            return request;
        }

        bool isWebUrl(const QString& url)
        {
            const QUrl parsed(url);
            return parsed.isValid() && (parsed.scheme() == QLatin1String("https") || parsed.scheme() == QLatin1String("http"));
        }

        QByteArray bitbucketAuth(const RemoteAvatarSource& source)
        {
            return source.username.isEmpty()
                ? QStringLiteral("Bearer %1").arg(source.token).toUtf8()
                : "Basic " + QStringLiteral("%1:%2").arg(source.username, source.token).toUtf8().toBase64();
        }

        bool isGravatarLike(const QString& url)
        {
            const QString host = QUrl(url).host().toLower();
            return host.endsWith(QLatin1String("gravatar.com")) || host.endsWith(QLatin1String("libravatar.org"));
        }
    } // namespace

    QString canonicalProviderHost(const QString& host)
    {
        const QString h = host.trimmed().toLower();
        if (h == QLatin1String("ssh.bitbucket.org") || h == QLatin1String("altssh.bitbucket.org"))
        {
            return QStringLiteral("bitbucket.org");
        }
        if (h == QLatin1String("ssh.github.com")) return QStringLiteral("github.com");
        if (h == QLatin1String("altssh.gitlab.com")) return QStringLiteral("gitlab.com");
        return h;
    }

    QString customServerApiBase(const core::git::bo::GitProviderProfile& profile)
    {
        QString apiUrl = profile.customApiUrl.empty()
                             ? QStringLiteral("https://%1").arg(QString::fromStdString(profile.host))
                             : QString::fromStdString(profile.customApiUrl);
        // Strip an SSH port like :2222 pasted as the server address
        apiUrl.replace(QStringLiteral(":2222"), QString());
        apiUrl = trimTrailingSlash(apiUrl);
        if (!apiUrl.contains(QStringLiteral("/api/v1")))
        {
            apiUrl.append(QStringLiteral("/api/v1"));
        }
        return apiUrl;
    }

    namespace
    {
        /// Sets provider and API base of `source` (whose host is set) from the well-known host or the
        /// profile; `web` is the server's "https://host[:port]" used when the profile names no API URL.
        void resolveProvider(RemoteAvatarSource& source, const QString& web, const bool webFromHttpRemote,
                             const core::git::bo::GitProviderProfile* profile)
        {
            const QString customApi = profile ? trimTrailingSlash(QString::fromStdString(profile->customApiUrl))
                                              : QString();
            if (source.host == QLatin1String("github.com"))
            {
                source.provider = AvatarProvider::GitHub;
                source.apiBase = QStringLiteral("https://api.github.com");
            }
            else if (source.host == QLatin1String("gitlab.com"))
            {
                source.provider = AvatarProvider::GitLab;
                source.apiBase = QStringLiteral("https://gitlab.com/api/v4");
            }
            else if (source.host == QLatin1String("bitbucket.org"))
            {
                source.provider = AvatarProvider::Bitbucket;
                source.apiBase = QStringLiteral("https://api.bitbucket.org/2.0");
            }
            else if (profile)
            {
                switch (profile->providerType)
                {
                case GitProviderType::GitHub: // GitHub Enterprise Server
                    source.provider = AvatarProvider::GitHub;
                    source.apiBase = customApi.isEmpty() ? web + QStringLiteral("/api/v3") : customApi;
                    break;
                case GitProviderType::GitLab:
                    source.provider = AvatarProvider::GitLab;
                    source.apiBase = customApi.isEmpty() ? web + QStringLiteral("/api/v4") : customApi;
                    break;
                case GitProviderType::Custom:
                    source.provider = AvatarProvider::Gitea;
                    source.apiBase = customApi.isEmpty() && webFromHttpRemote ? web + QStringLiteral("/api/v1")
                                                                              : customServerApiBase(*profile);
                    break;
                case GitProviderType::Bitbucket: // Bitbucket Data Center has another API: not supported
                    break;
                }
            }
            if (profile && source.provider == AvatarProvider::Bitbucket)
            {
                source.username = QString::fromStdString(profile->username);
            }
        }
    } // namespace

    RemoteAvatarSource avatarSourceForRemote(const QString& remoteUrl,
                                             const core::git::bo::GitProviderProfile* profile)
    {
        RemoteAvatarSource source;
        const auto parsed = core::git::bo::parseRemoteUrl(remoteUrl.trimmed().toStdString());
        if (!parsed || parsed->host.empty())
        {
            return source;
        }

        // An SSH "Host" alias resolves to the profile's real server name
        source.host = canonicalProviderHost((profile && !profile->host.empty())
                                                ? QString::fromStdString(profile->host)
                                                : QString::fromStdString(parsed->host));

        QString path = QString::fromStdString(parsed->path).trimmed();
        while (path.startsWith(QLatin1Char('/'))) path.remove(0, 1);
        path = trimTrailingSlash(path);
        if (path.endsWith(QLatin1String(".git"))) path.chop(4);
        const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 2)
        {
            source.repo = parts.last();
            source.owner = parts.mid(0, parts.size() - 1).join(QLatin1Char('/'));
        }

        const QString scheme = QString::fromStdString(parsed->scheme).toLower();
        const bool httpRemote = scheme == QLatin1String("http") || scheme == QLatin1String("https");
        resolveProvider(source, webBase(*parsed, source.host), httpRemote, profile);

        // Every provider but GitLab finds the avatar through a commit of the repository
        if (source.provider != AvatarProvider::GitLab && (source.owner.isEmpty() || source.repo.isEmpty()))
        {
            source.provider = AvatarProvider::None;
            source.apiBase.clear();
        }
        return source;
    }

    RemoteAvatarSource avatarSourceForProfile(const core::git::bo::GitProviderProfile& profile)
    {
        RemoteAvatarSource source;
        source.host = canonicalProviderHost(QString::fromStdString(profile.host));
        if (source.host.isEmpty())
        {
            return source;
        }
        resolveProvider(source, QStringLiteral("https://%1").arg(source.host), false, &profile);
        return source;
    }

    std::optional<QNetworkRequest> accountLookupRequest(const RemoteAvatarSource& source)
    {
        if (source.provider == AvatarProvider::None || source.apiBase.isEmpty() || source.token.isEmpty())
        {
            return std::nullopt;
        }
        auto request = jsonRequest(QUrl(source.apiBase + QStringLiteral("/user")), "application/json");
        switch (source.provider)
        {
        case AvatarProvider::GitHub:
            request.setRawHeader("Accept", "application/vnd.github+json");
            request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
            request.setRawHeader("Authorization", QStringLiteral("Bearer %1").arg(source.token).toUtf8());
            break;
        case AvatarProvider::Gitea:
            request.setRawHeader("Authorization", QStringLiteral("token %1").arg(source.token).toUtf8());
            break;
        case AvatarProvider::GitLab:
            request.setRawHeader("PRIVATE-TOKEN", source.token.toUtf8());
            break;
        case AvatarProvider::Bitbucket:
            request.setRawHeader("Authorization", bitbucketAuth(source));
            break;
        case AvatarProvider::None:
            return std::nullopt;
        }
        return request;
    }

    AccountAvatar accountAvatarFromReply(const AvatarProvider provider, const QByteArray& body)
    {
        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        AccountAvatar account;
        QStringList emailKeys;
        switch (provider)
        {
        case AvatarProvider::GitHub:
        case AvatarProvider::Gitea:
            account.avatarUrl = obj.value(QStringLiteral("avatar_url")).toString().trimmed();
            emailKeys = {QStringLiteral("email")};
            break;
        case AvatarProvider::GitLab:
            account.avatarUrl = obj.value(QStringLiteral("avatar_url")).toString().trimmed();
            emailKeys = {QStringLiteral("email"), QStringLiteral("public_email"), QStringLiteral("commit_email")};
            break;
        case AvatarProvider::Bitbucket:
            account.avatarUrl = obj.value(QStringLiteral("links")).toObject().value(QStringLiteral("avatar"))
                                   .toObject().value(QStringLiteral("href")).toString().trimmed();
            break;
        case AvatarProvider::None:
            break;
        }
        // A Gravatar URL is fine here: it is the avatar the server shows for this account (Bitbucket serves
        // every account avatar, the generic one too, as a Gravatar link with its own default image)
        if (!isWebUrl(account.avatarUrl))
        {
            account.avatarUrl.clear();
        }
        for (const QString& key : emailKeys)
        {
            const QString email = obj.value(key).toString().trimmed().toLower();
            if (email.contains(QLatin1Char('@')) && !account.emails.contains(email))
            {
                account.emails.append(email);
            }
        }
        return account;
    }

    std::optional<QNetworkRequest> avatarLookupRequest(const RemoteAvatarSource& source,
                                                       const QString& commitSha,
                                                       const QString& email,
                                                       const bool committer)
    {
        if (!source.isValid())
        {
            return std::nullopt;
        }
        const QString repoPath = [&]()
        {
            QStringList segments;
            for (const QString& s : source.owner.split(QLatin1Char('/'), Qt::SkipEmptyParts))
            {
                segments.append(encodeSegment(s));
            }
            segments.append(encodeSegment(source.repo));
            return segments.join(QLatin1Char('/'));
        }();
        const QString sha = encodeSegment(commitSha.trimmed());

        switch (source.provider)
        {
        case AvatarProvider::GitHub:
            {
                if (sha.isEmpty()) return std::nullopt;
                // The commit list leaves out the file patches the single-commit endpoint returns
                QUrl url(QStringLiteral("%1/repos/%2/commits").arg(source.apiBase, repoPath));
                QUrlQuery query;
                query.addQueryItem(QStringLiteral("sha"), sha);
                query.addQueryItem(QStringLiteral("per_page"), QStringLiteral("1"));
                url.setQuery(query);
                auto request = jsonRequest(url, "application/vnd.github+json");
                request.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
                if (!source.token.isEmpty())
                {
                    request.setRawHeader("Authorization", QStringLiteral("Bearer %1").arg(source.token).toUtf8());
                }
                return request;
            }
        case AvatarProvider::Gitea:
            {
                if (sha.isEmpty()) return std::nullopt;
                QUrl url(QStringLiteral("%1/repos/%2/git/commits/%3").arg(source.apiBase, repoPath, sha));
                QUrlQuery query;
                query.addQueryItem(QStringLiteral("stat"), QStringLiteral("false"));
                query.addQueryItem(QStringLiteral("verification"), QStringLiteral("false"));
                query.addQueryItem(QStringLiteral("files"), QStringLiteral("false"));
                url.setQuery(query);
                auto request = jsonRequest(url, "application/json");
                if (!source.token.isEmpty())
                {
                    request.setRawHeader("Authorization", QStringLiteral("token %1").arg(source.token).toUtf8());
                }
                return request;
            }
        case AvatarProvider::GitLab:
            {
                if (email.trimmed().isEmpty()) return std::nullopt;
                QUrl url(QStringLiteral("%1/avatar").arg(source.apiBase));
                QUrlQuery query;
                query.addQueryItem(QStringLiteral("email"),
                                   QString::fromLatin1(QUrl::toPercentEncoding(email.trimmed())));
                query.addQueryItem(QStringLiteral("size"), QStringLiteral("64"));
                url.setQuery(query);
                auto request = jsonRequest(url, "application/json");
                if (!source.token.isEmpty())
                {
                    request.setRawHeader("PRIVATE-TOKEN", source.token.toUtf8());
                }
                return request;
            }
        case AvatarProvider::Bitbucket:
            {
                if (sha.isEmpty() || committer) return std::nullopt; // Bitbucket only links the author
                const QUrl url(QStringLiteral("%1/repositories/%2/commit/%3").arg(source.apiBase, repoPath, sha));
                auto request = jsonRequest(url, "application/json");
                if (!source.token.isEmpty())
                {
                    request.setRawHeader("Authorization", bitbucketAuth(source));
                }
                return request;
            }
        case AvatarProvider::None:
            break;
        }
        return std::nullopt;
    }

    QString avatarUrlFromLookupReply(const AvatarProvider provider, const QByteArray& body, const bool committer)
    {
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        const QString role = committer ? QStringLiteral("committer") : QStringLiteral("author");
        QString url;
        switch (provider)
        {
        case AvatarProvider::GitHub:
            {
                const QJsonArray items = doc.array();
                if (items.isEmpty()) return {};
                // "author"/"committer" is the GitHub account linked to the e-mail (null when none)
                url = items.at(0).toObject().value(role).toObject()
                           .value(QStringLiteral("avatar_url")).toString().trimmed();
                if (!url.isEmpty())
                {
                    url += url.contains(QLatin1Char('?')) ? QStringLiteral("&s=64") : QStringLiteral("?s=64");
                }
                break;
            }
        case AvatarProvider::Gitea:
            url = doc.object().value(role).toObject().value(QStringLiteral("avatar_url")).toString().trimmed();
            break;
        case AvatarProvider::GitLab:
            url = doc.object().value(QStringLiteral("avatar_url")).toString().trimmed();
            // GitLab answers unknown e-mails with their Gravatar: not an avatar of this server
            if (isGravatarLike(url)) url.clear();
            break;
        case AvatarProvider::Bitbucket:
            url = doc.object().value(QStringLiteral("author")).toObject().value(QStringLiteral("user")).toObject()
                     .value(QStringLiteral("links")).toObject().value(QStringLiteral("avatar")).toObject()
                     .value(QStringLiteral("href")).toString().trimmed();
            break;
        case AvatarProvider::None:
            break;
        }
        return isWebUrl(url) ? url : QString();
    }
} // namespace gf::desktop::services
