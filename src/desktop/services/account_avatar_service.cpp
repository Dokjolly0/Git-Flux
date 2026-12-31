#include "desktop/services/account_avatar_service.hpp"

#include "desktop/services/author_avatar_helper.hpp"

#include <QNetworkReply>
#include <QPointer>
#include <QProcess>

namespace gf::desktop::services
{
    namespace
    {
        QString accountKey(const RemoteAvatarSource& account)
        {
            return QStringLiteral("%1|%2|%3|%4").arg(account.host, account.apiBase,
                                                     QString::number(account.tokenStamp),
                                                     account.requestToken ? QStringLiteral("t") : QString());
        }
    } // namespace

    AccountAvatarService::AccountAvatarService(QNetworkAccessManager* nam, std::filesystem::path gitExecutable,
                                               QObject* parent)
        : QObject(parent), m_nam(nam), m_gitExecutable(std::move(gitExecutable))
    {
    }

    void AccountAvatarService::setEnabled(const bool enabled)
    {
        if (enabled == m_enabled) return;
        m_enabled = enabled;
        m_accountsKey.clear();
        refresh();
    }

    void AccountAvatarService::setAccounts(std::vector<RemoteAvatarSource> accounts)
    {
        m_accounts = std::move(accounts);
        refresh();
    }

    void AccountAvatarService::refresh()
    {
        if (!m_enabled || !m_nam || qEnvironmentVariable("QT_QPA_PLATFORM") == QLatin1String("offscreen"))
        {
            return;
        }
        QStringList key;
        for (const auto& account : m_accounts)
        {
            if (account.provider != AvatarProvider::None && account.requestToken) key.append(accountKey(account));
        }
        if (key.isEmpty() || key == m_accountsKey)
        {
            return;
        }
        m_accountsKey = key;
        const std::uint64_t generation = ++m_generation;

        // The global Git identity: the address the user's commits carry in repositories without their own
        auto* git = new QProcess(this);
        connect(git, &QProcess::finished, this, [this, git, generation]()
        {
            git->deleteLater();
            if (generation != m_generation) return;
            m_identityEmails.clear();
            const auto lines = QString::fromUtf8(git->readAllStandardOutput()).split(QLatin1Char('\n'));
            for (const QString& line : lines)
            {
                const QString email = line.trimmed().toLower();
                if (email.contains(QLatin1Char('@')) && !m_identityEmails.contains(email)) m_identityEmails.append(email);
            }
            lookUpAccounts();
        });
        connect(git, &QProcess::errorOccurred, this, [this, git, generation](const QProcess::ProcessError error)
        {
            if (error != QProcess::FailedToStart) return; // finished() follows the other errors
            git->deleteLater();
            if (generation == m_generation) lookUpAccounts();
        });
        git->start(QString::fromStdString(m_gitExecutable.string()),
                   {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("--get-all"),
                    QStringLiteral("user.email")});
    }

    void AccountAvatarService::lookUpAccounts()
    {
        for (const auto& account : m_accounts)
        {
            if (account.provider == AvatarProvider::None || !account.requestToken) continue;
            QPointer<AccountAvatarService> self(this);
            const std::uint64_t generation = m_generation;
            RemoteAvatarSource target = account;
            account.requestToken([self, generation, target](const QString& token) mutable
            {
                if (!self || generation != self->m_generation || token.isEmpty()) return;
                target.token = token;
                self->lookUpAccount(target);
            });
        }
    }

    void AccountAvatarService::lookUpAccount(const RemoteAvatarSource& account)
    {
        const auto request = accountLookupRequest(account);
        if (!request) return;
        QNetworkReply* reply = m_nam->get(*request);
        const std::uint64_t generation = m_generation;
        connect(reply, &QNetworkReply::finished, this, [this, reply, generation, account]()
        {
            reply->deleteLater();
            if (generation != m_generation) return;
            if (reply->error() != QNetworkReply::NoError)
            {
                qCDebug(lcAvatars).noquote()
                    << "account avatar failed:" << account.host << "HTTP"
                    << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() << reply->errorString();
                return;
            }
            const AccountAvatar found = accountAvatarFromReply(account.provider, reply->readAll());
            qCDebug(lcAvatars).noquote() << "account avatar:" << account.host << found.avatarUrl
                                         << "for" << (found.emails + m_identityEmails).join(QStringLiteral(", "));
            if (found.avatarUrl.isEmpty()) return;
            QStringList emails = found.emails;
            for (const QString& email : m_identityEmails)
            {
                if (!emails.contains(email)) emails.append(email);
            }
            for (const QString& email : emails)
            {
                AuthorAvatarHelper::cacheAvatarForHost(account.host, email, found.avatarUrl);
            }
            if (!emails.isEmpty()) emit avatarsChanged();
        });
    }
} // namespace gf::desktop::services
