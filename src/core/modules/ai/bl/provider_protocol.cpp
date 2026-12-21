#include "core/modules/ai/bl/provider_protocol.hpp"

#include "core/modules/ai/bl/openai_compatible_protocol.hpp"
#include "core/modules/ai/bl/provider_json.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"

#include <algorithm>
#include <format>

namespace gf::ai::bl
{
    namespace
    {
        using Kind = bo::ProviderError::Kind;
        using bo::ProviderKind;
        using detail::JsonValue;
        using plugins::bl::detail::appendJsonString;

        std::unexpected<bo::ProviderError> fail(const Kind kind, const std::string_view detail = {})
        {
            return std::unexpected(bo::ProviderError{.kind = kind, .httpStatus = 200,
                                                     .detail = OpenAiCompatibleProtocol::cleanDetail(detail)});
        }

        bool blank(const std::string_view text)
        {
            return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
        }

        std::expected<std::string, bo::ProviderError> answer(std::string text)
        {
            if (blank(text)) return fail(Kind::EmptyAnswer);
            return text;
        }

        void appendField(std::string& out, const std::string_view name, const std::string_view value)
        {
            appendJsonString(out, name);
            out += ':';
            appendJsonString(out, value);
        }

        // --- request bodies --------------------------------------------------------------------------------

        std::string chatCompletions(const std::string_view model, const CommitPrompt& prompt, const std::size_t maxTokens)
        {
            return CommitPromptBuilder::chatCompletionsBody(model, prompt, maxTokens);
        }

        std::string responses(const std::string_view model, const CommitPrompt& prompt, const std::size_t maxTokens)
        {
            std::string body = "{";
            appendField(body, "model", model);
            body += ',';
            appendField(body, "instructions", prompt.system);
            body += ',';
            appendField(body, "input", prompt.user);
            body += std::format(R"(,"store":false,"max_output_tokens":{}}})", maxTokens);
            return body;
        }

        std::string generateContent(const CommitPrompt& prompt, const std::size_t maxTokens)
        {
            std::string body = R"({"systemInstruction":{"parts":[{)";
            appendField(body, "text", prompt.system);
            body += R"(}]},"contents":[{"role":"user","parts":[{)";
            appendField(body, "text", prompt.user);
            body += std::format(R"(}}]}}],"generationConfig":{{"temperature":0.2,"maxOutputTokens":{}}}}})", maxTokens);
            return body;
        }

        std::string messages(const std::string_view model, const CommitPrompt& prompt, const std::size_t maxTokens)
        {
            std::string body = "{";
            appendField(body, "model", model);
            body += std::format(R"(,"max_tokens":{},)", maxTokens);
            appendField(body, "system", prompt.system);
            body += R"(,"messages":[{"role":"user","content":)";
            appendJsonString(body, prompt.user);
            body += "}]}";
            return body;
        }

        // --- answers -----------------------------------------------------------------------------------------

        /// {"choices":[{"message":{"content":"...","refusal":null},"finish_reason":"stop"}]}
        std::expected<std::string, bo::ProviderError> readChatCompletions(const JsonValue& root)
        {
            const JsonValue* choices = root.find("choices");
            if (choices == nullptr || !choices->isArray()) return fail(Kind::MalformedResponse);
            if (choices->items.empty()) return fail(Kind::EmptyAnswer);
            const JsonValue& choice = choices->items.front();
            const JsonValue* message = choice.find("message");
            std::string content = message != nullptr ? std::string(message->stringAt("content")) : std::string{};
            const std::string_view finish = choice.stringAt("finish_reason");
            if (finish == "length") return fail(Kind::Truncated);
            if (finish == "content_filter") return fail(Kind::Refused);
            if (blank(content) && message != nullptr && !message->stringAt("refusal").empty())
            {
                return fail(Kind::Refused, message->stringAt("refusal"));
            }
            return answer(std::move(content));
        }

        /// {"status":"completed","output":[{"type":"reasoning",...},{"type":"message","content":[{"type":"output_text","text":"..."}]}]}
        std::expected<std::string, bo::ProviderError> readResponses(const JsonValue& root)
        {
            const JsonValue* output = root.find("output");
            if (output == nullptr || !output->isArray()) return fail(Kind::MalformedResponse);
            const std::string_view status = root.stringAt("status");
            if (status == "failed")
            {
                const JsonValue* error = root.find("error");
                return std::unexpected(bo::ProviderError{
                    .kind = Kind::ServerError, .httpStatus = 200,
                    .detail = OpenAiCompatibleProtocol::cleanDetail(error != nullptr ? error->stringAt("message") : "")});
            }
            if (status == "incomplete")
            {
                const JsonValue* details = root.find("incomplete_details");
                const std::string_view reason = details != nullptr ? details->stringAt("reason") : std::string_view{};
                return fail(reason == "content_filter" ? Kind::Refused : Kind::Truncated);
            }

            std::string text;
            std::string_view refusal;
            for (const JsonValue& item : output->items)
            {
                if (item.stringAt("type") != "message") continue; // reasoning summaries, tool calls...
                const JsonValue* content = item.find("content");
                if (content == nullptr || !content->isArray()) continue;
                for (const JsonValue& part : content->items)
                {
                    const std::string_view type = part.stringAt("type");
                    if (type == "output_text") text += part.stringAt("text");
                    else if (type == "refusal") refusal = part.stringAt("refusal");
                }
            }
            if (blank(text) && !refusal.empty()) return fail(Kind::Refused, refusal);
            return answer(std::move(text));
        }

        bool isSafetyStop(const std::string_view reason)
        {
            return reason == "SAFETY" || reason == "RECITATION" || reason == "BLOCKLIST" || reason == "PROHIBITED_CONTENT"
                || reason == "SPII" || reason == "IMAGE_SAFETY";
        }

        /// {"candidates":[{"content":{"parts":[{"text":"...","thought":true},{"text":"..."}]},"finishReason":"STOP"}]}
        std::expected<std::string, bo::ProviderError> readGenerateContent(const JsonValue& root)
        {
            if (const JsonValue* feedback = root.find("promptFeedback"); feedback != nullptr)
            {
                if (const std::string_view blocked = feedback->stringAt("blockReason"); !blocked.empty())
                {
                    return fail(Kind::Refused, blocked);
                }
            }
            const JsonValue* candidates = root.find("candidates");
            if (candidates == nullptr || !candidates->isArray()) return fail(Kind::MalformedResponse);
            if (candidates->items.empty()) return fail(Kind::EmptyAnswer);
            const JsonValue& candidate = candidates->items.front();
            const std::string_view finish = candidate.stringAt("finishReason");
            if (finish == "MAX_TOKENS") return fail(Kind::Truncated);
            if (isSafetyStop(finish)) return fail(Kind::Refused, finish);

            std::string text;
            if (const JsonValue* content = candidate.find("content"); content != nullptr)
            {
                if (const JsonValue* parts = content->find("parts"); parts != nullptr && parts->isArray())
                {
                    for (const JsonValue& part : parts->items)
                    {
                        if (!part.trueAt("thought")) text += part.stringAt("text");
                    }
                }
            }
            return answer(std::move(text));
        }

        /// {"type":"message","content":[{"type":"thinking",...},{"type":"text","text":"..."}],"stop_reason":"end_turn"}
        std::expected<std::string, bo::ProviderError> readMessages(const JsonValue& root)
        {
            const JsonValue* content = root.find("content");
            if (content == nullptr || !content->isArray()) return fail(Kind::MalformedResponse);
            const std::string_view stop = root.stringAt("stop_reason");
            if (stop == "refusal")
            {
                const JsonValue* details = root.find("stop_details");
                return fail(Kind::Refused, details != nullptr ? details->stringAt("explanation") : std::string_view{});
            }
            if (stop == "max_tokens") return fail(Kind::Truncated);

            std::string text;
            for (const JsonValue& block : content->items)
            {
                if (block.stringAt("type") == "text") text += block.stringAt("text"); // thinking blocks are skipped
            }
            return answer(std::move(text));
        }

        bool validModelChar(const char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        }
    } // namespace

    std::expected<std::string, bo::ProviderError> ProviderProtocol::checkModel(const ProviderKind kind, std::string_view model)
    {
        while (!model.empty() && (model.front() == ' ' || model.front() == '\t')) model.remove_prefix(1);
        while (!model.empty() && (model.back() == ' ' || model.back() == '\t')) model.remove_suffix(1);
        if (kind == ProviderKind::Gemini && model.starts_with("models/")) model.remove_prefix(7);
        const auto notConfigured = [](std::string detail)
        {
            return std::unexpected(bo::ProviderError{.kind = Kind::NotConfigured, .httpStatus = 0, .detail = std::move(detail)});
        };
        if (model.empty()) return notConfigured({});
        if (kind == ProviderKind::Gemini
            && (model.size() > 128 || model.front() == '.' || !std::ranges::all_of(model, validModelChar)))
        {
            return notConfigured("model id");
        }
        return std::string(model);
    }

    std::string ProviderProtocol::url(const ProviderKind kind, const bo::ProviderEndpoint& endpoint, const std::string_view model)
    {
        switch (kind)
        {
        case ProviderKind::OpenAi: return endpoint.urlWith("/responses");
        case ProviderKind::Gemini: return endpoint.urlWith(std::format("/models/{}:generateContent", model));
        case ProviderKind::Anthropic: return endpoint.urlWith("/messages");
        case ProviderKind::OpenAiCompatible: break;
        }
        return endpoint.chatCompletionsUrl();
    }

    std::string ProviderProtocol::body(const ProviderKind kind, const std::string_view model, const CommitPrompt& prompt,
                                       const std::size_t maxAnswerTokens)
    {
        const std::size_t nativeTokens = std::max(maxAnswerTokens, kNativeAnswerTokens);
        switch (kind)
        {
        case ProviderKind::OpenAi: return responses(model, prompt, nativeTokens);
        case ProviderKind::Gemini: return generateContent(prompt, nativeTokens);
        case ProviderKind::Anthropic: return messages(model, prompt, nativeTokens);
        case ProviderKind::OpenAiCompatible: break;
        }
        return chatCompletions(model, prompt, maxAnswerTokens);
    }

    std::string ProviderProtocol::connectionTestBody(const ProviderKind kind, const std::string_view model)
    {
        const CommitPrompt prompt{.system = "Answer with the single word OK.", .user = "Connection test."};
        switch (kind)
        {
        case ProviderKind::OpenAi: return responses(model, prompt, 16); // the Responses API minimum
        case ProviderKind::Gemini: return generateContent(prompt, 16);
        case ProviderKind::Anthropic: return messages(model, prompt, 16);
        case ProviderKind::OpenAiCompatible: break;
        }
        return CommitPromptBuilder::connectionTestBody(model);
    }

    std::vector<std::pair<std::string, std::string>> ProviderProtocol::headers(const ProviderKind kind, const std::string_view apiKey)
    {
        std::vector<std::pair<std::string, std::string>> out{{"Content-Type", "application/json"}, {"Accept", "application/json"}};
        if (kind == ProviderKind::Anthropic) out.emplace_back("anthropic-version", std::string(kAnthropicVersion));
        if (apiKey.empty()) return out;
        switch (kind)
        {
        case ProviderKind::Gemini: out.emplace_back("x-goog-api-key", std::string(apiKey)); break;
        case ProviderKind::Anthropic: out.emplace_back("x-api-key", std::string(apiKey)); break;
        case ProviderKind::OpenAi:
        case ProviderKind::OpenAiCompatible: out.emplace_back("Authorization", "Bearer " + std::string(apiKey)); break;
        }
        return out;
    }

    std::expected<std::string, bo::ProviderError> ProviderProtocol::parseAnswer(const ProviderKind kind, const std::string_view body)
    {
        const auto root = detail::parseJson(body);
        if (!root || !root->isObject()) return fail(Kind::MalformedResponse);
        switch (kind)
        {
        case ProviderKind::OpenAi: return readResponses(*root);
        case ProviderKind::Gemini: return readGenerateContent(*root);
        case ProviderKind::Anthropic: return readMessages(*root);
        case ProviderKind::OpenAiCompatible: break;
        }
        return readChatCompletions(*root);
    }
} // namespace gf::ai::bl
