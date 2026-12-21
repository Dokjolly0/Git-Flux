#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace gf::ai::bl
{
    /// Reading the answers of an OpenAI compatible /chat/completions endpoint (Ollama, llama.cpp server, vLLM,
    /// LM Studio...). The error envelope {"error":{"message":...}} is also the one of OpenAI's Responses API,
    /// Gemini and Anthropic, so errorFor() and fromTransport() serve every provider kind.
    class OpenAiCompatibleProtocol
    {
    public:
        /// The text of the first choice of a 200 answer (ProviderProtocol::parseAnswer for this kind).
        [[nodiscard]] static std::expected<std::string, bo::ProviderError> parseAnswer(std::string_view body);

        /// The error of a non-2xx answer: kind from the status, detail from {"error":{"message":...}} when present
        /// (controls removed, at most 300 bytes).
        [[nodiscard]] static bo::ProviderError errorFor(int status, std::string_view body);

        [[nodiscard]] static bo::ProviderError fromTransport(const bo::HttpError& error);

        /// Provider text made safe to show: controls replaced by spaces, at most 300 bytes.
        [[nodiscard]] static std::string cleanDetail(std::string_view text);
    };
} // namespace gf::ai::bl
