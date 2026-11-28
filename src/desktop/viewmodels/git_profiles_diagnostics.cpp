#include "desktop/viewmodels/git_profiles_internal.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <optional>
#include <string>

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
            return makeStep(QStringLiteral("Verifica di nuovo"), subtitle, cmd, {}, {},
                            QStringLiteral("recheckSsh"), QStringLiteral("Verifica di nuovo"));
        }

        [[nodiscard]] QVariantMap makeUseHttpsStep(const QString& subtitle = QString())
        {
            return makeStep(QStringLiteral("In alternativa usa HTTPS"), subtitle, {}, {}, {},
                            QStringLiteral("useHttps"), QStringLiteral("Usa HTTPS"));
        }

        [[nodiscard]] QVariantMap makeOpenTokenStep(const QString& title)
        {
            return makeStep(title, QString(), {}, {}, {},
                            QStringLiteral("openTokenConfig"), QStringLiteral("Inserisci token"));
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
            g.title = QStringLiteral("La chiave SSH non è accettata da %1").arg(providerName);
            g.summary = QStringLiteral(
                "Il server ha rifiutato le chiavi SSH di questo computer: probabilmente la chiave non è ancora "
                "registrata sul tuo account (ad esempio è registrata solo quella di un altro PC).");
            if (pubKey.isEmpty())
            {
                g.steps << makeStep(QStringLiteral("Crea una chiave SSH"),
                                    QStringLiteral("Su questo computer non c'è una chiave pubblica. Creane una nuova "
                                        "(premi Invio per accettare il percorso proposto)."),
                                    QStringLiteral("ssh-keygen -t ed25519 -C \"$(whoami)@$(hostname)\""));
                g.steps << makeStep(QStringLiteral("Copia la chiave pubblica"),
                                    QStringLiteral("Poi copia la chiave pubblica appena creata."),
                                    QStringLiteral("cat ~/.ssh/id_ed25519.pub"), {}, {},
                                    QStringLiteral("copyPublicKey"), QStringLiteral("Copia chiave pubblica"));
            }
            else
            {
                g.steps << makeStep(QStringLiteral("Copia la chiave pubblica"),
                                    QStringLiteral("Chiave trovata: %1").arg(pubKey),
                                    QStringLiteral("cat %1").arg(pubKey), {}, {},
                                    QStringLiteral("copyPublicKey"), QStringLiteral("Copia chiave pubblica"));
            }
            g.steps << makeStep(QStringLiteral("Aggiungila al tuo account %1").arg(providerName),
                                QStringLiteral("Apri le impostazioni delle chiavi SSH, scegli \"Aggiungi chiave\" e "
                                    "incolla la chiave pubblica."),
                                {}, sshKeysUrl(p, serverHost), QStringLiteral("Apri impostazioni chiavi SSH"));
            g.steps << makeStep(QStringLiteral("Verifica la connessione"),
                                QStringLiteral("Dovresti ricevere un messaggio di benvenuto con il tuo nome utente."),
                                testCommand, {}, {}, QStringLiteral("recheckSsh"), QStringLiteral("Verifica di nuovo"));
            g.steps << makeUseHttpsStep(QStringLiteral(
                "Funziona subito per i repository pubblici; per quelli privati serve un token di accesso."));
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
                spec.title = QStringLiteral("%1 non è ancora tra gli host SSH conosciuti").arg(serverHost);
                spec.summary = QStringLiteral(
                    "È la prima connessione SSH a questo server da questo computer: ssh deve memorizzarne "
                    "l'impronta (fingerprint). Git Flux non la accetta al posto tuo, per sicurezza.");
                spec.steps << makeStep(QStringLiteral("Connettiti una volta dal terminale"),
                                       QStringLiteral("Controlla che l'impronta mostrata corrisponda a quella ufficiale del "
                                           "server, poi rispondi \"yes\"."),
                                       testCommand, fpUrl, fpUrl.isEmpty() ? QString() : QStringLiteral("Impronte ufficiali"));
                spec.steps << makeRecheckStep();
                return spec;
            }

            spec.title = QStringLiteral("L'impronta SSH di %1 è cambiata").arg(serverHost);
            spec.summary = QStringLiteral(
                "La chiave del server non corrisponde a quella memorizzata. Può succedere dopo una reinstallazione "
                "del server, ma può anche indicare un attacco: procedi solo se sai perché è cambiata.");
            spec.steps << makeStep(QStringLiteral("Verifica la nuova impronta"),
                                   QStringLiteral("Confrontala con quella ufficiale o chiedi all'amministratore del server."),
                                   {}, fpUrl, fpUrl.isEmpty() ? QString() : QStringLiteral("Impronte ufficiali"));
            spec.steps << makeStep(QStringLiteral("Rimuovi la vecchia impronta"), QString(),
                                   QStringLiteral("ssh-keygen -R %1").arg(knownHostsEntry));
            spec.steps << makeStep(QStringLiteral("Connettiti di nuovo e accetta la nuova impronta"), QString(),
                                   testCommand, {}, {}, QStringLiteral("recheckSsh"), QStringLiteral("Verifica di nuovo"));
            return spec;
        }

        [[nodiscard]] TroubleshootingGuideSpec buildNetworkFailureGuide(const QString& serverHost,
                                                                      const QString& testCommand,
                                                                      const bool hostNotFound)
        {
            TroubleshootingGuideSpec spec;
            if (hostNotFound)
            {
                spec.title = QStringLiteral("Impossibile trovare il server %1").arg(serverHost);
                spec.summary = QStringLiteral(
                    "Il nome del server non viene risolto: controlla la connessione a internet e "
                    "che il nome sia scritto correttamente.");
                spec.steps << makeStep(QStringLiteral("Controlla il nome del server"), QString(),
                                       QStringLiteral("getent hosts %1").arg(serverHost));
                spec.steps << makeRecheckStep();
                return spec;
            }

            spec.title = QStringLiteral("Connessione SSH a %1 non riuscita").arg(serverHost);
            spec.summary = QStringLiteral(
                "Il server non risponde sulla porta SSH. Sui server Gitea/Forgejo in Docker "
                "SSH di solito è su una porta diversa (ad esempio 2222).");
            spec.steps << makeStep(QStringLiteral("Diagnostica dettagliata"),
                                   QStringLiteral("Mostra dove si ferma la connessione."),
                                   QStringLiteral("ssh -vT %1").arg(testCommand.mid(QStringLiteral("ssh -T ").size())));
            spec.steps << makeStep(QStringLiteral("Se SSH usa un'altra porta, aggiungila a ~/.ssh/config"),
                                   QStringLiteral("Git Flux legge il blocco al prossimo avvio e lo usa per i clone."),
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
                spec.title = QStringLiteral("Accesso HTTPS a %1 negato").arg(providerName);
                spec.summary = QStringLiteral(
                    "Il repository richiede l'autenticazione: crea un token di accesso personale "
                    "e inseriscilo in Git Flux.");
                spec.steps << makeStep(QStringLiteral("Crea un token di accesso"),
                                       QStringLiteral("Concedi almeno il permesso di lettura dei repository."),
                                       {}, tokenUrl(p, serverHost), QStringLiteral("Apri pagina token"));
                spec.steps << makeOpenTokenStep(QStringLiteral("Inseriscilo in Git Flux"));
                return spec;
            }

            spec.title = QStringLiteral("Repository non trovato");
            spec.summary = QStringLiteral(
                "Il server è raggiungibile ma il repository non esiste, oppure è privato e "
                "il tuo account non ha accesso.");
            spec.steps << makeStep(QStringLiteral("Controlla l'URL del repository"), QString());
            spec.steps << makeOpenTokenStep(QStringLiteral("Se è privato, accedi con un token"));
            return spec;
        }

        [[nodiscard]] TroubleshootingGuideSpec buildGenericFailureGuide(const QString& testCommand)
        {
            TroubleshootingGuideSpec spec;
            spec.title = QStringLiteral("Errore di accesso al server");
            spec.summary = QStringLiteral(
                "Copia il log qui sotto per i dettagli. Puoi provare la connessione dal terminale:");
            spec.steps << makeStep(QStringLiteral("Prova la connessione SSH"), QString(), testCommand, {}, {},
                                   QStringLiteral("recheckSsh"), QStringLiteral("Verifica di nuovo"));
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

        bool switched = m_sshAutoSwitched;
        if (isFinal && !isOk && m_selectedProtocol == QStringLiteral("ssh"))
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
} // namespace gf::desktop::viewmodels
