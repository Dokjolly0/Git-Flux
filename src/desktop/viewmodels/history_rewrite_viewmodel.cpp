#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QLocale>

namespace gf::desktop
{
    HistoryRewriteViewModel::HistoryRewriteViewModel(plugins::bl::HistoryRewriteService& service, QObject* parent)
        : QObject(parent)
        , m_service(service)
    {
        m_elapsedTimer.setInterval(250);
        connect(&m_elapsedTimer, &QTimer::timeout, this, [this]()
        {
            if (!isBusy())
            {
                m_elapsedTimer.stop();
                return;
            }
            m_liveElapsedMs = m_taskClock.elapsed();
            emit progressChanged();
        });
    }

    HistoryRewriteViewModel::~HistoryRewriteViewModel()
    {
        m_elapsedTimer.stop();
        stopWorker();
    }

    void HistoryRewriteViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_workerThread.joinable())
        {
            m_workerThread.request_stop();
            m_workerThread.join();
        }
    }

    template <typename Result>
    void HistoryRewriteViewModel::runTask(
        const QString& task,
        const QString& initialMessage,
        std::function<Result(std::stop_token, plugins::bo::HistoryRewriteProgressCallback)> work,
        std::function<void(Result&&)> done)
    {
        stopWorker();
        m_busyTask = task;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_progressMessage = initialMessage;
        m_liveElapsedMs = 0;
        m_taskClock.start();
        m_elapsedTimer.start();
        emit stateChanged();
        emit progressChanged();

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<HistoryRewriteViewModel> self(this);

        m_workerThread = std::jthread(
            [self, gen, work = std::move(work), done = std::move(done)](std::stop_token stopToken) mutable
            {
                auto onProgress = [self, gen](const plugins::bo::HistoryRewriteProgress& progress)
                {
                    const QString msg = translateCoreMessage(progress.message);
                    QMetaObject::invokeMethod(
                        self,
                        [self, gen, msg]()
                        {
                            if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                            if (self->m_progressMessage != msg)
                            {
                                self->m_progressMessage = msg;
                                self->m_liveElapsedMs = self->m_taskClock.elapsed();
                                emit self->progressChanged();
                            }
                        },
                        Qt::QueuedConnection);
                };

                Result result = work(stopToken, std::move(onProgress));

                QMetaObject::invokeMethod(
                    self,
                    [self, gen, done = std::move(done), result = std::move(result)]() mutable
                    {
                        if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                        self->finishTask();
                        done(std::move(result));
                        emit self->stateChanged();
                        emit self->progressChanged();
                        ui_utils::trimHeap();
                    },
                    Qt::QueuedConnection);
            });
    }

    void HistoryRewriteViewModel::finishTask()
    {
        m_elapsedTimer.stop();
        m_liveElapsedMs = m_taskClock.isValid() ? m_taskClock.elapsed() : 0;
        m_busyTask.clear();
        m_progressMessage.clear();
    }

    void HistoryRewriteViewModel::setError(const plugins::bo::PluginError& error)
    {
        if (error.code == plugins::bo::PluginErrorCode::Cancelled)
        {
            m_errorMessage.clear();
            return;
        }
        m_errorMessage = translateCoreMessage(error.message);
        m_missingBinaryError = error.code == plugins::bo::PluginErrorCode::BinaryNotFound
            || error.code == plugins::bo::PluginErrorCode::PluginDisabled;
    }

    void HistoryRewriteViewModel::prepareRepository(const QString& repoPath, const QString& repoName)
    {
        if (isBusy() && m_repositoryPath == repoPath) return;
        const bool changed = m_repositoryPath != repoPath;
        if (changed)
        {
            stopWorker();
            m_elapsedTimer.stop();
            m_busyTask.clear();
            m_analysis.reset();
            m_analysisSummary.clear();
            m_analysisRows.clear();
            m_analysisFilter.clear();
            m_errorMessage.clear();
            m_missingBinaryError = false;
        }
        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        emit stateChanged();
        emit progressChanged();
        emit analysisChanged();
    }

    void HistoryRewriteViewModel::analyze()
    {
        if (m_repositoryPath.isEmpty() || isBusy()) return;
        const auto repo = qStringToPath(m_repositoryPath);
        using Result = std::expected<plugins::bo::RepoAnalysisReport, plugins::bo::PluginError>;
        runTask<Result>(
            QStringLiteral("analyze"), tr("Analyzing repository history..."),
            [this, repo](std::stop_token stop, plugins::bo::HistoryRewriteProgressCallback progress)
            {
                return m_service.analyze(repo, stop, std::move(progress));
            },
            [this](Result&& result)
            {
                if (!result)
                {
                    setError(result.error());
                    return;
                }
                m_analysis = std::move(*result);
                QVariantMap summary;
                summary[QStringLiteral("commitCount")] = static_cast<qint64>(m_analysis->commitCount);
                summary[QStringLiteral("fileCount")] = static_cast<qint64>(m_analysis->fileCount);
                summary[QStringLiteral("directoryCount")] = static_cast<qint64>(m_analysis->directoryCount);
                summary[QStringLiteral("extensionCount")] = static_cast<qint64>(m_analysis->extensionCount);
                summary[QStringLiteral("packedText")] = formatBytes(m_analysis->totalPackedBytes);
                summary[QStringLiteral("unpackedText")] = formatBytes(m_analysis->totalUnpackedBytes);
                summary[QStringLiteral("deletedCount")] = static_cast<qint64>(m_analysis->deletedPaths.size());
                std::uint64_t deletedBytes = 0;
                for (const auto& d : m_analysis->deletedPaths) deletedBytes += d.packedBytes;
                summary[QStringLiteral("deletedPackedText")] = formatBytes(deletedBytes);
                summary[QStringLiteral("truncated")] = m_analysis->truncated;
                summary[QStringLiteral("providerVersion")] = QString::fromStdString(m_analysis->providerVersion);
                summary[QStringLiteral("elapsedMs")] = static_cast<qint64>(m_analysis->elapsedMs);
                m_analysisSummary = std::move(summary);
                rebuildAnalysisRows();
            });
    }

    void HistoryRewriteViewModel::cancel()
    {
        if (m_busyTask != QStringLiteral("analyze")) return;
        stopWorker();
        finishTask();
        emit stateChanged();
        emit progressChanged();
    }

    void HistoryRewriteViewModel::clearError()
    {
        if (m_errorMessage.isEmpty()) return;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        emit stateChanged();
    }

    void HistoryRewriteViewModel::setAnalysisView(const QString& view)
    {
        static const QStringList kViews{QStringLiteral("paths"), QStringLiteral("deleted"),
                                        QStringLiteral("directories"), QStringLiteral("extensions"),
                                        QStringLiteral("blobs")};
        if (!kViews.contains(view) || m_analysisView == view) return;
        m_analysisView = view;
        rebuildAnalysisRows();
    }

    void HistoryRewriteViewModel::setAnalysisFilter(const QString& text)
    {
        if (m_analysisFilter == text) return;
        m_analysisFilter = text;
        rebuildAnalysisRows();
    }

    QString HistoryRewriteViewModel::formatBytes(const std::uint64_t bytes)
    {
        return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeTraditionalFormat);
    }

    void HistoryRewriteViewModel::rebuildAnalysisRows()
    {
        m_analysisRows.clear();
        if (m_analysis)
        {
            const QString filter = m_analysisFilter.trimmed().toLower();
            const auto matches = [&filter](const QString& text)
            {
                return filter.isEmpty() || text.toLower().contains(filter);
            };

            if (m_analysisView == QStringLiteral("blobs"))
            {
                for (const auto& b : m_analysis->blobs)
                {
                    QStringList paths;
                    for (const auto& p : b.paths) paths << QString::fromStdString(p);
                    const QString name = paths.join(QStringLiteral(", "));
                    if (!matches(name) && !matches(QString::fromStdString(b.objectId))) continue;
                    QVariantMap row;
                    row[QStringLiteral("name")] = name;
                    row[QStringLiteral("paths")] = paths;
                    row[QStringLiteral("objectId")] = QString::fromStdString(b.objectId);
                    row[QStringLiteral("packedBytes")] = static_cast<qint64>(b.packedBytes);
                    row[QStringLiteral("packedText")] = formatBytes(b.packedBytes);
                    row[QStringLiteral("unpackedText")] = formatBytes(b.unpackedBytes);
                    row[QStringLiteral("deletedOn")] = QString();
                    m_analysisRows.append(std::move(row));
                }
            }
            else
            {
                const std::vector<plugins::bo::AnalysisSizeEntry>* rows = &m_analysis->paths;
                if (m_analysisView == QStringLiteral("deleted")) rows = &m_analysis->deletedPaths;
                else if (m_analysisView == QStringLiteral("directories")) rows = &m_analysis->directories;
                else if (m_analysisView == QStringLiteral("extensions")) rows = &m_analysis->extensions;
                for (const auto& r : *rows)
                {
                    const QString name = QString::fromStdString(r.name);
                    if (!matches(name)) continue;
                    QVariantMap row;
                    row[QStringLiteral("name")] = name;
                    row[QStringLiteral("paths")] = QStringList{name};
                    row[QStringLiteral("objectId")] = QString();
                    row[QStringLiteral("packedBytes")] = static_cast<qint64>(r.packedBytes);
                    row[QStringLiteral("packedText")] = formatBytes(r.packedBytes);
                    row[QStringLiteral("unpackedText")] = formatBytes(r.unpackedBytes);
                    row[QStringLiteral("deletedOn")] = QString::fromStdString(r.deletedOn);
                    m_analysisRows.append(std::move(row));
                }
            }
        }
        emit analysisChanged();
    }

    bool HistoryRewriteViewModel::copyAnalysisAsMarkdown() const
    {
        if (!m_analysis) return false;
        const std::string md =
            plugins::bl::HistoryRewriteService::formatAnalysisAsMarkdown(*m_analysis, m_repositoryName.toStdString());
        return copyTextToClipboard(QString::fromStdString(md));
    }
} // namespace gf::desktop
