#pragma once

#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/local_engine.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// A piece of the prompt. Template markers are tokenized as special tokens; instructions and data never are,
    /// so a diff that contains "<|im_end|>" stays text and cannot close the user turn.
    struct PromptPiece
    {
        std::string text;
        bool special = false;

        auto operator<=>(const PromptPiece&) const = default;
    };

    /// The pipe protocol between GitFlux and gf_llm_worker (task 7.5). Shared by both sides, without Qt or
    /// llama.cpp:
    /// - stdin: one JSON request, then end of input;
    /// - stdout: one JSON event per line (loaded, progress..., then done or error), then the process exits.
    /// The worker opens no socket and writes no file; cancelling means ending the process.
    class LocalEngineProtocol
    {
    public:
        [[nodiscard]] static std::string encodeRequest(const bo::LocalEngineRequest& request);
        /// Errors are short English texts. Unknown fields are ignored; a missing model, prompt or wrong protocol
        /// version is an error.
        [[nodiscard]] static std::expected<bo::LocalEngineRequest, std::string> decodeRequest(std::string_view json);

        /// One line, newline included.
        [[nodiscard]] static std::string encodeEvent(const bo::LocalEngineEvent& event);
        [[nodiscard]] static std::expected<bo::LocalEngineEvent, std::string> decodeEvent(std::string_view line);

        [[nodiscard]] static std::vector<PromptPiece> promptPieces(bo::LocalPromptFormat format, std::string_view system,
                                                                   std::string_view user);

        /// Memory the worker requires on a GPU before it loads a model there (task 7.9): the weights, a KV cache of
        /// `contextTokens` at 160 KiB a token (Qwen3 4B and 8B use 144 KiB in f16, 1.7B 112 KiB) and 768 MiB for
        /// the compute buffers. GitFlux sizes the context with the same rule, so the worker accepts what it sends.
        [[nodiscard]] static constexpr std::uint64_t gpuBytesNeeded(const std::uint64_t modelBytes, const std::uint64_t contextTokens)
        {
            return modelBytes + contextTokens * kGpuBytesPerToken + kGpuHeadroomBytes;
        }
        static constexpr std::uint64_t kGpuBytesPerToken = 160ULL * 1024;
        static constexpr std::uint64_t kGpuHeadroomBytes = 768ULL * 1024 * 1024;

        /// Longest body line of a local commit message (task 7.9). A line the model writes longer than this is ended
        /// inside a sentence, where the grammar takes "now" when " now" no longer fits: "catalognow" at 90 characters,
        /// "numberin" at 200. Qwen3 4B writes a paragraph per line, measured up to 467 characters and 106 tokens on
        /// 9 commits. GitFlux wraps the body at 72 afterwards (CommitDigest::reflowBody).
        static constexpr std::size_t kBodyLineChars = 600;
        /// One character of a local message (task 7.9): printable ASCII, Latin letters with accents, typographic dashes,
        /// quotes and the ellipsis. GitFlux writes English or Italian.
        static constexpr std::string_view kLatinChar = "[\\x20-\\x7E\\u00A0-\\u024F\\u2013\\u2014\\u2018\\u2019\\u201C\\u201D\\u2026]";
        /// The first character of a body line: kLatinChar without space and " # + - / < > @ ` |, which open diff lines,
        /// paths, tags and headings.
        static constexpr std::string_view kLineStartChar =
            "[\\x21\\x24-\\x2A\\x2C\\x2E\\x30-\\x3B\\x3D\\x3F\\x41-\\x5F\\x61-\\x7B\\x7D\\x7E\\u00A0-\\u024F\\u2013\\u2014\\u2018\\u2019\\u201C\\u201D\\u2026]";

        /// GBNF that bounds every answer: a subject line, then optionally a blank line and at most 13 body lines
        /// of kBodyLineChars, so the model always stops (free text copied the diff or repeated lines until the
        /// token limit in 3 of 21 cases, task 7.5a). For a Conventional Commits history the subject starts with
        /// one of the repository's types and fits in 72 characters with its "type(scope): " prefix.
        [[nodiscard]] static std::string commitGrammar(const bo::CommitStyleProfile& style);
        /// Characters of subject text the grammar allows after "type(scope): " (or the whole subject).
        [[nodiscard]] static std::size_t subjectChars(const bo::CommitStyleProfile& style);
    };
} // namespace gf::ai::bl
