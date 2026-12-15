#pragma once

#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/secret_check.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

namespace gf::git::ports
{
    class IGitCommandExecutor;
}

namespace gf::plugins::bl
{
    class SecretScanService;
}

namespace gf::desktop
{
    class SettingsViewModel;

    /// Preview of what an AI commit action would read (task 7.2c), without any model: the evidence pack of the
    /// staged changes, its coverage, the files left out, the commit style and the secret check.
    ///
    /// Nothing runs on its own: no analysis when a repository opens or the staging changes. Only open() and
    /// refresh(), started by the user, run git, on a worker; markStale() only records that the staging moved.
    /// Every start asks AiAccessPolicy first, and switching AI off (globally or for the repository) drops the
    /// preview and stops the worker.
    class AiEvidencePreviewViewModel final : public QObject
    {
        Q_OBJECT

        /// The global AI switch: the entry points show only when it is on. availabilityChanged also fires when a
        /// repository mode changes, so isAvailableFor() must be asked again.
        Q_PROPERTY(bool aiEnabled READ aiEnabled NOTIFY availabilityChanged)
        Q_PROPERTY(QString repositoryPath READ repositoryPath NOTIFY stateChanged)
        /// Mode for the open repository: "send_with_confirmation", "local_only" or "" (not open / not allowed).
        Q_PROPERTY(QString mode READ mode NOTIFY stateChanged)
        Q_PROPERTY(bool isBuilding READ isBuilding NOTIFY stateChanged)
        Q_PROPERTY(bool hasPack READ hasPack NOTIFY stateChanged)
        /// The staging changed after the preview was built (the view offers a refresh, nothing reruns by itself).
        Q_PROPERTY(bool stale READ stale NOTIFY stateChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)

        Q_PROPERTY(int stagedFiles READ stagedFiles NOTIFY stateChanged)
        Q_PROPERTY(int evidenceFiles READ evidenceFiles NOTIFY stateChanged)
        Q_PROPERTY(int metadataOnlyFiles READ metadataOnlyFiles NOTIFY stateChanged)
        Q_PROPERTY(int excludedFiles READ excludedFiles NOTIFY stateChanged)
        /// "14 files staged, 6 with excerpts, 8 metadata only"
        Q_PROPERTY(QString coverageText READ coverageText NOTIFY stateChanged)
        Q_PROPERTY(int estimatedTokens READ estimatedTokens NOTIFY stateChanged)
        Q_PROPERTY(int budgetTokens READ budgetTokens NOTIFY stateChanged)
        /// The inventory as the model reads it (file listing, or a summary by folder for large changes).
        Q_PROPERTY(QString headerText READ headerText NOTIFY stateChanged)
        /// [{path, kind: "evidence" | "metadata" | "excluded", added, removed, binary}]
        Q_PROPERTY(QVariantList files READ files NOTIFY stateChanged)
        /// [{path, excerptId, location, text, pinned, omitted: false}] in the order of the pack
        Q_PROPERTY(QVariantList excerpts READ excerpts NOTIFY stateChanged)
        /// Candidates left out for lack of space: [{path, excerptId, location, text, pinned: false, omitted: true}]
        Q_PROPERTY(QVariantList omittedExcerpts READ omittedExcerpts NOTIFY stateChanged)
        /// {sampled, conventional, expectBody, expectScope, suggestedScope, frequentScope, types, language,
        ///  medianSubjectLength}
        Q_PROPERTY(QVariantMap style READ style NOTIFY stateChanged)

        /// "not_needed" (Local only), "not_scanned" (no Gitleaks), "clear", "blocked", "failed"
        Q_PROPERTY(QString secretState READ secretState NOTIFY stateChanged)
        Q_PROPERTY(QString secretMessage READ secretMessage NOTIFY stateChanged)
        /// [{path, startLine, endLine, ruleId, description}]
        Q_PROPERTY(QVariantList secretFindings READ secretFindings NOTIFY stateChanged)
        Q_PROPERTY(bool secretsAcknowledged READ secretsAcknowledged NOTIFY stateChanged)
        /// The pack could leave the device now (mode, scan and "Send anyway" all agree). Used by task 7.3.
        Q_PROPERTY(bool externalSendAllowed READ externalSendAllowed NOTIFY stateChanged)

    public:
        /// `scanner` may be null (no Gitleaks support).
        AiEvidencePreviewViewModel(git::ports::IGitCommandExecutor& git, const SettingsViewModel& settings,
                                   const plugins::bl::SecretScanService* scanner, QObject* parent = nullptr);
        ~AiEvidencePreviewViewModel() override;

        AiEvidencePreviewViewModel(const AiEvidencePreviewViewModel&) = delete;
        AiEvidencePreviewViewModel& operator=(const AiEvidencePreviewViewModel&) = delete;

        [[nodiscard]] bool aiEnabled() const;
        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString mode() const { return m_mode; }
        [[nodiscard]] bool isBuilding() const noexcept { return m_isBuilding; }
        [[nodiscard]] bool hasPack() const noexcept { return m_pack.has_value(); }
        [[nodiscard]] bool stale() const noexcept { return m_stale; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] int stagedFiles() const noexcept;
        [[nodiscard]] int evidenceFiles() const noexcept;
        [[nodiscard]] int metadataOnlyFiles() const noexcept;
        [[nodiscard]] int excludedFiles() const noexcept;
        [[nodiscard]] QString coverageText() const;
        [[nodiscard]] int estimatedTokens() const noexcept;
        [[nodiscard]] int budgetTokens() const noexcept;
        [[nodiscard]] QString headerText() const;
        [[nodiscard]] QVariantList files() const;
        [[nodiscard]] QVariantList excerpts() const;
        [[nodiscard]] QVariantList omittedExcerpts() const;
        [[nodiscard]] QVariantMap style() const;
        [[nodiscard]] QString secretState() const;
        [[nodiscard]] QString secretMessage() const { return m_secretMessage; }
        [[nodiscard]] QVariantList secretFindings() const;
        [[nodiscard]] bool secretsAcknowledged() const noexcept { return m_secretOverride.has_value(); }
        [[nodiscard]] bool externalSendAllowed() const;

        /// Whether AI analysis is allowed for `repositoryId` (AI on and the repository not Disabled).
        Q_INVOKABLE bool isAvailableFor(const QString& repositoryId) const;
        /// Builds the preview of the staged changes of `repositoryPath`; false (and no git) when not allowed.
        Q_INVOKABLE bool open(const QString& repositoryPath, const QString& repositoryId);
        /// Builds again with the current staging, keeping the user's included excerpts.
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        /// Drops the preview (the view closed): stops the worker and forgets the content.
        Q_INVOKABLE void close();
        /// The staging may have changed: flags the preview, runs nothing.
        Q_INVOKABLE void markStale();
        /// Includes an excerpt that was left out (from omittedExcerpts) and rebuilds within the budget.
        Q_INVOKABLE void includeExcerpt(const QString& path, int excerptId);
        /// Gives an included excerpt back to the automatic selection and rebuilds.
        Q_INVOKABLE void removeInclusion(const QString& path, int excerptId);
        /// "Send anyway": accepts the current findings for the current content only.
        Q_INVOKABLE bool acknowledgeSecrets();

    signals:
        void availabilityChanged();
        void stateChanged();

    private:
        struct BuildResult;

        void start();
        void stopWorker();
        void clear();
        void applyResult(BuildResult result);
        void onPreferencesChanged();
        [[nodiscard]] bool allowedNow(int capability) const;

        git::ports::IGitCommandExecutor& m_git;
        const SettingsViewModel& m_settings;
        const plugins::bl::SecretScanService* m_scanner;

        QString m_repositoryPath;
        QString m_repositoryId;
        QString m_mode;
        bool m_isBuilding = false;
        bool m_stale = false;
        QString m_errorMessage;
        std::vector<ai::bo::ExcerptRef> m_pinned;
        std::optional<ai::bo::EvidencePack> m_pack;
        ai::bo::CommitStyleProfile m_style;
        ai::bo::SecretCheck m_secretCheck;
        bool m_secretNeeded = false;
        QString m_secretMessage;
        std::optional<ai::bo::SecretOverride> m_secretOverride;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_worker;
    };
} // namespace gf::desktop
