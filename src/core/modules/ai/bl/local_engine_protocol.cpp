#include "core/modules/ai/bl/local_engine_protocol.hpp"

#include "core/modules/ai/bl/provider_json.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace gf::ai::bl
{
    namespace
    {
        using bo::LocalEngineEvent;
        using bo::LocalEngineRequest;
        using detail::JsonValue;
        using plugins::bl::detail::appendJsonString;

        void field(std::string& out, const std::string_view name, const std::string_view value)
        {
            if (out.size() > 1) out += ',';
            appendJsonString(out, name);
            out += ':';
            appendJsonString(out, value);
        }

        void number(std::string& out, const std::string_view name, const std::uint64_t value)
        {
            if (out.size() > 1) out += ',';
            appendJsonString(out, name);
            out += std::format(":{}", value);
        }

        /// A non-negative integer member; `out` is left as it is when the member is missing. Fractions, negatives and huge values fail.
        bool readCount(const JsonValue& root, const std::string_view key, std::uint64_t& out)
        {
            const JsonValue* value = root.find(key);
            if (value == nullptr) return true;
            if (value->type != JsonValue::Type::Number || value->number < 0 || value->number > 1e15
                || std::floor(value->number) != value->number)
            {
                return false;
            }
            out = static_cast<std::uint64_t>(value->number);
            return true;
        }

        std::string_view kindName(const LocalEngineEvent::Kind kind)
        {
            switch (kind)
            {
            case LocalEngineEvent::Kind::Loaded: return "loaded";
            case LocalEngineEvent::Kind::Progress: return "progress";
            case LocalEngineEvent::Kind::Done: return "done";
            case LocalEngineEvent::Kind::Probe: return "probe";
            case LocalEngineEvent::Kind::Error: break;
            }
            return "error";
        }

        bool safeType(const std::string_view type)
        {
            return !type.empty() && type.size() <= 16
                && std::ranges::all_of(type, [](const char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
        }

        [[nodiscard]] bool conventional(const bo::CommitStyleProfile& style)
        {
            return style.sampledCommits > 0 && style.conventionalCommits * 2 > style.sampledCommits;
        }

        /// The types the grammar allows: the one the paths imply, or the repository's (task 7.9).
        [[nodiscard]] std::vector<std::string_view> grammarTypes(const bo::CommitStyleProfile& style)
        {
            if (!style.pathType.empty() && safeType(style.pathType)) return {style.pathType};
            std::vector<std::string_view> types;
            for (const auto& [type, weight] : style.types)
            {
                if (safeType(type) && types.size() < 12) types.push_back(type);
            }
            if (types.empty()) types = {"feat", "fix", "docs", "refactor", "test", "chore"};
            return types;
        }
    } // namespace

    std::string LocalEngineProtocol::encodeRequest(const LocalEngineRequest& request)
    {
        std::string out = "{";
        number(out, "protocol", LocalEngineRequest::kProtocol);
        if (request.probe)
        {
            field(out, "format", "qwen3_no_think");
            out += ",\"probe\":true";
            field(out, "gpu", bo::gpuModeId(request.gpu));
            out += "}\n";
            return out;
        }
        field(out, "model", request.modelPath);
        field(out, "format", "qwen3_no_think");
        field(out, "system", request.system);
        field(out, "user", request.user);
        field(out, "grammar", request.grammar);
        number(out, "max_tokens", request.maxTokens);
        number(out, "threads", request.threads);
        number(out, "context_limit", request.contextLimit);
        out += std::format(",\"temperature\":{}", request.temperature);
        number(out, "seed", request.seed);
        field(out, "gpu", bo::gpuModeId(request.gpu));
        out += "}\n";
        return out;
    }

    std::expected<LocalEngineRequest, std::string> LocalEngineProtocol::decodeRequest(const std::string_view json)
    {
        auto root = detail::parseJson(json);
        if (!root || !root->isObject()) return std::unexpected("The request is not a JSON object.");
        std::uint64_t protocol = 0;
        if (!readCount(*root, "protocol", protocol) || protocol != LocalEngineRequest::kProtocol)
        {
            return std::unexpected("Unsupported protocol version.");
        }
        if (root->stringAt("format") != "qwen3_no_think") return std::unexpected("Unsupported prompt format.");

        LocalEngineRequest request;
        if (const JsonValue* probe = root->find("probe"); probe != nullptr)
        {
            if (probe->type != JsonValue::Type::Bool) return std::unexpected("probe must be true or false.");
            request.probe = probe->boolean;
        }
        if (const JsonValue* gpu = root->find("gpu"); gpu != nullptr)
        {
            const std::string_view mode = gpu->isString() ? std::string_view(gpu->text) : std::string_view{};
            if (mode == "auto") request.gpu = bo::LocalGpuMode::Auto;
            else if (mode == "off") request.gpu = bo::LocalGpuMode::Off;
            else if (mode == "on") request.gpu = bo::LocalGpuMode::On;
            else return std::unexpected("gpu must be auto, off or on.");
        }
        if (request.probe) return request; // nothing else is read
        request.modelPath = root->stringAt("model");
        request.system = root->stringAt("system");
        request.user = root->stringAt("user");
        request.grammar = root->stringAt("grammar");
        if (request.modelPath.empty()) return std::unexpected("The request names no model.");
        if (request.user.empty()) return std::unexpected("The request has no prompt.");

        std::uint64_t maxTokens = request.maxTokens;
        std::uint64_t threads = request.threads;
        std::uint64_t context = request.contextLimit;
        std::uint64_t seed = request.seed;
        if (!readCount(*root, "max_tokens", maxTokens) || !readCount(*root, "threads", threads)
            || !readCount(*root, "context_limit", context) || !readCount(*root, "seed", seed))
        {
            return std::unexpected("A numeric field is invalid.");
        }
        if (maxTokens == 0 || maxTokens > 4096) return std::unexpected("max_tokens must be between 1 and 4096.");
        if (threads > 256) return std::unexpected("threads must be at most 256.");
        if (context < 256 || context > 131072) return std::unexpected("context_limit must be between 256 and 131072.");
        if (seed > 0xffffffffULL) return std::unexpected("seed must fit in 32 bits.");
        request.maxTokens = static_cast<std::size_t>(maxTokens);
        request.threads = static_cast<unsigned>(threads);
        request.contextLimit = static_cast<std::size_t>(context);
        request.seed = static_cast<std::uint32_t>(seed);
        if (const JsonValue* temperature = root->find("temperature"); temperature != nullptr)
        {
            if (temperature->type != JsonValue::Type::Number || temperature->number < 0 || temperature->number > 2)
            {
                return std::unexpected("temperature must be between 0 and 2.");
            }
            request.temperature = temperature->number;
        }
        return request;
    }

    std::string LocalEngineProtocol::encodeEvent(const LocalEngineEvent& event)
    {
        std::string out = "{";
        field(out, "event", kindName(event.kind));
        switch (event.kind)
        {
        case LocalEngineEvent::Kind::Loaded:
            number(out, "prompt_tokens", event.promptTokens);
            number(out, "context_tokens", event.contextTokens);
            number(out, "load_ms", event.loadMs);
            if (!event.device.empty()) field(out, "device", event.device);
            break;
        case LocalEngineEvent::Kind::Progress:
            number(out, "processed", event.processed);
            number(out, "prompt_tokens", event.promptTokens);
            break;
        case LocalEngineEvent::Kind::Done:
            field(out, "text", event.text);
            field(out, "finish", event.code);
            number(out, "prompt_tokens", event.promptTokens);
            number(out, "completion_tokens", event.completionTokens);
            number(out, "prompt_ms", event.promptMs);
            number(out, "generation_ms", event.generationMs);
            if (!event.device.empty()) field(out, "device", event.device);
            break;
        case LocalEngineEvent::Kind::Error:
            field(out, "code", event.code);
            field(out, "message", event.message);
            break;
        case LocalEngineEvent::Kind::Probe:
            field(out, "device", event.device.empty() ? std::string_view("cpu") : std::string_view(event.device));
            number(out, "gpu_free_bytes", event.gpuFreeBytes);
            number(out, "gpu_total_bytes", event.gpuTotalBytes);
            break;
        }
        out += "}\n";
        return out;
    }

    std::expected<LocalEngineEvent, std::string> LocalEngineProtocol::decodeEvent(std::string_view line)
    {
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
        auto root = detail::parseJson(line);
        if (!root || !root->isObject()) return std::unexpected("The worker wrote a line that is not a JSON object.");
        LocalEngineEvent event;
        const std::string_view kind = root->stringAt("event");
        if (kind == "loaded") event.kind = LocalEngineEvent::Kind::Loaded;
        else if (kind == "progress") event.kind = LocalEngineEvent::Kind::Progress;
        else if (kind == "done") event.kind = LocalEngineEvent::Kind::Done;
        else if (kind == "error") event.kind = LocalEngineEvent::Kind::Error;
        else if (kind == "probe") event.kind = LocalEngineEvent::Kind::Probe;
        else return std::unexpected("The worker wrote an unknown event.");

        std::uint64_t prompt = 0, context = 0, processed = 0, completion = 0;
        if (!readCount(*root, "prompt_tokens", prompt) || !readCount(*root, "context_tokens", context)
            || !readCount(*root, "processed", processed) || !readCount(*root, "completion_tokens", completion)
            || !readCount(*root, "load_ms", event.loadMs) || !readCount(*root, "prompt_ms", event.promptMs)
            || !readCount(*root, "generation_ms", event.generationMs) || !readCount(*root, "gpu_free_bytes", event.gpuFreeBytes)
            || !readCount(*root, "gpu_total_bytes", event.gpuTotalBytes))
        {
            return std::unexpected("The worker wrote an invalid number.");
        }
        event.promptTokens = static_cast<std::size_t>(prompt);
        event.contextTokens = static_cast<std::size_t>(context);
        event.processed = static_cast<std::size_t>(processed);
        event.completionTokens = static_cast<std::size_t>(completion);
        event.text = root->stringAt("text");
        event.code = event.kind == LocalEngineEvent::Kind::Done ? root->stringAt("finish") : root->stringAt("code");
        event.message = root->stringAt("message");
        // A device name is shown in Settings: printable ASCII, short
        const std::string_view device = root->stringAt("device");
        if (device.size() > 128 || !std::ranges::all_of(device, [](const char c) { return c >= 0x20 && c < 0x7f; }))
        {
            return std::unexpected("The worker wrote an invalid device name.");
        }
        event.device = std::string(device);
        if (event.kind == LocalEngineEvent::Kind::Done && event.code != "stop" && event.code != "length")
        {
            return std::unexpected("The worker ended with an unknown reason.");
        }
        return event;
    }

    std::vector<PromptPiece> LocalEngineProtocol::promptPieces(const bo::LocalPromptFormat format, const std::string_view system,
                                                               const std::string_view user)
    {
        switch (format)
        {
        case bo::LocalPromptFormat::Qwen3NoThink:
            // Qwen3's chat template with enable_thinking=false: an empty thinking block opens the answer. Text
            // between two markers is one piece, so it is tokenized as the template would tokenize it.
            return {{"<|im_start|>", true},
                    {"system\n" + std::string(system), false},
                    {"<|im_end|>", true},
                    {"\n", false},
                    {"<|im_start|>", true},
                    {"user\n" + std::string(user), false},
                    {"<|im_end|>", true},
                    {"\n", false},
                    {"<|im_start|>", true},
                    {"assistant\n", false},
                    {"<think>", true},
                    {"\n\n", false},
                    {"</think>", true},
                    {"\n\n", false}};
        }
        return {};
    }

    std::size_t LocalEngineProtocol::subjectChars(const bo::CommitStyleProfile& style)
    {
        if (!conventional(style)) return 72;
        // The grammar cannot tie the subject to the type and scope actually chosen. Bounding it for the longest
        // type and scope cut a 57-character "feat(ai): ..." header mid-word at 47, so the bound is the shortest
        // header ("type: "): a longer header is shown with a warning, never cut.
        std::size_t shortest = 72;
        for (const auto type : grammarTypes(style)) shortest = std::min(shortest, type.size());
        return 72 - shortest - 2;
    }

    std::string LocalEngineProtocol::commitGrammar(const bo::CommitStyleProfile& style)
    {
        // Task 7.9: the 1.7B model copied diff lines ("-        <location") and file paths into the body, and once
        // switched to Chinese. Latin script only (the messages are English or Italian), and a body line never starts
        // like a diff line, a tag, a heading or a path: "- " opens a bullet only before a word.
        static const std::string kBody = std::format("body ::= line (\"\\n\" line){{0,12}}\n"
                                                     "line ::= ((\"- \" | \"\") first char{{0,{}}})?\n"
                                                     "first ::= {}\n"
                                                     "char ::= {}\n",
                                                     kBodyLineChars - 1, kLineStartChar, kLatinChar);
        if (!conventional(style))
        {
            return std::format("root ::= subject (\"\\n\\n\" body)?\n"
                               "subject ::= char{{3,{}}}\n",
                               subjectChars(style))
                + std::string(kBody);
        }
        std::string alternatives;
        for (const auto type : grammarTypes(style)) alternatives += (alternatives.empty() ? "\"" : " | \"") + std::string(type) + "\"";
        constexpr std::size_t kScope = 16;
        const std::size_t subject = subjectChars(style);
        return std::format("root ::= type scope? \": \" subject (\"\\n\\n\" body)?\n"
                           "type ::= {}\n"
                           "scope ::= \"(\" [a-z0-9_./,-]{{1,{}}} \")\"\n"
                           "subject ::= char{{3,{}}}\n",
                           alternatives, kScope, subject)
            + std::string(kBody);
    }
} // namespace gf::ai::bl
