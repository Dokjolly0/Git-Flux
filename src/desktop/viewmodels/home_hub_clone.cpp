#include "desktop/viewmodels/home_hub_viewmodel.hpp"

#include "core/modules/git/bl/git_clone_service.hpp"
#include "core/modules/git/bl/remote_access_diagnostics.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

#include <QDebug>
#include <QDesktopServices>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include <filesystem>
#include <optional>
#include <thread>

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] QString normalizeCloneParentPath(const QString& rawParent)
        {
            QString cleanParent = rawParent.trimmed();
            if (const QUrl parentUrl(cleanParent); parentUrl.isLocalFile())
            {
                cleanParent = parentUrl.toLocalFile();
            }
            else if (cleanParent.startsWith(QLatin1String("file://")))
            {
                cleanParent = cleanParent.sliced(7);
            }
            while (cleanParent.length() > 1 &&
                   (cleanParent.endsWith(QLatin1Char('/')) || cleanParent.endsWith(QLatin1Char('\\'))))
            {
                cleanParent.chop(1);
            }
            return cleanParent;
        }

        [[nodiscard]] QString formatCloneFailureMessage(const gf::git::ports::GitOpsError& error,
                                                        const std::filesystem::path& targetPath,
                                                        const gf::core::git::bl::RemoteAccessIssue issue,
                                                        const QString& host,
                                                        bool& outKnown)
        {
            using gf::core::git::bl::RemoteAccessIssue;
            outKnown = issue != RemoteAccessIssue::Unknown &&
                       issue != RemoteAccessIssue::None &&
                       error.kind != gf::git::ports::GitOpsError::Kind::DestinationAlreadyExists;

            if (outKnown)
            {
                switch (issue)
                {
                case RemoteAccessIssue::SshKeyRejected:
                    return QStringLiteral("Clone non riuscito: la chiave SSH non è accettata da %1.").arg(host);
                case RemoteAccessIssue::SshHostKeyUnknown:
                    return QStringLiteral("Clone non riuscito: %1 non è tra gli host SSH conosciuti.").arg(host);
                case RemoteAccessIssue::SshHostKeyChanged:
                    return QStringLiteral("Clone non riuscito: l'impronta SSH di %1 è cambiata.").arg(host);
                case RemoteAccessIssue::HostNotFound:
                    return QStringLiteral("Clone non riuscito: server %1 non trovato.").arg(host);
                case RemoteAccessIssue::ConnectionFailed:
                    return QStringLiteral("Clone non riuscito: impossibile connettersi a %1.").arg(host);
                case RemoteAccessIssue::HttpsAuthFailed:
                    return QStringLiteral("Clone non riuscito: accesso HTTPS a %1 negato.").arg(host);
                case RemoteAccessIssue::RepositoryNotFound:
                    return QStringLiteral("Clone non riuscito: repository non trovato o non accessibile.");
                default:
                    break;
                }
            }

            switch (error.kind)
            {
            case gf::git::ports::GitOpsError::Kind::DestinationAlreadyExists:
                return QStringLiteral("La cartella di destinazione esiste già e non è vuota: %1")
                    .arg(QString::fromStdString(targetPath.string()));
            case gf::git::ports::GitOpsError::Kind::NetworkAuthenticationFailed:
                return QStringLiteral("Autenticazione fallita o host non raggiungibile durante il clone:\n%1")
                    .arg(QString::fromStdString(error.message));
            case gf::git::ports::GitOpsError::Kind::RemoteNotFound:
                return QStringLiteral("Repository remoto non trovato o URL non valido:\n%1")
                    .arg(QString::fromStdString(error.message));
            default:
                return QStringLiteral("Errore durante la clonazione del repository:\n%1")
                    .arg(QString::fromStdString(error.message));
            }
        }
    } // namespace

    QString HomeHubViewModel::extractRepoNameFromUrl(const QString& url) const
    {
        return QString::fromStdString(
            gf::git::bl::GitCloneService::extractRepositoryNameFromUrl(url.trimmed().toStdString()));
    }

    void HomeHubViewModel::cloneRepositoryAsync(const QString& remoteUrl,
                                                const QString& destinationParentFolder,
                                                const QString& directoryName,
                                                const QString& displayName)
    {
        qInfo() << "[HomeHubViewModel] cloneRepositoryAsync requested:"
            << "URL:" << remoteUrl
            << "Parent:" << destinationParentFolder
            << "Dir:" << directoryName
            << "DisplayName:" << displayName;

        auto failEarly = [this](const QString& err)
        {
            setLastError(err);
            setStatus(err);
            emit errorOccurred(err);
            emit cloneCompleted(false, err);
        };

        if (!m_cloneService)
        {
            const QString err = QStringLiteral("Servizio di clonazione non disponibile");
            qWarning() << "[HomeHubViewModel] Error:" << err;
            failEarly(err);
            return;
        }

        const QString cleanUrl = remoteUrl.trimmed();
        if (cleanUrl.isEmpty())
        {
            failEarly(QStringLiteral("L'URL del repository remoto non può essere vuoto"));
            return;
        }

        const QString cleanParent = normalizeCloneParentPath(destinationParentFolder);
        if (cleanParent.isEmpty())
        {
            failEarly(QStringLiteral("Specificare una cartella di destinazione locale valida"));
            return;
        }

        QString finalDirName = directoryName.trimmed();
        if (finalDirName.isEmpty()) finalDirName = extractRepoNameFromUrl(cleanUrl);
        const std::filesystem::path targetPath =
            std::filesystem::path(cleanParent.toStdString()) / finalDirName.toStdString();

        m_isCloning = true;
        m_cloneProgressPercent = 0;
        emit isCloningChanged(true);
        emit cloneProgressPercentChanged(0);
        m_cloneStatusMessage = QStringLiteral("Avvio clonazione da %1...").arg(cleanUrl);
        emit cloneStatusMessageChanged(m_cloneStatusMessage);
        setStatus(m_cloneStatusMessage);
        setLastError(QString());
        setCloneDiagnostics(QString(), QString(), QString());

        HttpsCredentialLoader credentialLoader =
            m_httpsCredentialResolver ? m_httpsCredentialResolver(cleanUrl) : HttpsCredentialLoader{};

        std::thread([this,
                credentialLoader = std::move(credentialLoader),
                cleanUrlStd = cleanUrl.toStdString(),
                targetPath,
                dispNameStd = displayName.trimmed().toStdString(),
                cleanParent]()
        {
            gf::git::bo::CloneRepositoryOptions opts{
                .remoteUrl = cleanUrlStd,
                .destinationPath = targetPath,
                .timeout = std::chrono::milliseconds{180'000},
                .progressCallback = [this](int percent, std::string_view statusText)
                {
                    QMetaObject::invokeMethod(
                        this, [this, percent, txt = QString::fromUtf8(
                            statusText.data(), static_cast<qsizetype>(statusText.size()))]()
                        {
                            if (percent >= 0)
                            {
                                m_cloneProgressPercent = percent;
                                emit cloneProgressPercentChanged(percent);
                            }
                            if (!txt.isEmpty())
                            {
                                m_cloneStatusMessage = txt;
                                emit cloneStatusMessageChanged(m_cloneStatusMessage);
                                setStatus(m_cloneStatusMessage);
                            }
                        }, Qt::QueuedConnection);
                }
            };

            if (credentialLoader)
            {
                if (auto credential = credentialLoader())
                {
                    opts.httpsUsername = std::move(credential->username);
                    opts.httpsToken = std::move(credential->password);
                }
            }

            std::optional<std::string> optDisp;
            if (!dispNameStd.empty()) optDisp = dispNameStd;
            auto result = m_cloneService->cloneAndRegister(opts, optDisp);

            QMetaObject::invokeMethod(this, [this, result, targetPath, cleanParent, cleanUrlStd]()
            {
                m_isCloning = false;
                m_cloneProgressPercent = result ? 100 : 0;
                emit isCloningChanged(false);
                emit cloneProgressPercentChanged(m_cloneProgressPercent);

                if (!result)
                {
                    const auto& rawLog = result.error().message;
                    const auto issue = gf::core::git::bl::classifyRemoteAccessOutput(rawLog);
                    const auto host = QString::fromStdString(gf::core::git::bl::extractRemoteHost(cleanUrlStd));
                    bool known = false;
                    const QString errStr = formatCloneFailureMessage(result.error(), targetPath, issue, host, known);

                    setCloneDiagnostics(
                        known ? QString::fromUtf8(gf::core::git::bl::remoteAccessIssueToString(issue).data()) : QString(),
                        host, QString::fromStdString(rawLog).trimmed());

                    m_cloneStatusMessage = errStr;
                    emit cloneStatusMessageChanged(errStr);
                    setLastError(errStr);
                    setStatus(errStr);
                    emit errorOccurred(errStr);
                    emit cloneCompleted(false, errStr);
                    return;
                }

                const QString repoName = QString::fromStdString(result->displayName);
                const QString repoSavedPath = QString::fromStdString(result->localPath.string());
                const QString successMsg = QStringLiteral("Repository '%1' clonato con successo!").arg(repoName);

                m_cloneStatusMessage = successMsg;
                emit cloneStatusMessageChanged(successMsg);
                setStatus(successMsg);
                setLastError(QString());

                emit repositoryAdded(repoName, repoSavedPath);
                emit cloneCompleted(true, successMsg);
                setLastCloneDestinationPath(cleanParent);
                refreshAll();
            }, Qt::QueuedConnection);
        }).detach();
    }

    void HomeHubViewModel::setLastCloneDestinationPath(const QString& path)
    {
        const QString trimmed = path.trimmed();
        if (trimmed.isEmpty() || m_lastCloneDestinationPath == trimmed) return;
        m_lastCloneDestinationPath = trimmed;
        emit lastCloneDestinationPathChanged(m_lastCloneDestinationPath);
        if (m_settings)
        {
            m_settings->setCloneDefaultParentFolder(m_lastCloneDestinationPath);
        }
    }

    void HomeHubViewModel::resetCloneState()
    {
        m_isCloning = false;
        m_cloneProgressPercent = 0;
        m_cloneStatusMessage.clear();
        emit isCloningChanged(false);
        emit cloneProgressPercentChanged(0);
        emit cloneStatusMessageChanged(QString());
        setLastError(QString());
        setCloneDiagnostics(QString(), QString(), QString());
        clearFeedback();
    }

    void HomeHubViewModel::setCloneDiagnostics(const QString& issue, const QString& host, const QString& log)
    {
        if (m_cloneIssue == issue && m_cloneIssueHost == host && m_cloneErrorLog == log) return;
        m_cloneIssue = issue;
        m_cloneIssueHost = host;
        m_cloneErrorLog = log;
        emit cloneDiagnosticsChanged();
    }

    void HomeHubViewModel::openInFileManager(const QString& path)
    {
        if (path.isEmpty())
        {
            return;
        }
        const QUrl url = QUrl::fromLocalFile(path);
        if (QDesktopServices::openUrl(url))
        {
            setStatus(QStringLiteral("Aperto nel gestore file: %1").arg(path));
        }
        else
        {
            const QString err = QStringLiteral("Impossibile aprire il gestore file per: %1").arg(path);
            setLastError(err);
            emit errorOccurred(err);
        }
    }

    void HomeHubViewModel::openInTerminal(const QString& path)
    {
        if (path.isEmpty())
        {
            return;
        }

        const QStringList terminals = {
            QString::fromLocal8Bit(qgetenv("TERMINAL")),
            QStringLiteral("x-terminal-emulator"),
            QStringLiteral("gnome-terminal"),
            QStringLiteral("konsole"),
            QStringLiteral("xfce4-terminal"),
            QStringLiteral("alacritty"),
            QStringLiteral("kitty"),
            QStringLiteral("wezterm"),
            QStringLiteral("terminator"),
            QStringLiteral("xterm")
        };

        for (const auto& term : terminals)
        {
            if (term.isEmpty())
            {
                continue;
            }
            if (!QStandardPaths::findExecutable(term).isEmpty())
            {
                bool started = false;
                if (term == QLatin1String("gnome-terminal") || term == QLatin1String("xfce4-terminal"))
                {
                    started = QProcess::startDetached(term, {QStringLiteral("--working-directory"), path});
                }
                else if (term == QLatin1String("konsole"))
                {
                    started = QProcess::startDetached(term, {QStringLiteral("--workdir"), path});
                }
                else
                {
                    started = QProcess::startDetached(term, {}, path);
                }
                if (started)
                {
                    setStatus(QStringLiteral("Terminale avviato in: %1").arg(path));
                    return;
                }
            }
        }

        const QString err = QStringLiteral("Nessun emulatore di terminale trovato nel sistema.");
        setLastError(err);
        emit errorOccurred(err);
    }
} // namespace gf::desktop
