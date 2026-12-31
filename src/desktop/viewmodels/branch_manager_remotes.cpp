#include "desktop/viewmodels/branch_manager_internal.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/services/qt_path.hpp"

#include "core/modules/git/bl/git_remote_merge_service.hpp"

#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <expected>
#include <optional>
#include <string>
#include <QCoreApplication>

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
                return QCoreApplication::translate("BranchManagerViewModel", "The push to '%1' was rejected because the local history diverges from the remote one (for example after an amend, rebase or reset).").arg(target);
            case ForcePushReason::FetchFirst:
                return QCoreApplication::translate("BranchManagerViewModel", "The push to '%1' was rejected because the remote repository contains commits that are not yet present locally.").arg(target);
            case ForcePushReason::StaleLease:
                return QCoreApplication::translate("BranchManagerViewModel", "The push with --force-with-lease to '%1' was rejected because the remote branch changed since the last fetch.").arg(target);
            case ForcePushReason::TagAlreadyExists:
                return QCoreApplication::translate("BranchManagerViewModel", "The push to '%1' was rejected because one or more tags already exist on the remote with a different reference.").arg(target);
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
                return QCoreApplication::translate("BranchManagerViewModel", "HTTPS authentication failed: no token saved for this server. Add a token to the provider profile (Clone repository window, provider section) or switch to the repository's SSH URL (e.g. git remote set-url origin git@github.com:...). Details: %1").arg(msg.trimmed());
            }
            if (msg.contains("Invalid username or token", Qt::CaseInsensitive) ||
                msg.contains("Invalid username or password", Qt::CaseInsensitive) ||
                msg.contains("Authentication failed", Qt::CaseInsensitive) ||
                msg.contains("returned error: 403", Qt::CaseInsensitive))
            {
                return QCoreApplication::translate("BranchManagerViewModel", "HTTPS authentication rejected by the server: the saved token is invalid, expired or lacks the required permissions (pushing requires write access to the repository contents). Generate a new token and update it in the provider profile. Details: %1")
                    .arg(msg.trimmed());
            }
            if (msg.contains("Permission denied (publickey)", Qt::CaseInsensitive))
            {
                return QCoreApplication::translate("BranchManagerViewModel", "SSH authentication failed. Check that the SSH key is loaded in the agent (ssh-add) and configured on GitHub/GitLab. Details: %1").arg(msg.trimmed());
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

    void BranchManagerViewModel::refreshAvatarSource()
    {
        QString url;
        if (!m_remotes.empty())
        {
            const auto name = resolveRemoteName(QString(), QString()).toStdString();
            const auto it = std::ranges::find_if(m_remotes, [&](const git::bo::GitRemote& r) { return r.name == name; });
            const auto& remote = it != m_remotes.end() ? *it : m_remotes.front();
            url = QString::fromStdString(remote.fetchUrl.empty() ? remote.pushUrl : remote.fetchUrl);
        }
        if (url == m_avatarRemoteUrl && !url.isEmpty())
        {
            return;
        }
        m_avatarRemoteUrl = url;
        if (url.isEmpty())
        {
            m_commitHistoryModel.setAvatarSource({});
            return;
        }
        m_commitHistoryModel.setAvatarSource(m_avatarSourceResolver ? m_avatarSourceResolver(url)
                                                                    : services::avatarSourceForRemote(url, nullptr));
    }

    QString BranchManagerViewModel::resolveRemoteName(const QString& requestedRemote, const QString& branchName) const
    {
        if (!requestedRemote.isEmpty())
        {
            return requestedRemote;
        }

        const QString target = branchName.isEmpty() ? m_currentBranch : branchName;
        if (!target.isEmpty())
        {
            const int rows = m_branchListModel.rowCount();
            for (int row = 0; row < rows; ++row)
            {
                const QModelIndex idx = m_branchListModel.index(row, 0);
                if (m_branchListModel.data(idx, BranchListModel::IsRemoteRole).toBool())
                {
                    continue;
                }
                const QString shortName = m_branchListModel.data(idx, BranchListModel::ShortNameRole).toString();
                const QString fullName = m_branchListModel.data(idx, BranchListModel::NameRole).toString();
                if (shortName != target && fullName != target)
                {
                    continue;
                }
                const QString upstream = m_branchListModel.data(idx, BranchListModel::UpstreamRole).toString();
                const int slash = upstream.indexOf(QLatin1Char('/'));
                if (slash > 0)
                {
                    const QString candidate = upstream.left(slash);
                    const std::string candidateStd = candidate.toStdString();
                    const bool knownRemote = std::ranges::any_of(
                        m_remotes, [&](const git::bo::GitRemote& r) { return r.name == candidateStd; });
                    if (knownRemote || m_remotes.empty())
                    {
                        return candidate;
                    }
                }
                break;
            }
        }

        const bool hasOrigin = std::ranges::any_of(
            m_remotes, [](const git::bo::GitRemote& r) { return r.name == "origin"; });
        if (hasOrigin)
        {
            return QStringLiteral("origin");
        }
        if (!m_remotes.empty() && !m_remotes.front().name.empty())
        {
            return QString::fromStdString(m_remotes.front().name);
        }
        return QStringLiteral("origin");
    }

    bool BranchManagerViewModel::fetchRemote(const QString& requestedRemote, const bool allRemotes)
    {
        // No name (or --all): the current branch's upstream remote, else "origin", else the first remote
        const QString remoteName = resolveRemoteName(allRemotes ? QString() : requestedRemote, QString());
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
        opts.httpsCredential = httpsCredentialFor(remoteName, false);

        const int operationId = runOperation(
            allRemotes ? QCoreApplication::translate("BranchManagerViewModel", "Fetching from all remotes...") : QCoreApplication::translate("BranchManagerViewModel", "Fetching from %1...").arg(remoteName),
            [&service, repoPath, opts]() { return service.fetchRemote(repoPath, opts); },
            [this, repoPath, remoteName, allRemotes](int id, bool sameRepo, auto res)
            {
                endRemoteOperation(id);
                if (!res)
                {
                    completeOperation(id, false, formatRemoteError(res.error().message));
                    return;
                }
                emit remoteSynced(pathToQString(repoPath));
                if (sameRepo)
                {
                    refresh();
                }
                completeOperation(id, true, allRemotes
                                                ? QCoreApplication::translate("BranchManagerViewModel", "Fetch from all remotes completed")
                                                : QCoreApplication::translate("BranchManagerViewModel", "Fetch from %1 completed").arg(remoteName));
            });
        beginRemoteOperation(operationId, QStringLiteral("fetch"));
        return true;
    }

    bool BranchManagerViewModel::pullRemote(const QString& requestedRemote, const QString& strategy,
                                            const QString& branchName)
    {
        const QString& remoteName = requestedRemote; // resolved per target branch by resolveRemoteName below
        if (m_repoPath.empty())
        {
            return false;
        }

        const QString targetBranch = branchName.isEmpty() ? m_currentBranch : branchName;
        const QString resolvedRemote = resolveRemoteName(remoteName, targetBranch);
        const bool isNonCurrentBranch = !targetBranch.isEmpty() && targetBranch != m_currentBranch;

        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;

        if (isNonCurrentBranch)
        {
            // Updating a non-checked-out local branch must NOT run `git pull` (which merges into HEAD);
            // `git fetch <remote> <branch>:<branch>` fast-forwards the local ref safely and updates
            // the remote-tracking ref in one round-trip without touching HEAD or the working tree.
            git::bo::RemoteOperationOptions opts{
                .remoteName = resolvedRemote.toStdString(),
                .branchName = (targetBranch + QLatin1Char(':') + targetBranch).toStdString(),
                .prune = false
            };
            opts.httpsCredential = httpsCredentialFor(resolvedRemote, false);

            const int operationId = runOperation(
                QCoreApplication::translate("BranchManagerViewModel", "Pulling '%1' from %2...")
                    .arg(targetBranch, resolvedRemote),
                [&service, repoPath, opts]() { return service.fetchRemote(repoPath, opts); },
                [this, repoPath, targetBranch, resolvedRemote](int id, bool sameRepo, auto res)
                {
                    endRemoteOperation(id);
                    if (!res)
                    {
                        completeOperation(id, false, formatRemoteError(res.error().message));
                        return;
                    }
                    emit remoteSynced(pathToQString(repoPath));
                    if (sameRepo)
                    {
                        refresh();
                    }
                    completeOperation(id, true,
                                      QCoreApplication::translate("BranchManagerViewModel",
                                                                  "Pull of '%1' from %2 completed successfully")
                                          .arg(targetBranch, resolvedRemote));
                });
            beginRemoteOperation(operationId, QStringLiteral("pull"));
            return true;
        }

        const QString stratLabel = (strategy == "rebase")
                                       ? QCoreApplication::translate("BranchManagerViewModel", " with rebase")
                                       : ((strategy == "ff-only") ? QCoreApplication::translate("BranchManagerViewModel", " (fast-forward only)") : QString());
        git::bo::RemoteOperationOptions opts{
            .remoteName = resolvedRemote.toStdString(),
            .branchName = targetBranch.isEmpty() ? std::nullopt : std::make_optional(targetBranch.toStdString()),
            .rebase = (strategy == "rebase"),
            .fastForwardOnly = (strategy == "ff-only")
        };
        opts.httpsCredential = httpsCredentialFor(resolvedRemote, false);

        const int operationId = runOperation(
            QCoreApplication::translate("BranchManagerViewModel", "Pulling from %1%2...").arg(resolvedRemote, stratLabel),
            [&service, repoPath, opts]() { return service.pullRemote(repoPath, opts); },
            [this, repoPath, resolvedRemote, stratLabel](int id, bool sameRepo, auto res)
            {
                endRemoteOperation(id);
                if (!res)
                {
                    completeOperation(id, false, formatRemoteError(res.error().message));
                    return;
                }
                emit remoteSynced(pathToQString(repoPath));
                if (sameRepo)
                {
                    m_followHeadPending = true;
                    refresh();
                }
                completeOperation(id, true,
                                  QCoreApplication::translate("BranchManagerViewModel", "Pull from %1 completed successfully%2").arg(resolvedRemote, stratLabel));
            });
        beginRemoteOperation(operationId, QStringLiteral("pull"));
        return true;
    }

    bool BranchManagerViewModel::pushRemote(const QString& requestedRemote, const bool setUpstream, const bool force,
                                            const bool tags, const bool forceUnconditional,
                                            const QString& branchName)
    {
        const QString& remoteName = requestedRemote; // resolved per target branch by resolveRemoteName below
        if (m_repoPath.empty())
        {
            return false;
        }

        const QString optsDesc = forceUnconditional
                                     ? (tags ? QCoreApplication::translate("BranchManagerViewModel", " (force, with tags)") : QStringLiteral(" (force)"))
                                     : (force
                                            ? (tags ? QCoreApplication::translate("BranchManagerViewModel", " (force-with-lease, with tags)")
                                                    : QStringLiteral(" (force-with-lease)"))
                                            : (tags ? QCoreApplication::translate("BranchManagerViewModel", " (with tags)")
                                                    : (setUpstream ? QStringLiteral(" (set-upstream)") : QString())));
        auto& service = m_remoteMergeService;
        const auto repoPath = m_repoPath;
        const bool hasExplicitBranch = !branchName.isEmpty();
        const QString targetBranch = hasExplicitBranch ? branchName : m_currentBranch;
        const QString resolvedRemote = resolveRemoteName(remoteName, targetBranch);
        git::bo::RemoteOperationOptions opts{
            .remoteName = resolvedRemote.toStdString(),
            .branchName = targetBranch.isEmpty() ? std::nullopt : std::make_optional(targetBranch.toStdString()),
            .setUpstream = setUpstream,
            .force = force,
            .forceUnconditional = forceUnconditional,
            .tags = tags
        };
        opts.httpsCredential = httpsCredentialFor(resolvedRemote, true);

        struct PushAttempt
        {
            std::expected<git::bo::RemoteOperationResult, git::ports::GitOpsError> result;
            bool usedSetUpstream = false;
        };

        const QString startMessage = hasExplicitBranch
            ? QCoreApplication::translate("BranchManagerViewModel", "Pushing '%1' to %2%3...")
                  .arg(targetBranch, resolvedRemote, optsDesc)
            : QCoreApplication::translate("BranchManagerViewModel", "Pushing to %1%2...")
                  .arg(resolvedRemote, optsDesc);

        const int operationId = runOperation(
            startMessage,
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
            [this, resolvedRemote, targetBranch, hasExplicitBranch, optsDesc, force, forceUnconditional, tags](
                int id, bool sameRepo, PushAttempt attempt)
            {
                endRemoteOperation(id);
                if (!attempt.result)
                {
                    const auto reason = classifyForcePushReason(attempt.result.error(), force, forceUnconditional);
                    if (sameRepo && reason != ForcePushReason::None)
                    {
                        const bool needsUnconditional = (reason != ForcePushReason::NonFastForward);
                        const QString summary = formatForcePushReasonSummary(reason, resolvedRemote, targetBranch);
                        const QString details = QString::fromStdString(attempt.result.error().message).trimmed();
                        setStatusMessage(QCoreApplication::translate("BranchManagerViewModel", "Push rejected by %1: force push required").arg(resolvedRemote));
                        emit operationFinished(id, false, summary);
                        emit forcePushConfirmationRequested(resolvedRemote, targetBranch, attempt.usedSetUpstream, tags,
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
                const QString okMessage = hasExplicitBranch
                    ? QCoreApplication::translate("BranchManagerViewModel",
                                                  "Push of '%1' to %2 completed successfully%3")
                          .arg(targetBranch, resolvedRemote, optsDesc)
                    : QCoreApplication::translate("BranchManagerViewModel",
                                                  "Push to %1 completed successfully%2")
                          .arg(resolvedRemote, optsDesc);
                completeOperation(id, true, okMessage);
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
            QCoreApplication::translate("BranchManagerViewModel", "Updating the URL of remote %1...").arg(remoteName),
            [&service, repoPath, remote = remoteName.toStdString(), url = newUrl.toStdString()]()
            {
                return service.setRemoteUrl(repoPath, remote, url);
            },
            [this, remoteName, newUrl](int id, bool sameRepo, auto res)
            {
                if (!res)
                {
                    completeOperation(id, false, translateCoreMessage(res.error().message));
                    return;
                }
                if (sameRepo)
                {
                    m_remoteUrl = newUrl;
                    emit remoteUrlChanged();
                }
                completeOperation(id, true,
                                  QCoreApplication::translate("BranchManagerViewModel", "URL of remote %1 updated successfully").arg(remoteName),
                                  QCoreApplication::translate("BranchManagerViewModel", "URL of remote %1 updated").arg(remoteName));
            });
        return true;
    }

    bool BranchManagerViewModel::convertRemoteToSsh(const QString& remoteName)
    {
        const QString resolvedRemote = resolveRemoteName(remoteName, QString());
        QString url = m_remoteUrl.trimmed();
        if (const auto it = std::ranges::find_if(m_remotes, [&](const git::bo::GitRemote& r)
            {
                return r.name == resolvedRemote.toStdString();
            }); it != m_remotes.end() && !it->fetchUrl.empty())
        {
            url = QString::fromStdString(it->fetchUrl).trimmed();
        }
        if (url.isEmpty())
        {
            emit operationCompleted(false, QCoreApplication::translate("BranchManagerViewModel", "No remote URL configured"));
            return false;
        }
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
                return setRemoteUrl(resolvedRemote, sshUrl);
            }
        }

        emit operationCompleted(
            false, QCoreApplication::translate("BranchManagerViewModel", "The remote URL is not a valid HTTP/HTTPS URL to convert: %1").arg(url));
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
