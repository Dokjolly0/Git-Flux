#pragma once

#include "core/modules/plugins/bl/secret_scan_service.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <atomic>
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
        Q_PROPERTY(QString scope READ scope NOTIFY optionsChanged)
        Q_PROPERTY(bool redactSecrets READ redactSecrets NOTIFY optionsChanged)
        Q_PROPERTY(QString filterText READ filterText NOTIFY viewDataChanged)
        Q_PROPERTY(int totalFindings READ totalFindings NOTIFY stateChanged)
        Q_PROPERTY(int affectedFiles READ affectedFiles NOTIFY stateChanged)
        Q_PROPERTY(QVariantList findings READ findings NOTIFY viewDataChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)

    public:
        explicit SecretScanViewModel(plugins::bl::SecretScanService& secretScanService, QObject* parent = nullptr);
        ~SecretScanViewModel() override;

        [[nodiscard]] bool isScanning() const noexcept { return m_isScanning; }
        [[nodiscard]] bool hasReport() const noexcept { return m_report.has_value(); }
        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString repositoryName() const { return m_repositoryName; }
        [[nodiscard]] QString providerVersion() const { return m_providerVersion; }
        [[nodiscard]] qint64 elapsedMs() const noexcept { return m_elapsedMs; }
        [[nodiscard]] QString scope() const { return m_scope; }
        [[nodiscard]] bool redactSecrets() const noexcept { return m_redactSecrets; }
        [[nodiscard]] QString filterText() const { return m_filterText; }
        [[nodiscard]] int totalFindings() const noexcept { return m_totalFindings; }
        [[nodiscard]] int affectedFiles() const noexcept { return m_affectedFiles; }
        [[nodiscard]] QVariantList findings() const { return m_findings; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] bool missingBinaryError() const noexcept { return m_missingBinaryError; }

        Q_INVOKABLE void scanRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void setScope(const QString& scope);
        Q_INVOKABLE void setRedactSecrets(bool redact);
        Q_INVOKABLE void setFilterText(const QString& text);
        Q_INVOKABLE bool copyReportAsMarkdown() const;

    signals:
        void stateChanged();
        void optionsChanged();
        void viewDataChanged();

    private:
        void stopWorker();
        void rebuildFindings();

        plugins::bl::SecretScanService& m_secretScanService;

        bool m_isScanning = false;
        QString m_repositoryPath;
        QString m_repositoryName;
        QString m_providerVersion;
        qint64 m_elapsedMs = 0;
        QString m_scope = QStringLiteral("working_tree");
        bool m_redactSecrets = true;
        QString m_filterText;
        int m_totalFindings = 0;
        int m_affectedFiles = 0;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::SecretScanReport> m_report;
        QVariantList m_findings;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;
    };
} // namespace gf::desktop
