#include "desktop/viewmodels/secret_scan_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>
#include <QSet>
#include <QVariantMap>

#include <algorithm>

namespace gf::desktop
{
    SecretScanViewModel::SecretScanViewModel(plugins::bl::SecretScanService& secretScanService, QObject* parent)
        : QObject(parent)
        , m_secretScanService(secretScanService)
    {
        m_elapsedTimer.setInterval(250);
        connect(&m_elapsedTimer, &QTimer::timeout, this, [this]()
        {
            if (!m_isScanning)
            {
                m_elapsedTimer.stop();
                return;
            }
            m_liveElapsedMs = m_scanClock.elapsed();
            emit progressChanged();
        });
    }

    SecretScanViewModel::~SecretScanViewModel()
    {
        m_elapsedTimer.stop();
        stopWorker();
    }

    void SecretScanViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_workerThread.joinable())
        {
            m_workerThread.request_stop();
            m_workerThread.join();
        }
    }

    void SecretScanViewModel::clearReportState()
    {
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_report.reset();
        m_findings.clear();
        m_totalFindings = 0;
        m_affectedFiles = 0;
        m_elapsedMs = 0;
        m_providerVersion.clear();
    }

    void SecretScanViewModel::prepareRepository(const QString& repoPath, const QString& repoName)
    {
        stopWorker();
        m_elapsedTimer.stop();

        const bool repoChanged = (m_repositoryPath != repoPath);
        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        m_isScanning = false;
        m_liveElapsedMs = 0;
        m_progressMessage.clear();

        if (repoChanged || !m_errorMessage.isEmpty())
        {
            clearReportState();
        }
        emit stateChanged();
        emit progressChanged();
        emit viewDataChanged();
    }

    void SecretScanViewModel::scanRepository(const QString& repoPath, const QString& repoName)
    {
        stopWorker();

        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        m_isScanning = true;
        clearReportState();
        m_liveElapsedMs = 0;
        m_progressMessage = tr("Preparing Gitleaks scan...");
        m_scanClock.start();
        m_elapsedTimer.start();
        emit stateChanged();
        emit progressChanged();
        emit viewDataChanged();

        const auto fsRepoPath = qStringToPath(repoPath);
        plugins::bo::SecretScanOptions opts;
        opts.scope =
            plugins::bo::parseSecretScanScope(m_scope.toStdString()).value_or(plugins::bo::SecretScanScope::WorkingTree);
        opts.redactSecrets = m_redactSecrets;
        opts.respectGitIgnore = m_respectGitIgnore;
        opts.historyCommitLimit = m_historyCommitLimit;
        opts.maxTargetMegabytes = m_maxTargetMegabytes;
        opts.timeoutSeconds = m_timeoutSeconds;

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<SecretScanViewModel> self(this);

        const bool redacted = opts.redactSecrets;
        m_workerThread = std::jthread([this, self, fsRepoPath, opts, gen, redacted](std::stop_token stopToken)
        {
            auto onProgress = [self, gen](const plugins::bo::SecretScanProgress& progress)
            {
                const QString msg = translateCoreMessage(progress.message);
                QMetaObject::invokeMethod(
                    self,
                    [self, gen, msg]()
                    {
                        if (!self || !self->m_isScanning
                            || self->m_generation.load(std::memory_order_acquire) != gen)
                        {
                            return;
                        }
                        if (self->m_progressMessage != msg)
                        {
                            self->m_progressMessage = msg;
                            self->m_liveElapsedMs = self->m_scanClock.elapsed();
                            emit self->progressChanged();
                        }
                    },
                    Qt::QueuedConnection);
            };

            auto result = m_secretScanService.scanRepository(fsRepoPath, opts, stopToken, std::move(onProgress));

            QMetaObject::invokeMethod(
                self,
                [self, gen, redacted, result = std::move(result)]() mutable
                {
                    if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                    self->m_reportRedacted = redacted;
                    self->m_elapsedTimer.stop();
                    self->m_isScanning = false;
                    self->m_liveElapsedMs = self->m_scanClock.elapsed();
                    self->m_progressMessage.clear();

                    if (!result)
                    {
                        if (result.error().code == plugins::bo::PluginErrorCode::Cancelled)
                        {
                            self->m_errorMessage.clear();
                        }
                        else
                        {
                            self->m_errorMessage = translateCoreMessage(result.error().message);
                            self->m_missingBinaryError =
                                result.error().code == plugins::bo::PluginErrorCode::BinaryNotFound
                                || result.error().code == plugins::bo::PluginErrorCode::PluginDisabled;
                        }
                        emit self->progressChanged();
                        emit self->stateChanged();
                        ui_utils::trimHeap();
                        return;
                    }

                    self->m_report = std::move(*result);
                    self->m_providerVersion = QString::fromStdString(self->m_report->providerVersion);
                    self->m_elapsedMs = self->m_report->elapsedMs;
                    self->m_totalFindings = static_cast<int>(self->m_report->findings.size());

                    QSet<QString> files;
                    for (const auto& f : self->m_report->findings)
                    {
                        files.insert(QString::fromStdString(f.file));
                    }
                    self->m_affectedFiles = static_cast<int>(files.size());
                    self->rebuildFindings();
                    emit self->progressChanged();
                    emit self->stateChanged();
                    ui_utils::trimHeap();
                },
                Qt::QueuedConnection);
        });
    }

    void SecretScanViewModel::refresh()
    {
        if (!m_repositoryPath.isEmpty())
        {
            scanRepository(m_repositoryPath, m_repositoryName);
        }
    }

    void SecretScanViewModel::cancel()
    {
        if (!m_isScanning) return;
        m_elapsedTimer.stop();
        stopWorker();
        m_isScanning = false;
        m_progressMessage.clear();
        emit progressChanged();
        emit stateChanged();
        ui_utils::trimHeap();
    }

    void SecretScanViewModel::setScope(const QString& scope)
    {
        const auto parsed = plugins::bo::parseSecretScanScope(scope.toStdString());
        if (!parsed) return;
        const QString canonical = QString::fromLatin1(
            plugins::bo::toCode(*parsed).data(), static_cast<qsizetype>(plugins::bo::toCode(*parsed).size()));
        if (m_scope == canonical) return;
        m_scope = canonical;
        // Clear any stale report from the previous scope so the user can review options before starting.
        clearReportState();
        emit optionsChanged();
        emit stateChanged();
        emit viewDataChanged();
    }

    void SecretScanViewModel::setRedactSecrets(const bool redact)
    {
        if (m_redactSecrets == redact) return;
        if (m_isScanning) cancel();
        m_redactSecrets = redact;
        clearReportState();
        emit optionsChanged();
        emit stateChanged();
        emit viewDataChanged();
    }

    void SecretScanViewModel::setRespectGitIgnore(const bool respect)
    {
        if (m_respectGitIgnore == respect) return;
        m_respectGitIgnore = respect;
        emit optionsChanged();
    }

    void SecretScanViewModel::setHistoryCommitLimit(const int limit)
    {
        const int clamped = std::max(0, limit);
        if (m_historyCommitLimit == clamped) return;
        m_historyCommitLimit = clamped;
        emit optionsChanged();
    }

    void SecretScanViewModel::setMaxTargetMegabytes(const int megabytes)
    {
        const int clamped = std::clamp(megabytes, 0, 500);
        if (m_maxTargetMegabytes == clamped) return;
        m_maxTargetMegabytes = clamped;
        emit optionsChanged();
    }

    void SecretScanViewModel::setTimeoutSeconds(const int seconds)
    {
        const int clamped = std::clamp(seconds, 30, 1800);
        if (m_timeoutSeconds == clamped) return;
        m_timeoutSeconds = clamped;
        emit optionsChanged();
    }

    void SecretScanViewModel::setFilterText(const QString& text)
    {
        if (m_filterText == text) return;
        m_filterText = text;
        rebuildFindings();
    }

    void SecretScanViewModel::rebuildFindings()
    {
        m_findings.clear();
        if (!m_report)
        {
            emit viewDataChanged();
            return;
        }

        const QString filterLower = m_filterText.trimmed().toLower();
        int findingIndex = -1;
        for (const auto& f : m_report->findings)
        {
            ++findingIndex;
            const QString ruleId = QString::fromStdString(f.ruleId);
            const QString desc = QString::fromStdString(f.description);
            const QString file = QString::fromStdString(f.file);
            if (!filterLower.isEmpty() && !ruleId.toLower().contains(filterLower)
                && !desc.toLower().contains(filterLower) && !file.toLower().contains(filterLower))
            {
                continue;
            }

            QVariantMap row;
            row[QStringLiteral("ruleId")] = ruleId;
            row[QStringLiteral("description")] = desc;
            row[QStringLiteral("file")] = file;
            row[QStringLiteral("startLine")] = static_cast<qint64>(f.startLine);
            row[QStringLiteral("endLine")] = static_cast<qint64>(f.endLine);
            row[QStringLiteral("secretPreview")] = QString::fromStdString(f.secretPreview);
            row[QStringLiteral("matchedText")] = QString::fromStdString(f.matchedText);
            row[QStringLiteral("commit")] = QString::fromStdString(f.commit);
            row[QStringLiteral("author")] = QString::fromStdString(f.author);
            row[QStringLiteral("date")] = QString::fromStdString(f.date);
            row[QStringLiteral("entropy")] = f.entropy;
            row[QStringLiteral("findingIndex")] = findingIndex;
            // Single-line raw secrets only: filter-repo replaces text line by line.
            row[QStringLiteral("secretReplaceable")] = !m_reportRedacted && !f.secretPreview.empty()
                && f.secretPreview.find_first_of("\r\n") == std::string::npos;
            m_findings.append(std::move(row));
        }

        emit viewDataChanged();
    }

    bool SecretScanViewModel::copyReportAsMarkdown() const
    {
        if (!m_report) return false;
        const std::string md =
            plugins::bl::SecretScanService::formatReportAsMarkdown(*m_report, m_repositoryName.toStdString());
        return copyTextToClipboard(QString::fromStdString(md));
    }

    bool SecretScanViewModel::sendFindingToHistoryCleanup(const int findingIndex, const bool replaceSecret)
    {
        if (!m_historyCleanupHandler || !m_report || findingIndex < 0
            || static_cast<std::size_t>(findingIndex) >= m_report->findings.size())
        {
            return false;
        }
        const auto& finding = m_report->findings[static_cast<std::size_t>(findingIndex)];
        if (replaceSecret)
        {
            if (m_reportRedacted || finding.secretPreview.empty()
                || finding.secretPreview.find_first_of("\r\n") != std::string::npos)
            {
                m_errorMessage = tr("Scan again with secret redaction off to replace only the secret, or remove the whole file.");
                emit stateChanged();
                return false;
            }
            return m_historyCleanupHandler(m_repositoryPath, m_repositoryName, {}, finding.secretPreview);
        }
        if (finding.file.empty()) return false;
        return m_historyCleanupHandler(m_repositoryPath, m_repositoryName, QString::fromStdString(finding.file), {});
    }
} // namespace gf::desktop
