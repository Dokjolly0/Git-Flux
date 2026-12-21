#pragma once

#include "core/modules/ai/bl/local_context_planner.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_split.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/draft_review.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/secret_check.hpp"
#include "core/modules/ai/bo/selection_explanation.hpp"
#include "desktop/i18n/lazy_text.hpp"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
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

namespace gf::ai::ports
{
    class IHttpTransport;
    class ILocalEngineRunner;
}

namespace gf::ai::bl
{
    struct DigestCache;
    struct GenerationInput;
    struct PreparedSend;
}

namespace gf::infra::security
{
    class CryptoVault;
}

namespace gf::desktop
{
    class SettingsViewModel;
    class LocalEngineViewModel;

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
        /// The pack could leave the device now (mode, scan and "Send anyway" all agree).
        Q_PROPERTY(bool externalSendAllowed READ externalSendAllowed NOTIFY stateChanged)

        // Generation with the configured provider (task 7.3). Flow: prepareSend() shows the exact content and the
        // destination ("confirm"), confirmSend() sends what was shown ("generating"), the answer is a proposal
        // ("proposal") that changes the draft only through applyProposal().
        /// Optional sentence on why the change was made; part of the approved content.
        Q_PROPERTY(QString note READ note WRITE setNote NOTIFY sendStateChanged)
        /// "auto", "en" or "it"
        Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY sendStateChanged)
        /// Endpoint URL and model are set and valid.
        Q_PROPERTY(bool providerReady READ providerReady NOTIFY sendStateChanged)
        /// "host[:port] · model"
        Q_PROPERTY(QString destinationText READ destinationText NOTIFY sendStateChanged)
        /// A send may be prepared now: externalSendAllowed and providerReady.
        Q_PROPERTY(bool canSend READ canSend NOTIFY sendStateChanged)
        /// "Send without confirmation" applies: the repository uses it and the provider is the approved destination.
        /// A send with secret findings still shows the confirmation.
        Q_PROPERTY(bool sendsWithoutConfirmation READ sendsWithoutConfirmation NOTIFY sendStateChanged)
        /// The repository uses "Send without confirmation" but the provider changed since it was approved.
        Q_PROPERTY(bool confirmationSuspended READ confirmationSuspended NOTIFY sendStateChanged)
        /// The last send skipped the confirmation; sendText still holds what was sent.
        Q_PROPERTY(bool sentWithoutConfirmation READ sentWithoutConfirmation NOTIFY sendStateChanged)
        /// "" (preview), "confirm", "generating", "proposal" (a message), "review" (a draft check) or "explanation"
        Q_PROPERTY(QString sendPhase READ sendPhase NOTIFY sendStateChanged)
        /// The repository of the current generation, with the dialog open or detached.
        Q_PROPERTY(QString busyRepositoryPath READ busyRepositoryPath NOTIFY sendStateChanged)
        Q_PROPERTY(bool detached READ detached NOTIFY sendStateChanged)
        Q_PROPERTY(bool aiQuickGenerate READ aiQuickGenerate NOTIFY aiQuickGenerateChanged)
        /// The content to approve, as readable text (instructions, then data), its size and URL.
        Q_PROPERTY(QString sendText READ sendText NOTIFY sendStateChanged)
        Q_PROPERTY(int sendBytes READ sendBytes NOTIFY sendStateChanged)
        Q_PROPERTY(QString sendUrl READ sendUrl NOTIFY sendStateChanged)
        Q_PROPERTY(bool sendsApiKey READ sendsApiKey NOTIFY sendStateChanged)
        Q_PROPERTY(QString sendError READ sendError NOTIFY sendStateChanged)
        Q_PROPERTY(QString proposalSubject READ proposalSubject NOTIFY sendStateChanged)
        Q_PROPERTY(QString proposalBody READ proposalBody NOTIFY sendStateChanged)
        /// The draft in the commit box when the dialog opened, for the comparison.
        Q_PROPERTY(QString draftSubject READ draftSubject NOTIFY sendStateChanged)
        Q_PROPERTY(QString draftBody READ draftBody NOTIFY sendStateChanged)

        // "Check the draft" (task 7b.1): the same pack, consent and phases, with the draft of the commit box as part of
        // the approved content. The answer is a review ("review"): findings that GitFlux checked, and, when some
        // statements are unsupported, the draft without them, offered through proposalSubject/proposalBody and
        // applyProposal(). The draft is never changed by the review.
        /// "message" (write a message), "review" (check the draft) or "split" (assess two commits) for the staging;
        /// always "explain" for a selection.
        /// Changing it drops the previous result.
        Q_PROPERTY(QString task READ task WRITE setTask NOTIFY sendStateChanged)
        /// The commit box has a subject to check.
        Q_PROPERTY(bool hasDraft READ hasDraft NOTIFY sendStateChanged)
        /// GitFlux's own check, without a model: files the draft names that are not staged. Same rows as
        /// reviewFindings.
        Q_PROPERTY(QVariantList draftChecks READ draftChecks NOTIFY sendStateChanged)
        /// [{kind: "unsupported" | "missing" | "unknown_file", quote, path, reason, fromGitFlux}]
        Q_PROPERTY(QVariantList reviewFindings READ reviewFindings NOTIFY sendStateChanged)
        /// Parts of the answer GitFlux dropped because they did not check out.
        Q_PROPERTY(int reviewDiscarded READ reviewDiscarded NOTIFY sendStateChanged)
        /// The installed local model finds invented statements reliably enough (LocalModel::checksDrafts).
        Q_PROPERTY(bool localReviewReliable READ localReviewReliable NOTIFY sendStateChanged)
        /// Statements of the draft with no verdict backed by a staged file (past the limit, skipped, no evidence).
        Q_PROPERTY(int reviewUnchecked READ reviewUnchecked NOTIFY sendStateChanged)

        // "Assess two commits" (task 7b.4): the same pack, consent and phases as a message. The answer ("split") is a
        // proposal of two groups of whole staged files, checked by GitFlux against the staging. highlightGroup() shows a
        // group's files in the staging list; nothing stages, unstages or commits for it.
        /// At least two staged files the model may see: a split by file is possible.
        Q_PROPERTY(bool canSplitFiles READ canSplitFiles NOTIFY stateChanged)
        /// "together", "split", "unclear" (a split that did not check out) or "" (no answer).
        Q_PROPERTY(QString splitVerdict READ splitVerdict NOTIFY sendStateChanged)
        /// Why the changes belong together, or why the groups are independent.
        Q_PROPERTY(QString splitReason READ splitReason NOTIFY sendStateChanged)
        /// [{paths: [..], reason, onlyTests}] for a split: two groups, no file in both. onlyTests: a group of test files
        /// alone, which usually belong with the code they test.
        Q_PROPERTY(QVariantList splitGroups READ splitGroups NOTIFY sendStateChanged)
        /// Staged files the model saw but put in no group.
        Q_PROPERTY(QStringList splitUnassigned READ splitUnassigned NOTIFY sendStateChanged)
        /// Staged files the model never saw (excluded by name, or too many files).
        Q_PROPERTY(QStringList splitNotShown READ splitNotShown NOTIFY sendStateChanged)
        Q_PROPERTY(int splitDiscarded READ splitDiscarded NOTIFY sendStateChanged)
        /// The installed local model finds independent groups reliably enough (LocalModel::assessesSplits).
        Q_PROPERTY(bool localSplitReliable READ localSplitReliable NOTIFY sendStateChanged)
        /// The group whose files are highlighted (0 or 1), or -1.
        Q_PROPERTY(int highlightedGroup READ highlightedGroup NOTIFY sendStateChanged)
        /// The highlighted group's paths, for the staging list of the same repository.
        Q_PROPERTY(QStringList highlightedFiles READ highlightedFiles NOTIFY sendStateChanged)

        // "Explain selection" (task 7b.2): an instance opened with openCommit() or openHunk() reads only that
        // selection, never the staging, and its only task is "explain". The answer ("explanation") ties every line to
        // an excerpt, so openLine() can show it in the diff; the test files are GitFlux's, never tests that ran.
        /// "staging" (open()) or "selection" (openCommit(), openHunk())
        Q_PROPERTY(QString source READ source NOTIFY stateChanged)
        /// "commit", "hunk" or "range"; empty for the staging.
        Q_PROPERTY(QString selectionKind READ selectionKind NOTIFY stateChanged)
        /// Where a hunk comes from: "staged", "unstaged" or "commit"; "commit" for a commit, "range" for a range.
        Q_PROPERTY(QString selectionSource READ selectionSource NOTIFY stateChanged)
        /// The commit of the selection (full id), for a commit or a hunk of a commit.
        Q_PROPERTY(QString selectionCommit READ selectionCommit NOTIFY stateChanged)
        /// A hunk's file.
        Q_PROPERTY(QString selectionPath READ selectionPath NOTIFY stateChanged)
        /// The selection in words: "Commit 1a2b3c4 against its parent 5d6e7f8", "One block of a.cpp, staged changes".
        Q_PROPERTY(QString selectionText READ selectionText NOTIFY stateChanged)
        /// Parents of the selected commit: [{id, shortId}]; more than one for a merge.
        Q_PROPERTY(QVariantList parents READ parents NOTIFY stateChanged)
        /// The parent the commit is compared with (full id); empty for a root commit or a hunk not from a commit. For a
        /// range: where the branch left the base.
        Q_PROPERTY(QString parent READ parent NOTIFY stateChanged)

        // "Summarize before push" (task 7b.3): an instance opened with openRange() reads the commits of a local branch
        // after a base, resolved from local refs only: GitFlux never fetches or pushes for it. The range is shown
        // before any model runs; the answer has the same format as an explanation.
        /// [{ref, name, shortId, kind: "upstream" | "remote_default" | "local_default"}]: what the branch can be
        /// compared with.
        Q_PROPERTY(QVariantList rangeBases READ rangeBases NOTIFY stateChanged)
        /// The full ref of the base in use.
        Q_PROPERTY(QString rangeBase READ rangeBase NOTIFY stateChanged)
        /// The range's commits, oldest first, at most 50: [{id, shortId, subject}].
        Q_PROPERTY(QVariantList rangeCommits READ rangeCommits NOTIFY stateChanged)
        Q_PROPERTY(int rangeTotal READ rangeTotal NOTIFY stateChanged)
        /// "present", "not_fetched" (configured, no local copy) or "not_set"; empty before the range is read.
        Q_PROPERTY(QString upstreamState READ upstreamState NOTIFY stateChanged)
        Q_PROPERTY(QString upstreamName READ upstreamName NOTIFY stateChanged)
        /// What the range is compared with, in words, and why when it is not the upstream.
        Q_PROPERTY(QString upstreamNotice READ upstreamNotice NOTIFY stateChanged)
        /// Test files of the selection, found by GitFlux from their paths: [{path, added, removed}]. Changed, not run.
        Q_PROPERTY(QVariantList testFiles READ testFiles NOTIFY stateChanged)
        Q_PROPERTY(QString explanationSummary READ explanationSummary NOTIFY sendStateChanged)
        /// [{kind: "change" | "check", text, path, line, oldSide, newLine, excerpt}] in the order of the diff, changes
        /// first. `line` is on the old side for an excerpt that only removes lines.
        Q_PROPERTY(QVariantList explanationItems READ explanationItems NOTIFY sendStateChanged)
        /// Lines of the answer GitFlux dropped: no excerpt of the selection, or a claim that tests ran or passed.
        Q_PROPERTY(int explanationDiscarded READ explanationDiscarded NOTIFY sendStateChanged)
        Q_PROPERTY(int explanationTestClaims READ explanationTestClaims NOTIFY sendStateChanged)

        // Generation with the managed local engine (task 7.5c): nothing leaves the device, so there is no
        // confirmation step and Local only repositories may use it. Same phases: "generating", then "proposal".
        /// Worker and model are installed.
        Q_PROPERTY(bool localReady READ localReady NOTIFY sendStateChanged)
        /// A local generation may start now: a fresh pack, the repository allows local inference, localReady.
        Q_PROPERTY(bool canGenerateLocally READ canGenerateLocally NOTIFY sendStateChanged)
        /// The running or last generation was local.
        Q_PROPERTY(bool generatingLocally READ generatingLocally NOTIFY sendStateChanged)
        /// While generating locally: "loading", "reading" (the prompt), "writing" (the answer).
        Q_PROPERTY(QString localStage READ localStage NOTIFY sendStateChanged)
        /// Share of the prompt read, 0..1.
        Q_PROPERTY(double localProgress READ localProgress NOTIFY sendStateChanged)
        /// Parts a local commit message would read the staging in first (task 7.8); 0 when one pack is enough.
        Q_PROPERTY(int localDigestParts READ localDigestParts NOTIFY stateChanged)
        /// While a digest runs: its parts, and the part being read from 1 (localParts + 1: the message itself).
        Q_PROPERTY(int localParts READ localParts NOTIFY sendStateChanged)
        Q_PROPERTY(int localPart READ localPart NOTIFY sendStateChanged)
        /// Seconds left, from the parts already read; -1 until the first part is done.
        Q_PROPERTY(int localRemainingSeconds READ localRemainingSeconds NOTIFY sendStateChanged)
        /// The pack was planned for a GPU, or the last local answer ran on one (task 7.9); false on the processor
        /// or without an engine.
        Q_PROPERTY(bool localOnGpu READ localOnGpu NOTIFY sendStateChanged)
        /// The local model that would answer (task 7.9), e.g. "Qwen3 4B"; empty without an engine.
        Q_PROPERTY(QString localModelName READ localModelName NOTIFY sendStateChanged)
        /// Where it would run: the GPU's name from the probe, "cpu", or empty when unknown (no probe).
        Q_PROPERTY(QString localDevice READ localDevice NOTIFY sendStateChanged)
        /// The context the pack was planned for, in tokens; the model's own without a plan.
        Q_PROPERTY(int localContextTokens READ localContextTokens NOTIFY sendStateChanged)
        /// The last local answer came from the processor after the GPU failed.
        Q_PROPERTY(bool localFellBack READ localFellBack NOTIFY sendStateChanged)

    public:
        /// `scanner` may be null (no Gitleaks support). Without `transport` (and `vault` for a stored key) the
        /// preview works but nothing can be sent.
        AiEvidencePreviewViewModel(git::ports::IGitCommandExecutor& git, const SettingsViewModel& settings,
                                   const plugins::bl::SecretScanService* scanner,
                                   ai::ports::IHttpTransport* transport = nullptr,
                                   const infra::security::CryptoVault* vault = nullptr, QObject* parent = nullptr);
        ~AiEvidencePreviewViewModel() override;

        AiEvidencePreviewViewModel(const AiEvidencePreviewViewModel&) = delete;
        AiEvidencePreviewViewModel& operator=(const AiEvidencePreviewViewModel&) = delete;

        [[nodiscard]] bool aiEnabled() const;
        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString mode() const { return m_mode; }
        [[nodiscard]] bool isBuilding() const noexcept { return m_isBuilding; }
        [[nodiscard]] bool hasPack() const noexcept { return m_pack.has_value(); }
        [[nodiscard]] bool stale() const noexcept { return m_stale; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage.text(); }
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
        [[nodiscard]] QString secretMessage() const { return m_secretMessage.text(); }
        [[nodiscard]] QVariantList secretFindings() const;
        [[nodiscard]] bool secretsAcknowledged() const noexcept { return m_secretOverride.has_value(); }
        [[nodiscard]] bool externalSendAllowed() const;
        [[nodiscard]] QString note() const { return m_note; }
        void setNote(const QString& note);
        [[nodiscard]] QString language() const { return m_language; }
        void setLanguage(const QString& language);
        [[nodiscard]] bool providerReady() const;
        [[nodiscard]] QString destinationText() const;
        [[nodiscard]] bool canSend() const;
        [[nodiscard]] bool sendsWithoutConfirmation() const;
        [[nodiscard]] bool confirmationSuspended() const;
        [[nodiscard]] bool sentWithoutConfirmation() const noexcept { return m_sentWithoutConfirmation; }
        [[nodiscard]] QString sendPhase() const { return m_sendPhase; }
        [[nodiscard]] QString busyRepositoryPath() const;
        [[nodiscard]] bool detached() const noexcept { return m_detached; }
        [[nodiscard]] bool aiQuickGenerate() const;
        [[nodiscard]] QString sendText() const;
        [[nodiscard]] int sendBytes() const;
        [[nodiscard]] QString sendUrl() const;
        [[nodiscard]] bool sendsApiKey() const;
        [[nodiscard]] QString sendError() const { return m_sendError.text(); }
        [[nodiscard]] QString proposalSubject() const { return m_proposalSubject; }
        [[nodiscard]] QString proposalBody() const { return m_proposalBody; }
        [[nodiscard]] QString draftSubject() const { return m_draftSubject; }
        [[nodiscard]] QString draftBody() const { return m_draftBody; }
        [[nodiscard]] QString task() const { return m_task; }
        void setTask(const QString& task);
        [[nodiscard]] bool hasDraft() const { return !m_draftSubject.trimmed().isEmpty(); }
        [[nodiscard]] QVariantList draftChecks() const;
        [[nodiscard]] QVariantList reviewFindings() const;
        [[nodiscard]] int reviewDiscarded() const noexcept { return m_review ? static_cast<int>(m_review->discarded) : 0; }
        [[nodiscard]] bool localReviewReliable() const;
        [[nodiscard]] int reviewUnchecked() const noexcept { return m_review ? static_cast<int>(m_review->unchecked) : 0; }
        [[nodiscard]] bool canSplitFiles() const;
        [[nodiscard]] QString splitVerdict() const;
        [[nodiscard]] QString splitReason() const { return m_split ? QString::fromStdString(m_split->reason) : QString(); }
        [[nodiscard]] QVariantList splitGroups() const;
        [[nodiscard]] QStringList splitUnassigned() const;
        [[nodiscard]] QStringList splitNotShown() const;
        [[nodiscard]] bool localSplitReliable() const;
        [[nodiscard]] int splitDiscarded() const noexcept { return m_split ? static_cast<int>(m_split->discarded) : 0; }
        [[nodiscard]] int highlightedGroup() const noexcept { return m_highlightedGroup; }
        [[nodiscard]] QStringList highlightedFiles() const;
        [[nodiscard]] QString source() const { return m_selection ? QStringLiteral("selection") : QStringLiteral("staging"); }
        [[nodiscard]] QString selectionKind() const;
        [[nodiscard]] QString selectionSource() const;
        [[nodiscard]] QString selectionCommit() const;
        [[nodiscard]] QString selectionPath() const;
        [[nodiscard]] QString selectionText() const;
        [[nodiscard]] QVariantList parents() const;
        [[nodiscard]] QString parent() const;
        [[nodiscard]] QVariantList testFiles() const;
        [[nodiscard]] QVariantList rangeBases() const;
        [[nodiscard]] QString rangeBase() const;
        [[nodiscard]] QVariantList rangeCommits() const;
        [[nodiscard]] int rangeTotal() const noexcept;
        [[nodiscard]] QString upstreamState() const;
        [[nodiscard]] QString upstreamName() const;
        [[nodiscard]] QString upstreamNotice() const;
        [[nodiscard]] QString explanationSummary() const;
        [[nodiscard]] QVariantList explanationItems() const;
        [[nodiscard]] int explanationDiscarded() const noexcept { return m_explanation ? static_cast<int>(m_explanation->discarded) : 0; }
        [[nodiscard]] int explanationTestClaims() const noexcept { return m_explanation ? static_cast<int>(m_explanation->testClaims) : 0; }
        [[nodiscard]] bool localReady() const;
        [[nodiscard]] bool canGenerateLocally() const;
        [[nodiscard]] bool generatingLocally() const noexcept { return m_local; }
        [[nodiscard]] QString localStage() const { return m_localStage; }
        [[nodiscard]] double localProgress() const noexcept { return m_localProgress; }
        [[nodiscard]] int localDigestParts() const;
        [[nodiscard]] int localParts() const noexcept { return m_localParts; }
        [[nodiscard]] int localPart() const noexcept { return m_localPart; }
        [[nodiscard]] int localRemainingSeconds() const noexcept { return m_localRemainingSeconds; }
        [[nodiscard]] bool localOnGpu() const;
        [[nodiscard]] QString localModelName() const;
        [[nodiscard]] QString localDevice() const;
        [[nodiscard]] int localContextTokens() const;
        [[nodiscard]] bool localFellBack() const;

        /// Connects the managed local engine; both may stay null (no local generation).
        void setLocalEngine(LocalEngineViewModel* engine, ai::ports::ILocalEngineRunner* runner);

        /// Whether AI analysis is allowed for `repositoryId` (AI on and the repository not Disabled).
        Q_INVOKABLE bool isAvailableFor(const QString& repositoryId) const;
        /// The language changed: messages are translated on read, so notifying is enough.
        void retranslate();
        /// Builds the preview of the staged changes of `repositoryPath`; false (and no git) when not allowed.
        Q_INVOKABLE bool open(const QString& repositoryPath, const QString& repositoryId);
        /// "Explain selection" of a commit (full id) against its first parent; false (and no git) when not allowed.
        Q_INVOKABLE bool openCommit(const QString& repositoryPath, const QString& repositoryId, const QString& commit);
        /// "Explain selection" of one hunk: {source: "staged" | "unstaged" | "commit", commit, path, oldPath,
        /// oldStart, oldCount, newStart, newCount} as its "@@" line reads. Only the changed lines inside it are read.
        Q_INVOKABLE bool openHunk(const QString& repositoryPath, const QString& repositoryId, const QVariantMap& hunk);
        /// Compares the commit with another of its parents (a merge) and builds again.
        Q_INVOKABLE void setParent(const QString& parentId);
        /// "Summarize before push" of local `branch`: its commits after the local copy of its upstream, else after the
        /// remote's or the local main branch; false (and no git) when not allowed.
        Q_INVOKABLE bool openRange(const QString& repositoryPath, const QString& repositoryId, const QString& branch);
        /// Compares the branch with another of rangeBases (its `ref`) and builds again.
        Q_INVOKABLE void setBase(const QString& ref);
        /// Highlights the files of group `index` of splitGroups in the staging list; the same index again, or -1, clears.
        Q_INVOKABLE void highlightGroup(int index);
        /// The assessment as plain text, to copy.
        Q_INVOKABLE QString splitText() const;
        /// Emits lineRequested for item `index` of explanationItems.
        Q_INVOKABLE bool openLine(int index);
        /// The explanation as plain text, to copy into a review.
        Q_INVOKABLE QString explanationText() const;
        /// Builds again with the current staging, keeping the user's included excerpts.
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        /// A running commit message continues in the background. Other tasks stop when their dialog closes.
        Q_INVOKABLE void close();
        /// Builds the staged context and generates locally or via an approved provider when possible.
        Q_INVOKABLE bool generateQuickly(const QString& repositoryPath, const QString& repositoryId,
                                         const QString& draftSubject, const QString& draftBody);
        /// The staging may have changed: flags the preview, runs nothing.
        Q_INVOKABLE void markStale();
        /// Includes an excerpt that was left out (from omittedExcerpts) and rebuilds within the budget.
        Q_INVOKABLE void includeExcerpt(const QString& path, int excerptId);
        /// Gives an included excerpt back to the automatic selection and rebuilds.
        Q_INVOKABLE void removeInclusion(const QString& path, int excerptId);
        /// "Send anyway": accepts the current findings for the current content only.
        Q_INVOKABLE bool acknowledgeSecrets();

        /// The draft of the commit box, shown next to the proposal. Never changed by the view model.
        Q_INVOKABLE void setCurrentDraft(const QString& subject, const QString& body);
        /// Shows what would be sent and where ("confirm"). False when sending is not possible now (sendError says why).
        Q_INVOKABLE bool prepareSend();
        /// Sends exactly the content shown by prepareSend().
        Q_INVOKABLE bool confirmSend();
        /// Asks again with the approved content; if anything changed it goes back to "confirm".
        Q_INVOKABLE bool regenerate();
        /// Generates with the local engine; false (sendError says why) when it cannot start now.
        Q_INVOKABLE bool generateLocally();
        /// Stops a running request, or leaves the confirmation: back to the preview, draft untouched.
        Q_INVOKABLE void cancelSend();
        Q_INVOKABLE void discardProposal();
        /// "Use subject" (includeBody false) or "Use message": emits proposalAccepted for the dialog's repository.
        Q_INVOKABLE bool applyProposal(bool includeBody);

    signals:
        void availabilityChanged();
        void stateChanged();
        void sendStateChanged();
        /// The user took the proposal for `repositoryPath`: replace the subject, and the body when `includeBody`.
        void proposalAccepted(const QString& repositoryPath, const QString& subject, const QString& body, bool includeBody);
        /// A generation in the background failed; `message` says why.
        void backgroundFailed(const QString& repositoryPath, const QString& message);
        void aiQuickGenerateChanged();
        /// The context is ready to preview before generating for this repository.
        void previewNeeded(const QString& repositoryPath, const QString& repositoryId);
        /// The user followed a link of the explanation: show `path` in the selection's diff at new-side line
        /// `newLine` (for removed lines, the line they come before). `source` and `commit` as selectionSource and
        /// selectionCommit.
        void lineRequested(const QString& repositoryPath, const QString& source, const QString& commit, const QString& path,
                           int newLine);

    private:
        struct BuildResult;

        void start();
        void stopWorker();
        void clear();
        void applyResult(BuildResult result);
        void onPreferencesChanged();
        [[nodiscard]] bool allowedNow(int capability) const;
        [[nodiscard]] ai::bl::GenerationInput generationInput() const;
        void startGeneration(const std::string& approvalKey);
        /// What a request returns: a message, the review of the draft or the explanation of a selection.
        struct Answer
        {
            std::optional<ai::bo::CommitProposal> proposal;
            std::optional<ai::bo::DraftReview> review;
            std::optional<ai::bo::SelectionExplanation> explanation{};
            std::optional<ai::bo::CommitSplit> split{};
        };
        bool openSelection(const QString& repositoryPath, const QString& repositoryId, ai::bo::EvidenceRequest request,
                           ai::bo::ExplainSelection selection);
        void finishGeneration(std::expected<Answer, ai::bo::ProviderError> result, bool keyUnreadable);
        /// The phase to go back to after a cancel or an error: the last result, if any.
        [[nodiscard]] QString restingPhase() const;
        /// sendsWithoutConfirmation() and no secret finding in the content (accepted findings are shown again).
        [[nodiscard]] bool skipsConfirmationNow() const;
        [[nodiscard]] bool reviewing() const { return m_task == QStringLiteral("review"); }
        [[nodiscard]] bool splitting() const { return m_task == QStringLiteral("split") && !m_selection; }
        [[nodiscard]] bool explaining() const { return m_selection.has_value(); }
        [[nodiscard]] bool rangeMode() const { return m_selection && m_selection->kind == ai::bo::ExplainSelection::Kind::Range; }
        /// A request can be made of the current pack: a draft to review, changed lines to explain.
        [[nodiscard]] bool taskReady() const;
        void stopSendWorker();
        void resetSend();
        /// Content, destination or permissions changed: an approval waiting for confirmation is void.
        void invalidateApproval();
        /// close() without a background: stops everything and forgets the content.
        void closeNow();
        void failInBackground(const QString& message);
        bool beginStagingPreview(const QString& repositoryPath, const QString& repositoryId);
        void continueQuickly();
        bool startLocalGeneration(bool summarizeInParts);

        git::ports::IGitCommandExecutor& m_git;
        const SettingsViewModel& m_settings;
        const plugins::bl::SecretScanService* m_scanner;

        QString m_repositoryPath;
        QString m_repositoryId;
        QString m_mode;
        bool m_isBuilding = false;
        bool m_stale = false;
        LazyText m_errorMessage;
        std::vector<ai::bo::ExcerptRef> m_pinned;
        std::optional<ai::bo::EvidencePack> m_pack;
        ai::bo::CommitStyleProfile m_style;
        ai::bo::SecretCheck m_secretCheck;
        bool m_secretNeeded = false;
        LazyText m_secretMessage;
        std::optional<ai::bo::SecretOverride> m_secretOverride;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_worker;

        ai::ports::IHttpTransport* m_transport;
        const infra::security::CryptoVault* m_vault;
        QString m_note;
        QString m_language = QStringLiteral("auto");
        QString m_sendPhase;
        std::shared_ptr<const ai::bl::PreparedSend> m_prepared;
        std::string m_approvedKey;
        LazyText m_sendError;
        QString m_proposalSubject;
        QString m_proposalBody;
        QString m_draftSubject;
        QString m_draftBody;
        QString m_task = QStringLiteral("message");
        std::optional<ai::bo::DraftReview> m_review;
        /// Set for a selection: what it is (the parent once resolved) and the request that reads it.
        std::optional<ai::bo::ExplainSelection> m_selection;
        ai::bo::EvidenceRequest m_selectionRequest;
        std::vector<std::string> m_parents;
        /// A range as last read, and the base the user chose (empty: the first offered).
        std::optional<ai::bo::RevisionRange> m_range;
        std::string m_rangeBaseRef;
        std::optional<ai::bo::SelectionExplanation> m_explanation;
        std::optional<ai::bo::CommitSplit> m_split;
        int m_highlightedGroup = -1;
        std::atomic<std::uint64_t> m_sendGeneration{0};
        std::jthread m_sendWorker;

        LocalEngineViewModel* m_localEngine = nullptr;
        ai::ports::ILocalEngineRunner* m_localRunner = nullptr;
        bool m_local = false;
        bool m_sentWithoutConfirmation = false;
        QString m_localStage;
        double m_localProgress = 0.0;
        /// Part summaries kept between local generations (task 7.8).
        std::shared_ptr<ai::bl::DigestCache> m_digestCache;
        /// The local context the pack was built for (task 7.9), and the model it was planned for.
        std::optional<ai::bl::LocalContextPlan> m_contextPlan;
        std::string m_contextModelId;
        /// The GPU's memory ran short after a probe: the next builds plan for the processor, until the preview closes.
        bool m_cpuContext = false;
        int m_localParts = 0;
        int m_localPart = 0;
        int m_localRemainingSeconds = -1;
        std::int64_t m_digestStartMs = 0;
        bool m_detached = false;
        bool m_quick = false;
    };
} // namespace gf::desktop
