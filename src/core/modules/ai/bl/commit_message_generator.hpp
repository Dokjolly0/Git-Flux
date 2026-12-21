#pragma once

#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_split.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/draft_review.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/secret_check.hpp"
#include "core/modules/ai/bo/selection_explanation.hpp"
#include "core/modules/ai/ports/http_transport.hpp"

#include <expected>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace gf::ai::bl
{
    /// Everything a request depends on: a commit message or the review of the user's draft (the staging), or the
    /// explanation of a selection.
    struct GenerationInput
    {
        bo::AiTask task = bo::AiTask::CommitMessage;
        bo::AiPreferences preferences{};
        std::string repositoryId{};
        bo::AiProviderSettings provider{};
        bo::EvidencePack pack{};
        bo::CommitStyleProfile style{};
        /// Optional sentence of the user on why the change was made: it is part of what is approved.
        std::string note{};
        /// "auto", "en" or "it"
        std::string language = "auto";
        /// Secret check of the pack (EvidenceSecretGate, note empty) and the user's "Send anyway", if any.
        bo::SecretCheck secretCheck{};
        std::optional<bo::SecretOverride> secretOverride{};
        std::size_t maxAnswerTokens = 256;
        /// DraftReview: the message to check. Part of the approved content; never changed.
        bo::CommitProposal draft{};
        /// Explain: what the pack holds (a hunk, or a commit against a parent). The pack is the selection only.
        bo::ExplainSelection selection{};
    };

    /// What would leave the device, shown to the user before the send.
    struct PreparedSend
    {
        bo::ProviderKind kind = bo::ProviderKind::OpenAiCompatible;
        bo::ProviderEndpoint endpoint;
        std::string url;
        std::string model;
        /// The exact request body (JSON). The API key travels in a header and is not part of it.
        std::string body;
        /// The same content as readable text: instructions, then data.
        std::string readableText;
        /// Identity of kind, url, model and body: the user's approval names it, and the send checks it again.
        std::string approvalKey;
        bool sendsApiKey = false;
    };

    /// Asks the configured provider for a commit message: an OpenAI compatible endpoint (task 7.3) or the
    /// native APIs of OpenAI, Gemini and Anthropic (task 7.4b, see ProviderProtocol).
    ///
    /// Nothing is sent unless every check passes again at the moment of the send: AI on, the repository in
    /// "Send with confirmation" (Local only refuses even a loopback endpoint), an accepted endpoint, the secret
    /// check passed or accepted for this pack, and an approval whose key matches the request about to be sent.
    /// A refused or failed request never retries on its own and never switches provider.
    class CommitMessageGenerator
    {
    public:
        explicit CommitMessageGenerator(ports::IHttpTransport& transport) noexcept;

        [[nodiscard]] static std::expected<PreparedSend, bo::ProviderError> prepare(const GenerationInput& input);

        /// Sends the request `approvalKey` approved. `apiKey` is attached only when the stored key belongs to this
        /// base URL; it may be empty for compatible endpoints without authentication (native providers need one).
        [[nodiscard]] std::expected<bo::CommitProposal, bo::ProviderError>
        generate(const GenerationInput& input, std::string_view approvalKey, std::string_view apiKey,
                 std::stop_token stopToken = {}) const;

        /// "Check the draft" (task 7b.1): the same checks and approval as generate(), for an input whose task is
        /// DraftReview. Findings that do not check out against the draft and the pack are dropped (DraftReviewer).
        [[nodiscard]] std::expected<bo::DraftReview, bo::ProviderError>
        review(const GenerationInput& input, std::string_view approvalKey, std::string_view apiKey,
               std::stop_token stopToken = {}) const;

        /// "Explain selection" (task 7b.2): the same checks and approval, for an input whose task is Explain and
        /// whose pack holds the selection only. Lines that cite no excerpt of the pack are dropped (SelectionExplainer).
        [[nodiscard]] std::expected<bo::SelectionExplanation, bo::ProviderError>
        explain(const GenerationInput& input, std::string_view approvalKey, std::string_view apiKey,
                std::stop_token stopToken = {}) const;

        /// "Assess two commits" (task 7b.4): the same checks and approval, for an input whose task is Split. Groups
        /// are checked against the staged files (CommitSplitter); nothing changes the index.
        [[nodiscard]] std::expected<bo::CommitSplit, bo::ProviderError>
        split(const GenerationInput& input, std::string_view approvalKey, std::string_view apiKey,
              std::stop_token stopToken = {}) const;

        /// "Test connection": a fixed request with no repository data. Needs AI on. Any readable answer passes, even
        /// an empty or cut one: the test checks address, key and model, not the answer.
        [[nodiscard]] std::expected<void, bo::ProviderError>
        testConnection(const bo::AiPreferences& preferences, const bo::AiProviderSettings& provider, std::string_view apiKey,
                       std::stop_token stopToken = {}) const;

    private:
        /// Checks everything again, matches the approval and returns the answer's text.
        [[nodiscard]] std::expected<std::string, bo::ProviderError>
        ask(const GenerationInput& input, std::string_view approvalKey, std::string_view apiKey, std::stop_token stopToken) const;

        [[nodiscard]] std::expected<std::string, bo::ProviderError>
        post(bo::ProviderKind kind, const std::string& url, const std::string& body, std::string_view apiKey, bool attachKey,
             std::stop_token stopToken) const;

        ports::IHttpTransport& transport_;
    };
} // namespace gf::ai::bl
