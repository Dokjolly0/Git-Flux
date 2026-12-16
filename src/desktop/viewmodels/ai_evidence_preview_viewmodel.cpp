#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bl/commit_message_generator.hpp"
#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/draft_review.hpp"
#include "core/modules/ai/bl/endpoint_policy.hpp"
#include "core/modules/ai/bl/local_commit_generator.hpp"
#include "core/modules/ai/bl/provider_protocol.hpp"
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

        QString errorText(const ai::bo::EvidenceError& error)
        {
            using Kind = ai::bo::EvidenceError::Kind;
            switch (error.kind)
            {
            case Kind::NothingStaged: return AiEvidencePreviewViewModel::tr("Nothing is staged: stage the changes to describe first.");
            case Kind::UnresolvedConflicts: return AiEvidencePreviewViewModel::tr("Resolve the conflicts before asking for a commit message.");
            case Kind::StagingChanged: return AiEvidencePreviewViewModel::tr("The staging changed while it was read. Refresh to try again.");
            case Kind::Cancelled: return {};
            case Kind::GitFailed: break;
            }
            return AiEvidencePreviewViewModel::tr("Git could not read the staged changes: %1").arg(translateCoreMessage(error.message));
        }
    } // namespace

    AiEvidencePreviewViewModel::AiEvidencePreviewViewModel(git::ports::IGitCommandExecutor& git,
                                                           const SettingsViewModel& settings,
                                                           const plugins::bl::SecretScanService* scanner,
                                                           ai::ports::IHttpTransport* transport,
                                                           const infra::security::CryptoVault* vault, QObject* parent)
        : QObject(parent), m_git(git), m_settings(settings), m_scanner(scanner), m_transport(transport), m_vault(vault)
    {
        // canSend and the other send properties depend on the preview state too
        connect(this, &AiEvidencePreviewViewModel::stateChanged, this, &AiEvidencePreviewViewModel::sendStateChanged);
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
        stopWorker();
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
        start();
        return true;
    }

    void AiEvidencePreviewViewModel::refresh()
    {
        if (m_repositoryPath.isEmpty()) return;
        if (!isAvailableFor(m_repositoryId))
        {
            close();
            return;
        }
        start();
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
        ai::bo::EvidenceRequest request;
        request.repository = qStringToPath(m_repositoryPath);
        request.pinned = m_pinned;
        const bool scan = m_secretNeeded;
        QPointer<AiEvidencePreviewViewModel> self(this);
        m_worker = std::jthread([this, self, request, scan, generation](const std::stop_token stopToken)
        {
            BuildResult result{.generation = generation,
                               .pack = ai::bl::StagedEvidenceService(m_git).build(request, stopToken),
                               .style = {},
                               .secretCheck = {}};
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
            close();
            return;
        }
        if (!result.pack)
        {
            m_pack.reset();
            m_errorMessage = [error = result.pack.error()] { return errorText(error); };
            emit stateChanged();
            return;
        }
        m_pack = std::move(*result.pack);
        m_pinned = m_pack->pinned; // forget inclusions that no longer exist or fit
        m_style = std::move(result.style);
        m_secretCheck = std::move(result.secretCheck);
        if (m_secretCheck.message.empty()) m_secretMessage.clear();
        else m_secretMessage = [message = m_secretCheck.message] { return translateCoreMessage(message); };
        if (m_secretOverride && m_secretOverride->contentKey != m_secretCheck.contentKey) m_secretOverride.reset();
        emit stateChanged();
    }

    void AiEvidencePreviewViewModel::cancel()
    {
        if (!m_isBuilding) return;
        stopWorker();
        m_isBuilding = false;
        emit stateChanged();
    }

    void AiEvidencePreviewViewModel::close()
    {
        stopWorker();
        resetSend();
        m_note.clear();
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
            close();
            return;
        }
        // Local only now: a request on its way is stopped and an approval is void. A local generation goes on
        // while the repository allows local inference.
        if (!allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend)))
        {
            if (m_sendPhase == QStringLiteral("generating") && !m_local) cancelSend();
            invalidateApproval();
        }
        if (m_local && m_sendPhase == QStringLiteral("generating")
            && !allowedNow(static_cast<int>(ai::bl::AiCapability::LocalInference)))
        {
            cancelSend();
        }
        emit sendStateChanged();
        // Local only <-> Send with confirmation: the secret check applies or not; build again on request
        if (allowedNow(static_cast<int>(ai::bl::AiCapability::ExternalSend)) != m_secretNeeded) markStale();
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
        QString text = stagedFiles() == 1 ? tr("1 file staged") : tr("%1 files staged").arg(stagedFiles());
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
        return m_transport != nullptr && providerReady() && externalSendAllowed() && (!reviewing() || hasDraft());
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
        if (reviewing())
        {
            input.task = ai::bo::AiTask::DraftReview;
            input.draft = currentDraft(m_draftSubject, m_draftBody);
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
        if (task == m_task || (task != QStringLiteral("message") && task != QStringLiteral("review"))) return;
        if (m_sendPhase == QStringLiteral("generating")) return;
        m_task = task;
        resetSend(); // a result and an approval belong to one action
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

    QVariantList AiEvidencePreviewViewModel::reviewFindings() const
    {
        return m_review ? findingRows(m_review->findings) : QVariantList();
    }

    QString AiEvidencePreviewViewModel::restingPhase() const
    {
        if (m_review) return QStringLiteral("review");
        return m_proposalSubject.isEmpty() ? QString() : QStringLiteral("proposal");
    }

    bool AiEvidencePreviewViewModel::prepareSend()
    {
        if (m_sendPhase == QStringLiteral("generating")) return false;
        m_sendError.clear();
        if (!m_pack || m_isBuilding || m_stale || !m_transport)
        {
            m_sendError = [stale = m_stale] { return stale ? tr("The staging changed: refresh the preview first.") : tr("Nothing to send yet."); };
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
        m_sendPhase = QStringLiteral("confirm");
        emit sendStateChanged();
        return true;
    }

    bool AiEvidencePreviewViewModel::confirmSend()
    {
        if (m_sendPhase != QStringLiteral("confirm") || !m_prepared) return false;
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
            // Something changed since the approval: show it again
            m_prepared = std::make_shared<const ai::bl::PreparedSend>(std::move(*prepared));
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
                if (input.task == ai::bo::AiTask::DraftReview)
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

    void AiEvidencePreviewViewModel::finishGeneration(std::expected<Answer, ai::bo::ProviderError> result, const bool keyUnreadable)
    {
        m_localStage.clear();
        if (keyUnreadable)
        {
            m_sendPhase.clear();
            m_sendError = [] { return tr("The saved API key cannot be read. Enter it again in Settings > AI."); };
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
            && allowedNow(static_cast<int>(ai::bl::AiCapability::LocalInference)) && (!reviewing() || hasDraft());
    }

    bool AiEvidencePreviewViewModel::generateLocally()
    {
        if (m_sendPhase == QStringLiteral("generating")) return false;
        m_sendError.clear();
        if (!m_pack || m_isBuilding || m_stale)
        {
            m_sendError = [stale = m_stale] { return stale ? tr("The staging changed: refresh the preview first.") : tr("Nothing to send yet."); };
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
        if (reviewing())
        {
            input.task = ai::bo::AiTask::DraftReview;
            input.draft = currentDraft(m_draftSubject, m_draftBody);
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
        m_localStage = QStringLiteral("loading");
        m_localProgress = 0.0;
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
            const ai::bl::LocalCommitGenerator generator(*runner);
            std::expected<Answer, ai::bo::ProviderError> result =
                input.task == ai::bo::AiTask::DraftReview
                    ? generator.review(input, onProgress, stop)
                          .transform([](ai::bo::DraftReview review) { return Answer{.proposal = {}, .review = std::move(review)}; })
                    : generator.generate(input, onProgress, stop)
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
        if (m_sendPhase == QStringLiteral("generating"))
        {
            stopSendWorker();
            m_localStage.clear();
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
        m_sendPhase.clear();
        m_sendError.clear();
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
        m_local = false;
        m_localStage.clear();
        emit sendStateChanged();
    }
} // namespace gf::desktop
