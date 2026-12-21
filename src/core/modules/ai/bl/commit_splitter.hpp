#pragma once

#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_split.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// "Assess two commits" (task 7b.4): whether the staged changes are one commit or two independent ones, and which
    /// files go in each.
    ///
    /// The model reads the same pack as for a commit message, with the staged files labelled F1, F2, ... It answers
    /// "together" with a reason, or two groups of labels, each with what it changes, and why they are independent.
    /// GitFlux turns the labels back into paths and drops what does not check out: a label the staging lacks, a file
    /// already in the other group. A split with fewer than two groups left is not offered. Files the model left out
    /// are listed for the user to place. Groups are whole files: a file with changes for both commits needs a
    /// partial staging, which only the user does. Nothing here changes the index.
    class CommitSplitter
    {
    public:
        /// Indices into pack.files of the files the model may group, in the order of the staging: every staged file
        /// but those excluded by name, at most kMaxFiles. F1 is the first.
        [[nodiscard]] static std::vector<std::size_t> labelledFiles(const bo::EvidencePack& pack);

        /// A split by file needs at least two files the model can see. GitFlux tells the user before any model runs.
        [[nodiscard]] static bool canSplit(const bo::EvidencePack& pack);

        /// Instructions and data: the labelled files, the author's optional note, then the pack as for a message.
        [[nodiscard]] static CommitPrompt buildPrompt(const bo::EvidencePack& pack, const bo::CommitStyleProfile& style,
                                                      std::string_view note, std::string_view language);

        /// GBNF grammar that bounds a local answer to the format, with only the labels of `pack`.
        [[nodiscard]] static std::string grammar(const bo::EvidencePack& pack);

        /// Reads the answer and checks it against the labelled files. MalformedResponse when there is no verdict,
        /// EmptyAnswer when it is empty.
        [[nodiscard]] static std::expected<bo::CommitSplit, bo::ProviderError> parse(std::string_view answer,
                                                                                    const bo::EvidencePack& pack);

        /// Files labelled for the model; the rest are listed as not shown.
        static constexpr std::size_t kMaxFiles = 60;
        /// A verdict, two groups of labels and three short sentences.
        static constexpr std::size_t kMaxAnswerTokens = 384;

        /// Context a local assessment needs beyond the model's own for a message: the file list, the longer answer.
        [[nodiscard]] static std::size_t extraContextTokens(const bo::EvidencePack& pack);
    };
} // namespace gf::ai::bl
