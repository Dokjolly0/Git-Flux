#pragma once

#include <QString>
#include <QStringList>

namespace gf::desktop
{
    /// Shared helpers for author palette colors, initials and avatar URLs.
    ///
    /// The avatar of an e-mail address comes, in order, from:
    ///  1. the custom avatar, when the address matches one of its patterns (local, works offline);
    ///  2. with online avatars on: the avatar found on the server of the repository's remote
    ///     (and, with a GitHub remote, the GitHub no-reply address);
    ///  3. the avatar of the user's own accounts, cached per server by AccountAvatarService;
    ///  4. the avatar found for that address on any other server;
    ///  5. with a GitHub remote only, the GitHub account named like the author.
    /// Empty when none applies: the views show the author's initials.
    class AuthorAvatarHelper final
    {
    public:
        [[nodiscard]] static const QStringList& palette();

        /// Global flag for remote avatars, set from the "online avatars" setting (on by default). Off, commit
        /// authors stay strictly offline: custom avatar or initials.
        static void setOnlineAvatarsEnabled(bool enabled) noexcept;
        [[nodiscard]] static bool isOnlineAvatarsEnabled() noexcept;

        /// Server of the open repository's remote (lower-case host); empty without a remote.
        static void setAvatarHost(const QString& host);
        [[nodiscard]] static QString avatarHost();

        /// Image shown for the addresses matching `patterns` ('*' matches any text, case-insensitive).
        /// An empty URL or list turns the custom avatar off.
        static void setCustomAvatar(const QString& imageUrl, const QStringList& patterns);
        [[nodiscard]] static QString customAvatarFor(const QString& rawEmail);
        [[nodiscard]] static bool emailMatchesPattern(const QString& rawEmail, const QString& pattern);

        /// Avatars found on a server, persisted between runs (key: host and e-mail address).
        [[nodiscard]] static QString cachedAvatarForHost(const QString& host, const QString& rawEmail);
        static void cacheAvatarForHost(const QString& host, const QString& rawEmail, const QString& avatarUrl);
        /// Off: the cache lives in memory only, the user's settings are neither read nor written (tests).
        static void setPersistentCacheEnabled(bool enabled) noexcept;

        [[nodiscard]] static QString computeAvatarUrl(const QString& name, const QString& rawEmail, bool online);
        [[nodiscard]] static QString computeCommitAvatarUrl(const QString& authorName,
                                                            const QString& authorEmail,
                                                            const QString& committerName,
                                                            const QString& committerEmail,
                                                            bool online);

        [[nodiscard]] static QString computeInitials(const QString& name);
        [[nodiscard]] static QString computeColorForKey(const QString& key);
        [[nodiscard]] static QString computeAuthorColor(const QString& name, const QString& email);
    };
} // namespace gf::desktop
