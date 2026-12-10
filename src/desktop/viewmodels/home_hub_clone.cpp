#include "desktop/viewmodels/home_hub_viewmodel.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"

#include "core/modules/git/bl/git_clone_service.hpp"
#include "core/modules/git/bl/remote_access_diagnostics.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QRegularExpression>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include <filesystem>
#include <optional>
#include <thread>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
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
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: the SSH key is not accepted by %1.").arg(host);
                case RemoteAccessIssue::SshHostKeyUnknown:
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: %1 is not among the known SSH hosts.").arg(host);
                case RemoteAccessIssue::SshHostKeyChanged:
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: the SSH fingerprint of %1 has changed.").arg(host);
                case RemoteAccessIssue::HostNotFound:
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: server %1 not found.").arg(host);
                case RemoteAccessIssue::ConnectionFailed:
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: unable to connect to %1.").arg(host);
                case RemoteAccessIssue::HttpsAuthFailed:
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: HTTPS access to %1 denied.").arg(host);
                case RemoteAccessIssue::RepositoryNotFound:
                    return QCoreApplication::translate("HomeHubViewModel", "Clone failed: repository not found or not accessible.");
                default:
                    break;
                }
            }

            switch (error.kind)
            {
            case gf::git::ports::GitOpsError::Kind::DestinationAlreadyExists:
                return QCoreApplication::translate("HomeHubViewModel", "The destination folder already exists and is not empty: %1")
                    .arg(pathToQString(targetPath));
            case gf::git::ports::GitOpsError::Kind::NetworkAuthenticationFailed:
                return QCoreApplication::translate("HomeHubViewModel", "Authentication failed or host unreachable during the clone:\n%1")
                    .arg(translateCoreMessage(error.message));
            case gf::git::ports::GitOpsError::Kind::RemoteNotFound:
                return QCoreApplication::translate("HomeHubViewModel", "Remote repository not found or invalid URL:\n%1")
                    .arg(translateCoreMessage(error.message));
            default:
                return QCoreApplication::translate("HomeHubViewModel", "Error while cloning the repository:\n%1")
                    .arg(translateCoreMessage(error.message));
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

        // One clone at a time: a double click must not start a second thread on the same state
        if (m_isCloning)
        {
            return;
        }

        if (!m_cloneService)
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Clone service not available");
            qWarning() << "[HomeHubViewModel] Error:" << err;
            failEarly(err);
            return;
        }

        const QString cleanUrl = remoteUrl.trimmed();
        if (cleanUrl.isEmpty())
        {
            failEarly(QCoreApplication::translate("HomeHubViewModel", "The remote repository URL cannot be empty"));
            return;
        }

        const QString cleanParent = normalizeCloneParentPath(destinationParentFolder);
        if (cleanParent.isEmpty())
        {
            failEarly(QCoreApplication::translate("HomeHubViewModel", "Specify a valid local destination folder"));
            return;
        }
        // A relative folder would resolve against the app's working directory (where it was started from)
        if (!QDir::isAbsolutePath(cleanParent))
        {
            failEarly(QCoreApplication::translate("HomeHubViewModel",
                                                  "The destination folder must be a full path (for example C:/Projects): %1")
                          .arg(cleanParent));
            return;
        }

        QString finalDirName = directoryName.trimmed();
        if (finalDirName.isEmpty()) finalDirName = extractRepoNameFromUrl(cleanUrl);
        const std::filesystem::path targetPath =
            qStringToPath(cleanParent) / qStringToPath(finalDirName);

        m_isCloning = true;
        m_cloneProgressPercent = 0;
        emit isCloningChanged(true);
        emit cloneProgressPercentChanged(0);
        m_cloneStatusMessage = QCoreApplication::translate("HomeHubViewModel", "Starting clone from %1...").arg(cleanUrl);
        emit cloneStatusMessageChanged(m_cloneStatusMessage);
        setStatus(m_cloneStatusMessage);
        setLastError(QString());
        setCloneDiagnostics(QString(), QString(), QString());

        HttpsCredentialLoader credentialLoader =
            m_httpsCredentialResolver ? m_httpsCredentialResolver(cleanUrl) : HttpsCredentialLoader{};

        // The previous clone has finished (m_isCloning is false): reclaim its thread before starting one
        if (m_cloneThread.joinable()) m_cloneThread.join();
        m_cloneThread = std::jthread([this,
                credentialLoader = std::move(credentialLoader),
                cleanUrlStd = cleanUrl.toStdString(),
                targetPath,
                dispNameStd = displayName.trimmed().toStdString(),
                cleanParent](const std::stop_token stopToken)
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

            opts.stopToken = stopToken;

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
                const QString repoSavedPath = pathToQString(result->localPath);
                const QString successMsg = QCoreApplication::translate("HomeHubViewModel", "Repository '%1' cloned successfully!").arg(repoName);

                m_cloneStatusMessage = successMsg;
                emit cloneStatusMessageChanged(successMsg);
                setStatus(successMsg);
                setLastError(QString());

                emit repositoryAdded(repoName, repoSavedPath);
                emit cloneCompleted(true, successMsg);
                setLastCloneDestinationPath(cleanParent);
                refreshAll();
            }, Qt::QueuedConnection);
        });
    }

    QString HomeHubViewModel::normalizeCloneParentPath(const QString& rawParent)
    {
        QString cleanParent = rawParent.trimmed();
        if (cleanParent.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
        {
            cleanParent = ui_utils::urlToLocalPath(cleanParent);
        }
        if (cleanParent.isEmpty())
        {
            return {};
        }
        // cleanPath drops trailing separators but keeps a root ("/", "F:/")
        cleanParent = QDir::cleanPath(QDir::fromNativeSeparators(cleanParent));
        static const QRegularExpression bareDrive(QStringLiteral("^[A-Za-z]:$"));
        if (bareDrive.match(cleanParent).hasMatch())
        {
            cleanParent += QLatin1Char('/');
        }
        return cleanParent;
    }

    void HomeHubViewModel::setLastCloneDestinationPath(const QString& path)
    {
        const QString trimmed = normalizeCloneParentPath(path);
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
        // The clone thread still runs and will report: its state is not the form's to reset
        if (m_isCloning) return;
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
            setStatus(QCoreApplication::translate("HomeHubViewModel", "Opened in the file manager: %1").arg(path));
        }
        else
        {
            const QString err = QCoreApplication::translate("HomeHubViewModel", "Unable to open the file manager for: %1").arg(path);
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

        const auto reportStarted = [this, &path]()
        {
            setStatus(QCoreApplication::translate("HomeHubViewModel", "Terminal started in: %1").arg(path));
        };
#if defined(Q_OS_WIN)
        // Windows Terminal when installed, else PowerShell / cmd in its own console window.
        // Use "-d ." with workingDirectory=nativePath so paths containing ';' (wt's command separator)
        // are never split, and launch the resolved absolute executable path from findExecutable.
        const QString nativePath = QDir::toNativeSeparators(path);
        if (const QString wtExe = QStandardPaths::findExecutable(QStringLiteral("wt"));
            !wtExe.isEmpty() &&
            QProcess::startDetached(wtExe, {QStringLiteral("-d"), QStringLiteral(".")}, nativePath))
        {
            reportStarted();
            return;
        }
        for (const auto& shell : {QStringLiteral("pwsh"), QStringLiteral("powershell"), QStringLiteral("cmd")})
        {
            if (const QString shellExe = QStandardPaths::findExecutable(shell);
                !shellExe.isEmpty() && QProcess::startDetached(shellExe, {}, nativePath))
            {
                reportStarted();
                return;
            }
        }
#elif defined(Q_OS_MACOS)
        if (QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("-a"), QStringLiteral("Terminal"), path}))
        {
            reportStarted();
            return;
        }
#else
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
            if (const QString termExe = QStandardPaths::findExecutable(term); !termExe.isEmpty())
            {
                bool started = false;
                if (term == QLatin1String("gnome-terminal") || term == QLatin1String("xfce4-terminal"))
                {
                    started = QProcess::startDetached(termExe, {QStringLiteral("--working-directory"), path});
                }
                else if (term == QLatin1String("konsole"))
                {
                    started = QProcess::startDetached(termExe, {QStringLiteral("--workdir"), path});
                }
                else
                {
                    started = QProcess::startDetached(termExe, {}, path);
                }
                if (started)
                {
                    reportStarted();
                    return;
                }
            }
        }
#endif

        const QString err = QCoreApplication::translate("HomeHubViewModel", "No terminal emulator found on the system.");
        setLastError(err);
        emit errorOccurred(err);
    }
} // namespace gf::desktop
