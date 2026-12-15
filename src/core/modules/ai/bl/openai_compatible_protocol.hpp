#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace gf::ai::bl
{
    /// Reading the answers of an OpenAI compatible /chat/completions endpoint (OpenAI, Ollama, llama.cpp
    /// server, vLLM, LM Studio...).
    class OpenAiCompatibleProtocol
    {
    public:
        /// The text of the first choice of a 200 answer.
        [[nodiscard]] static std::expected<std::string, bo::ProviderError> parseAnswer(std::string_view body);

        /// The error of a non-2xx answer: kind from the status, detail from {"error":{"message":...}} when present
        /// (controls removed, at most 300 bytes).
        [[nodiscard]] static bo::ProviderError errorFor(int status, std::string_view body);

        [[nodiscard]] static bo::ProviderError fromTransport(const bo::HttpError& error);
    };
} // namespace gf::ai::bl
