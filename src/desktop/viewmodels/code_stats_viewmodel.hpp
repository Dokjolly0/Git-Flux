#pragma once

#include "core/modules/plugins/bl/code_stats_service.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>

namespace gf::desktop
{
    /// ViewModel driving CodeStatsModal.qml: runs repository analysis asynchronously with cooperative
    /// cancellation, generation guarding against stale responses, client-side sorting/filtering, and
    /// Markdown export.
    class CodeStatsViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool isAnalyzing READ isAnalyzing NOTIFY stateChanged)
        Q_PROPERTY(bool hasReport READ hasReport NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryPath READ repositoryPath NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryName READ repositoryName NOTIFY stateChanged)
        Q_PROPERTY(QString providerVersion READ providerVersion NOTIFY stateChanged)
        Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY stateChanged)
        Q_PROPERTY(qint64 totalFiles READ totalFiles NOTIFY stateChanged)
        Q_PROPERTY(qint64 totalLines READ totalLines NOTIFY stateChanged)
        Q_PROPERTY(qint64 totalCode READ totalCode NOTIFY stateChanged)
        Q_PROPERTY(qint64 totalComments READ totalComments NOTIFY stateChanged)
        Q_PROPERTY(qint64 totalBlanks READ totalBlanks NOTIFY stateChanged)
        Q_PROPERTY(QVariantList languages READ languages NOTIFY viewDataChanged)
        Q_PROPERTY(QVariantList chartSegments READ chartSegments NOTIFY viewDataChanged)
        Q_PROPERTY(QString sortBy READ sortBy NOTIFY viewDataChanged)
        Q_PROPERTY(QString filterText READ filterText NOTIFY viewDataChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)

    public:
        explicit CodeStatsViewModel(plugins::bl::CodeStatsService& codeStatsService, QObject* parent = nullptr);
        ~CodeStatsViewModel() override;

        [[nodiscard]] bool isAnalyzing() const noexcept { return m_isAnalyzing; }
        [[nodiscard]] bool hasReport() const noexcept { return m_report.has_value(); }
        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString repositoryName() const { return m_repositoryName; }
        [[nodiscard]] QString providerVersion() const { return m_providerVersion; }
        [[nodiscard]] qint64 elapsedMs() const noexcept { return m_elapsedMs; }
        [[nodiscard]] qint64 totalFiles() const noexcept { return m_totalFiles; }
        [[nodiscard]] qint64 totalLines() const noexcept { return m_totalLines; }
        [[nodiscard]] qint64 totalCode() const noexcept { return m_totalCode; }
        [[nodiscard]] qint64 totalComments() const noexcept { return m_totalComments; }
        [[nodiscard]] qint64 totalBlanks() const noexcept { return m_totalBlanks; }
        [[nodiscard]] QVariantList languages() const { return m_languages; }
        [[nodiscard]] QVariantList chartSegments() const { return m_chartSegments; }
        [[nodiscard]] QString sortBy() const { return m_sortBy; }
        [[nodiscard]] QString filterText() const { return m_filterText; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] bool missingBinaryError() const noexcept { return m_missingBinaryError; }

        Q_INVOKABLE void analyzeRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void setSortBy(const QString& sortBy);
        Q_INVOKABLE void setFilterText(const QString& text);
        Q_INVOKABLE bool copySummaryAsMarkdown() const;
        Q_INVOKABLE void retranslate();

    signals:
        void stateChanged();
        void viewDataChanged();

    private:
        void stopWorker();
        void rebuildViewLists();
        [[nodiscard]] static QString colorForLanguage(const std::string& languageName);

        plugins::bl::CodeStatsService& m_codeStatsService;

        bool m_isAnalyzing = false;
        QString m_repositoryPath;
        QString m_repositoryName;
        QString m_providerVersion;
        qint64 m_elapsedMs = 0;
        qint64 m_totalFiles = 0;
        qint64 m_totalLines = 0;
        qint64 m_totalCode = 0;
        qint64 m_totalComments = 0;
        qint64 m_totalBlanks = 0;
        QString m_sortBy = QStringLiteral("code");
        QString m_filterText;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::CodeStatsReport> m_report;
        QVariantList m_languages;
        QVariantList m_chartSegments;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;
    };
} // namespace gf::desktop
