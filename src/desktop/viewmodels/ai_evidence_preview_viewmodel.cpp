#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bl/commit_message_generator.hpp"
#include "core/modules/ai/bl/commit_splitter.hpp"
#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/draft_review.hpp"
#include "core/modules/ai/bl/endpoint_policy.hpp"
#include "core/modules/ai/bl/local_commit_generator.hpp"
#include "core/modules/ai/bl/provider_protocol.hpp"
#include "core/modules/ai/bl/selection_explainer.hpp"
#include "core/modules/ai/bl/evidence_secret_gate.hpp"
#include "core/modules/ai/bl/staged_evidence_service.hpp"
#include "core/modules/ai/bo/ai_repository_mode.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/services/ai_provider_messages.hpp"
#include "desktop/services/ai_secret_codec.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/local_engine_viewmodel.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "infrastructure/security/crypto_vault.hpp"

#include <QDateTime>
#include <QMetaObject>
#include <QPointer>

#include <algorithm>
#include <expected>
#include <utility>

namespace gf::desktop
{
    struct AiEvidencePreviewViewModel::BuildResult
    {
        std::uint64_t generation = 0;
        std::expected<ai::bo::EvidencePack, ai::bo::EvidenceError> pack;
        ai::bo::CommitStyleProfile style;
        ai::bo::SecretCheck secretCheck;
        /// A selection of a commit: its parents and the one it was compared with.
        std::vector<std::string> parents{};
        std::string parent{};
        /// "Summarize before push": the range as resolved for this build.
        std::optional<ai::bo::RevisionRange> range{};
        /// The local context the pack was sized for (task 7.9); none without the local engine.
        std::optional<ai::bl::LocalContextPlan> plan{};
        std::string planModelId{};
    };

    namespace
    {
        QString kindCode(const ai::bo::EvidencePathKind kind)
        {
            switch (kind)
            {
            case ai::bo::EvidencePathKind::Evidence: return QStringLiteral("evidence");
            case ai::bo::EvidencePathKind::MetadataOnly: return QStringLiteral("metadata");
            case ai::bo::EvidencePathKind::Excluded: return QStringLiteral("excluded");
            }
            return {};
        }

        QString location(const ai::bo::EvidenceExcerpt& excerpt)
        {
            if (excerpt.addedLines > 0) return QStringLiteral("+%1").arg(excerpt.newLine);
            return QStringLiteral("-%1").arg(excerpt.oldLine);
        }

        QVariantMap excerptRow(const ai::bo::EvidencePack& pack, const ai::bo::EvidenceExcerpt& excerpt, const bool pinned,
                               const bool omitted)
        {
            QVariantMap row;
            row[QStringLiteral("path")] = excerpt.fileIndex < pack.files.size()
                ? QString::fromStdString(pack.files[excerpt.fileIndex].displayPath) : QString();
            row[QStringLiteral("excerptId")] = static_cast<int>(excerpt.id);
            row[QStringLiteral("location")] = location(excerpt);
            row[QStringLiteral("text")] = QString::fromStdString(excerpt.text);
            row[QStringLiteral("pinned")] = pinned;
            row[QStringLiteral("omitted")] = omitted;
            return row;
        }

        ai::bo::CommitProposal currentDraft(const QString& subject, const QString& body)
        {
            return ai::bo::CommitProposal{.subject = subject.trimmed().toStdString(), .body = body.trimmed().toStdString()};
        }

        QVariantList findingRows(const std::vector<ai::bo::DraftFinding>& findings)
        {
            using Kind = ai::bo::DraftFinding::Kind;
            QVariantList rows;
            for (const auto& finding : findings)
            {
                QVariantMap row;
                row[QStringLiteral("kind")] = finding.kind == Kind::Unsupported ? QStringLiteral("unsupported")
                    : finding.kind == Kind::Missing                             ? QStringLiteral("missing")
                                                                                : QStringLiteral("unknown_file");
                row[QStringLiteral("quote")] = QString::fromStdString(finding.quote);
                row[QStringLiteral("path")] = QString::fromStdString(finding.path);
                row[QStringLiteral("reason")] = QString::fromStdString(finding.reason);
                row[QStringLiteral("fromGitFlux")] = finding.fromGitFlux;
                rows.push_back(row);
            }
            return rows;
        }

        QString errorText(const ai::bo::EvidenceError& error, const bool selection)
        {
            using Kind = ai::bo::EvidenceError::Kind;
            switch (error.kind)
            {
            case Kind::NothingStaged: return AiEvidencePreviewViewModel::tr("Nothing is staged: stage the changes to describe first.");
            case Kind::UnresolvedConflicts: return AiEvidencePreviewViewModel::tr("Resolve the conflicts before asking for a commit message.");
            case Kind::StagingChanged: return AiEvidencePreviewViewModel::tr("The staging changed while it was read. Refresh to try again.");
            case Kind::SelectionNotFound:
                return AiEvidencePreviewViewModel::tr("The selection is no longer in the diff: it was staged, edited or rewritten. Choose it again.");
            case Kind::EmptyRange:
                return AiEvidencePreviewViewModel::tr("Nothing to summarize: the branch has no commit after the base.");
            case Kind::NoRangeBase:
                return AiEvidencePreviewViewModel::tr("No local revision to compare the branch with: no local copy of its upstream, of the "
                                                      "remote's main branch or of a local main branch shares its history. GitFlux "
                                                      "does not fetch: fetch first, then try again.");
            case Kind::Cancelled: return {};
            case Kind::GitFailed: break;
            }
            if (selection) return AiEvidencePreviewViewModel::tr("Git could not read the selection: %1").arg(translateCoreMessage(error.message));
            return AiEvidencePreviewViewModel::tr("Git could not read the staged changes: %1").arg(translateCoreMessage(error.message));
        }

        QString shortId(const std::string& id)
        {
            return QString::fromStdString(id.substr(0, 7));
        }
    } // namespace

    AiEvidencePreviewViewModel::AiEvidencePreviewViewModel(git::ports::IGitCommandExecutor& git,
                                                           const SettingsViewModel& settings,
                                                           const plugins::bl::SecretScanService* scanner,
                                                           ai::ports::IHttpTransport* transport,
                                                           const infra::security::CryptoVault* vault, QObject* parent)
        : QObject(parent), m_git(git), m_settings(settings), m_scanner(scanner), m_transport(transport), m_vault(vault),
          m_digestCache(std::make_shared<ai::bl::DigestCache>())
    {
        // canSend and the other send properties depend on the preview state too
        connect(this, &AiEvidencePreviewViewModel::stateChanged, this, &AiEvidencePreviewViewModel::sendStateChanged);
        connect(&m_settings, &SettingsViewModel::aiQuickGenerateChanged, this, &AiEvidencePreviewViewModel::aiQuickGenerateChanged);
        connect(&m_settings, &SettingsViewModel::aiProviderChanged, this, [this]()
        {
            invalidateApproval();
            emit sendStateChanged();
        });
        connect(&m_settings, &SettingsViewModel::aiEnabledChanged, this, [this]()
        {
            emit availabilityChanged();
            onPreferencesChanged();
        });
        connect(&m_settings, &SettingsViewModel::aiPreferencesChanged, this, [this]()
        {
            emit availabilityChanged();
            onPreferencesChanged();
        });
    }

    AiEvidencePreviewViewModel::~AiEvidencePreviewViewModel()
    {
        stopSendWorker();
        stopWorker();
    }

    bool AiEvidencePreviewViewModel::aiEnabled() const
    {
        return m_settings.aiEnabled();
    }

    bool AiEvidencePreviewViewModel::aiQuickGenerate() const
    {
        return m_settings.aiQuickGenerate();
    }

    void AiEvidencePreviewViewModel::retranslate()
    {
        emit stateChanged();
        emit sendStateChanged();
    }

    bool AiEvidencePreviewViewModel::isAvailableFor(const QString& repositoryId) const
    {
        return ai::bl::AiAccessPolicy::allows(m_settings.aiPreferences(), repositoryId.toStdString(),
                                              ai::bl::AiCapability::LocalAnalysis);
    }

    bool AiEvidencePreviewViewModel::allowedNow(const int capability) const
    {
        return ai::bl::AiAccessPolicy::allows(m_settings.aiPreferences(), m_repositoryId.toStdString(),
                                              static_cast<ai::bl::AiCapability>(capability));
    }

    bool AiEvidencePreviewViewModel::open(const QString& repositoryPath, const QString& repositoryId)
    {
        if (m_detached && repositoryPath == m_repositoryPath && repositoryId == m_repositoryId)
        {
            m_detached = false;
            emit sendStateChanged();
            return true;
        }
        if (!beginStagingPreview(repositoryPath, repositoryId)) return false;
        start();
        return true;
    }

    bool AiEvidencePreviewViewModel::beginStagingPreview(const QString& repositoryPath, const QString& repositoryId)
    {
        if (!busyRepositoryPath().isEmpty()) return false;
        m_detached = false;
        m_cpuContext = false;
        stopWorker();
        m_selection.reset(); // the staging: never mixed with a selection
        m_parents.clear();
        m_range.reset();
        m_rangeBaseRef.clear();
        if (m_task == QStringLiteral("explain")) m_task = QStringLiteral("message");
        resetSend();
        m_note.clear();
        m_language = QStringLiteral("auto");
        clear();
        m_pinned.clear();
        m_repositoryPath = repositoryPath;
        m_repositoryId = repositoryId;
        if (repositoryPath.isEmpty() || !isAvailableFor(repositoryId))
        {
            m_errorMessage = [] { return tr("AI assistance is turned off for this repository."); };
            m_repositoryPath.clear();
            emit stateChanged();
            return false;
        }
        return true;
    }

    bool AiEvidencePreviewViewModel::openCommit(const QString& repositoryPath, const QString& repositoryId, const QString& commit)
    {
        ai::bo::EvidenceRequest request;
        request.commit = commit.trimmed().toStdString();
        ai::bo::ExplainSelection selection{.kind = ai::bo::ExplainSelection::Kind::Commit,
                                           .source = ai::bo::ExplainSelection::Source::Commit,
                                           .commit = request.commit};
        return openSelection(repositoryPath, repositoryId, std::move(request), std::move(selection));
    }

    bool AiEvidencePreviewViewModel::openRange(const QString& repositoryPath, const QString& repositoryId, const QString& branch)
    {
        const std::string name = branch.trimmed().toStdString();
        if (name.empty()) return false;
        // The commits and the base are resolved by the worker, from local refs only
        ai::bo::ExplainSelection selection{.kind = ai::bo::ExplainSelection::Kind::Range,
                                           .source = ai::bo::ExplainSelection::Source::Commit};
        selection.branch = name;
        m_rangeBaseRef.clear();
        return openSelection(repositoryPath, repositoryId, ai::bo::EvidenceRequest{}, std::move(selection));
    }

    void AiEvidencePreviewViewModel::setBase(const QString& ref)
    {
        if (!rangeMode() || !m_range || m_sendPhase == QStringLiteral("generating")) return;
        const std::string wanted = ref.toStdString();
        const auto& bases = m_range->bases;
        const auto found = std::ranges::find_if(bases, [&wanted](const ai::bo::RangeBase& base) { return base.ref == wanted; });
        if (found == bases.end() || static_cast<std::size_t>(found - bases.begin()) == m_range->chosen) return;
        m_rangeBaseRef = wanted;
        resetSend(); // a summary and an approval belong to one range
        start();
    }

    bool AiEvidencePreviewViewModel::openHunk(const QString& repositoryPath, const QString& repositoryId, const QVariantMap& hunk)
    {
        using Source = ai::bo::ExplainSelection::Source;
        const QString source = hunk.value(QStringLiteral("source")).toString();
        const QString path = hunk.value(QStringLiteral("path")).toString();
        const QString oldPath = hunk.value(QStringLiteral("oldPath")).toString();
        const auto number = [&hunk](const QString& key) { return static_cast<std::uint32_t>(std::max(0, hunk.value(key).toInt())); };
        ai::bo::ExplainSelection selection{.kind = ai::bo::ExplainSelection::Kind::Hunk,
                                           .source = source == QStringLiteral("staged")     ? Source::Staged
                                                     : source == QStringLiteral("unstaged") ? Source::Unstaged
                                                                                            : Source::Commit,
                                           .commit = {},
                                           .parent = {},
                                           .path = path.toStdString(),
                                           .oldStart = number(QStringLiteral("oldStart")),
                                           .oldCount = number(QStringLiteral("oldCount")),
                                           .newStart = number(QStringLiteral("newStart")),
                                           .newCount = number(QStringLiteral("newCount"))};
        ai::bo::EvidenceRequest request;
        if (selection.source == Source::Commit)
        {
            selection.commit = hunk.value(QStringLiteral("commit")).toString().trimmed().toStdString();
            request.commit = selection.commit;
        }
        request.unstaged = selection.source == Source::Unstaged;
        request.paths.push_back(selection.path);
        if (!oldPath.isEmpty() && oldPath != path) request.paths.push_back(oldPath.toStdString());
        request.hunk = ai::bo::HunkSelector{.oldStart = selection.oldStart, .oldCount = selection.oldCount,
                                            .newStart = selection.newStart, .newCount = selection.newCount};
        const bool known = source == QStringLiteral("staged") || source == QStringLiteral("unstaged") || source == QStringLiteral("commit");
        if (!known || path.isEmpty() || (selection.source == Source::Commit && selection.commit.empty())) return false;
        return openSelection(repositoryPath, repositoryId, std::move(request), std::move(selection));
    }

    bool AiEvidencePreviewViewModel::openSelection(const QString& repositoryPath, const QString& repositoryId,
                                                   ai::bo::EvidenceRequest request, ai::bo::ExplainSelection selection)
    {
        if (!busyRepositoryPath().isEmpty()) return false;
        m_detached = false;
        stopWorker();
        m_selection = std::move(selection);
        m_selectionRequest = std::move(request);
        m_parents.clear();
        m_range.reset();
        m_task = QStringLiteral("explain");
        resetSend();
        m_note.clear(); // an explanation sends no note
        m_language = QStringLiteral("auto");
        clear();
        m_pinned.clear();
        m_repositoryPath = repositoryPath;
        m_repositoryId = repositoryId;
        if (repositoryPath.isEmpty() || !isAvailableFor(repositoryId))
        {
            m_errorMessage = [] { return tr("AI assistance is turned off for this repository."); };
            m_repositoryPath.clear();
            m_selection.reset();
            emit stateChanged();
            return false;
        }
        start();
        return true;
    }

    void AiEvidencePreviewViewModel::setParent(const QString& parentId)
    {
        if (!m_selection || m_selection->commit.empty() || m_sendPhase == QStringLiteral("generating")) return;
        const std::string id = parentId.toStdString();
        if (std::ranges::find(m_parents, id) == m_parents.end() || id == m_selection->parent) return;
        m_selectionRequest.parent = id;
        resetSend(); // an explanation and an approval belong to one comparison
        start();
    }

    void AiEvidencePreviewViewModel::refresh()
    {
        if (m_repositoryPath.isEmpty()) return;
        if (!isAvailableFor(m_repositoryId))
        {
            closeNow();
            return;
        }
        if (busyRepositoryPath().isEmpty()) start();
    }

    void AiEvidencePreviewViewModel::start()
    {
        stopWorker();
        const auto mode = ai::bl::AiAccessPolicy::effectiveMode(m_settings.aiPreferences(), m_repositoryId.toStdString());
        m_mode = mode ? QString::fromStdString(std::string(ai::bo::toCode(*mode))) : QString();
        m_secretNeeded = allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend));
        m_isBuilding = true;
        m_stale = false;
        m_errorMessage.clear();
        invalidateApproval();
        emit stateChanged();

        const std::uint64_t generation = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        // A selection reads only what the user chose; the staging is read only by open()
        ai::bo::EvidenceRequest request = m_selection ? m_selectionRequest : ai::bo::EvidenceRequest{};
        request.repository = qStringToPath(m_repositoryPath);
        request.pinned = m_pinned;
        const bool scan = m_secretNeeded;
        const std::string rangeBranch = rangeMode() ? m_selection->branch : std::string();
        const std::string rangeBase = m_rangeBaseRef;
        // The local engine sizes the evidence (task 7.9): on a GPU with free memory the pack grows beyond the
        // processor's 3,072 tokens. Without the engine, or with Local inference not allowed, nothing is asked.
        std::optional<LocalEngineViewModel::Setup> local;
        if (localReady() && allowedNow(static_cast<int>(ai::bl::AiCapability::LocalInference))) local = m_localEngine->setup();
        if (local)
        {
            const auto state = m_localEngine->deviceState();
            const std::scoped_lock lock(state->mutex);
            // After a GPU failure in Automatic, or memory that ran short: the processor's plan
            if ((local->gpu == ai::bo::LocalGpuMode::Auto && state->gpuFailed) || m_cpuContext) local->gpu = ai::bo::LocalGpuMode::Off;
        }
        auto* runner = m_localRunner;
        QPointer<AiEvidencePreviewViewModel> self(this);
        m_worker = std::jthread([this, self, request, scan, generation, rangeBranch, rangeBase, local, runner](const std::stop_token stopToken) mutable
        {
            const ai::bl::StagedEvidenceService service(m_git);
            BuildResult result{.generation = generation, .pack = std::unexpected(ai::bo::EvidenceError{}), .style = {}, .secretCheck = {}};
            if (local && runner != nullptr)
            {
                const auto probe = ai::bl::LocalCommitGenerator(*runner).probe(local->worker, local->gpu, stopToken);
                result.plan = ai::bl::LocalContextPlanner::plan(local->model, local->gpu, probe);
                result.planModelId = local->model.id;
                if (result.plan->onGpu) request.budgetTokens = result.plan->packTokens;
            }
            if (!rangeBranch.empty())
            {
                // "Summarize before push": the range from local refs (never a fetch), then its combined diff
                auto range = service.range(request.repository, rangeBranch, rangeBase, stopToken);
                if (range)
                {
                    request.commit = range->head;
                    request.base = range->mergeBase;
                    result.range = std::move(*range);
                    result.pack = service.build(request, stopToken);
                }
                else
                {
                    result.pack = std::unexpected(range.error());
                }
            }
            else
            {
                result.pack = service.build(request, stopToken);
            }
            if (result.pack && rangeBranch.empty() && !request.commit.empty() && !stopToken.stop_requested())
            {
                if (auto parents = service.parents(request.repository, request.commit, stopToken))
                {
                    result.parents = std::move(*parents);
                    const auto chosen = std::ranges::find_if(result.parents, [&request](const std::string& id)
                    {
                        return !request.parent.empty() && id.starts_with(request.parent);
                    });
                    result.parent = chosen != result.parents.end() ? *chosen
                                    : result.parents.empty()       ? std::string()
                                                                   : result.parents.front();
                }
                else
                {
                    result.pack = std::unexpected(parents.error());
                }
            }
            if (result.pack && !stopToken.stop_requested())
            {
                std::vector<std::string> paths;
                for (const auto& file : result.pack->files)
                {
                    if (file.kind != ai::bo::EvidencePathKind::Excluded) paths.push_back(file.path);
                }
                if (auto style = ai::bl::CommitStyleService(m_git).profile(request.repository, "HEAD", paths, stopToken))
                {
                    result.style = std::move(*style);
                }
                if (scan && !stopToken.stop_requested())
                {
                    result.secretCheck = ai::bl::EvidenceSecretGate(m_scanner).check(request.repository, *result.pack, {}, stopToken);
                }
            }
            QMetaObject::invokeMethod(
                self,
                [self, result = std::move(result)]() mutable
                {
                    if (self) self->applyResult(std::move(result));
                },
                Qt::QueuedConnection);
        });
    }

    void AiEvidencePreviewViewModel::applyResult(BuildResult result)
    {
        if (result.generation != m_generation.load(std::memory_order_acquire)) return;
        m_isBuilding = false;
        if (!isAvailableFor(m_repositoryId))
        {
            closeNow();
            return;
        }
        if (!result.pack)
        {
            m_pack.reset();
            if (rangeMode()) m_range.reset();
            m_errorMessage = [error = result.pack.error(), selection = m_selection.has_value()] { return errorText(error, selection); };
            const bool backgroundBuild = m_detached && (m_retryLocal || m_quick);
            m_quick = false;
            m_retryLocal = false;
            if (backgroundBuild) failInBackground(errorMessage());
            else emit stateChanged();
            return;
        }
        m_pack = std::move(*result.pack);
        m_pinned = m_pack->pinned; // forget inclusions that no longer exist or fit
        if (m_selection && result.range)
        {
            m_range = std::move(result.range);
            m_selection->commit = m_range->head;
            m_selection->parent = m_range->mergeBase;
            m_selection->baseName = m_range->bases[m_range->chosen].name;
            m_selection->commits = m_range->commits;
            m_selection->totalCommits = m_range->totalCommits;
        }
        else if (m_selection)
        {
            m_parents = std::move(result.parents);
            m_selection->parent = std::move(result.parent);
        }
        m_style = std::move(result.style);
        m_contextPlan = std::move(result.plan);
        m_contextModelId = std::move(result.planModelId);
        m_secretCheck = std::move(result.secretCheck);
        if (m_secretCheck.message.empty()) m_secretMessage.clear();
        else m_secretMessage = [message = m_secretCheck.message] { return translateCoreMessage(message); };
        if (m_secretOverride && m_secretOverride->contentKey != m_secretCheck.contentKey) m_secretOverride.reset();
        if (m_secretNeeded != allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend))) m_stale = true;
        if (m_quick)
        {
            continueQuickly();
            return;
        }
        if (m_retryLocal)
        {
            const bool started = generateLocally();
            m_retryLocal = false;
            if (!started && m_detached)
            {
                failInBackground(sendError());
                return;
            }
        }
        emit stateChanged();
    }

    void AiEvidencePreviewViewModel::cancel()
    {
        if (!m_isBuilding) return;
        if (m_retryLocal || m_quick)
        {
            cancelSend();
            return;
        }
        stopWorker();
        m_isBuilding = false;
        emit stateChanged();
    }

    QString AiEvidencePreviewViewModel::busyRepositoryPath() const
    {
        return m_sendPhase == QStringLiteral("generating") || m_retryLocal || m_quick ? m_repositoryPath : QString();
    }

    void AiEvidencePreviewViewModel::close()
    {
        if (m_repositoryPath.isEmpty()) return;
        if (!explaining() && !reviewing() && !splitting() && !busyRepositoryPath().isEmpty())
        {
            m_detached = true;
            emit sendStateChanged();
            return;
        }
        closeNow();
    }

    bool AiEvidencePreviewViewModel::generateQuickly(const QString& repositoryPath, const QString& repositoryId,
                                                     const QString& draftSubject, const QString& draftBody)
    {
        if (repositoryPath.isEmpty() || !isAvailableFor(repositoryId)
            || !beginStagingPreview(repositoryPath, repositoryId)) return false;
        m_task = QStringLiteral("message");
        m_draftSubject = draftSubject;
        m_draftBody = draftBody;
        m_detached = true;
        m_quick = true;
        start();
        return true;
    }

    void AiEvidencePreviewViewModel::continueQuickly()
    {
        m_quick = false;
        bool needsPreview = false;
        if (canGenerateLocally())
        {
            if (!generateLocally() && m_detached)
            {
                failInBackground(sendError());
                return;
            }
        }
        else if (!(canSend() && skipsConfirmationNow() && prepareSend()))
        {
            needsPreview = true;
        }
        emit stateChanged();
        if (needsPreview && m_detached) emit previewNeeded(m_repositoryPath, m_repositoryId);
    }

    void AiEvidencePreviewViewModel::failInBackground(const QString& message)
    {
        const QString path = m_repositoryPath;
        closeNow();
        emit backgroundFailed(path, message);
    }

    void AiEvidencePreviewViewModel::closeNow()
    {
        m_detached = false;
        m_retryLocal = false;
        m_quick = false;
        stopWorker();
        resetSend();
        m_selection.reset();
        m_parents.clear();
        m_range.reset();
        m_rangeBaseRef.clear();
        m_note.clear();
        m_cpuContext = false;
        clear();
        m_pinned.clear();
        m_repositoryPath.clear();
        m_repositoryId.clear();
        m_mode.clear();
        emit stateChanged();
    }

    void AiEvidencePreviewViewModel::markStale()
    {
        if (!m_pack || m_stale) return;
        m_stale = true;
        invalidateApproval();
        emit stateChanged();
    }

    void AiEvidencePreviewViewModel::includeExcerpt(const QString& path, const int excerptId)
    {
        if (!m_pack || excerptId < 0) return;
        const ai::bo::ExcerptRef ref{.path = path.toStdString(), .id = static_cast<std::uint32_t>(excerptId)};
        std::erase(m_pinned, ref);
        m_pinned.insert(m_pinned.begin(), ref); // the latest choice wins the space
        start();
    }

    void AiEvidencePreviewViewModel::removeInclusion(const QString& path, const int excerptId)
    {
        if (!m_pack || excerptId < 0) return;
        const auto removed = std::erase(m_pinned, ai::bo::ExcerptRef{.path = path.toStdString(),
                                                                     .id = static_cast<std::uint32_t>(excerptId)});
        if (removed > 0) start();
    }

    bool AiEvidencePreviewViewModel::acknowledgeSecrets()
    {
        if (!m_pack || m_stale || m_secretCheck.state != ai::bo::SecretCheck::State::Blocked) return false;
        m_secretOverride = ai::bl::EvidenceSecretGate::acknowledge(m_secretCheck);
        emit stateChanged();
        emit sendStateChanged();
        return true;
    }

    void AiEvidencePreviewViewModel::onPreferencesChanged()
    {
        if (m_repositoryPath.isEmpty()) return;
        if (!isAvailableFor(m_repositoryId))
        {
            closeNow();
            return;
        }
        // Local only now: a request on its way is stopped and an approval is void. A local generation goes on
        // while the repository allows local inference.
        const bool canSendExternally = allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend));
        if (!canSendExternally)
        {
            if (m_sendPhase == QStringLiteral("generating") && !m_local) cancelSend();
            invalidateApproval();
        }
        if (m_local && !busyRepositoryPath().isEmpty()
            && !allowedNow(static_cast<int>(ai::bl::AiCapability::LocalInference)))
        {
            cancelSend();
        }
        if (m_repositoryPath.isEmpty()) return;
        emit sendStateChanged();
        // Local only <-> Send with confirmation: the secret check applies or not; build again on request
        if (canSendExternally != m_secretNeeded) markStale();
        const auto mode = ai::bl::AiAccessPolicy::effectiveMode(m_settings.aiPreferences(), m_repositoryId.toStdString());
        const QString code = mode ? QString::fromStdString(std::string(ai::bo::toCode(*mode))) : QString();
        if (code != m_mode)
        {
            m_mode = code;
            emit stateChanged();
        }
    }

    void AiEvidencePreviewViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_worker.joinable())
        {
            m_worker.request_stop();
            m_worker.join();
        }
    }

    void AiEvidencePreviewViewModel::clear()
    {
        m_isBuilding = false;
        m_stale = false;
        m_errorMessage.clear();
        m_pack.reset();
        m_style = {};
        m_secretCheck = {};
        m_secretNeeded = false;
        m_secretMessage.clear();
        m_secretOverride.reset();
    }

    int AiEvidencePreviewViewModel::stagedFiles() const noexcept
    {
        return m_pack ? static_cast<int>(m_pack->coverage.changedFiles) : 0;
    }

    int AiEvidencePreviewViewModel::evidenceFiles() const noexcept
    {
        return m_pack ? static_cast<int>(m_pack->coverage.filesWithExcerpts) : 0;
    }

    int AiEvidencePreviewViewModel::metadataOnlyFiles() const noexcept
    {
        return m_pack ? static_cast<int>(m_pack->coverage.metadataOnlyFiles) : 0;
    }

    int AiEvidencePreviewViewModel::excludedFiles() const noexcept
    {
        return m_pack ? static_cast<int>(m_pack->coverage.excludedFiles) : 0;
    }

    QString AiEvidencePreviewViewModel::coverageText() const
    {
        if (!m_pack) return {};
        QString text = m_selection ? (stagedFiles() == 1 ? tr("1 file in the selection") : tr("%1 files in the selection").arg(stagedFiles()))
                                   : (stagedFiles() == 1 ? tr("1 file staged") : tr("%1 files staged").arg(stagedFiles()));
        text += tr(", %1 with excerpts, %2 metadata only").arg(evidenceFiles()).arg(metadataOnlyFiles());
        if (excludedFiles() > 0) text += tr(", %1 excluded").arg(excludedFiles());
        return text;
    }

    int AiEvidencePreviewViewModel::estimatedTokens() const noexcept
    {
        return m_pack ? static_cast<int>(m_pack->estimatedTokens) : 0;
    }

    int AiEvidencePreviewViewModel::budgetTokens() const noexcept
    {
        return m_pack ? static_cast<int>(m_pack->budgetTokens) : 0;
    }

    QString AiEvidencePreviewViewModel::headerText() const
    {
        return m_pack ? QString::fromStdString(m_pack->header) : QString();
    }

    QVariantList AiEvidencePreviewViewModel::files() const
    {
        QVariantList rows;
        if (!m_pack) return rows;
        for (const auto& file : m_pack->files)
        {
            QVariantMap row;
            row[QStringLiteral("path")] = QString::fromStdString(file.displayPath);
            row[QStringLiteral("kind")] = kindCode(file.kind);
            row[QStringLiteral("binary")] = !file.added.has_value();
            row[QStringLiteral("added")] = file.added ? static_cast<int>(*file.added) : 0;
            row[QStringLiteral("removed")] = file.removed ? static_cast<int>(*file.removed) : 0;
            rows.push_back(row);
        }
        return rows;
    }

    QVariantList AiEvidencePreviewViewModel::excerpts() const
    {
        QVariantList rows;
        if (!m_pack) return rows;
        for (const auto& excerpt : m_pack->excerpts)
        {
            const std::string& path = excerpt.fileIndex < m_pack->files.size() ? m_pack->files[excerpt.fileIndex].displayPath
                                                                                : std::string();
            const bool pinned = std::ranges::find(m_pack->pinned, ai::bo::ExcerptRef{.path = path, .id = excerpt.id})
                != m_pack->pinned.end();
            rows.push_back(excerptRow(*m_pack, excerpt, pinned, false));
        }
        return rows;
    }

    QVariantList AiEvidencePreviewViewModel::omittedExcerpts() const
    {
        QVariantList rows;
        if (!m_pack) return rows;
        for (const auto& excerpt : m_pack->omittedExcerpts) rows.push_back(excerptRow(*m_pack, excerpt, false, true));
        return rows;
    }

    QVariantMap AiEvidencePreviewViewModel::style() const
    {
        QVariantMap map;
        if (!m_pack) return map;
        map[QStringLiteral("sampled")] = static_cast<int>(m_style.sampledCommits);
        map[QStringLiteral("conventional")] = static_cast<int>(m_style.conventionalCommits);
        map[QStringLiteral("expectBody")] = m_style.expectBody;
        map[QStringLiteral("expectScope")] = m_style.expectScope;
        map[QStringLiteral("suggestedScope")] = QString::fromStdString(m_style.suggestedScope);
        map[QStringLiteral("frequentScope")] = QString::fromStdString(m_style.frequentScope);
        map[QStringLiteral("language")] = QString::fromStdString(m_style.language);
        map[QStringLiteral("medianSubjectLength")] = static_cast<int>(m_style.medianSubjectLength);
        QStringList types;
        for (const auto& [type, count] : m_style.types) types.push_back(QString::fromStdString(type));
        map[QStringLiteral("types")] = types;
        return map;
    }

    QString AiEvidencePreviewViewModel::secretState() const
    {
        if (!m_pack) return {};
        if (!m_secretNeeded) return QStringLiteral("not_needed");
        switch (m_secretCheck.state)
        {
        case ai::bo::SecretCheck::State::NotScanned: return QStringLiteral("not_scanned");
        case ai::bo::SecretCheck::State::Clear: return QStringLiteral("clear");
        case ai::bo::SecretCheck::State::Blocked: return QStringLiteral("blocked");
        case ai::bo::SecretCheck::State::Failed: return QStringLiteral("failed");
        }
        return {};
    }

    QVariantList AiEvidencePreviewViewModel::secretFindings() const
    {
        QVariantList rows;
        if (!m_pack) return rows;
        for (const auto& finding : m_secretCheck.findings)
        {
            QVariantMap row;
            row[QStringLiteral("path")] = QString::fromStdString(finding.path);
            row[QStringLiteral("startLine")] = static_cast<qulonglong>(finding.startLine);
            row[QStringLiteral("endLine")] = static_cast<qulonglong>(finding.endLine);
            row[QStringLiteral("ruleId")] = QString::fromStdString(finding.ruleId);
            row[QStringLiteral("description")] = QString::fromStdString(finding.description);
            rows.push_back(row);
        }
        return rows;
    }

    bool AiEvidencePreviewViewModel::externalSendAllowed() const
    {
        if (!m_pack || m_stale || m_isBuilding || !m_secretNeeded) return false;
        if (!allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend))) return false;
        return ai::bl::EvidenceSecretGate::allowsSend(m_secretCheck, ai::bl::EvidenceSecretGate::contentKey(*m_pack, {}),
                                                      m_secretOverride);
    }

    // --- Generation (task 7.3) -------------------------------------------------------------------------------

    void AiEvidencePreviewViewModel::setNote(const QString& note)
    {
        if (note == m_note) return;
        m_note = note;
        invalidateApproval();
        emit sendStateChanged();
    }

    void AiEvidencePreviewViewModel::setLanguage(const QString& language)
    {
        if (language == m_language || (language != QStringLiteral("auto") && language != QStringLiteral("en")
                                       && language != QStringLiteral("it")))
        {
            return;
        }
        m_language = language;
        invalidateApproval();
        emit sendStateChanged();
    }

    bool AiEvidencePreviewViewModel::providerReady() const
    {
        const auto& provider = m_settings.aiProvider();
        return ai::bl::ProviderProtocol::checkModel(provider.kind, provider.model).has_value()
            && ai::bl::EndpointPolicy::parse(provider.baseUrl).has_value()
            && (!ai::bo::requiresKey(provider.kind) || provider.hasKey());
    }

    QString AiEvidencePreviewViewModel::destinationText() const
    {
        const auto& provider = m_settings.aiProvider();
        const auto endpoint = ai::bl::EndpointPolicy::parse(provider.baseUrl);
        if (!endpoint || provider.model.empty()) return {};
        return QString::fromStdString(endpoint->authority()) + QStringLiteral(" · ") + QString::fromStdString(provider.model);
    }

    bool AiEvidencePreviewViewModel::canSend() const
    {
        return m_transport != nullptr && providerReady() && externalSendAllowed() && taskReady();
    }

    bool AiEvidencePreviewViewModel::sendsWithoutConfirmation() const
    {
        if (!allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend))) return false;
        return ai::bl::AiAccessPolicy::skipsConfirmation(m_settings.aiPreferences(), m_repositoryId.toStdString(),
                                                         m_settings.aiProvider());
    }

    bool AiEvidencePreviewViewModel::confirmationSuspended() const
    {
        const auto mode = ai::bl::AiAccessPolicy::effectiveMode(m_settings.aiPreferences(), m_repositoryId.toStdString());
        return mode == ai::bo::AiRepositoryMode::SendWithoutConfirmation && !sendsWithoutConfirmation();
    }

    QString AiEvidencePreviewViewModel::sendText() const
    {
        return m_prepared ? QString::fromStdString(m_prepared->readableText) : QString();
    }

    int AiEvidencePreviewViewModel::sendBytes() const
    {
        return m_prepared ? static_cast<int>(m_prepared->body.size()) : 0;
    }

    QString AiEvidencePreviewViewModel::sendUrl() const
    {
        return m_prepared ? QString::fromStdString(m_prepared->url) : QString();
    }

    bool AiEvidencePreviewViewModel::sendsApiKey() const
    {
        return m_prepared && m_prepared->sendsApiKey;
    }

    ai::bl::GenerationInput AiEvidencePreviewViewModel::generationInput() const
    {
        ai::bl::GenerationInput input;
        input.preferences = m_settings.aiPreferences();
        input.repositoryId = m_repositoryId.toStdString();
        input.provider = m_settings.aiProvider();
        if (m_pack) input.pack = *m_pack;
        input.style = m_style;
        input.note = m_note.trimmed().toStdString();
        input.language = m_language.toStdString();
        input.secretCheck = m_secretCheck;
        input.secretOverride = m_secretOverride;
        if (explaining())
        {
            input.task = ai::bo::AiTask::Explain;
            input.selection = *m_selection;
            input.note.clear();
        }
        else if (reviewing())
        {
            input.task = ai::bo::AiTask::DraftReview;
            input.draft = currentDraft(m_draftSubject, m_draftBody);
        }
        else if (splitting())
        {
            input.task = ai::bo::AiTask::Split;
        }
        return input;
    }

    void AiEvidencePreviewViewModel::setCurrentDraft(const QString& subject, const QString& body)
    {
        if (subject == m_draftSubject && body == m_draftBody) return;
        m_draftSubject = subject;
        m_draftBody = body;
        if (reviewing()) invalidateApproval(); // the draft is part of what a review sends
        emit sendStateChanged();
    }

    void AiEvidencePreviewViewModel::setTask(const QString& task)
    {
        if (task == m_task || (task != QStringLiteral("message") && task != QStringLiteral("review") && task != QStringLiteral("split")))
        {
            return;
        }
        if (!busyRepositoryPath().isEmpty() || explaining()) return; // a selection has only "explain"
        m_task = task;
        resetSend(); // a result and an approval belong to one action
    }

    bool AiEvidencePreviewViewModel::taskReady() const
    {
        if (explaining()) return m_pack.has_value() && !m_pack->excerpts.empty();
        if (splitting()) return m_pack.has_value() && ai::bl::CommitSplitter::canSplit(*m_pack);
        return !reviewing() || hasDraft();
    }

    // --- Explain selection (task 7b.2) ------------------------------------------------------------------------

    QString AiEvidencePreviewViewModel::selectionKind() const
    {
        if (!m_selection) return {};
        switch (m_selection->kind)
        {
        case ai::bo::ExplainSelection::Kind::Commit: return QStringLiteral("commit");
        case ai::bo::ExplainSelection::Kind::Hunk: return QStringLiteral("hunk");
        case ai::bo::ExplainSelection::Kind::Range: break;
        }
        return QStringLiteral("range");
    }

    QString AiEvidencePreviewViewModel::selectionSource() const
    {
        if (!m_selection) return {};
        if (rangeMode()) return QStringLiteral("range");
        switch (m_selection->source)
        {
        case ai::bo::ExplainSelection::Source::Staged: return QStringLiteral("staged");
        case ai::bo::ExplainSelection::Source::Unstaged: return QStringLiteral("unstaged");
        case ai::bo::ExplainSelection::Source::Commit: break;
        }
        return QStringLiteral("commit");
    }

    QString AiEvidencePreviewViewModel::selectionCommit() const
    {
        return m_selection ? QString::fromStdString(m_selection->commit) : QString();
    }

    QString AiEvidencePreviewViewModel::selectionPath() const
    {
        return m_selection ? QString::fromStdString(m_selection->path) : QString();
    }

    QString AiEvidencePreviewViewModel::selectionText() const
    {
        if (!m_selection) return {};
        const auto& selection = *m_selection;
        if (rangeMode())
        {
            const QString branch = QString::fromStdString(selection.branch);
            if (!m_range) return tr("Branch %1").arg(branch);
            const QString base = QString::fromStdString(selection.baseName);
            return selection.totalCommits == 1
                ? tr("1 commit of %1 after %2 (%3..%4)").arg(branch, base, shortId(selection.parent), shortId(selection.commit))
                : tr("%1 commits of %2 after %3 (%4..%5)")
                      .arg(QString::number(selection.totalCommits), branch, base, shortId(selection.parent), shortId(selection.commit));
        }
        const QString commit = shortId(selection.commit);
        const QString against = selection.parent.empty()
            ? (m_pack ? tr("Commit %1, the first of the history: compared with an empty tree").arg(commit) : tr("Commit %1").arg(commit))
            : tr("Commit %1 against its parent %2").arg(commit, shortId(selection.parent));
        if (selection.kind == ai::bo::ExplainSelection::Kind::Commit) return against;
        const QString hunk = tr("One block of %1 (%2)")
                                 .arg(QString::fromStdString(selection.path),
                                      QStringLiteral("@@ -%1,%2 +%3,%4 @@")
                                          .arg(selection.oldStart)
                                          .arg(selection.oldCount)
                                          .arg(selection.newStart)
                                          .arg(selection.newCount));
        switch (selection.source)
        {
        case ai::bo::ExplainSelection::Source::Staged: return tr("%1, in the staged changes").arg(hunk);
        case ai::bo::ExplainSelection::Source::Unstaged: return tr("%1, in the changes not staged").arg(hunk);
        case ai::bo::ExplainSelection::Source::Commit: break;
        }
        return tr("%1, in: %2").arg(hunk, against);
    }

    QVariantList AiEvidencePreviewViewModel::parents() const
    {
        QVariantList rows;
        for (const auto& id : m_parents)
        {
            QVariantMap row;
            row[QStringLiteral("id")] = QString::fromStdString(id);
            row[QStringLiteral("shortId")] = shortId(id);
            rows.push_back(row);
        }
        return rows;
    }

    QString AiEvidencePreviewViewModel::parent() const
    {
        return m_selection ? QString::fromStdString(m_selection->parent) : QString();
    }

    QVariantList AiEvidencePreviewViewModel::rangeBases() const
    {
        QVariantList rows;
        if (!m_range) return rows;
        for (const auto& base : m_range->bases)
        {
            QVariantMap row;
            row[QStringLiteral("ref")] = QString::fromStdString(base.ref);
            row[QStringLiteral("name")] = QString::fromStdString(base.name);
            row[QStringLiteral("shortId")] = shortId(base.id);
            switch (base.kind)
            {
            case ai::bo::RangeBase::Kind::Upstream: row[QStringLiteral("kind")] = QStringLiteral("upstream"); break;
            case ai::bo::RangeBase::Kind::RemoteDefault: row[QStringLiteral("kind")] = QStringLiteral("remote_default"); break;
            case ai::bo::RangeBase::Kind::LocalDefault: row[QStringLiteral("kind")] = QStringLiteral("local_default"); break;
            }
            rows.push_back(row);
        }
        return rows;
    }

    QString AiEvidencePreviewViewModel::rangeBase() const
    {
        return m_range ? QString::fromStdString(m_range->bases[m_range->chosen].ref) : QString();
    }

    QVariantList AiEvidencePreviewViewModel::rangeCommits() const
    {
        QVariantList rows;
        if (!m_range) return rows;
        for (const auto& commit : m_range->commits)
        {
            QVariantMap row;
            row[QStringLiteral("id")] = QString::fromStdString(commit.id);
            row[QStringLiteral("shortId")] = shortId(commit.id);
            row[QStringLiteral("subject")] = QString::fromStdString(commit.subject);
            rows.push_back(row);
        }
        return rows;
    }

    int AiEvidencePreviewViewModel::rangeTotal() const noexcept
    {
        return m_range ? static_cast<int>(m_range->totalCommits) : 0;
    }

    QString AiEvidencePreviewViewModel::upstreamState() const
    {
        if (!m_range) return {};
        switch (m_range->upstream)
        {
        case ai::bo::RevisionRange::Upstream::Present: return QStringLiteral("present");
        case ai::bo::RevisionRange::Upstream::NotFetched: return QStringLiteral("not_fetched");
        case ai::bo::RevisionRange::Upstream::NotSet: break;
        }
        return QStringLiteral("not_set");
    }

    QString AiEvidencePreviewViewModel::upstreamName() const
    {
        return m_range ? QString::fromStdString(m_range->upstreamName) : QString();
    }

    QString AiEvidencePreviewViewModel::upstreamNotice() const
    {
        if (!m_range) return {};
        const QString base = QString::fromStdString(m_range->bases[m_range->chosen].name);
        switch (m_range->upstream)
        {
        case ai::bo::RevisionRange::Upstream::Present:
            return tr("Compared with %1 as of the last fetch. GitFlux did not fetch, and pushes nothing.").arg(base);
        case ai::bo::RevisionRange::Upstream::NotFetched:
            return tr("No local copy of the upstream %1: never fetched, or not on the remote yet. Compared with %2 instead. "
                      "GitFlux did not fetch, and pushes nothing.")
                .arg(QString::fromStdString(m_range->upstreamName), base);
        case ai::bo::RevisionRange::Upstream::NotSet: break;
        }
        return tr("The branch has no upstream, so there is no local copy of a remote branch to compare with. Compared with "
                  "%1 instead. GitFlux did not fetch, and pushes nothing.")
            .arg(base);
    }

    QVariantList AiEvidencePreviewViewModel::testFiles() const
    {
        QVariantList rows;
        if (!m_pack || !m_selection) return rows;
        for (const auto& test : ai::bl::SelectionExplainer::testFiles(*m_pack))
        {
            QVariantMap row;
            row[QStringLiteral("path")] = QString::fromStdString(test.path);
            row[QStringLiteral("added")] = static_cast<int>(test.added);
            row[QStringLiteral("removed")] = static_cast<int>(test.removed);
            rows.push_back(row);
        }
        return rows;
    }

    QString AiEvidencePreviewViewModel::explanationSummary() const
    {
        return m_explanation ? QString::fromStdString(m_explanation->summary) : QString();
    }

    // --- Assess two commits (task 7b.4) -------------------------------------------------------------------------

    bool AiEvidencePreviewViewModel::canSplitFiles() const
    {
        return m_pack.has_value() && ai::bl::CommitSplitter::canSplit(*m_pack);
    }

    QString AiEvidencePreviewViewModel::splitVerdict() const
    {
        if (!m_split) return {};
        switch (m_split->verdict)
        {
        case ai::bo::CommitSplit::Verdict::Split:
            return QStringLiteral("split");
        case ai::bo::CommitSplit::Verdict::Unclear:
            return QStringLiteral("unclear");
        case ai::bo::CommitSplit::Verdict::Together:
            break;
        }
        return QStringLiteral("together");
    }

    namespace
    {
        QStringList toStringList(const std::vector<std::string>& paths)
        {
            QStringList out;
            out.reserve(static_cast<qsizetype>(paths.size()));
            for (const auto& path : paths) out.append(QString::fromStdString(path));
            return out;
        }
    } // namespace

    QVariantList AiEvidencePreviewViewModel::splitGroups() const
    {
        QVariantList rows;
        if (!m_split) return rows;
        for (const auto& group : m_split->groups)
        {
            rows.append(QVariantMap{{QStringLiteral("paths"), toStringList(group.paths)},
                                    {QStringLiteral("reason"), QString::fromStdString(group.reason)},
                                    {QStringLiteral("onlyTests"), group.onlyTests}});
        }
        return rows;
    }

    QStringList AiEvidencePreviewViewModel::splitUnassigned() const
    {
        return m_split ? toStringList(m_split->unassigned) : QStringList();
    }

    QStringList AiEvidencePreviewViewModel::splitNotShown() const
    {
        return m_split ? toStringList(m_split->notShown) : QStringList();
    }

    QStringList AiEvidencePreviewViewModel::highlightedFiles() const
    {
        if (!m_split || m_highlightedGroup < 0 || m_highlightedGroup >= static_cast<int>(m_split->groups.size())) return {};
        return toStringList(m_split->groups[static_cast<std::size_t>(m_highlightedGroup)].paths);
    }

    void AiEvidencePreviewViewModel::highlightGroup(const int index)
    {
        const bool valid = m_split && index >= 0 && index < static_cast<int>(m_split->groups.size());
        const int next = valid && index != m_highlightedGroup ? index : -1;
        if (next == m_highlightedGroup) return;
        m_highlightedGroup = next;
        emit sendStateChanged();
    }

    QString AiEvidencePreviewViewModel::splitText() const
    {
        if (!m_split) return {};
        QString text;
        const auto list = [&text](const std::vector<std::string>& paths)
        {
            for (const auto& path : paths) text += QStringLiteral("- ") + QString::fromStdString(path) + QStringLiteral("\n");
        };
        switch (m_split->verdict)
        {
        case ai::bo::CommitSplit::Verdict::Together:
            text = tr("One commit: the staged changes belong together.") + QStringLiteral("\n");
            break;
        case ai::bo::CommitSplit::Verdict::Unclear:
            text = tr("No usable split: the proposed groups did not match the staged files.") + QStringLiteral("\n");
            break;
        case ai::bo::CommitSplit::Verdict::Split:
            text = tr("Two independent commits:") + QStringLiteral("\n");
            for (std::size_t i = 0; i < m_split->groups.size(); ++i)
            {
                const auto& group = m_split->groups[i];
                text += QStringLiteral("\n") + tr("Commit %1").arg(i + 1);
                if (!group.reason.empty()) text += QStringLiteral(": ") + QString::fromStdString(group.reason);
                text += QStringLiteral("\n");
                list(group.paths);
            }
            break;
        }
        if (!m_split->reason.empty()) text += QStringLiteral("\n") + QString::fromStdString(m_split->reason) + QStringLiteral("\n");
        if (!m_split->unassigned.empty())
        {
            text += QStringLiteral("\n") + tr("Not placed by the model:") + QStringLiteral("\n");
            list(m_split->unassigned);
        }
        if (!m_split->notShown.empty())
        {
            text += QStringLiteral("\n") + tr("Not shown to the model:") + QStringLiteral("\n");
            list(m_split->notShown);
        }
        return text;
    }

    QVariantList AiEvidencePreviewViewModel::explanationItems() const
    {
        QVariantList rows;
        if (!m_explanation) return rows;
        for (const auto& item : m_explanation->items)
        {
            QVariantMap row;
            row[QStringLiteral("kind")] = item.kind == ai::bo::ExplanationItem::Kind::Change ? QStringLiteral("change") : QStringLiteral("check");
            row[QStringLiteral("text")] = QString::fromStdString(item.text);
            row[QStringLiteral("path")] = QString::fromStdString(item.path);
            row[QStringLiteral("line")] = static_cast<int>(item.line);
            row[QStringLiteral("oldSide")] = item.oldSide;
            row[QStringLiteral("newLine")] = static_cast<int>(item.newLine);
            row[QStringLiteral("excerpt")] = static_cast<int>(item.excerpt);
            rows.push_back(row);
        }
        return rows;
    }

    bool AiEvidencePreviewViewModel::openLine(const int index)
    {
        if (!m_explanation || !m_selection || index < 0 || static_cast<std::size_t>(index) >= m_explanation->items.size())
        {
            return false;
        }
        const auto& item = m_explanation->items[static_cast<std::size_t>(index)];
        emit lineRequested(m_repositoryPath, selectionSource(), selectionCommit(), QString::fromStdString(item.path),
                           static_cast<int>(item.newLine));
        return true;
    }

    QString AiEvidencePreviewViewModel::explanationText() const
    {
        if (!m_explanation || !m_selection) return {};
        QString text = selectionText() + QStringLiteral("\n\n");
        if (m_range && m_range->upstream != ai::bo::RevisionRange::Upstream::Present) text += upstreamNotice() + QStringLiteral("\n\n");
        if (!m_explanation->summary.empty()) text += QString::fromStdString(m_explanation->summary) + QStringLiteral("\n\n");
        for (const auto kind : {ai::bo::ExplanationItem::Kind::Change, ai::bo::ExplanationItem::Kind::Check})
        {
            bool first = true;
            for (const auto& item : m_explanation->items)
            {
                if (item.kind != kind) continue;
                if (first) text += (kind == ai::bo::ExplanationItem::Kind::Change ? tr("Changes:") : tr("To verify:")) + QStringLiteral("\n");
                first = false;
                text += QStringLiteral("- %1:%2 %3\n").arg(QString::fromStdString(item.path)).arg(item.line).arg(QString::fromStdString(item.text));
            }
            if (!first) text += QStringLiteral("\n");
        }
        if (m_range)
        {
            text += (m_range->commits.size() < m_range->totalCommits
                         ? tr("Commits (the %1 most recent of %2):").arg(m_range->commits.size()).arg(m_range->totalCommits)
                         : tr("Commits:"))
                + QStringLiteral("\n");
            for (const auto& commit : m_range->commits)
            {
                text += QStringLiteral("- %1 %2\n").arg(shortId(commit.id), QString::fromStdString(commit.subject));
            }
            text += QStringLiteral("\n");
        }
        const auto tests = testFiles();
        if (tests.isEmpty())
        {
            text += tr("Tests: the selection changes no test file.");
        }
        else
        {
            QStringList paths;
            for (const auto& row : tests) paths.push_back(row.toMap().value(QStringLiteral("path")).toString());
            text += tr("Tests added or changed (not run): %1").arg(paths.join(QStringLiteral(", ")));
        }
        return text + QStringLiteral("\n");
    }

    QVariantList AiEvidencePreviewViewModel::draftChecks() const
    {
        if (!m_pack || !hasDraft()) return {};
        return findingRows(ai::bl::DraftReviewer::unknownFiles(currentDraft(m_draftSubject, m_draftBody), *m_pack));
    }

    bool AiEvidencePreviewViewModel::localReviewReliable() const
    {
        return m_localEngine != nullptr && m_localEngine->model().checksDrafts;
    }

    bool AiEvidencePreviewViewModel::localSplitReliable() const
    {
        return m_localEngine != nullptr && m_localEngine->model().assessesSplits;
    }

    QVariantList AiEvidencePreviewViewModel::reviewFindings() const
    {
        return m_review ? findingRows(m_review->findings) : QVariantList();
    }

    QString AiEvidencePreviewViewModel::restingPhase() const
    {
        if (m_explanation) return QStringLiteral("explanation");
        if (m_split) return QStringLiteral("split");
        if (m_review) return QStringLiteral("review");
        return m_proposalSubject.isEmpty() ? QString() : QStringLiteral("proposal");
    }

    bool AiEvidencePreviewViewModel::prepareSend()
    {
        if (m_sendPhase == QStringLiteral("generating")) return false;
        m_sendError.clear();
        if (!m_pack || m_isBuilding || m_stale || !m_transport)
        {
            m_sendError = [stale = m_stale, selection = explaining()]
            {
                if (!stale) return tr("Nothing to send yet.");
                return selection ? tr("The selection changed: refresh the preview first.") : tr("The staging changed: refresh the preview first.");
            };
            emit sendStateChanged();
            return false;
        }
        auto prepared = ai::bl::CommitMessageGenerator::prepare(generationInput());
        if (!prepared)
        {
            m_sendError = [error = prepared.error()] { return aiProviderErrorText(error); };
            emit sendStateChanged();
            return false;
        }
        m_prepared = std::make_shared<const ai::bl::PreparedSend>(std::move(*prepared));
        if (skipsConfirmationNow())
        {
            // Approved once in Settings for this destination; the content stays readable in sendText
            m_sentWithoutConfirmation = true;
            startGeneration(m_prepared->approvalKey);
            return true;
        }
        m_sendPhase = QStringLiteral("confirm");
        emit sendStateChanged();
        return true;
    }

    bool AiEvidencePreviewViewModel::skipsConfirmationNow() const
    {
        // Findings accepted with "Send anyway" are a decision about this content: it is shown before it leaves
        return sendsWithoutConfirmation() && m_secretCheck.state != ai::bo::SecretCheck::State::Blocked;
    }

    bool AiEvidencePreviewViewModel::confirmSend()
    {
        if (m_sendPhase != QStringLiteral("confirm") || !m_prepared) return false;
        m_sentWithoutConfirmation = false;
        startGeneration(m_prepared->approvalKey);
        return true;
    }

    bool AiEvidencePreviewViewModel::regenerate()
    {
        if (m_local && m_sendPhase != QStringLiteral("generating")) return generateLocally();
        if (m_approvedKey.empty() || m_sendPhase == QStringLiteral("generating")) return false;
        auto prepared = ai::bl::CommitMessageGenerator::prepare(generationInput());
        if (!prepared)
        {
            m_sendError = [error = prepared.error()] { return aiProviderErrorText(error); };
            emit sendStateChanged();
            return false;
        }
        if (prepared->approvalKey != m_approvedKey)
        {
            // Something changed since the approval: show it again, unless no confirmation is needed
            m_prepared = std::make_shared<const ai::bl::PreparedSend>(std::move(*prepared));
            if (skipsConfirmationNow())
            {
                m_sentWithoutConfirmation = true;
                startGeneration(m_prepared->approvalKey);
                return true;
            }
            m_sendPhase = QStringLiteral("confirm");
            emit sendStateChanged();
            return true;
        }
        startGeneration(m_approvedKey);
        return true;
    }

    void AiEvidencePreviewViewModel::startGeneration(const std::string& approvalKey)
    {
        stopSendWorker();
        m_local = false;
        m_localStage.clear();
        m_localParts = 0;
        m_approvedKey = approvalKey;
        m_sendPhase = QStringLiteral("generating");
        m_sendError.clear();
        emit sendStateChanged();

        const std::uint64_t generation = m_sendGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<AiEvidencePreviewViewModel> self(this);
        m_sendWorker = std::jthread([this, self, input = generationInput(), approvalKey, generation](const std::stop_token stopToken)
        {
            std::expected<Answer, ai::bo::ProviderError> result =
                std::unexpected(ai::bo::ProviderError{ai::bo::ProviderError::Kind::Cancelled, 0, {}});
            bool keyUnreadable = false;
            std::string apiKey;
            if (input.provider.hasKey())
            {
                const auto secret = decodeAiSecret(input.provider.encryptedKey);
                auto plain = (secret && m_vault) ? m_vault->decrypt(*secret) : std::unexpected(std::string("unreadable"));
                if (plain) apiKey = std::move(*plain);
                else keyUnreadable = true;
            }
            if (!keyUnreadable && !stopToken.stop_requested())
            {
                const ai::bl::CommitMessageGenerator generator(*m_transport);
                if (input.task == ai::bo::AiTask::Split)
                {
                    result = generator.split(input, approvalKey, apiKey, stopToken)
                                 .transform([](ai::bo::CommitSplit split) { return Answer{.proposal = {}, .review = {}, .explanation = {}, .split = std::move(split)}; });
                }
                else if (input.task == ai::bo::AiTask::Explain)
                {
                    result = generator.explain(input, approvalKey, apiKey, stopToken)
                                 .transform([](ai::bo::SelectionExplanation explanation)
                                 { return Answer{.proposal = {}, .review = {}, .explanation = std::move(explanation)}; });
                }
                else if (input.task == ai::bo::AiTask::DraftReview)
                {
                    result = generator.review(input, approvalKey, apiKey, stopToken)
                                 .transform([](ai::bo::DraftReview review) { return Answer{.proposal = {}, .review = std::move(review)}; });
                }
                else
                {
                    result = generator.generate(input, approvalKey, apiKey, stopToken)
                                 .transform([](ai::bo::CommitProposal proposal) { return Answer{.proposal = std::move(proposal), .review = {}}; });
                }
            }
            QMetaObject::invokeMethod(
                self,
                [self, generation, keyUnreadable, result = std::move(result)]() mutable
                {
                    if (!self || generation != self->m_sendGeneration.load(std::memory_order_acquire)) return;
                    self->finishGeneration(std::move(result), keyUnreadable);
                },
                Qt::QueuedConnection);
        });
    }

    bool AiEvidencePreviewViewModel::localOnGpu() const
    {
        if (m_localEngine == nullptr) return false;
        if (m_contextPlan && m_contextPlan->onGpu) return true;
        const QString device = m_localEngine->lastDevice();
        return !device.isEmpty() && device != QStringLiteral("cpu");
    }

    QString AiEvidencePreviewViewModel::localModelName() const
    {
        return m_localEngine != nullptr ? QString::fromStdString(m_localEngine->model().displayName) : QString();
    }

    QString AiEvidencePreviewViewModel::localDevice() const
    {
        if (m_contextPlan && !m_contextPlan->device.empty()) return QString::fromStdString(m_contextPlan->device);
        return m_localEngine != nullptr ? m_localEngine->lastDevice() : QString();
    }

    int AiEvidencePreviewViewModel::localContextTokens() const
    {
        if (m_localEngine == nullptr) return 0;
        if (m_contextPlan && m_contextModelId == m_localEngine->model().id) return static_cast<int>(m_contextPlan->contextTokens);
        return static_cast<int>(m_localEngine->model().contextTokens);
    }

    bool AiEvidencePreviewViewModel::localFellBack() const
    {
        if (m_localEngine == nullptr) return false;
        const auto state = m_localEngine->deviceState();
        const std::scoped_lock lock(state->mutex);
        return state->fellBack;
    }

    void AiEvidencePreviewViewModel::finishGeneration(std::expected<Answer, ai::bo::ProviderError> result, const bool keyUnreadable)
    {
        m_localStage.clear();
        if (m_local && m_localEngine) m_localEngine->noteDeviceUsed(); // Settings shows the device of this run
        if (m_detached)
        {
            if (!keyUnreadable && result && result->proposal)
            {
                emit proposalAccepted(m_repositoryPath, QString::fromStdString(result->proposal->subject),
                                      QString::fromStdString(result->proposal->body), true);
                closeNow();
                return;
            }
            if (!keyUnreadable && !result && result.error().detail == "gpu_memory")
            {
                m_cpuContext = true;
                m_retryLocal = true;
                m_sendPhase.clear();
                start();
                return;
            }
            failInBackground(keyUnreadable ? tr("The saved API key cannot be read. Enter it again in Settings > AI.")
                : aiProviderErrorText(result ? ai::bo::ProviderError{ai::bo::ProviderError::Kind::EmptyAnswer, 0, {}} : result.error()));
            return;
        }
        if (keyUnreadable)
        {
            m_sendPhase.clear();
            m_sendError = [] { return tr("The saved API key cannot be read. Enter it again in Settings > AI."); };
        }
        else if (result && result->split)
        {
            m_split = std::move(*result->split);
            m_highlightedGroup = -1;
            m_sendPhase = QStringLiteral("split");
        }
        else if (result && result->explanation)
        {
            m_explanation = std::move(*result->explanation);
            m_sendPhase = QStringLiteral("explanation");
        }
        else if (result && result->review)
        {
            m_review = std::move(*result->review);
            // The corrected message, if any, goes through the same "Use subject" / "Use message" as a proposal
            m_proposalSubject = m_review->suggestion ? QString::fromStdString(m_review->suggestion->subject) : QString();
            m_proposalBody = m_review->suggestion ? QString::fromStdString(m_review->suggestion->body) : QString();
            m_sendPhase = QStringLiteral("review");
        }
        else if (result && result->proposal)
        {
            m_proposalSubject = QString::fromStdString(result->proposal->subject);
            m_proposalBody = QString::fromStdString(result->proposal->body);
            m_sendPhase = QStringLiteral("proposal");
        }
        else
        {
            m_sendPhase = restingPhase();
            m_sendError = [error = result ? ai::bo::ProviderError{ai::bo::ProviderError::Kind::EmptyAnswer, 0, {}} : result.error()]
            { return aiProviderErrorText(error); };
            // The GPU's memory was taken after the probe (task 7.9): the evidence is built again for the
            // processor, and the user sees it before sending
            if (!result && result.error().detail == "gpu_memory")
            {
                m_cpuContext = true;
                emit sendStateChanged();
                start();
                return;
            }
        }
        emit sendStateChanged();
    }

    // --- Local generation (task 7.5c) -----------------------------------------------------------------------

    void AiEvidencePreviewViewModel::setLocalEngine(LocalEngineViewModel* engine, ai::ports::ILocalEngineRunner* runner)
    {
        if (m_localEngine) disconnect(m_localEngine, nullptr, this, nullptr);
        m_localEngine = engine;
        m_localRunner = runner;
        if (m_localEngine) connect(m_localEngine, &LocalEngineViewModel::changed, this, &AiEvidencePreviewViewModel::sendStateChanged);
        emit sendStateChanged();
    }

    bool AiEvidencePreviewViewModel::localReady() const
    {
        return m_localEngine != nullptr && m_localRunner != nullptr && m_localEngine->ready();
    }

    bool AiEvidencePreviewViewModel::canGenerateLocally() const
    {
        return m_pack.has_value() && !m_stale && !m_isBuilding && localReady()
            && allowedNow(static_cast<int>(ai::bl::AiCapability::LocalInference)) && taskReady();
    }

    int AiEvidencePreviewViewModel::localDigestParts() const
    {
        if (!m_pack || explaining() || reviewing() || splitting()) return 0;
        ai::bl::LocalGenerationInput input;
        input.pack = *m_pack;
        return static_cast<int>(ai::bl::LocalCommitGenerator::digestParts(input));
    }

    bool AiEvidencePreviewViewModel::generateLocally()
    {
        if (m_sendPhase == QStringLiteral("generating")) return false;
        m_sendError.clear();
        if (!m_pack || m_isBuilding || m_stale)
        {
            m_sendError = [stale = m_stale, selection = explaining()]
            {
                if (!stale) return tr("Nothing to send yet.");
                return selection ? tr("The selection changed: refresh the preview first.") : tr("The staging changed: refresh the preview first.");
            };
            emit sendStateChanged();
            return false;
        }
        const auto setup = (m_localEngine && m_localRunner) ? m_localEngine->setup() : std::nullopt;
        if (!setup)
        {
            m_sendError = [] { return tr("The local engine is not installed. Install it in Settings > AI."); };
            emit sendStateChanged();
            return false;
        }
        ai::bl::LocalGenerationInput input;
        input.preferences = m_settings.aiPreferences();
        input.repositoryId = m_repositoryId.toStdString();
        input.pack = *m_pack;
        input.style = m_style;
        input.note = m_note.trimmed().toStdString();
        input.language = m_language.toStdString();
        input.worker = setup->worker;
        input.modelPath = setup->modelPath;
        input.model = setup->model;
        input.gpu = setup->gpu;
        input.device = m_localEngine->deviceState();
        input.digestCache = m_digestCache;
        // A pack sized for another model's GPU context would not fit this one: build it again first
        if (m_contextPlan && m_contextPlan->onGpu && m_contextModelId != setup->model.id)
        {
            m_sendError = [] { return tr("The local model changed: refresh the preview first."); };
            emit sendStateChanged();
            return false;
        }
        if (m_contextModelId == setup->model.id) input.context = m_contextPlan;
        if (explaining())
        {
            input.task = ai::bo::AiTask::Explain;
            input.selection = *m_selection;
            input.note.clear();
        }
        else if (reviewing())
        {
            input.task = ai::bo::AiTask::DraftReview;
            input.draft = currentDraft(m_draftSubject, m_draftBody);
        }
        else if (splitting())
        {
            input.task = ai::bo::AiTask::Split;
        }
        if (const auto request = ai::bl::LocalCommitGenerator::prepare(input); !request)
        {
            m_sendError = [error = request.error()] { return aiProviderErrorText(error); };
            emit sendStateChanged();
            return false;
        }

        stopSendWorker();
        m_prepared.reset();
        m_approvedKey.clear();
        m_local = true;
        m_sentWithoutConfirmation = false;
        m_localStage = QStringLiteral("loading");
        m_localProgress = 0.0;
        m_localParts = 0;
        m_localPart = 0;
        m_localRemainingSeconds = -1;
        m_sendPhase = QStringLiteral("generating");
        emit sendStateChanged();

        const std::uint64_t generation = m_sendGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<AiEvidencePreviewViewModel> self(this);
        auto* runner = m_localRunner;
        m_sendWorker = std::jthread([self, runner, input = std::move(input), generation](const std::stop_token stop)
        {
            const auto onProgress = [self, generation](const ai::bo::LocalEngineEvent& event)
            {
                const bool reading = event.kind == ai::bo::LocalEngineEvent::Kind::Loaded
                    || event.processed < event.promptTokens;
                const double share = event.promptTokens > 0
                    ? static_cast<double>(event.processed) / static_cast<double>(event.promptTokens) : 0.0;
                QMetaObject::invokeMethod(
                    self,
                    [self, generation, reading, share]()
                    {
                        if (!self || generation != self->m_sendGeneration.load(std::memory_order_acquire)) return;
                        self->m_localStage = reading ? QStringLiteral("reading") : QStringLiteral("writing");
                        self->m_localProgress = share;
                        emit self->sendStateChanged();
                    },
                    Qt::QueuedConnection);
            };
            // A digest (task 7.8): which part is read, and the time left from the parts already read
            const auto onPart = [self, generation](const std::size_t part, const std::size_t parts)
            {
                QMetaObject::invokeMethod(
                    self,
                    [self, generation, part, parts]()
                    {
                        if (!self || generation != self->m_sendGeneration.load(std::memory_order_acquire)) return;
                        const std::int64_t now = QDateTime::currentMSecsSinceEpoch();
                        if (part == 0) self->m_digestStartMs = now;
                        self->m_localParts = static_cast<int>(parts);
                        self->m_localPart = static_cast<int>(part) + 1;
                        // The message itself costs about one part
                        const std::int64_t left = static_cast<std::int64_t>(parts + 1 - part);
                        self->m_localRemainingSeconds = part == 0 ? -1
                            : static_cast<int>((now - self->m_digestStartMs) / static_cast<std::int64_t>(part) * left / 1000);
                        emit self->sendStateChanged();
                    },
                    Qt::QueuedConnection);
            };
            const ai::bl::LocalCommitGenerator generator(*runner);
            std::expected<Answer, ai::bo::ProviderError> result =
                input.task == ai::bo::AiTask::Split
                    ? generator.split(input, onProgress, stop)
                          .transform([](ai::bo::CommitSplit split) { return Answer{.proposal = {}, .review = {}, .explanation = {}, .split = std::move(split)}; })
                : input.task == ai::bo::AiTask::Explain
                    ? generator.explain(input, onProgress, stop)
                          .transform([](ai::bo::SelectionExplanation explanation)
                          { return Answer{.proposal = {}, .review = {}, .explanation = std::move(explanation)}; })
                : input.task == ai::bo::AiTask::DraftReview
                    ? generator.review(input, onProgress, stop)
                          .transform([](ai::bo::DraftReview review) { return Answer{.proposal = {}, .review = std::move(review)}; })
                    : generator.generate(input, onProgress, stop, onPart)
                          .transform([](ai::bo::CommitProposal proposal) { return Answer{.proposal = std::move(proposal), .review = {}}; });
            QMetaObject::invokeMethod(
                self,
                [self, generation, result = std::move(result)]() mutable
                {
                    if (!self || generation != self->m_sendGeneration.load(std::memory_order_acquire)) return;
                    self->finishGeneration(std::move(result), false);
                },
                Qt::QueuedConnection);
        });
        return true;
    }

    void AiEvidencePreviewViewModel::cancelSend()
    {
        if (m_detached || m_retryLocal || m_quick)
        {
            closeNow();
            return;
        }
        if (m_sendPhase == QStringLiteral("generating"))
        {
            stopSendWorker();
            m_localStage.clear();
            m_localParts = 0;
            m_sendPhase = restingPhase();
        }
        else if (m_sendPhase == QStringLiteral("confirm"))
        {
            m_sendPhase = restingPhase();
            m_prepared.reset();
        }
        emit sendStateChanged();
    }

    void AiEvidencePreviewViewModel::discardProposal()
    {
        if (m_sendPhase == QStringLiteral("generating")) stopSendWorker();
        m_proposalSubject.clear();
        m_proposalBody.clear();
        m_review.reset();
        m_explanation.reset();
        m_split.reset();
        m_highlightedGroup = -1;
        m_sendPhase.clear();
        m_sendError.clear();
        m_sentWithoutConfirmation = false;
        emit sendStateChanged();
    }

    bool AiEvidencePreviewViewModel::applyProposal(const bool includeBody)
    {
        const bool resultShown = m_sendPhase == QStringLiteral("proposal") || m_sendPhase == QStringLiteral("review");
        if (!resultShown || m_proposalSubject.isEmpty() || m_repositoryPath.isEmpty()) return false;
        emit proposalAccepted(m_repositoryPath, m_proposalSubject, includeBody ? m_proposalBody : QString(), includeBody);
        return true;
    }

    void AiEvidencePreviewViewModel::invalidateApproval()
    {
        if (m_sendPhase != QStringLiteral("confirm")) return;
        m_prepared.reset();
        m_sendPhase = restingPhase();
        emit sendStateChanged();
    }

    void AiEvidencePreviewViewModel::stopSendWorker()
    {
        m_sendGeneration.fetch_add(1, std::memory_order_acq_rel);
        if (m_sendWorker.joinable())
        {
            m_sendWorker.request_stop();
            m_sendWorker.join();
        }
    }

    void AiEvidencePreviewViewModel::resetSend()
    {
        stopSendWorker();
        m_sendPhase.clear();
        m_prepared.reset();
        m_approvedKey.clear();
        m_sendError.clear();
        m_proposalSubject.clear();
        m_proposalBody.clear();
        m_review.reset();
        m_explanation.reset();
        m_split.reset();
        m_highlightedGroup = -1;
        m_local = false;
        m_localStage.clear();
        m_localParts = 0;
        m_sentWithoutConfirmation = false;
        emit sendStateChanged();
    }
} // namespace gf::desktop
