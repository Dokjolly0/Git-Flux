#pragma once

#include "core/modules/plugins/bl/secret_scan_service.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <atomic>
#include <functional>
#include <cstdint>
#include <optional>
#include <thread>

namespace gf::desktop
{
    /// ViewModel driving SecretScanModal.qml (Gitleaks official plugin).
    class SecretScanViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool isScanning READ isScanning NOTIFY stateChanged)
        Q_PROPERTY(bool hasReport READ hasReport NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryPath READ repositoryPath NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryName READ repositoryName NOTIFY stateChanged)
        Q_PROPERTY(QString providerVersion READ providerVersion NOTIFY stateChanged)
        Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY stateChanged)
        Q_PROPERTY(qint64 liveElapsedMs READ liveElapsedMs NOTIFY progressChanged)
        Q_PROPERTY(QString progressMessage READ progressMessage NOTIFY progressChanged)
        Q_PROPERTY(QString scope READ scope NOTIFY optionsChanged)
        Q_PROPERTY(bool redactSecrets READ redactSecrets NOTIFY optionsChanged)
        Q_PROPERTY(bool respectGitIgnore READ respectGitIgnore NOTIFY optionsChanged)
        Q_PROPERTY(int historyCommitLimit READ historyCommitLimit NOTIFY optionsChanged)
        Q_PROPERTY(int maxTargetMegabytes READ maxTargetMegabytes NOTIFY optionsChanged)
        Q_PROPERTY(int timeoutSeconds READ timeoutSeconds NOTIFY optionsChanged)
        Q_PROPERTY(QString filterText READ filterText NOTIFY viewDataChanged)
        Q_PROPERTY(int totalFindings READ totalFindings NOTIFY stateChanged)
        Q_PROPERTY(int affectedFiles READ affectedFiles NOTIFY stateChanged)
        Q_PROPERTY(QVariantList findings READ findings NOTIFY viewDataChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)
        /// A History Cleanup handler is connected: findings can be purged from history.
        Q_PROPERTY(bool canCleanHistory READ canCleanHistory CONSTANT)

    public:
        /// Hands a finding to History Cleanup: the file to remove, or the raw secret to replace (in memory only).
        using HistoryCleanupHandler = std::function<bool(const QString& repoPath, const QString& repoName,
                                                         const QString& filePath, const std::string& rawSecret)>;

        explicit SecretScanViewModel(plugins::bl::SecretScanService& secretScanService, QObject* parent = nullptr);
        ~SecretScanViewModel() override;

        [[nodiscard]] bool isScanning() const noexcept { return m_isScanning; }
        [[nodiscard]] bool hasReport() const noexcept { return m_report.has_value(); }
        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString repositoryName() const { return m_repositoryName; }
        [[nodiscard]] QString providerVersion() const { return m_providerVersion; }
        [[nodiscard]] qint64 elapsedMs() const noexcept { return m_elapsedMs; }
        [[nodiscard]] qint64 liveElapsedMs() const noexcept { return m_liveElapsedMs; }
        [[nodiscard]] QString progressMessage() const { return m_progressMessage; }
        [[nodiscard]] QString scope() const { return m_scope; }
        [[nodiscard]] bool redactSecrets() const noexcept { return m_redactSecrets; }
        [[nodiscard]] bool respectGitIgnore() const noexcept { return m_respectGitIgnore; }
        [[nodiscard]] int historyCommitLimit() const noexcept { return m_historyCommitLimit; }
        [[nodiscard]] int maxTargetMegabytes() const noexcept { return m_maxTargetMegabytes; }
        [[nodiscard]] int timeoutSeconds() const noexcept { return m_timeoutSeconds; }
        [[nodiscard]] QString filterText() const { return m_filterText; }
        [[nodiscard]] int totalFindings() const noexcept { return m_totalFindings; }
        [[nodiscard]] int affectedFiles() const noexcept { return m_affectedFiles; }
        [[nodiscard]] QVariantList findings() const { return m_findings; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] bool missingBinaryError() const noexcept { return m_missingBinaryError; }
        [[nodiscard]] bool canCleanHistory() const noexcept { return static_cast<bool>(m_historyCleanupHandler); }
        void setHistoryCleanupHandler(HistoryCleanupHandler handler) { m_historyCleanupHandler = std::move(handler); }

        /// Sends finding `findingIndex` (the row's "findingIndex") to History Cleanup: `replaceSecret` replaces
        /// only the secret everywhere in history (needs a scan without redaction), else the whole file is removed.
        Q_INVOKABLE bool sendFindingToHistoryCleanup(int findingIndex, bool replaceSecret);

        /// Selects the target repository without launching a scan automatically.
        Q_INVOKABLE void prepareRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void scanRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void setScope(const QString& scope);
        Q_INVOKABLE void setRedactSecrets(bool redact);
        Q_INVOKABLE void setRespectGitIgnore(bool respect);
        Q_INVOKABLE void setHistoryCommitLimit(int limit);
        Q_INVOKABLE void setMaxTargetMegabytes(int megabytes);
        Q_INVOKABLE void setTimeoutSeconds(int seconds);
        Q_INVOKABLE void setFilterText(const QString& text);
        Q_INVOKABLE bool copyReportAsMarkdown() const;

    signals:
        void stateChanged();
        void optionsChanged();
        void progressChanged();
        void viewDataChanged();

    private:
        void stopWorker();
        void clearReportState();
        void rebuildFindings();

        plugins::bl::SecretScanService& m_secretScanService;

        bool m_isScanning = false;
        QString m_repositoryPath;
        QString m_repositoryName;
        QString m_providerVersion;
        qint64 m_elapsedMs = 0;
        qint64 m_liveElapsedMs = 0;
        QString m_progressMessage;
        QString m_scope = QStringLiteral("working_tree");
        bool m_redactSecrets = true;
        bool m_respectGitIgnore = true;
        int m_historyCommitLimit = 500;
        int m_maxTargetMegabytes = 5;
        int m_timeoutSeconds = 300;
        QString m_filterText;
        int m_totalFindings = 0;
        int m_affectedFiles = 0;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::SecretScanReport> m_report;
        /// The report was produced with redaction on: it holds no raw secret.
        bool m_reportRedacted = true;
        HistoryCleanupHandler m_historyCleanupHandler;
        QVariantList m_findings;

        QTimer m_elapsedTimer;
        QElapsedTimer m_scanClock;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;
    };
} // namespace gf::desktop
