#include "desktop/viewmodels/git_profiles_internal.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <optional>
#include <string>
#include <QCoreApplication>

namespace gf::desktop::viewmodels
{
    namespace
    {
        QVariantMap makeStep(const QString& title, const QString& detail,
                             const QString& command = {}, const QString& url = {}, const QString& urlLabel = {},
                             const QString& action = {}, const QString& actionLabel = {})
        {
            QVariantMap step;
            step[QStringLiteral("title")] = title;
            step[QStringLiteral("detail")] = detail;
            step[QStringLiteral("command")] = command;
            step[QStringLiteral("url")] = url;
            step[QStringLiteral("urlLabel")] = urlLabel;
            step[QStringLiteral("action")] = action;
            step[QStringLiteral("actionLabel")] = actionLabel;
            return step;
        }

        // Web base of a self-hosted server: its API URL without "/api/v1", else https://<host>.
        QString webBaseUrl(const core::git::bo::GitProviderProfile* p, const QString& host)
        {
            if (p && !p->customApiUrl.empty())
            {
                QString base = QString::fromStdString(p->customApiUrl);
                if (const auto api = base.indexOf(QStringLiteral("/api/v")); api >= 0) base.truncate(api);
                while (base.endsWith(QLatin1Char('/'))) base.chop(1);
                return base;
            }
            return QStringLiteral("https://") + host;
        }

        QString sshKeysUrl(const core::git::bo::GitProviderProfile* p, const QString& host)
        {
            using T = core::git::bo::GitProviderType;
            if (p && p->providerType == T::GitHub) return QStringLiteral("https://github.com/settings/keys");
            if (p && p->providerType == T::GitLab) return QStringLiteral("https://gitlab.com/-/user_settings/ssh_keys");
            if (p && p->providerType == T::Bitbucket)
                return QStringLiteral("https://bitbucket.org/account/settings/ssh-keys/");
            return webBaseUrl(p, host) + QStringLiteral("/user/settings/keys"); // Gitea / Forgejo
        }

        QString tokenUrl(const core::git::bo::GitProviderProfile* p, const QString& host)
        {
            using T = core::git::bo::GitProviderType;
            if (p && p->providerType == T::GitHub) return QStringLiteral("https://github.com/settings/tokens");
            if (p && p->providerType == T::GitLab)
                return QStringLiteral("https://gitlab.com/-/user_settings/personal_access_tokens");
            if (p && p->providerType == T::Bitbucket)
                return QStringLiteral("https://id.atlassian.com/manage-profile/security/api-tokens");
            return webBaseUrl(p, host) + QStringLiteral("/user/settings/applications");
        }

        QString hostKeyFingerprintsUrl(const core::git::bo::GitProviderProfile* p)
        {
            using T = core::git::bo::GitProviderType;
            if (p && p->providerType == T::GitHub)
                return QStringLiteral(
                    "https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/githubs-ssh-key-fingerprints");
            if (p && p->providerType == T::GitLab)
                return QStringLiteral("https://docs.gitlab.com/user/gitlab_com/#ssh-host-keys-fingerprints");
            return {};
        }

        [[nodiscard]] QVariantMap makeRecheckStep(const QString& cmd = QString(), const QString& subtitle = QString())
        {
            return makeStep(QCoreApplication::translate("GitProfilesViewModel", "Check again"), subtitle, cmd, {}, {},
                            QStringLiteral("recheckSsh"), QCoreApplication::translate("GitProfilesViewModel", "Check again"));
        }

        [[nodiscard]] QVariantMap makeUseHttpsStep(const QString& subtitle = QString())
        {
            return makeStep(QCoreApplication::translate("GitProfilesViewModel", "Or use HTTPS"), subtitle, {}, {}, {},
                            QStringLiteral("useHttps"), QCoreApplication::translate("GitProfilesViewModel", "Use HTTPS"));
        }

        [[nodiscard]] QVariantMap makeOpenTokenStep(const QString& title)
        {
            return makeStep(title, QString(), {}, {}, {},
                            QStringLiteral("openTokenConfig"), QCoreApplication::translate("GitProfilesViewModel", "Enter token"));
        }

        struct TroubleshootingGuideSpec
        {
            QString title;
            QString summary;
            QVariantList steps;
        };

        [[nodiscard]] TroubleshootingGuideSpec buildSshKeyRejectedGuide(const core::git::bo::GitProviderProfile* p,
                                                                        const QString& providerName,
                                                                        const QString& serverHost,
                                                                        const QString& pubKey,
                                                                        const QString& testCommand)
        {
            TroubleshootingGuideSpec g;
            g.title = QCoreApplication::translate("GitProfilesViewModel", "The SSH key is not accepted by %1").arg(providerName);
            g.summary = QCoreApplication::translate("GitProfilesViewModel", "The server rejected this computer's SSH keys: the key is probably not registered on your account yet (for example only another PC's key is registered).");
            if (pubKey.isEmpty())
            {
                g.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Create an SSH key"),
                                    QCoreApplication::translate("GitProfilesViewModel", "There is no public key on this computer. Create a new one (press Enter to accept the proposed path)."),
                                    QStringLiteral("ssh-keygen -t ed25519 -C \"$(whoami)@$(hostname)\""));
                g.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Copy the public key"),
                                    QCoreApplication::translate("GitProfilesViewModel", "Then copy the newly created public key."),
                                    QStringLiteral("cat ~/.ssh/id_ed25519.pub"), {}, {},
                                    QStringLiteral("copyPublicKey"), QCoreApplication::translate("GitProfilesViewModel", "Copy public key"));
            }
            else
            {
                g.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Copy the public key"),
                                    QCoreApplication::translate("GitProfilesViewModel", "Key found: %1").arg(pubKey),
                                    QStringLiteral("cat %1").arg(pubKey), {}, {},
                                    QStringLiteral("copyPublicKey"), QCoreApplication::translate("GitProfilesViewModel", "Copy public key"));
            }
            g.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Add it to your %1 account").arg(providerName),
                                QCoreApplication::translate("GitProfilesViewModel", "Open the SSH key settings, choose \"Add key\" and paste the public key."),
                                {}, sshKeysUrl(p, serverHost), QCoreApplication::translate("GitProfilesViewModel", "Open SSH key settings"));
            g.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Check the connection"),
                                QCoreApplication::translate("GitProfilesViewModel", "You should receive a welcome message with your username."),
                                testCommand, {}, {}, QStringLiteral("recheckSsh"), QCoreApplication::translate("GitProfilesViewModel", "Check again"));
            g.steps << makeUseHttpsStep(QCoreApplication::translate("GitProfilesViewModel", "Works right away for public repositories; private ones need an access token."));
            return g;
        }

        [[nodiscard]] TroubleshootingGuideSpec buildSshHostKeyGuide(const core::git::bo::GitProviderProfile* p,
                                                                    const QString& serverHost,
                                                                    const QString& knownHostsEntry,
                                                                    const QString& testCommand,
                                                                    const bool keyChanged)
        {
            TroubleshootingGuideSpec spec;
            const auto fpUrl = hostKeyFingerprintsUrl(p);
            if (!keyChanged)
            {
                spec.title = QCoreApplication::translate("GitProfilesViewModel", "%1 is not among the known SSH hosts yet").arg(serverHost);
                spec.summary = QCoreApplication::translate("GitProfilesViewModel", "This is the first SSH connection to this server from this computer: ssh must store its fingerprint. Git Flux does not accept it on your behalf, for safety.");
                spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Connect once from the terminal"),
                                       QCoreApplication::translate("GitProfilesViewModel", "Check that the fingerprint shown matches the server's official one, then answer \"yes\"."),
                                       testCommand, fpUrl, fpUrl.isEmpty() ? QString() : QCoreApplication::translate("GitProfilesViewModel", "Official fingerprints"));
                spec.steps << makeRecheckStep();
                return spec;
            }

            spec.title = QCoreApplication::translate("GitProfilesViewModel", "The SSH fingerprint of %1 has changed").arg(serverHost);
            spec.summary = QCoreApplication::translate("GitProfilesViewModel", "The server key does not match the stored one. This can happen after reinstalling the server, but it can also indicate an attack: proceed only if you know why it changed.");
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Verify the new fingerprint"),
                                   QCoreApplication::translate("GitProfilesViewModel", "Compare it with the official one or ask the server administrator."),
                                   {}, fpUrl, fpUrl.isEmpty() ? QString() : QCoreApplication::translate("GitProfilesViewModel", "Official fingerprints"));
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Remove the old fingerprint"), QString(),
                                   QStringLiteral("ssh-keygen -R %1").arg(knownHostsEntry));
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Connect again and accept the new fingerprint"), QString(),
                                   testCommand, {}, {}, QStringLiteral("recheckSsh"), QCoreApplication::translate("GitProfilesViewModel", "Check again"));
            return spec;
        }

        // Command that resolves a host name in the user's terminal: getent exists only on Linux (where it also
        // honors /etc/hosts), nslookup ships with Windows and macOS.
        [[nodiscard]] QString hostLookupCommand(const QString& serverHost)
        {
#if defined(Q_OS_LINUX)
            return QStringLiteral("getent hosts %1").arg(serverHost);
#else
            return QStringLiteral("nslookup %1").arg(serverHost);
#endif
        }

        [[nodiscard]] TroubleshootingGuideSpec buildNetworkFailureGuide(const QString& serverHost,
                                                                      const QString& testCommand,
                                                                      const bool hostNotFound)
        {
            TroubleshootingGuideSpec spec;
            if (hostNotFound)
            {
                spec.title = QCoreApplication::translate("GitProfilesViewModel", "Unable to find the server %1").arg(serverHost);
                spec.summary = QCoreApplication::translate("GitProfilesViewModel", "The server name cannot be resolved: check your internet connection and that the name is spelled correctly.");
                spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Check the server name"), QString(),
                                       hostLookupCommand(serverHost));
                spec.steps << makeRecheckStep();
                return spec;
            }

            spec.title = QCoreApplication::translate("GitProfilesViewModel", "SSH connection to %1 failed").arg(serverHost);
            spec.summary = QCoreApplication::translate("GitProfilesViewModel", "The server does not respond on the SSH port. On Gitea/Forgejo servers in Docker, SSH is usually on a different port (for example 2222).");
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Detailed diagnostics"),
                                   QCoreApplication::translate("GitProfilesViewModel", "Shows where the connection stops."),
                                   QStringLiteral("ssh -vT %1").arg(testCommand.mid(QStringLiteral("ssh -T ").size())));
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "If SSH uses another port, add it to ~/.ssh/config"),
                                   QCoreApplication::translate("GitProfilesViewModel", "Git Flux reads the block at the next startup and uses it for clones."),
                                   QStringLiteral("Host %1\n    HostName %1\n    Port 2222\n    User git").arg(serverHost));
            spec.steps << makeRecheckStep();
            spec.steps << makeUseHttpsStep();
            return spec;
        }

        [[nodiscard]] TroubleshootingGuideSpec buildHttpsAuthOrNotFoundGuide(const core::git::bo::GitProviderProfile* p,
                                                                           const QString& providerName,
                                                                           const QString& serverHost,
                                                                           const bool authFailed)
        {
            TroubleshootingGuideSpec spec;
            if (authFailed)
            {
                spec.title = QCoreApplication::translate("GitProfilesViewModel", "HTTPS access to %1 denied").arg(providerName);
                spec.summary = QCoreApplication::translate("GitProfilesViewModel", "The repository requires authentication: create a personal access token and enter it in Git Flux.");
                spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Create an access token"),
                                       QCoreApplication::translate("GitProfilesViewModel", "Grant at least the permission to read repositories."),
                                       {}, tokenUrl(p, serverHost), QCoreApplication::translate("GitProfilesViewModel", "Open token page"));
                spec.steps << makeOpenTokenStep(QCoreApplication::translate("GitProfilesViewModel", "Enter it in Git Flux"));
                return spec;
            }

            spec.title = QCoreApplication::translate("GitProfilesViewModel", "Repository not found");
            spec.summary = QCoreApplication::translate("GitProfilesViewModel", "The server is reachable but the repository does not exist, or it is private and your account has no access.");
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Check the repository URL"), QString());
            spec.steps << makeOpenTokenStep(QCoreApplication::translate("GitProfilesViewModel", "If it is private, sign in with a token"));
            return spec;
        }

        [[nodiscard]] TroubleshootingGuideSpec buildGenericFailureGuide(const QString& testCommand)
        {
            TroubleshootingGuideSpec spec;
            spec.title = QCoreApplication::translate("GitProfilesViewModel", "Server access error");
            spec.summary = QCoreApplication::translate("GitProfilesViewModel", "Copy the log below for details. You can try the connection from the terminal:");
            spec.steps << makeStep(QCoreApplication::translate("GitProfilesViewModel", "Try the SSH connection"), QString(), testCommand, {}, {},
                                   QStringLiteral("recheckSsh"), QCoreApplication::translate("GitProfilesViewModel", "Check again"));
            return spec;
        }
    } // namespace

    // ---------------------------------------------------------------------------------------------
    // SSH key check & troubleshooting guide
    // ---------------------------------------------------------------------------------------------

    services::SshConnectionProbe::Request GitProfilesViewModel::sshRequestFor(
        const core::git::bo::GitProviderProfile& profile)
    {
        services::SshConnectionProbe::Request req;
        if (!profile.sshHostAlias.empty())
        {
            // The ~/.ssh/config block supplies HostName, Port and IdentityFile.
            req.target = QString::fromStdString(profile.sshHostAlias);
        }
        else
        {
            req.target = QString::fromStdString(profile.host);
            req.port = profile.sshPort;
            req.identityFile = QString::fromStdString(profile.sshKeyPath);
        }
        return req;
    }

    void GitProfilesViewModel::checkActiveProfileSsh(const bool force, const bool quiet)
    {
        const auto* p = findProfile(m_activeProfileId);
        if (!p || !p->hasSshKey || !m_sshProbe)
        {
            applySshCheckResult(m_activeProfileId, QString(), QString(), QString());
            return;
        }
        if (!force)
        {
            if (const auto it = m_sshChecks.constFind(m_activeProfileId); it != m_sshChecks.cend())
            {
                applySshCheckResult(m_activeProfileId, it->state, it->account, it->output);
                return;
            }
        }
        m_sshChecks.remove(m_activeProfileId);
        if (m_sshProbesInFlight.contains(m_activeProfileId)) return;
        m_sshProbesInFlight.insert(m_activeProfileId);
        if (!quiet || m_sshCheckState.isEmpty())
        {
            applySshCheckResult(m_activeProfileId, QStringLiteral("checking"), QString(), QString());
        }
        m_sshProbe->probe(m_activeProfileId, sshRequestFor(*p));
    }

    void GitProfilesViewModel::applySshCheckResult(const QString& profileId, const QString& state,
                                                   const QString& account, const QString& output)
    {
        const bool isFinal = !state.isEmpty() && state != QStringLiteral("checking");
        const bool isOk = state == QStringLiteral("ok");
        if (isOk)
        {
            m_sshChecks.insert(profileId, SshCheckResult{state, account, output});
        }
        if (profileId != m_activeProfileId) return;

        const bool changed = m_sshCheckState != state || m_sshCheckAccount != account || m_sshCheckOutput != output;
        m_sshCheckState = state;
        m_sshCheckAccount = account;
        m_sshCheckOutput = output;

        // The fallback only moves a protocol the app picked: an explicit user choice stays as it is
        bool switched = m_sshAutoSwitched;
        if (isFinal && !isOk && m_selectedProtocol == QStringLiteral("ssh") && !m_protocolChosenByUser)
        {
            setSelectedProtocol(QStringLiteral("https"));
            switched = true;
        }
        else if (isOk)
        {
            if (m_sshAutoSwitched && m_selectedProtocol == QStringLiteral("https"))
            {
                setSelectedProtocol(QStringLiteral("ssh"));
            }
            switched = false;
        }
        else if (state.isEmpty())
        {
            switched = false;
        }
        const bool switchChanged = m_sshAutoSwitched != switched;
        m_sshAutoSwitched = switched;
        if (changed || switchChanged) emit sshCheckChanged();
    }

    void GitProfilesViewModel::recheckSshIfFailing()
    {
        const auto& st = m_sshCheckState;
        if (st.isEmpty() || st == QStringLiteral("ok") || st == QStringLiteral("checking")) return;
        refreshSshDetection();
        checkActiveProfileSsh(true, true);
    }

    void GitProfilesViewModel::recheckSsh()
    {
        refreshSshDetection();
        checkActiveProfileSsh(true);
    }

    void GitProfilesViewModel::refreshSshDetection()
    {
        if (auto* p = findProfileMut(m_activeProfileId))
        {
            const auto detected = m_detector.detectProfiles();
            const auto d = std::find_if(detected.begin(), detected.end(), [&](const auto& x)
            {
                return x.id == p->id || detail::isSameServer(p->host, x);
            });
            if (d != detected.end())
            {
                const bool gainedKey = d->hasSshKey && !p->hasSshKey;
                if (d->hasSshKey)
                {
                    p->hasSshKey = true;
                    p->sshKeyPath = d->sshKeyPath;
                }
                p->sshHostAlias = d->sshHostAlias;
                p->sshPort = d->sshPort;
                if (gainedKey)
                {
                    emit profilesChanged();
                    emit activeProfileChanged();
                }
            }
        }
    }

    const core::git::bo::GitProviderProfile* GitProfilesViewModel::findProfileByHost(const QString& host) const
    {
        if (host.isEmpty()) return findProfile(m_activeProfileId);
        const auto h = host.toLower().toStdString();
        for (const auto& p : m_profiles)
        {
            if (detail::equalsIgnoreCase(p.host, h) ||
                (!p.sshHostAlias.empty() && detail::equalsIgnoreCase(p.sshHostAlias, h)))
            {
                return &p;
            }
        }
        return nullptr;
    }

    QString GitProfilesViewModel::publicKeyPathFor(const core::git::bo::GitProviderProfile* profile)
    {
        if (profile && !profile->sshKeyPath.empty())
        {
            const auto pub = QString::fromStdString(profile->sshKeyPath) + QStringLiteral(".pub");
            if (QFileInfo::exists(pub)) return pub;
        }
        const QDir ssh(QDir::homePath() + QStringLiteral("/.ssh"));
        for (const auto* name : {"id_ed25519.pub", "id_ecdsa.pub", "id_rsa.pub"})
        {
            const auto path = ssh.filePath(QString::fromLatin1(name));
            if (QFileInfo::exists(path)) return path;
        }
        return {};
    }

    bool GitProfilesViewModel::copyPublicKey(const QString& host)
    {
        const auto path = publicKeyPathFor(findProfileByHost(host));
        if (path.isEmpty()) return false;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
        const auto key = QString::fromUtf8(file.readAll()).trimmed();
        if (key.isEmpty() || key.contains(QStringLiteral("PRIVATE KEY"))) return false;
        gf::desktop::copyTextToClipboard(key);
        return true;
    }

    QVariantMap GitProfilesViewModel::troubleshootingGuide(const QString& issue, const QString& host) const
    {
        const auto* p = findProfileByHost(host);
        const QString serverHost = p ? QString::fromStdString(p->host) : host;
        const QString providerName = p ? QString::fromStdString(p->displayName) : serverHost;
        services::SshConnectionProbe::Request req{};
        if (p)
        {
            req = sshRequestFor(*p);
        }
        else
        {
            req.target = serverHost;
        }
        const QString testCommand = services::SshConnectionProbe::commandLine(req);
        const QString pubKey = publicKeyPathFor(p);
        const QString knownHostsEntry = req.port > 0 && req.port != 22
            ? QStringLiteral("\"[%1]:%2\"").arg(req.target).arg(req.port)
            : req.target;

        TroubleshootingGuideSpec spec;
        if (issue == QStringLiteral("sshKeyRejected"))
            spec = buildSshKeyRejectedGuide(p, providerName, serverHost, pubKey, testCommand);
        else if (issue == QStringLiteral("sshHostKeyUnknown"))
            spec = buildSshHostKeyGuide(p, serverHost, knownHostsEntry, testCommand, false);
        else if (issue == QStringLiteral("sshHostKeyChanged"))
            spec = buildSshHostKeyGuide(p, serverHost, knownHostsEntry, testCommand, true);
        else if (issue == QStringLiteral("hostNotFound"))
            spec = buildNetworkFailureGuide(serverHost, testCommand, true);
        else if (issue == QStringLiteral("connectionFailed"))
            spec = buildNetworkFailureGuide(serverHost, testCommand, false);
        else if (issue == QStringLiteral("httpsAuthFailed"))
            spec = buildHttpsAuthOrNotFoundGuide(p, providerName, serverHost, true);
        else if (issue == QStringLiteral("repositoryNotFound"))
            spec = buildHttpsAuthOrNotFoundGuide(p, providerName, serverHost, false);
        else
            spec = buildGenericFailureGuide(testCommand);

        QVariantMap guide;
        guide[QStringLiteral("issue")] = issue;
        guide[QStringLiteral("title")] = spec.title;
        guide[QStringLiteral("summary")] = spec.summary;
        guide[QStringLiteral("steps")] = spec.steps;
        guide[QStringLiteral("hasPublicKey")] = !pubKey.isEmpty();
        return guide;
    }

    GitProfilesViewModel::HttpsCredentialLoader GitProfilesViewModel::httpsCredentialLoader(
        const QString& remoteUrl) const
    {
        const auto url = remoteUrl.trimmed().toStdString();
        if (!gf::git::bl::isHttpRemoteUrl(url)) return {};
        const auto host = QString::fromStdString(core::git::bl::extractRemoteHost(url));
        const auto* p = findProfileByHost(host);
        if (!p) return {};
        const auto hostName = host.toStdString();

        using T = core::git::bo::GitProviderType;
        std::string username;
        switch (p->providerType)
        {
        case T::GitHub:
            username = (p->username.empty() || p->username == "git") ? "x-access-token" : p->username;
            break;
        case T::GitLab:
            username = "oauth2";
            break;
        case T::Bitbucket:
            username = "x-bitbucket-api-token-auth";
            break;
        case T::Custom:
            username = (p->username.empty() || p->username == "git") ? "oauth2" : p->username;
            break;
        }

        if (!p->tokenSecret.empty())
        {
            auto& vault = m_vault;
            return [&vault, secret = p->tokenSecret, username, hostName]() -> std::optional<gf::git::bl::HttpsCredential>
            {
                auto plain = vault.decrypt(secret);
                if (!plain || plain->empty()) return std::nullopt;
                return gf::git::bl::HttpsCredential{.username = username, .password = std::move(*plain),
                                                    .host = hostName};
            };
        }
        if (auto envToken = detail::environmentToken(p->providerType))
        {
            return [token = std::move(*envToken), username, hostName]() -> std::optional<gf::git::bl::HttpsCredential>
            {
                return gf::git::bl::HttpsCredential{.username = username, .password = token, .host = hostName};
            };
        }
        return {};
    }

    std::function<GitProfilesViewModel::HttpsCredentialLoader(const std::string& remoteUrl)>
    GitProfilesViewModel::httpsCredentialResolverSnapshot() const
    {
        struct HostEntry
        {
            std::string host;
            std::string sshHostAlias;
            HttpsCredentialLoader loader;
        };

        std::vector<HostEntry> entries;
        entries.reserve(m_profiles.size());
        for (const auto& p : m_profiles)
        {
            if (p.host.empty()) continue;
            auto loader = httpsCredentialLoader(QStringLiteral("https://%1").arg(QString::fromStdString(p.host)));
            if (!loader) continue;
            entries.push_back(HostEntry{
                .host = p.host,
                .sshHostAlias = p.sshHostAlias,
                .loader = std::move(loader),
            });
        }

        return [entries = std::move(entries)](const std::string& remoteUrl) -> HttpsCredentialLoader
        {
            if (!gf::git::bl::isHttpRemoteUrl(remoteUrl)) return {};
            const auto host = core::git::bl::extractRemoteHost(remoteUrl);
            if (host.empty()) return {};
            for (const auto& entry : entries)
            {
                if (detail::equalsIgnoreCase(entry.host, host) ||
                    (!entry.sshHostAlias.empty() && detail::equalsIgnoreCase(entry.sshHostAlias, host)))
                {
                    return entry.loader;
                }
            }
            return {};
        };
    }
} // namespace gf::desktop::viewmodels
