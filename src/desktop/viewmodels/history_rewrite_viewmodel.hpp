#pragma once

#include "core/modules/plugins/bl/history_rewrite_service.hpp"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <thread>
#include <utility>

namespace gf::desktop
{
    /// ViewModel driving HistoryRewriteModal.qml (git-filter-repo official plugin).
    class HistoryRewriteViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QString repositoryPath READ repositoryPath NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryName READ repositoryName NOTIFY stateChanged)
        Q_PROPERTY(bool isBusy READ isBusy NOTIFY stateChanged)
        Q_PROPERTY(QString busyTask READ busyTask NOTIFY stateChanged)
        Q_PROPERTY(QString progressMessage READ progressMessage NOTIFY progressChanged)
        Q_PROPERTY(qint64 liveElapsedMs READ liveElapsedMs NOTIFY progressChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)

        Q_PROPERTY(bool hasAnalysis READ hasAnalysis NOTIFY analysisChanged)
        Q_PROPERTY(QVariantMap analysisSummary READ analysisSummary NOTIFY analysisChanged)
        Q_PROPERTY(QString analysisView READ analysisView NOTIFY analysisChanged)
        Q_PROPERTY(QString analysisFilter READ analysisFilter NOTIFY analysisChanged)
        Q_PROPERTY(QVariantList analysisRows READ analysisRows NOTIFY analysisChanged)

    public:
        explicit HistoryRewriteViewModel(plugins::bl::HistoryRewriteService& service, QObject* parent = nullptr);
        ~HistoryRewriteViewModel() override;

        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString repositoryName() const { return m_repositoryName; }
        [[nodiscard]] bool isBusy() const noexcept { return !m_busyTask.isEmpty(); }
        [[nodiscard]] QString busyTask() const { return m_busyTask; }
        [[nodiscard]] QString progressMessage() const { return m_progressMessage; }
        [[nodiscard]] qint64 liveElapsedMs() const noexcept { return m_liveElapsedMs; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] bool missingBinaryError() const noexcept { return m_missingBinaryError; }

        [[nodiscard]] bool hasAnalysis() const noexcept { return m_analysis.has_value(); }
        [[nodiscard]] QVariantMap analysisSummary() const { return m_analysisSummary; }
        [[nodiscard]] QString analysisView() const { return m_analysisView; }
        [[nodiscard]] QString analysisFilter() const { return m_analysisFilter; }
        [[nodiscard]] QVariantList analysisRows() const { return m_analysisRows; }

        /// Selects the repository; resets everything when it changes.
        Q_INVOKABLE void prepareRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void analyze();
        /// Stops the running task (analysis only: a rewrite cannot be interrupted half-way).
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void clearError();
        /// "paths" | "deleted" | "directories" | "extensions" | "blobs"
        Q_INVOKABLE void setAnalysisView(const QString& view);
        Q_INVOKABLE void setAnalysisFilter(const QString& text);
        Q_INVOKABLE bool copyAnalysisAsMarkdown() const;

        [[nodiscard]] static QString formatBytes(std::uint64_t bytes);

    signals:
        void stateChanged();
        void progressChanged();
        void analysisChanged();

    protected:
        /// Runs `work` on the worker thread, then `done(result)` on the GUI thread unless superseded.
        template <typename Result>
        void runTask(const QString& task,
                     const QString& initialMessage,
                     std::function<Result(std::stop_token, plugins::bo::HistoryRewriteProgressCallback)> work,
                     std::function<void(Result&&)> done);

        void finishTask();
        void setError(const plugins::bo::PluginError& error);
        void rebuildAnalysisRows();

        plugins::bl::HistoryRewriteService& m_service;

        QString m_repositoryPath;
        QString m_repositoryName;
        QString m_busyTask;
        QString m_progressMessage;
        qint64 m_liveElapsedMs = 0;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::RepoAnalysisReport> m_analysis;
        QVariantMap m_analysisSummary;
        QString m_analysisView = QStringLiteral("paths");
        QString m_analysisFilter;
        QVariantList m_analysisRows;

        QTimer m_elapsedTimer;
        QElapsedTimer m_taskClock;
        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;

    private:
        void stopWorker();
    };
} // namespace gf::desktop
