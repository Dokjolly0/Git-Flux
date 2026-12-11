#include "desktop/viewmodels/secret_scan_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>
#include <QSet>
#include <QVariantMap>

namespace gf::desktop
{
    SecretScanViewModel::SecretScanViewModel(plugins::bl::SecretScanService& secretScanService, QObject* parent)
        : QObject(parent)
        , m_secretScanService(secretScanService)
    {
    }

    SecretScanViewModel::~SecretScanViewModel()
    {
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

    void SecretScanViewModel::scanRepository(const QString& repoPath, const QString& repoName)
    {
        stopWorker();

        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        m_isScanning = true;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_report.reset();
        m_findings.clear();
        m_totalFindings = 0;
        m_affectedFiles = 0;
        m_elapsedMs = 0;
        m_providerVersion.clear();
        emit stateChanged();
        emit viewDataChanged();

        const auto fsRepoPath = qStringToPath(repoPath);
        plugins::bo::SecretScanOptions opts;
        opts.scope =
            plugins::bo::parseSecretScanScope(m_scope.toStdString()).value_or(plugins::bo::SecretScanScope::WorkingTree);
        opts.redactSecrets = m_redactSecrets;

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<SecretScanViewModel> self(this);

        m_workerThread = std::jthread([this, self, fsRepoPath, opts, gen](std::stop_token stopToken)
        {
            auto result = m_secretScanService.scanRepository(fsRepoPath, opts, stopToken);

            QMetaObject::invokeMethod(
                self,
                [self, gen, result = std::move(result)]() mutable
                {
                    if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                    self->m_isScanning = false;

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
        stopWorker();
        m_isScanning = false;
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
        emit optionsChanged();
        if (!m_repositoryPath.isEmpty()) refresh();
    }

    void SecretScanViewModel::setRedactSecrets(const bool redact)
    {
        if (m_redactSecrets == redact) return;
        m_redactSecrets = redact;
        emit optionsChanged();
        if (!m_repositoryPath.isEmpty()) refresh();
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
        for (const auto& f : m_report->findings)
        {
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
            const QString fullCommit = QString::fromStdString(f.commit);
            row[QStringLiteral("commit")] = fullCommit.size() > 8 ? fullCommit.left(8) : fullCommit;
            row[QStringLiteral("author")] = QString::fromStdString(f.author);
            row[QStringLiteral("date")] = QString::fromStdString(f.date);
            row[QStringLiteral("entropy")] = f.entropy;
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
} // namespace gf::desktop
