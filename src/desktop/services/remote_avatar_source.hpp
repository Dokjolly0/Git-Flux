#pragma once

#include "core/modules/git/bo/git_provider_profile.hpp"

#include <QByteArray>
#include <QLoggingCategory>
#include <QNetworkRequest>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <optional>

// Avatar lookups (sources, requests, replies): QT_LOGGING_RULES="gitflux.avatars.debug=true"
Q_DECLARE_LOGGING_CATEGORY(lcAvatars)

namespace gf::desktop::services
{
    enum class AvatarProvider
    {
        None,
        GitHub,
        GitLab,
        Gitea, // also Forgejo: "Custom" provider profiles
        Bitbucket
    };

    /// Where the commit avatars of a repository come from: the server of its remote, reached
    /// through that provider's REST API. Built from the remote URL and, for self-hosted servers,
    /// from the matching provider profile.
    struct RemoteAvatarSource
    {
        /// Asks for the saved provider token; `done` runs on the GUI thread (empty token: none).
        using TokenRequest = std::function<void(std::function<void(const QString&)> done)>;

        AvatarProvider provider{AvatarProvider::None};
        QString host;     // lower-case server host: set for any remote, even an unsupported one
        QString apiBase;  // e.g. "https://api.github.com", "https://git.example.com/api/v1"
        QString owner;    // repository namespace (owner, organization or group path)
        QString repo;
        QString username; // Bitbucket basic authentication
        QString token;    // filled once requestToken answers; empty: anonymous requests
        TokenRequest requestToken;
        std::int64_t tokenStamp{0}; // changes when the saved token does (profile update time)

        [[nodiscard]] bool isValid() const noexcept
        {
            return provider != AvatarProvider::None && !host.isEmpty() && !apiBase.isEmpty();
        }

        /// Same server and repository (the token is not compared).
        [[nodiscard]] bool sameEndpoint(const RemoteAvatarSource& other) const noexcept
        {
            return provider == other.provider && host == other.host && apiBase == other.apiBase &&
                owner == other.owner && repo == other.repo;
        }
    };

    /// The provider's main host for the alternative SSH hosts it offers (e.g. "ssh.bitbucket.org",
    /// "ssh.github.com", "altssh.gitlab.com"); any other host unchanged. Lower-case.
    [[nodiscard]] QString canonicalProviderHost(const QString& host);

    /// Base URL of the Gitea/Forgejo API of a "Custom" provider profile (".../api/v1").
    [[nodiscard]] QString customServerApiBase(const core::git::bo::GitProviderProfile& profile);

    /// Recognizes the provider of `remoteUrl` from its well-known host (github.com, gitlab.com,
    /// bitbucket.org) or from `profile`, the provider profile saved for that host (may be null).
    /// An unknown host without a profile gives a source with only `host` set (no lookup).
    [[nodiscard]] RemoteAvatarSource avatarSourceForRemote(const QString& remoteUrl,
                                                           const core::git::bo::GitProviderProfile* profile);

    /// The provider and API of a saved profile, without a repository: for the account's own avatar.
    [[nodiscard]] RemoteAvatarSource avatarSourceForProfile(const core::git::bo::GitProviderProfile& profile);

    /// The account behind a token: its avatar and the e-mail addresses the provider tells.
    struct AccountAvatar
    {
        QString avatarUrl;
        QStringList emails; // lower-case
    };

    /// GET <api>/user with the source's token (std::nullopt without one).
    [[nodiscard]] std::optional<QNetworkRequest> accountLookupRequest(const RemoteAvatarSource& source);
    [[nodiscard]] AccountAvatar accountAvatarFromReply(AvatarProvider provider, const QByteArray& body);

    /// The API request that finds the avatar of the author (or, with `committer`, of the
    /// committer) of `commitSha`, whose e-mail is `email`. GitLab looks the e-mail up directly.
    [[nodiscard]] std::optional<QNetworkRequest> avatarLookupRequest(const RemoteAvatarSource& source,
                                                                     const QString& commitSha,
                                                                     const QString& email,
                                                                     bool committer);

    /// Extracts the avatar URL from the body of an `avatarLookupRequest` reply (empty: none).
    [[nodiscard]] QString avatarUrlFromLookupReply(AvatarProvider provider, const QByteArray& body, bool committer);
} // namespace gf::desktop::services
