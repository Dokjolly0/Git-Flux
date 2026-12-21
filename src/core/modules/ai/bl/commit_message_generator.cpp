#include "core/modules/ai/bl/commit_message_generator.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/commit_proposal_parser.hpp"
#include "core/modules/ai/bl/commit_splitter.hpp"
#include "core/modules/ai/bl/draft_review.hpp"
#include "core/modules/ai/bl/endpoint_policy.hpp"
#include "core/modules/ai/bl/evidence_secret_gate.hpp"
#include "core/modules/ai/bl/openai_compatible_protocol.hpp"
#include "core/modules/ai/bl/provider_protocol.hpp"
#include "core/modules/ai/bl/selection_explainer.hpp"

#include <algorithm>
#include <cstdint>
#include <format>

namespace gf::ai::bl
{
    namespace
    {
        using Kind = bo::ProviderError::Kind;

        std::unexpected<bo::ProviderError> fail(const Kind kind, std::string detail = {})
        {
            return std::unexpected(bo::ProviderError{.kind = kind, .httpStatus = 0, .detail = std::move(detail)});
        }

        std::string identity(const std::string_view kind, const std::string_view url, const std::string_view model,
                             const std::string_view body)
        {
            std::uint64_t hash = 0xcbf29ce484222325ULL;
            for (const std::string_view part : {kind, url, model, body})
            {
                for (const char c : part)
                {
                    hash ^= static_cast<unsigned char>(c);
                    hash *= 0x100000001b3ULL;
                }
                hash ^= 0xffU;
                hash *= 0x100000001b3ULL;
            }
            return std::format("{:016x}-{}", hash, body.size());
        }

        /// Model, endpoint and key presence: what every request needs, whatever it carries.
        struct Target
        {
            std::string model;
            bo::ProviderEndpoint endpoint;
        };

        std::expected<Target, bo::ProviderError> resolve(const bo::AiProviderSettings& provider)
        {
            if (provider.baseUrl.empty()) return fail(Kind::NotConfigured);
            auto model = ProviderProtocol::checkModel(provider.kind, provider.model);
            if (!model) return std::unexpected(model.error());
            auto endpoint = EndpointPolicy::parse(provider.baseUrl);
            if (!endpoint) return std::unexpected(endpoint.error());
            if (bo::requiresKey(provider.kind) && !provider.hasKey()) return fail(Kind::NotConfigured, "key");
            return Target{.model = std::move(*model), .endpoint = std::move(*endpoint)};
        }
    } // namespace

    CommitMessageGenerator::CommitMessageGenerator(ports::IHttpTransport& transport) noexcept
        : transport_(transport)
    {
    }

    std::expected<PreparedSend, bo::ProviderError> CommitMessageGenerator::prepare(const GenerationInput& input)
    {
        if (!AiAccessPolicy::allows(input.preferences, input.repositoryId, AiCapability::ExternalSend)) return fail(Kind::NotAllowed);
        auto target = resolve(input.provider);
        if (!target) return std::unexpected(target.error());
        if (!EvidenceSecretGate::allowsSend(input.secretCheck, EvidenceSecretGate::contentKey(input.pack, {}), input.secretOverride))
        {
            return fail(Kind::SecretsBlocked);
        }

        const bool review = input.task == bo::AiTask::DraftReview;
        const bool explain = input.task == bo::AiTask::Explain;
        const bool split = input.task == bo::AiTask::Split;
        if (review && input.draft.subject.empty()) return fail(Kind::NotConfigured, "draft");
        if (explain && input.pack.excerpts.empty()) return fail(Kind::NotConfigured, "selection");
        if (split && !CommitSplitter::canSplit(input.pack)) return fail(Kind::NotConfigured, "files");
        const auto prompt = review    ? DraftReviewer::buildPrompt(input.pack, input.style, input.draft, input.note, input.language)
                            : explain ? SelectionExplainer::buildPrompt(input.pack, input.selection, input.style, input.language)
                            : split   ? CommitSplitter::buildPrompt(input.pack, input.style, input.note, input.language)
                                      : CommitPromptBuilder::build(input.pack, input.style, input.note, input.language);
        const std::size_t maxTokens = review    ? std::max(input.maxAnswerTokens, DraftReviewer::kMaxAnswerTokens)
                                      : explain ? std::max(input.maxAnswerTokens, SelectionExplainer::kMaxAnswerTokens)
                                      : split   ? std::max(input.maxAnswerTokens, CommitSplitter::kMaxAnswerTokens)
                                                : input.maxAnswerTokens;
        const bo::ProviderKind kind = input.provider.kind;
        PreparedSend send;
        send.kind = kind;
        send.endpoint = target->endpoint;
        send.url = ProviderProtocol::url(kind, target->endpoint, target->model);
        send.model = target->model;
        send.body = ProviderProtocol::body(kind, target->model, prompt, maxTokens);
        send.readableText = "[instructions]\n" + prompt.system + "\n[data]\n" + prompt.user;
        send.approvalKey = identity(bo::providerKindId(kind), send.url, send.model, send.body);
        send.sendsApiKey = input.provider.hasKey();
        return send;
    }

    std::expected<bo::CommitProposal, bo::ProviderError>
    CommitMessageGenerator::generate(const GenerationInput& input, const std::string_view approvalKey,
                                     const std::string_view apiKey, const std::stop_token stopToken) const
    {
        if (input.task != bo::AiTask::CommitMessage) return fail(Kind::NotConfigured, "task");
        auto text = ask(input, approvalKey, apiKey, stopToken);
        if (!text) return std::unexpected(text.error());
        return CommitProposalParser::parse(*text);
    }

    std::expected<bo::DraftReview, bo::ProviderError>
    CommitMessageGenerator::review(const GenerationInput& input, const std::string_view approvalKey,
                                   const std::string_view apiKey, const std::stop_token stopToken) const
    {
        if (input.task != bo::AiTask::DraftReview) return fail(Kind::NotConfigured, "task");
        auto text = ask(input, approvalKey, apiKey, stopToken);
        if (!text) return std::unexpected(text.error());
        return DraftReviewer::parse(*text, input.draft, input.pack);
    }

    std::expected<bo::SelectionExplanation, bo::ProviderError>
    CommitMessageGenerator::explain(const GenerationInput& input, const std::string_view approvalKey,
                                    const std::string_view apiKey, const std::stop_token stopToken) const
    {
        if (input.task != bo::AiTask::Explain) return fail(Kind::NotConfigured, "task");
        auto text = ask(input, approvalKey, apiKey, stopToken);
        if (!text) return std::unexpected(text.error());
        return SelectionExplainer::parse(*text, input.pack);
    }

    std::expected<bo::CommitSplit, bo::ProviderError>
    CommitMessageGenerator::split(const GenerationInput& input, const std::string_view approvalKey,
                                  const std::string_view apiKey, const std::stop_token stopToken) const
    {
        if (input.task != bo::AiTask::Split) return fail(Kind::NotConfigured, "task");
        auto text = ask(input, approvalKey, apiKey, stopToken);
        if (!text) return std::unexpected(text.error());
        return CommitSplitter::parse(*text, input.pack);
    }

    std::expected<std::string, bo::ProviderError>
    CommitMessageGenerator::ask(const GenerationInput& input, const std::string_view approvalKey,
                                const std::string_view apiKey, const std::stop_token stopToken) const
    {
        auto prepared = prepare(input); // every check again, now
        if (!prepared) return std::unexpected(prepared.error());
        if (approvalKey.empty() || approvalKey != prepared->approvalKey) return fail(Kind::NotApproved);
        return post(prepared->kind, prepared->url, prepared->body, apiKey, input.provider.hasKey(), stopToken);
    }

    std::expected<void, bo::ProviderError>
    CommitMessageGenerator::testConnection(const bo::AiPreferences& preferences, const bo::AiProviderSettings& provider,
                                           const std::string_view apiKey, const std::stop_token stopToken) const
    {
        if (!preferences.enabled) return fail(Kind::NotAllowed);
        auto target = resolve(provider);
        if (!target) return std::unexpected(target.error());
        auto text = post(provider.kind, ProviderProtocol::url(provider.kind, target->endpoint, target->model),
                         ProviderProtocol::connectionTestBody(provider.kind, target->model), apiKey, provider.hasKey(), stopToken);
        if (!text && text.error().kind != Kind::EmptyAnswer && text.error().kind != Kind::Truncated)
        {
            return std::unexpected(text.error());
        }
        return {};
    }

    std::expected<std::string, bo::ProviderError>
    CommitMessageGenerator::post(const bo::ProviderKind kind, const std::string& url, const std::string& body,
                                 const std::string_view apiKey, const bool attachKey, const std::stop_token stopToken) const
    {
        bo::HttpRequest request;
        request.url = url;
        request.body = body;
        request.headers = ProviderProtocol::headers(kind, attachKey ? apiKey : std::string_view{});
        auto response = transport_.post(request, stopToken);
        if (!response) return std::unexpected(OpenAiCompatibleProtocol::fromTransport(response.error()));
        if (response->status < 200 || response->status >= 300)
        {
            return std::unexpected(OpenAiCompatibleProtocol::errorFor(response->status, response->body));
        }
        return ProviderProtocol::parseAnswer(kind, response->body);
    }
} // namespace gf::ai::bl
