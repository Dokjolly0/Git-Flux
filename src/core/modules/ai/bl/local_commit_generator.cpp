#include "core/modules/ai/bl/local_message_repair.hpp"
#include "core/modules/ai/bl/local_commit_generator.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bl/commit_digest.hpp"
#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/commit_proposal_parser.hpp"
#include "core/modules/ai/bl/commit_splitter.hpp"
#include "core/modules/ai/bl/draft_review.hpp"
#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/modules/ai/bl/selection_explainer.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <system_error>

namespace gf::ai::bl
{
    namespace
    {
        using Kind = bo::ProviderError::Kind;

        std::unexpected<bo::ProviderError> fail(const Kind kind, std::string detail = {})
        {
            return std::unexpected(bo::ProviderError{.kind = kind, .httpStatus = 0, .detail = std::move(detail)});
        }

        bool isFile(const std::filesystem::path& path)
        {
            std::error_code ec;
            return !path.empty() && path.is_absolute() && std::filesystem::is_regular_file(path, ec);
        }
    } // namespace

    LocalCommitGenerator::LocalCommitGenerator(ports::ILocalEngineRunner& runner) noexcept
        : runner_(runner)
    {
    }

    std::expected<bo::LocalEngineRequest, bo::ProviderError> LocalCommitGenerator::prepare(const LocalGenerationInput& input)
    {
        if (!AiAccessPolicy::allows(input.preferences, input.repositoryId, AiCapability::LocalInference))
        {
            return fail(Kind::NotAllowed);
        }
        if (!isFile(input.worker)) return fail(Kind::NotConfigured, "local worker");
        if (!isFile(input.modelPath) || input.modelPath.extension() != ".gguf") return fail(Kind::NotConfigured, "local model");

        const bool review = input.task == bo::AiTask::DraftReview;
        const bool explain = input.task == bo::AiTask::Explain;
        const bool split = input.task == bo::AiTask::Split;
        if (review && input.draft.subject.empty()) return fail(Kind::NotConfigured, "draft");
        if (explain && input.pack.excerpts.empty()) return fail(Kind::NotConfigured, "selection");
        if (split && !CommitSplitter::canSplit(input.pack)) return fail(Kind::NotConfigured, "files");
        const CommitPrompt prompt = review    ? DraftReviewer::buildPrompt(input.pack, input.style, input.draft, input.note, input.language)
                                    : explain ? SelectionExplainer::buildPrompt(input.pack, input.selection, input.style, input.language)
                                    : split   ? CommitSplitter::buildPrompt(input.pack, input.style, input.note, input.language)
                                              : CommitPromptBuilder::build(input.pack, input.style, input.note, input.language);
        bo::LocalEngineRequest request;
        request.modelPath = core::pathToUtf8(input.modelPath);
        request.format = input.model.format;
        request.system = prompt.system;
        request.user = prompt.user;
        request.grammar = review    ? DraftReviewer::grammar(input.draft)
                          : explain ? SelectionExplainer::grammar()
                          : split   ? CommitSplitter::grammar(input.pack)
                                    : LocalEngineProtocol::commitGrammar(input.style);
        request.maxTokens = review    ? std::max(input.maxAnswerTokens, DraftReviewer::kMaxAnswerTokens)
                            : explain ? std::max(input.maxAnswerTokens, SelectionExplainer::kMaxAnswerTokens)
                            : split   ? std::max(input.maxAnswerTokens, CommitSplitter::kMaxAnswerTokens)
                                      : input.maxAnswerTokens;
        request.threads = input.threads;
        request.gpu = input.gpu;
        // A review also carries the draft's statements, and both a review and an explanation a longer answer
        const std::size_t extra = review    ? DraftReviewer::kExtraContextTokens
                                  : explain ? SelectionExplainer::extraContextTokens(input.selection)
                                  : split   ? CommitSplitter::extraContextTokens(input.pack)
                                            : 0;
        request.contextLimit = input.context ? input.context->limitWith(extra) : input.model.contextTokens + extra;
        // A context the processor would read for minutes: the GPU or nothing (task 7.9)
        if (input.context && input.context->onGpu && input.gpu != bo::LocalGpuMode::Off) request.gpu = bo::LocalGpuMode::On;
        // A check, an explanation or an assessment should not vary between runs
        request.temperature = review || explain || split ? 0.0 : 0.2;
        return request;
    }

    std::size_t LocalCommitGenerator::digestParts(const LocalGenerationInput& input)
    {
        if (input.task != bo::AiTask::CommitMessage || !input.summarizeInParts) return 0;
        const auto plan = CommitDigest::plan(input.pack);
        return CommitDigest::applies(input.pack, plan) ? plan.parts.size() : 0;
    }

    std::optional<LocalDeviceProbe> LocalCommitGenerator::probe(const std::filesystem::path& worker, const bo::LocalGpuMode mode,
                                                                const std::stop_token stop) const
    {
        if (mode == bo::LocalGpuMode::Off || !isFile(worker) || stop.stop_requested()) return std::nullopt;
        // A worker answers in about 0.2 s; one that hangs must not hold the preview for long
        bo::LocalEngineRequest request;
        request.probe = true;
        request.gpu = mode;
        const auto answer = runner_.run(ports::LocalEngineRun{.worker = worker, .request = request, .timeout = std::chrono::seconds(5)},
                                        {}, stop);
        if (!answer || answer->kind != bo::LocalEngineEvent::Kind::Probe) return std::nullopt;
        return LocalDeviceProbe{.device = answer->device.empty() ? std::string("cpu") : answer->device,
                                .gpuFreeBytes = answer->gpuFreeBytes, .gpuTotalBytes = answer->gpuTotalBytes};
    }

    std::expected<bo::CommitProposal, bo::ProviderError> LocalCommitGenerator::generate(const LocalGenerationInput& input,
                                                                                       const ports::LocalEngineProgress& onProgress,
                                                                                       const std::stop_token stop,
                                                                                       const LocalPartProgress& onPart) const
    {
        if (input.task != bo::AiTask::CommitMessage) return fail(Kind::NotConfigured, "task");
        const auto single = prepare(input);
        if (!single) return std::unexpected(single.error());
        const auto plan = input.summarizeInParts ? CommitDigest::plan(input.pack) : DigestPlan{};
        if (!CommitDigest::applies(input.pack, plan))
        {
            auto text = runRequest(input, *single, onProgress, stop);
            if (!text) return std::unexpected(text.error());
            // The body as the digest's: lines cut by the grammar joined, then wrapped at 72 between words
            return CommitProposalParser::parse(CommitDigest::reflowBody(LocalMessageRepair::repair(*text, LocalEngineProtocol::subjectChars(input.style)), LocalEngineProtocol::kBodyLineChars));
        }

        std::vector<std::vector<std::string>> summaries;
        for (std::size_t i = 0; i < plan.parts.size(); ++i)
        {
            if (stop.stop_requested()) return fail(Kind::Cancelled);
            if (onPart) onPart(i, plan.parts.size());
            const CommitPrompt prompt = CommitDigest::partPrompt(input.pack, plan, i, input.note);
            const std::string key = input.model.id + '\x1f' + prompt.system + '\x1f' + prompt.user;
            if (input.digestCache)
            {
                const std::scoped_lock lock(input.digestCache->mutex);
                if (const auto it = input.digestCache->parts.find(key); it != input.digestCache->parts.end())
                {
                    summaries.push_back(it->second);
                    continue;
                }
            }
            bo::LocalEngineRequest request = *single;
            request.system = prompt.system;
            request.user = prompt.user;
            request.grammar = CommitDigest::partGrammar();
            request.maxTokens = CommitDigest::kPartAnswerTokens;
            request.temperature = 0.0; // the same part always reads the same way, so the cache holds
            auto text = runRequest(input, std::move(request), onProgress, stop);
            if (!text) return std::unexpected(text.error());
            summaries.push_back(CommitDigest::parsePart(*text, input.pack, plan.parts[i]));
            if (input.digestCache)
            {
                const std::scoped_lock lock(input.digestCache->mutex);
                if (input.digestCache->parts.size() >= 256) input.digestCache->parts.clear();
                input.digestCache->parts[key] = summaries.back();
            }
        }

        if (stop.stop_requested()) return fail(Kind::Cancelled);
        if (onPart) onPart(plan.parts.size(), plan.parts.size());
        const CommitPrompt prompt = CommitDigest::finalPrompt(input.pack, plan, summaries, input.style, input.note, input.language);
        bo::LocalEngineRequest request = *single;
        request.system = prompt.system;
        request.user = prompt.user;
        request.grammar = CommitDigest::messageGrammar(input.style);
        // Up to 16 parts of summaries next to the inventory: a little more room than one pack
        request.contextLimit = input.context ? input.context->limitWith(1024) : input.model.contextTokens + 1024;
        auto text = runRequest(input, std::move(request), onProgress, stop);
        if (!text) return std::unexpected(text.error());
        return CommitProposalParser::parse(CommitDigest::reflowBody(LocalMessageRepair::repair(*text, LocalEngineProtocol::subjectChars(input.style)), CommitDigest::kMessageLineChars));
    }

    std::expected<bo::DraftReview, bo::ProviderError> LocalCommitGenerator::review(const LocalGenerationInput& input,
                                                                                   const ports::LocalEngineProgress& onProgress,
                                                                                   const std::stop_token stop) const
    {
        if (input.task != bo::AiTask::DraftReview) return fail(Kind::NotConfigured, "task");
        auto text = run(input, onProgress, stop);
        if (!text) return std::unexpected(text.error());
        return DraftReviewer::parse(*text, input.draft, input.pack);
    }

    std::expected<bo::SelectionExplanation, bo::ProviderError> LocalCommitGenerator::explain(const LocalGenerationInput& input,
                                                                                            const ports::LocalEngineProgress& onProgress,
                                                                                            const std::stop_token stop) const
    {
        if (input.task != bo::AiTask::Explain) return fail(Kind::NotConfigured, "task");
        auto text = run(input, onProgress, stop);
        if (!text) return std::unexpected(text.error());
        return SelectionExplainer::parse(*text, input.pack);
    }

    std::expected<bo::CommitSplit, bo::ProviderError> LocalCommitGenerator::split(const LocalGenerationInput& input,
                                                                                  const ports::LocalEngineProgress& onProgress,
                                                                                  const std::stop_token stop) const
    {
        if (input.task != bo::AiTask::Split) return fail(Kind::NotConfigured, "task");
        auto text = run(input, onProgress, stop);
        if (!text) return std::unexpected(text.error());
        return CommitSplitter::parse(*text, input.pack);
    }

    std::expected<std::string, bo::ProviderError> LocalCommitGenerator::run(const LocalGenerationInput& input,
                                                                            const ports::LocalEngineProgress& onProgress,
                                                                            const std::stop_token stop) const
    {
        auto request = prepare(input);
        if (!request) return std::unexpected(request.error());
        return runRequest(input, std::move(*request), onProgress, stop);
    }

    std::expected<std::string, bo::ProviderError> LocalCommitGenerator::runRequest(const LocalGenerationInput& input,
                                                                                   bo::LocalEngineRequest request,
                                                                                   const ports::LocalEngineProgress& onProgress,
                                                                                   const std::stop_token stop) const
    {
        if (stop.stop_requested()) return fail(Kind::Cancelled);
        const bool automatic = request.gpu == bo::LocalGpuMode::Auto;
        if (automatic && input.device)
        {
            const std::scoped_lock lock(input.device->mutex);
            if (input.device->gpuFailed) request.gpu = bo::LocalGpuMode::Off;
        }
        bool fellBack = false;
        auto done = runner_.run(ports::LocalEngineRun{.worker = input.worker, .request = request}, onProgress, stop);
        // A worker that crashed or failed while running (a GPU driver can): once more on the processor. Errors
        // the processor would repeat (a missing model, a bad request, a timeout, a cancel) are not retried.
        if (!done && automatic && request.gpu == bo::LocalGpuMode::Auto && !stop.stop_requested()
            && (done.error().kind == Kind::ServerError || done.error().kind == Kind::MalformedResponse))
        {
            request.gpu = bo::LocalGpuMode::Off;
            fellBack = true;
            done = runner_.run(ports::LocalEngineRun{.worker = input.worker, .request = request}, onProgress, stop);
        }
        if (input.device)
        {
            const std::scoped_lock lock(input.device->mutex);
            if (fellBack && done) input.device->gpuFailed = true;
            input.device->fellBack = fellBack && done;
            if (done) input.device->lastDevice = done->device;
        }
        // The GPU's memory was taken after the probe: the pack must be built again for the processor
        if (!done && input.context && input.context->onGpu && done.error().kind == Kind::NotConfigured
            && done.error().detail == "gpu")
        {
            return fail(Kind::NotConfigured, "gpu_memory");
        }
        if (!done) return std::unexpected(done.error());
        if (done->code == "length") return fail(Kind::Truncated);
        return std::move(done->text);
    }
} // namespace gf::ai::bl
