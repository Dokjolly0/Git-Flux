#pragma once

#include <QString>
#include <QStringList>

namespace gf::desktop
{
    /// Shared helpers for deterministic author palette colors, initials, and remote avatar URLs.
    class AuthorAvatarHelper final
    {
    public:
        [[nodiscard]] static const QStringList& palette();

        /// Global opt-in flag for remote avatar URLs (GitHub / Gravatar). Defaults to false so
        /// commit authors stay strictly offline (initials only) unless the user opts in.
        static void setOnlineAvatarsEnabled(bool enabled) noexcept;
        [[nodiscard]] static bool isOnlineAvatarsEnabled() noexcept;

        /// Server of the open repository's remote (lower-case host). Empty: no remote, authors use the
        /// GitHub heuristics and Gravatar. "github.com": the GitHub heuristics, then the avatars found
        /// through its API. Any other host: only the avatars found on that server (else initials).
        static void setAvatarHost(const QString& host);
        [[nodiscard]] static QString avatarHost();

        /// Avatar cache of the current avatar host (see setAvatarHost).
        [[nodiscard]] static QString cachedAvatarForEmail(const QString& rawEmail);
        static void cacheAvatarForEmail(const QString& rawEmail, const QString& avatarUrl);
        /// Avatar cache of a given server host; an empty host is the cache used without a remote.
        [[nodiscard]] static QString cachedAvatarForHost(const QString& host, const QString& rawEmail);
        static void cacheAvatarForHost(const QString& host, const QString& rawEmail, const QString& avatarUrl);

        [[nodiscard]] static QString computeAvatarUrl(const QString& name, const QString& rawEmail);
        [[nodiscard]] static QString computeCommitAvatarUrl(const QString& authorName,
                                                            const QString& authorEmail,
                                                            const QString& committerName,
                                                            const QString& committerEmail);

        [[nodiscard]] static QString computeInitials(const QString& name);
        [[nodiscard]] static QString computeColorForKey(const QString& key);
        [[nodiscard]] static QString computeAuthorColor(const QString& name, const QString& email);
    };
} // namespace gf::desktop
