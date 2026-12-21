#pragma once

#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace gf::ai::bl
{
    struct CommitPrompt
    {
        /// Instructions: fixed text of GitFlux plus the style aggregates.
        std::string system;
        /// Data: the user's note and the evidence pack, marked as data and never as instructions.
        std::string user;
    };

    /// Composes the request for a commit message. Data and instructions stay apart: the pack, file names and
    /// the note go in the user message between markers, and the instructions tell the model to treat them as
    /// data. The model gets no tools: it can only answer with text.
    class CommitPromptBuilder
    {
    public:
        /// `language`: "auto" (the history's language, else English), "en" or "it".
        [[nodiscard]] static CommitPrompt build(const bo::EvidencePack& pack, const bo::CommitStyleProfile& style,
                                                std::string_view note, std::string_view language);

        /// Body of POST {base}/chat/completions: one non-streamed answer, low temperature.
        [[nodiscard]] static std::string chatCompletionsBody(std::string_view model, const CommitPrompt& prompt,
                                                             std::size_t maxAnswerTokens);

        /// The connection test: a fixed question with no repository data.
        [[nodiscard]] static std::string connectionTestBody(std::string_view model);
    };
} // namespace gf::ai::bl
