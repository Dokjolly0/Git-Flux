#pragma once

#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::ai::bl
{
    /// How each provider kind is spoken to (task 7.4b). The prompt is the same for every kind; only the
    /// envelope changes:
    /// - OpenAI compatible: POST {base}/chat/completions, temperature 0.2;
    /// - OpenAI: POST {base}/responses, "store": false, one request, no tools; no temperature (reasoning models
    ///   refuse it);
    /// - Gemini: POST {base}/models/{model}:generateContent, key in x-goog-api-key (never in the URL);
    /// - Anthropic: POST {base}/messages, key in x-api-key, an explicit anthropic-version; no sampling
    ///   parameters (that version refuses them).
    /// Native providers get a larger output limit because their reasoning models spend it thinking before
    /// they write; only what they write is used and paid tokens stay bounded by that limit.
    class ProviderProtocol
    {
    public:
        /// API version GitFlux was written and tested against.
        static constexpr std::string_view kAnthropicVersion = "2026-10-21";
        /// Output limit of the native providers (thinking included).
        static constexpr std::size_t kNativeAnswerTokens = 4096;

        /// The model id as sent. Gemini puts it in the URL path: only [A-Za-z0-9._-] are accepted there, and a
        /// leading "models/" is dropped. Error NotConfigured otherwise.
        [[nodiscard]] static std::expected<std::string, bo::ProviderError> checkModel(bo::ProviderKind kind,
                                                                                      std::string_view model);

        [[nodiscard]] static std::string url(bo::ProviderKind kind, const bo::ProviderEndpoint& endpoint, std::string_view model);

        [[nodiscard]] static std::string body(bo::ProviderKind kind, std::string_view model, const CommitPrompt& prompt,
                                              std::size_t maxAnswerTokens);

        /// The connection test: a fixed question with no repository data and a tiny output limit.
        [[nodiscard]] static std::string connectionTestBody(bo::ProviderKind kind, std::string_view model);

        /// Content type, plus the key in the header the provider expects when `apiKey` is not empty.
        [[nodiscard]] static std::vector<std::pair<std::string, std::string>> headers(bo::ProviderKind kind,
                                                                                      std::string_view apiKey);

        /// The text the model wrote in a 2xx answer. Thinking or reasoning parts are skipped. Truncated when the
        /// output limit stopped it, Refused when a safety filter did, EmptyAnswer when nothing is left.
        [[nodiscard]] static std::expected<std::string, bo::ProviderError> parseAnswer(bo::ProviderKind kind,
                                                                                       std::string_view body);
    };
} // namespace gf::ai::bl
