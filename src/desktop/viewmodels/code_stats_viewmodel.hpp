#pragma once

#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "desktop/viewmodels/code_stats_path_list_model.hpp"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <thread>

namespace gf::desktop
{
    /// ViewModel driving CodeStatsModal.qml: runs repository analysis asynchronously with cooperative
    /// cancellation, generation guarding against stale responses, client-side sorting/filtering, and
    /// Markdown / CSV / JSON export.
    ///
    /// Exclusions: the global patterns of the plugin settings (read-only here) plus the patterns of the
    /// repository, edited here and stored with CodeStatsService::saveRepositorySettings. Each change starts a
    /// new analysis after kReanalyzeDelayMs, so quick edits run Tokei once.
    ///
    /// Cache: the last kMaxCachedReports successful reports, by repository and options, are reused for
    /// kCacheTtlMs when the modal opens again; refresh() always runs Tokei. A change to the files of a repository
    /// (onRepositoryFilesChanged, from the watcher) drops its reports and marks the one shown as outdated;
    /// changes inside a `.git` folder do not count.
    class CodeStatsViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool isAnalyzing READ isAnalyzing NOTIFY stateChanged)
        Q_PROPERTY(bool hasReport READ hasReport NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryPath READ repositoryPath NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryName READ repositoryName NOTIFY stateChanged)
        Q_PROPERTY(QString providerVersion READ providerVersion NOTIFY stateChanged)
        Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY stateChanged)
        Q_PROPERTY(qint64 totalFiles READ totalFiles NOTIFY viewDataChanged)
        Q_PROPERTY(qint64 totalLines READ totalLines NOTIFY viewDataChanged)
        Q_PROPERTY(qint64 totalCode READ totalCode NOTIFY viewDataChanged)
        Q_PROPERTY(qint64 totalComments READ totalComments NOTIFY viewDataChanged)
        Q_PROPERTY(qint64 totalBlanks READ totalBlanks NOTIFY viewDataChanged)
        Q_PROPERTY(QVariantList languages READ languages NOTIFY viewDataChanged)
        Q_PROPERTY(QVariantList chartSegments READ chartSegments NOTIFY viewDataChanged)
        Q_PROPERTY(QString sortBy READ sortBy NOTIFY viewDataChanged)
        Q_PROPERTY(QString filterText READ filterText NOTIFY viewDataChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)

        /// "languages" | "folders" | "files"
        Q_PROPERTY(QString viewMode READ viewMode NOTIFY viewDataChanged)
        /// Language whose files the file list shows ("" = all).
        Q_PROPERTY(QString languageFilter READ languageFilter NOTIFY viewDataChanged)
        Q_PROPERTY(QObject* pathModel READ pathModel CONSTANT)
        Q_PROPERTY(bool includeEmbedded READ includeEmbedded NOTIFY viewDataChanged)
        /// The report holds code embedded in files of another language (e.g. Bash blocks in Markdown).
        Q_PROPERTY(bool hasEmbeddedCode READ hasEmbeddedCode NOTIFY stateChanged)
        Q_PROPERTY(bool filesTruncated READ filesTruncated NOTIFY stateChanged)
        Q_PROPERTY(QStringList inaccurateLanguages READ inaccurateLanguages NOTIFY stateChanged)
        /// The report shown comes from the cache.
        Q_PROPERTY(bool fromCache READ fromCache NOTIFY stateChanged)
        /// Files of the repository changed after the report shown was made.
        Q_PROPERTY(bool outdated READ outdated NOTIFY stateChanged)

        Q_PROPERTY(QStringList repositoryExcludePatterns READ repositoryExcludePatterns NOTIFY settingsChanged)
        Q_PROPERTY(QStringList globalExcludePatterns READ globalExcludePatterns NOTIFY settingsChanged)
        /// Global and repository patterns together, without duplicates.
        Q_PROPERTY(int activeExclusionCount READ activeExclusionCount NOTIFY settingsChanged)
        Q_PROPERTY(bool respectIgnoreFiles READ respectIgnoreFiles NOTIFY settingsChanged)
        Q_PROPERTY(bool respectVcsIgnore READ respectVcsIgnore NOTIFY settingsChanged)
        /// {id, name, patterns (QStringList), active}: active when every pattern is among the repository's.
        Q_PROPERTY(QVariantList exclusionPresets READ exclusionPresets NOTIFY settingsChanged)
        /// Why the last change to the exclusions could not be applied ("" = none).
        Q_PROPERTY(QString settingsError READ settingsError NOTIFY settingsChanged)

    public:
        static constexpr int kReanalyzeDelayMs = 400;
        static constexpr qint64 kCacheTtlMs = 5 * 60 * 1000;
        static constexpr std::size_t kMaxCachedReports = 4;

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

        [[nodiscard]] QString viewMode() const { return m_viewMode; }
        [[nodiscard]] QString languageFilter() const { return m_languageFilter; }
        [[nodiscard]] QObject* pathModel() noexcept { return &m_pathModel; }
        [[nodiscard]] CodeStatsPathListModel& paths() noexcept { return m_pathModel; }
        [[nodiscard]] bool includeEmbedded() const noexcept { return m_includeEmbedded; }
        [[nodiscard]] bool hasEmbeddedCode() const noexcept;
        [[nodiscard]] bool filesTruncated() const noexcept { return m_report && m_report->filesTruncated; }
        [[nodiscard]] QStringList inaccurateLanguages() const;
        [[nodiscard]] bool fromCache() const noexcept { return m_fromCache; }
        [[nodiscard]] bool outdated() const noexcept { return m_outdated; }
        [[nodiscard]] std::size_t cachedReportCount() const noexcept { return m_cache.size(); }

        [[nodiscard]] QStringList repositoryExcludePatterns() const;
        [[nodiscard]] QStringList globalExcludePatterns() const;
        [[nodiscard]] int activeExclusionCount() const;
        [[nodiscard]] bool respectIgnoreFiles() const noexcept { return m_repositorySettings.respectIgnoreFiles; }
        [[nodiscard]] bool respectVcsIgnore() const noexcept { return m_repositorySettings.respectVcsIgnore; }
        [[nodiscard]] QVariantList exclusionPresets() const;
        [[nodiscard]] QString settingsError() const { return m_settingsError; }
        /// A change to the exclusions waits for kReanalyzeDelayMs before the analysis starts.
        [[nodiscard]] bool reanalysisPending() const { return m_reanalyzeTimer.isActive(); }

        Q_INVOKABLE void analyzeRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void setSortBy(const QString& sortBy);
        Q_INVOKABLE void setFilterText(const QString& text);
        Q_INVOKABLE void setViewMode(const QString& mode);
        /// Opens the file list on the files of `language` ("" = every file).
        Q_INVOKABLE void showLanguageFiles(const QString& language);
        Q_INVOKABLE void setLanguageFilter(const QString& language);
        Q_INVOKABLE void setIncludeEmbedded(bool include);

        /// Adds a pattern of the repository; false when it is empty, invalid or already there.
        Q_INVOKABLE bool addExcludePattern(const QString& pattern);
        Q_INVOKABLE void removeExcludePattern(const QString& pattern);
        /// Adds the patterns of the preset, or removes them all when it is active.
        Q_INVOKABLE void togglePreset(const QString& presetId);
        /// Excludes a folder or a file of the report (`relativePath` as the path model gives it).
        Q_INVOKABLE bool excludePath(const QString& relativePath, bool isDirectory);
        Q_INVOKABLE void setRespectIgnoreFiles(bool respect);
        Q_INVOKABLE void setRespectVcsIgnore(bool respect);

        Q_INVOKABLE bool copySummaryAsMarkdown() const;
        Q_INVOKABLE bool copySummaryAsCsv() const;
        Q_INVOKABLE bool copySummaryAsJson() const;
        /// Writes the report to `fileUrl`; `format` is "markdown", "csv" or "json" (the JSON lists every file).
        Q_INVOKABLE bool saveExport(const QUrl& fileUrl, const QString& format) const;
        /// "<repository>-code-stats.<extension>" for `format`.
        Q_INVOKABLE QString suggestedExportFileName(const QString& format) const;
        Q_INVOKABLE void retranslate();

        /// True when one of `changedPaths` (absolute) is inside `repoPath` and outside every `.git` folder, or when
        /// the list is empty (the watcher could not tell which files changed).
        [[nodiscard]] static bool changesTouchWorkingTree(const QString& repoPath, const QStringList& changedPaths);

        /// The pattern excludePath() stores: anchored to the repository root ('/' first), '/' last for a
        /// folder, with the glob characters of the name escaped.
        [[nodiscard]] static QString patternForPath(const QString& relativePath, bool isDirectory);
        /// The text of the report in `format` ("markdown", "csv", "json"); empty without a report.
        [[nodiscard]] QString exportText(const QString& format, bool withFiles) const;

    public slots:
        /// Drops the cached reports of `repoPath` when its working tree changed (see changesTouchWorkingTree).
        void onRepositoryFilesChanged(const QString& repoPath, const QStringList& changedPaths);

    signals:
        void stateChanged();
        void viewDataChanged();
        void settingsChanged();

    private:
        struct CacheEntry
        {
            plugins::bo::CodeStatsReport report;
            qint64 storedAtMs = 0;
            std::uint64_t lastUse = 0;
        };

        void stopWorker();
        void startAnalysis(bool useCache);
        void showReport(plugins::bo::CodeStatsReport report, bool fromCache, bool outdated = false);
        void clearReportState();
        void rebuildViewLists();
        void loadSettings();
        void storeRepositorySettings(plugins::bo::RepositoryCodeStatsSettings settings);
        void storeInCache(const std::string& cacheKey, const plugins::bo::CodeStatsReport& report);
        [[nodiscard]] static QString presetDisplayName(const plugins::bo::CodeStatsExclusionPreset& preset);
        [[nodiscard]] static std::string fingerprintOf(const plugins::bo::CodeStatsOptions& options);
        [[nodiscard]] std::string repositoryKey() const;
        [[nodiscard]] std::uint64_t changeCount(const std::string& repoKey) const;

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
        bool m_fromCache = false;
        bool m_outdated = false;

        QString m_viewMode = QStringLiteral("languages");
        QString m_languageFilter;
        bool m_includeEmbedded = true;
        CodeStatsPathListModel m_pathModel;

        plugins::bo::CodeStatsOptions m_globalOptions;
        plugins::bo::RepositoryCodeStatsSettings m_repositorySettings;
        QString m_settingsError;
        QTimer m_reanalyzeTimer;

        std::optional<plugins::bo::CodeStatsReport> m_report;
        QVariantList m_languages;
        QVariantList m_chartSegments;

        /// By repository key and options fingerprint.
        std::map<std::string, CacheEntry> m_cache;
        std::uint64_t m_cacheClock = 0;
        /// Changes seen by repository key: a report started before a change is shown as outdated, never cached.
        std::map<std::string, std::uint64_t> m_changeCounts;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;
    };
} // namespace gf::desktop
