#pragma once

#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "desktop/viewmodels/history_path_list_model.hpp"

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

        /// What the history contains (read with git): pick paths, identities and tags from it.
        Q_PROPERTY(bool hasInventory READ hasInventory NOTIFY inventoryChanged)
        Q_PROPERTY(QVariantMap inventorySummary READ inventorySummary NOTIFY inventoryChanged)
        /// Remove / keep only: multiple selection, kept in sync with the plan.
        Q_PROPERTY(gf::desktop::HistoryPathListModel* pathModel READ pathModel CONSTANT)
        /// Pick one path or folder (extract, rename).
        Q_PROPERTY(gf::desktop::HistoryPathListModel* pickModel READ pickModel CONSTANT)
        /// Files bigger than the size limit; picks into pathModel's selection.
        Q_PROPERTY(gf::desktop::HistoryPathListModel* largeFileModel READ largeFileModel CONSTANT)
        Q_PROPERTY(QVariantList identities READ identities NOTIFY inventoryChanged)
        /// Cleanup presets: the repository's .gitignore (when it has one), the built-in ones, the user's.
        /// {index, id, name, builtIn, editable, rules, reviewRules, matched, safeFiles, safeSizeText, reviewFiles,
        /// reviewSizeText}; the counts after refreshPresetMatches().
        Q_PROPERTY(QVariantList cleanupPresets READ cleanupPresets NOTIFY presetsChanged)
        /// Index of the preset shown as a filter of pathModel, or -1.
        Q_PROPERTY(int shownPreset READ shownPreset NOTIFY presetsChanged)
        Q_PROPERTY(QStringList tags READ tags NOTIFY inventoryChanged)

        /// "plan" | "review" | "done" | "backups"
        Q_PROPERTY(QString page READ page NOTIFY stateChanged)

        Q_PROPERTY(QVariantList planOperations READ planOperations NOTIFY planChanged)
        Q_PROPERTY(bool hasPlan READ hasPlan NOTIFY planChanged)
        Q_PROPERTY(QString planError READ planError NOTIFY planChanged)
        /// The plan, as the editors show it: kind -> values (see planState()).
        Q_PROPERTY(QVariantMap planState READ planState NOTIFY planChanged)

        Q_PROPERTY(bool hasPreflight READ hasPreflight NOTIFY reviewChanged)
        Q_PROPERTY(QVariantList preflightBlockers READ preflightBlockers NOTIFY reviewChanged)
        Q_PROPERTY(QVariantList preflightWarnings READ preflightWarnings NOTIFY reviewChanged)
        Q_PROPERTY(bool canRewrite READ canRewrite NOTIFY reviewChanged)
        Q_PROPERTY(QString backupRootPath READ backupRootPath NOTIFY reviewChanged)

        Q_PROPERTY(QVariantMap rewriteSummary READ rewriteSummary NOTIFY rewriteChanged)
        Q_PROPERTY(QStringList pushRemotes READ pushRemotes NOTIFY rewriteChanged)
        Q_PROPERTY(QString defaultPushRemote READ defaultPushRemote NOTIFY rewriteChanged)
        Q_PROPERTY(QVariantList pushBranches READ pushBranches NOTIFY rewriteChanged)
        Q_PROPERTY(QVariantList pushResults READ pushResults NOTIFY rewriteChanged)

        Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsChanged)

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

        [[nodiscard]] bool hasInventory() const noexcept { return m_inventory.has_value(); }
        [[nodiscard]] QVariantMap inventorySummary() const;
        [[nodiscard]] HistoryPathListModel* pathModel() noexcept { return &m_pathModel; }
        [[nodiscard]] HistoryPathListModel* pickModel() noexcept { return &m_pickModel; }
        [[nodiscard]] HistoryPathListModel* largeFileModel() noexcept { return &m_largeFileModel; }
        [[nodiscard]] QVariantList identities() const;
        [[nodiscard]] QStringList tags() const;
        [[nodiscard]] QVariantList cleanupPresets() const;
        [[nodiscard]] int shownPreset() const noexcept { return m_shownPreset; }

        [[nodiscard]] QString page() const { return m_page; }
        [[nodiscard]] QVariantList planOperations() const;
        [[nodiscard]] bool hasPlan() const noexcept { return !m_plan.operations.empty(); }
        [[nodiscard]] QString planError() const { return m_planError; }
        [[nodiscard]] QVariantMap planState() const;

        [[nodiscard]] bool hasPreflight() const noexcept { return m_preflight.has_value(); }
        [[nodiscard]] QVariantList preflightBlockers() const;
        [[nodiscard]] QVariantList preflightWarnings() const;
        [[nodiscard]] bool canRewrite() const noexcept { return m_preflight && m_preflight->canProceed() && hasPlan(); }
        [[nodiscard]] QString backupRootPath() const;

        [[nodiscard]] QVariantMap rewriteSummary() const { return m_rewriteSummary; }
        [[nodiscard]] QStringList pushRemotes() const;
        [[nodiscard]] QString defaultPushRemote() const;
        [[nodiscard]] QVariantList pushBranches() const;
        [[nodiscard]] QVariantList pushResults() const { return m_pushResults; }

        [[nodiscard]] QVariantList backups() const;

        using HttpsCredentialResolver = std::function<git::bo::HttpsCredentialLoader(const QString& remoteUrl)>;
        void setHttpsCredentialResolver(HttpsCredentialResolver resolver) { m_httpsCredentialResolver = std::move(resolver); }

        /// Selects the repository; resets everything when it changes.
        Q_INVOKABLE void prepareRepository(const QString& repoPath, const QString& repoName);
        /// Reads the inventory of the history (paths, identities, tags) for the pickers.
        Q_INVOKABLE void loadInventory();
        /// Stops the running task (inventory and checks; a rewrite cannot be interrupted half-way).
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void clearError();

        /// Back/forward navigation between pages (ignored while busy). "review" also runs the preflight.
        Q_INVOKABLE void setPage(const QString& page);

        // --- Plan editing (operations of the same kind are merged) ---
        /// One path or glob per line. `keepOnly` = keep only these paths, else remove them.
        Q_INVOKABLE bool addPathsOperation(bool keepOnly, const QString& lines, bool glob);
        /// "10M", "500 KB", "1.5G", "1048576".
        Q_INVOKABLE bool setStripBlobsBiggerThan(const QString& sizeText);
        /// One literal text per line; empty replacement = "***REMOVED***".
        Q_INVOKABLE bool addReplaceText(const QString& lines, const QString& replacement);
        Q_INVOKABLE bool addRenamePath(const QString& from, const QString& to);
        /// Commits by `oldEmail` (and `oldName` when set) get the new name and/or email.
        Q_INVOKABLE bool addIdentityMapping(const QString& oldName, const QString& oldEmail,
                                            const QString& newName, const QString& newEmail);
        /// One literal text per line, replaced in commit and tag messages.
        Q_INVOKABLE bool addMessageReplacement(const QString& lines, const QString& replacement);
        /// Keeps only `directory`'s history and makes it the root.
        Q_INVOKABLE bool setExtractSubdirectory(const QString& directory);
        /// Moves everything into `directory`.
        Q_INVOKABLE bool setMoveToSubdirectory(const QString& directory);
        Q_INVOKABLE bool setTagRename(const QString& oldPrefix, const QString& newPrefix);
        /// Sets the remove / keep-only operation from the selection of pathModel plus patterns (one per line).
        /// Nothing selected and no pattern = no such operation.
        Q_INVOKABLE bool applyPathSelection(bool keepOnly, const QString& patternLines);
        // --- Cleanup presets ---
        /// Counts what each preset matches in the inventory (done when the presets are shown).
        Q_INVOKABLE void refreshPresetMatches();
        /// Shows only what preset `index` matches in pathModel (-1 = stop).
        Q_INVOKABLE void showPresetMatches(int index);
        /// Adds what preset `index` matches to pathModel's selection (rules to review too when `includeReview`).
        Q_INVOKABLE bool applyPreset(int index, bool includeReview);
        /// Creates (index -1) or changes a user preset: one .gitignore rule per line. Returns its index, or -1.
        Q_INVOKABLE int savePreset(int index, const QString& name, const QString& rules, const QString& reviewRules);
        /// A user copy of preset `index`; returns its index.
        Q_INVOKABLE int duplicatePreset(int index);
        Q_INVOKABLE bool deletePreset(int index);

        /// Size limit for --strip-blobs-bigger-than; empty text = no limit.
        Q_INVOKABLE bool setLargeFileLimit(const QString& sizeText);
        Q_INVOKABLE void removeReplaceText(int index);
        Q_INVOKABLE void removeMessageReplacement(int index);
        Q_INVOKABLE void removeIdentityMapping(int index);
        Q_INVOKABLE void removeRenamePath(int index);
        /// Removes the operation of one kind ("remove", "keep", "strip", "replace", "messages", "identities",
        /// "extract", "nest", "tags", "rename").
        Q_INVOKABLE void removeOperationKind(const QString& kind);
        Q_INVOKABLE void removePlanOperation(int index);
        Q_INVOKABLE void clearPlan();

        /// Runs the preflight checks for the review page.
        Q_INVOKABLE void runPreflight();
        /// Rewrites the history; `typedConfirmation` must equal the repository name.
        Q_INVOKABLE void rewrite(const QString& typedConfirmation);
        Q_INVOKABLE void forcePush(const QString& remote, const QStringList& branches);

        Q_INVOKABLE void refreshBackups();
        /// Restores backup `index`; `typedConfirmation` must equal the repository name.
        Q_INVOKABLE void restoreBackup(int index, const QString& typedConfirmation);
        Q_INVOKABLE bool copyBackupPath(int index) const;

        /// Starts a plan from a secret-scan finding and opens the plan page: removes `filePath` from history,
        /// or replaces `rawSecret` everywhere (kept in memory only, never shown in full).
        bool planFromSecretFinding(const QString& repoPath, const QString& repoName,
                                   const QString& filePath, const std::string& rawSecret);

        /// parseSizeText for QML: bytes, or -1 when the text is not a size.
        Q_INVOKABLE qint64 sizeTextToBytes(const QString& text) const;
        /// "v1.0" with the tag prefix `oldPrefix` replaced by `newPrefix` ("" when it does not start with it).
        Q_INVOKABLE QVariantList previewTagRename(const QString& oldPrefix, const QString& newPrefix) const;
        [[nodiscard]] static std::optional<std::uint64_t> parseSizeText(const QString& text);

        [[nodiscard]] static QString formatBytes(std::uint64_t bytes);

    signals:
        void stateChanged();
        void progressChanged();
        void inventoryChanged();
        void planChanged();
        void reviewChanged();
        void rewriteChanged();
        void backupsChanged();
        void presetsChanged();
        /// The repository's refs changed (rewrite, restore or rollback): views must reload it.
        void repositoryRewritten();

    protected:
        /// Runs `work` on the worker thread, then `done(result)` on the GUI thread unless superseded.
        template <typename Result>
        void runTask(const QString& task,
                     const QString& initialMessage,
                     std::function<Result(std::stop_token, plugins::bo::HistoryRewriteProgressCallback)> work,
                     std::function<void(Result&&)> done);

        void finishTask();
        void setError(const plugins::bo::PluginError& error);
        void syncPathSelectionFromPlan();
        void reloadPresets();
        [[nodiscard]] bool presetMatchesReady() const noexcept;
        /// User presets of m_presets (no .gitignore, no built-in) saved through the service.
        bool saveUserPresets(std::vector<plugins::bo::CleanupPreset> user);
        void resetInventory();
        void setPlanError(const QString& message);
        bool commitPlan(plugins::bo::RewritePlan candidate);
        [[nodiscard]] bool confirmationMatches(const QString& typed);

        plugins::bl::HistoryRewriteService& m_service;

        QString m_repositoryPath;
        QString m_repositoryName;
        QString m_busyTask;
        QString m_progressMessage;
        qint64 m_liveElapsedMs = 0;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::HistoryInventory> m_inventory;
        HistoryPathListModel m_pathModel;
        HistoryPathListModel m_pickModel;
        HistoryPathListModel m_largeFileModel;
        /// .gitignore of the repository (when it has one), then the service's presets.
        std::vector<plugins::bo::CleanupPreset> m_presets;
        /// Same order as m_presets; empty until refreshPresetMatches.
        std::vector<HistoryPathListModel::PresetMatch> m_presetMatches;
        int m_shownPreset = -1;

        QString m_page = QStringLiteral("plan");
        plugins::bo::RewritePlan m_plan;
        QString m_planError;
        std::optional<plugins::bo::RewritePreflight> m_preflight;
        std::optional<plugins::bo::RewriteOutcome> m_outcome;
        QVariantMap m_rewriteSummary;
        QVariantList m_pushResults;
        std::vector<plugins::bo::BackupInfo> m_backups;
        HttpsCredentialResolver m_httpsCredentialResolver;

        QTimer m_elapsedTimer;
        QElapsedTimer m_taskClock;
        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;

    private:
        void stopWorker();
    };
} // namespace gf::desktop
