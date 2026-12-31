#pragma once

#include "desktop/services/remote_avatar_source.hpp"

#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace gf::desktop::services
{
    /// Finds the avatar of the user's own accounts: for every saved provider profile with a token,
    /// asks the server who the token belongs to (GET <api>/user) and caches that avatar, on that
    /// server, for the account's e-mail addresses and for the global Git identity (user.email).
    /// Commits of the user then show their avatar even without a remote or before a push.
    class AccountAvatarService : public QObject
    {
        Q_OBJECT

    public:
        AccountAvatarService(QNetworkAccessManager* nam, std::filesystem::path gitExecutable,
                             QObject* parent = nullptr);

        /// Off (the default) nothing is requested: follows the "online avatars" setting.
        void setEnabled(bool enabled);
        /// One source per profile with a token (avatarSourceForProfile + requestToken).
        void setAccounts(std::vector<RemoteAvatarSource> accounts);

    signals:
        /// New avatars were cached: the views should read theirs again.
        void avatarsChanged();

    private:
        void refresh();
        void lookUpAccounts();
        void lookUpAccount(const RemoteAvatarSource& account);

        QNetworkAccessManager* m_nam;
        std::filesystem::path m_gitExecutable;
        std::vector<RemoteAvatarSource> m_accounts;
        QStringList m_accountsKey; // what the last refresh looked up: refresh only when it changes
        QStringList m_identityEmails;
        std::uint64_t m_generation = 0;
        bool m_enabled = false;
    };
} // namespace gf::desktop::services
