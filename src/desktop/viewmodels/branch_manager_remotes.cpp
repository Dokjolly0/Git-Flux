#include "desktop/viewmodels/branch_manager_internal.hpp"

#include "core/modules/git/bl/git_remote_merge_service.hpp"

#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <expected>
#include <optional>
#include <string>

namespace gf::desktop
{
    namespace
    {
        enum class ForcePushReason
        {
            None,
            NonFastForward,
            FetchFirst,
            StaleLease,
            TagAlreadyExists
        };

        [[nodiscard]] ForcePushReason classifyForcePushReason(const git::ports::GitOpsError& error,
                                                              const bool alreadyForceWithLease,
                                                              const bool alreadyForceUnconditional)
        {
            if (alreadyForceUnconditional || error.kind != git::ports::GitOpsError::Kind::RemoteRejected)
            {
                return ForcePushReason::None;
            }

            const QString msg = QString::fromStdString(error.message);
            // Server-side hooks / branch protection rules print "[remote rejected]"; force push cannot override them.
            if (msg.contains(QStringLiteral("[remote rejected]"), Qt::CaseInsensitive))
            {
                return ForcePushReason::None;
            }
            if (msg.contains(QStringLiteral("stale info"), Qt::CaseInsensitive))
            {
                return ForcePushReason::StaleLease;
            }
            if (msg.contains(QStringLiteral("already exists"), Qt::CaseInsensitive))
            {
                return ForcePushReason::TagAlreadyExists;
            }
            if (msg.contains(QStringLiteral("fetch first"), Qt::CaseInsensitive))
            {
                return ForcePushReason::FetchFirst;
            }
            if (!alreadyForceWithLease &&
                msg.contains(QStringLiteral("non-fast-forward"), Qt::CaseInsensitive))
            {
                return ForcePushReason::NonFastForward;
            }
            return ForcePushReason::None;
        }

        [[nodiscard]] QString formatForcePushReasonSummary(const ForcePushReason reason,
                                                           const QString& remoteName,
                                                           const QString& branchName)
        {
            const QString target = branchName.isEmpty()
                                       ? remoteName
                                       : QStringLiteral("%1/%2").arg(remoteName, branchName);
            switch (reason)
            {
            case ForcePushReason::NonFastForward:
                return QStringLiteral(
                    "Il push su '%1' è stato rifiutato perché la cronologia locale diverge da quella remota "
                    "(ad esempio dopo un amend, rebase o reset).").arg(target);
            case ForcePushReason::FetchFirst:
                return QStringLiteral(
                    "Il push su '%1' è stato rifiutato perché il repository remoto contiene commit che non "
                    "sono ancora presenti in locale.").arg(target);
            case ForcePushReason::StaleLease:
                return QStringLiteral(
                    "Il push con --force-with-lease su '%1' è stato rifiutato perché il branch remoto è "
                    "cambiato rispetto all'ultimo fetch.").arg(target);
            case ForcePushReason::TagAlreadyExists:
                return QStringLiteral(
                    "Il push su '%1' è stato rifiutato perché uno o più tag esistono già sul remote con un "
                    "riferimento diverso.").arg(target);
            case ForcePushReason::None:
                break;
            }
            return {};
        }

        [[nodiscard]] QString formatRemoteError(const std::string& rawMsg)
        {
            const QString msg = QString::fromStdString(rawMsg);
            if (msg.contains("could not read Username", Qt::CaseInsensitive) ||
                msg.contains("terminal prompts disabled", Qt::CaseInsensitive))
            {
                return QStringLiteral(
                    "Autenticazione HTTPS non riuscita: nessun token salvato per questo server. "
                    "Aggiungi un token al profilo del provider (finestra Clona repository, sezione del provider) "
                    "oppure passa all'URL SSH del repository (es. git remote set-url origin git@github.com:...). "
                    "Dettagli: %1").arg(msg.trimmed());
            }
            if (msg.contains("Invalid username or token", Qt::CaseInsensitive) ||
                msg.contains("Invalid username or password", Qt::CaseInsensitive) ||
                msg.contains("Authentication failed", Qt::CaseInsensitive) ||
                msg.contains("returned error: 403", Qt::CaseInsensitive))
            {
                return QStringLiteral(
                    "Autenticazione HTTPS rifiutata dal server: il token salvato non è valido, è scaduto "
                    "o non ha i permessi necessari (per il push serve l'accesso in scrittura ai contenuti del "
                    "repository). Genera un nuovo token e aggiornalo nel profilo del provider. Dettagli: %1")
                    .arg(msg.trimmed());
            }
            if (msg.contains("Permission denied (publickey)", Qt::CaseInsensitive))
            {
                return QStringLiteral(
                    "Autenticazione SSH fallita. Verifica che la chiave SSH sia caricata nell'agente (ssh-add) "
                    "e configurata su GitHub/GitLab. Dettagli: %1").arg(msg.trimmed());
            }
            return msg;
        }
    } // namespace

    git::bo::HttpsCredentialLoader BranchManagerViewModel::httpsCredentialFor(const QString& remoteName,
                                                                           const bool forPush) const
    {
        if (!m_httpsCredentialResolver) return {};
        const auto name = remoteName.toStdString();
        const auto it = std::find_if(m_remotes.begin(), m_remotes.end(),
                                     [&](const git::bo::GitRemote& r) { return r.name == name; });
        if (it == m_remotes.end()) return {};
        const auto& url = (forPush && !it->pushUrl.empty()) ? it->pushUrl : it->fetchUrl;
        return m_httpsCredentialResolver(QString::fromStdString(url));
    }

    bool BranchManagerViewModel::fetchRemote(const QString& remoteName, const bool allRemotes)
    {
        if (m_repoPath.empty())
        {
            return false;
        }

        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        git::bo::RemoteOperationOptions opts{
            .remoteName = remoteName.toStdString(),
            .prune = true,
            .allRemotes = allRemotes
        };
        opts.httpsCredential = httpsCredentialFor(allRemotes ? QStringLiteral("origin") : remoteName, false);

        const int operationId = runOperation(
            allRemotes ? QStringLiteral("Fetch da tutti i remote...") : QStringLiteral("Fetch da %1...").arg(remoteName),
            [&service, repoPath, opts]() { return service.fetchRemote(repoPath, opts); },
            [this, remoteName, allRemotes](int id, bool sameRepo, auto res)
            {
                endRemoteOperation(id);
                if (!res)
                {
                    completeOperation(id, false, formatRemoteError(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    refresh();
                }
                completeOperation(id, true, allRemotes
                                                ? QStringLiteral("Fetch da tutti i remote completato")
                                                : QStringLiteral("Fetch da %1 completato").arg(remoteName));
            });
        beginRemoteOperation(operationId, QStringLiteral("fetch"));
        return true;
    }

    bool BranchManagerViewModel::pullRemote(const QString& remoteName, const QString& strategy)
    {
        if (m_repoPath.empty())
        {
            return false;
        }

        const QString stratLabel = (strategy == "rebase")
                                       ? QStringLiteral(" con rebase")
                                       : ((strategy == "ff-only") ? QStringLiteral(" (solo fast-forward)") : QString());
        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        git::bo::RemoteOperationOptions opts{
            .remoteName = remoteName.toStdString(),
            .branchName = m_currentBranch.isEmpty() ? std::nullopt : std::make_optional(m_currentBranch.toStdString()),
            .rebase = (strategy == "rebase"),
            .fastForwardOnly = (strategy == "ff-only")
        };
        opts.httpsCredential = httpsCredentialFor(remoteName, false);

        const int operationId = runOperation(
            QStringLiteral("Pull da %1%2 in corso...").arg(remoteName, stratLabel),
            [&service, repoPath, opts]() { return service.pullRemote(repoPath, opts); },
            [this, remoteName, stratLabel](int id, bool sameRepo, auto res)
            {
                endRemoteOperation(id);
                if (!res)
                {
                    completeOperation(id, false, formatRemoteError(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_followHeadPending = true;
                    refresh();
                }
                completeOperation(id, true,
                                  QStringLiteral("Pull da %1 completato con successo%2").arg(remoteName, stratLabel));
            });
        beginRemoteOperation(operationId, QStringLiteral("pull"));
        return true;
    }

    bool BranchManagerViewModel::pushRemote(const QString& remoteName, const bool setUpstream, const bool force,
                                            const bool tags, const bool forceUnconditional)
    {
        if (m_repoPath.empty())
        {
            return false;
        }

        const QString optsDesc = forceUnconditional
                                     ? (tags ? QStringLiteral(" (force, con tag)") : QStringLiteral(" (force)"))
                                     : (force
                                            ? (tags ? QStringLiteral(" (force-with-lease, con tag)")
                                                    : QStringLiteral(" (force-with-lease)"))
                                            : (tags ? QStringLiteral(" (con tag)")
                                                    : (setUpstream ? QStringLiteral(" (set-upstream)") : QString())));
        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        const QString branchName = m_currentBranch;
        git::bo::RemoteOperationOptions opts{
            .remoteName = remoteName.toStdString(),
            .branchName = branchName.isEmpty() ? std::nullopt : std::make_optional(branchName.toStdString()),
            .setUpstream = setUpstream,
            .force = force,
            .forceUnconditional = forceUnconditional,
            .tags = tags
        };
        opts.httpsCredential = httpsCredentialFor(remoteName, true);

        struct PushAttempt
        {
            std::expected<git::bo::RemoteOperationResult, git::ports::GitOpsError> result;
            bool usedSetUpstream = false;
        };

        const int operationId = runOperation(
            QStringLiteral("Push verso %1%2 in corso...").arg(remoteName, optsDesc),
            [&service, repoPath, options = opts]() -> PushAttempt
            {
                auto optsCopy = options;
                auto res = service.pushRemote(repoPath, optsCopy);
                if (!res && !optsCopy.setUpstream &&
                    (res.error().message.find("no upstream branch") != std::string::npos ||
                     res.error().message.find("set-upstream") != std::string::npos))
                {
                    optsCopy.setUpstream = true;
                    res = service.pushRemote(repoPath, optsCopy);
                }
                return PushAttempt{std::move(res), optsCopy.setUpstream};
            },
            [this, remoteName, branchName, optsDesc, force, forceUnconditional, tags](int id, bool sameRepo,
                                                                                      PushAttempt attempt)
            {
                endRemoteOperation(id);
                if (!attempt.result)
                {
                    const auto reason = classifyForcePushReason(attempt.result.error(), force, forceUnconditional);
                    if (sameRepo && reason != ForcePushReason::None)
                    {
                        const bool needsUnconditional = (reason != ForcePushReason::NonFastForward);
                        const QString summary = formatForcePushReasonSummary(reason, remoteName, branchName);
                        const QString details = QString::fromStdString(attempt.result.error().message).trimmed();
                        setStatusMessage(QStringLiteral("Push rifiutato da %1: richiesto force push").arg(remoteName));
                        emit operationFinished(id, false, summary);
                        emit forcePushConfirmationRequested(remoteName, branchName, attempt.usedSetUpstream, tags,
                                                            needsUnconditional, summary, details);
                        return;
                    }
                    completeOperation(id, false, formatRemoteError(attempt.result.error().message));
                    return;
                }
                if (sameRepo)
                {
                    refresh();
                }
                completeOperation(id, true,
                                  QStringLiteral("Push verso %1 completato con successo%2").arg(remoteName, optsDesc));
            });
        beginRemoteOperation(operationId, QStringLiteral("push"));
        return true;
    }

    bool BranchManagerViewModel::setRemoteUrl(const QString& remoteName, const QString& newUrl)
    {
        if (m_repoPath.empty())
        {
            return false;
        }

        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        runOperation(
            QStringLiteral("Aggiornamento dell'URL del remote %1...").arg(remoteName),
            [&service, repoPath, remote = remoteName.toStdString(), url = newUrl.toStdString()]()
            {
                return service.setRemoteUrl(repoPath, remote, url);
            },
            [this, remoteName, newUrl](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, QString::fromStdString(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_remoteUrl = newUrl;
                    emit remoteUrlChanged();
                }
                completeOperation(id, true,
                                  QStringLiteral("URL del remote %1 aggiornato con successo").arg(remoteName),
                                  QStringLiteral("URL del remote %1 aggiornato").arg(remoteName));
            });
        return true;
    }

    bool BranchManagerViewModel::convertRemoteToSsh(const QString& remoteName)
    {
        if (m_remoteUrl.isEmpty())
        {
            emit operationCompleted(false, QStringLiteral("Nessun URL remoto configurato"));
            return false;
        }

        const QString url = m_remoteUrl.trimmed();
        if (url.startsWith("https://", Qt::CaseInsensitive) || url.startsWith("http://", Qt::CaseInsensitive))
        {
            const int slashSlash = url.indexOf("://");
            const QString withoutScheme = url.mid(slashSlash + 3);
            const int slashHost = withoutScheme.indexOf('/');
            if (slashHost != -1)
            {
                const QString host = withoutScheme.left(slashHost);
                QString path = withoutScheme.mid(slashHost + 1);
                if (!path.endsWith(".git", Qt::CaseInsensitive))
                {
                    path += ".git";
                }
                const QString sshUrl = QStringLiteral("git@%1:%2").arg(host, path);
                return setRemoteUrl(remoteName, sshUrl);
            }
        }

        emit operationCompleted(
            false, QStringLiteral("L'URL remoto non è in formato HTTP/HTTPS valido da convertire: %1").arg(url));
        return false;
    }

    QString BranchManagerViewModel::buildPullRequestUrl(const QString& sourceBranch,
                                                        const QString& targetBranch,
                                                        const QString& title,
                                                        const QString& body) const
    {
        if (m_remoteUrl.isEmpty() || sourceBranch.isEmpty() || targetBranch.isEmpty())
        {
            return {};
        }

        const QString cleanSource = detail::localBranchName(sourceBranch);
        const QString cleanTarget = detail::localBranchName(targetBranch);

        const QString rawUrl = m_remoteUrl.trimmed();
        QString host;
        QString repoPath;

        if (rawUrl.startsWith(QLatin1String("git@")))
        {
            if (const int colon = rawUrl.indexOf(':'); colon != -1)
            {
                host = rawUrl.mid(4, colon - 4);
                repoPath = rawUrl.mid(colon + 1);
            }
        }
        else
        {
            const QUrl parsed(rawUrl);
            host = parsed.host();
            repoPath = parsed.path();
            if (repoPath.startsWith('/'))
            {
                repoPath = repoPath.mid(1);
            }
        }

        if (repoPath.endsWith(QLatin1String(".git"), Qt::CaseInsensitive))
        {
            repoPath.chop(4);
        }

        if (host.isEmpty() || repoPath.isEmpty())
        {
            return {};
        }

        if (host.contains(QLatin1String("github.com"), Qt::CaseInsensitive))
        {
            QUrl url(QStringLiteral("https://%1/%2/compare/%3...%4").arg(host, repoPath, cleanTarget, cleanSource));
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("expand"), QStringLiteral("1"));
            if (!title.isEmpty()) query.addQueryItem(QStringLiteral("title"), title);
            if (!body.isEmpty()) query.addQueryItem(QStringLiteral("body"), body);
            url.setQuery(query);
            return url.toString();
        }
        if (host.contains(QLatin1String("gitlab.com"), Qt::CaseInsensitive))
        {
            QUrl url(QStringLiteral("https://%1/%2/-/merge_requests/new").arg(host, repoPath));
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("merge_request[source_branch]"), cleanSource);
            query.addQueryItem(QStringLiteral("merge_request[target_branch]"), cleanTarget);
            if (!title.isEmpty()) query.addQueryItem(QStringLiteral("merge_request[title]"), title);
            if (!body.isEmpty()) query.addQueryItem(QStringLiteral("merge_request[description]"), body);
            url.setQuery(query);
            return url.toString();
        }
        if (host.contains(QLatin1String("bitbucket.org"), Qt::CaseInsensitive))
        {
            QUrl url(QStringLiteral("https://%1/%2/pull-requests/new").arg(host, repoPath));
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("source"), cleanSource);
            query.addQueryItem(QStringLiteral("dest"), cleanTarget);
            url.setQuery(query);
            return url.toString();
        }

        return QStringLiteral("https://%1/%2/compare/%3...%4").arg(host, repoPath, cleanTarget, cleanSource);
    }
} // namespace gf::desktop
