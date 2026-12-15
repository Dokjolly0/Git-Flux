#include "core/modules/ai/bl/commit_message_generator.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/commit_proposal_parser.hpp"
#include "core/modules/ai/bl/endpoint_policy.hpp"
#include "core/modules/ai/bl/evidence_secret_gate.hpp"
#include "core/modules/ai/bl/openai_compatible_protocol.hpp"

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

        std::string identity(const std::string_view url, const std::string_view model, const std::string_view body)
        {
            std::uint64_t hash = 0xcbf29ce484222325ULL;
            for (const std::string_view part : {url, model, body})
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

        std::string trimmed(std::string_view s)
        {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
            return std::string(s);
        }
    } // namespace

    CommitMessageGenerator::CommitMessageGenerator(ports::IHttpTransport& transport) noexcept
        : transport_(transport)
    {
    }

    std::expected<PreparedSend, bo::ProviderError> CommitMessageGenerator::prepare(const GenerationInput& input)
    {
        if (!AiAccessPolicy::allows(input.preferences, input.repositoryId, AiCapability::ExternalSend)) return fail(Kind::NotAllowed);
        const std::string model = trimmed(input.provider.model);
        if (input.provider.baseUrl.empty() || model.empty()) return fail(Kind::NotConfigured);
        auto endpoint = EndpointPolicy::parse(input.provider.baseUrl);
        if (!endpoint) return std::unexpected(endpoint.error());
        if (!EvidenceSecretGate::allowsSend(input.secretCheck, EvidenceSecretGate::contentKey(input.pack, {}), input.secretOverride))
        {
            return fail(Kind::SecretsBlocked);
        }

        const auto prompt = CommitPromptBuilder::build(input.pack, input.style, input.note, input.language);
        PreparedSend send;
        send.endpoint = *endpoint;
        send.url = endpoint->chatCompletionsUrl();
        send.model = model;
        send.body = CommitPromptBuilder::chatCompletionsBody(model, prompt, input.maxAnswerTokens);
        send.readableText = "[instructions]\n" + prompt.system + "\n[data]\n" + prompt.user;
        send.approvalKey = identity(send.url, send.model, send.body);
        send.sendsApiKey = input.provider.hasKey();
        return send;
    }

    std::expected<bo::CommitProposal, bo::ProviderError>
    CommitMessageGenerator::generate(const GenerationInput& input, const std::string_view approvalKey,
                                     const std::string_view apiKey, const std::stop_token stopToken) const
    {
        auto prepared = prepare(input); // every check again, now
        if (!prepared) return std::unexpected(prepared.error());
        if (approvalKey.empty() || approvalKey != prepared->approvalKey) return fail(Kind::NotApproved);
        auto text = post(prepared->endpoint, prepared->body, apiKey, input.provider.hasKey(), stopToken);
        if (!text) return std::unexpected(text.error());
        return CommitProposalParser::parse(*text);
    }

    std::expected<void, bo::ProviderError>
    CommitMessageGenerator::testConnection(const bo::AiPreferences& preferences, const bo::AiProviderSettings& provider,
                                           const std::string_view apiKey, const std::stop_token stopToken) const
    {
        if (!preferences.enabled) return fail(Kind::NotAllowed);
        const std::string model = trimmed(provider.model);
        if (provider.baseUrl.empty() || model.empty()) return fail(Kind::NotConfigured);
        auto endpoint = EndpointPolicy::parse(provider.baseUrl);
        if (!endpoint) return std::unexpected(endpoint.error());
        auto text = post(*endpoint, CommitPromptBuilder::connectionTestBody(model), apiKey, provider.hasKey(), stopToken);
        if (!text) return std::unexpected(text.error());
        return {};
    }

    std::expected<std::string, bo::ProviderError>
    CommitMessageGenerator::post(const bo::ProviderEndpoint& endpoint, const std::string& body, const std::string_view apiKey,
                                 const bool attachKey, const std::stop_token stopToken) const
    {
        bo::HttpRequest request;
        request.url = endpoint.chatCompletionsUrl();
        request.body = body;
        request.headers = {{"Content-Type", "application/json"}, {"Accept", "application/json"}};
        if (attachKey && !apiKey.empty()) request.headers.emplace_back("Authorization", "Bearer " + std::string(apiKey));
        auto response = transport_.post(request, stopToken);
        if (!response) return std::unexpected(OpenAiCompatibleProtocol::fromTransport(response.error()));
        if (response->status < 200 || response->status >= 300)
        {
            return std::unexpected(OpenAiCompatibleProtocol::errorFor(response->status, response->body));
        }
        return OpenAiCompatibleProtocol::parseAnswer(response->body);
    }
} // namespace gf::ai::bl
