#pragma once

#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/draft_review.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// One statement of a draft: a subject, a sentence or a list item, where it is in the draft's text
    /// (subject, empty line, body).
    struct DraftStatement
    {
        std::string text; // on one line, list marker removed
        std::size_t begin = 0;
        std::size_t end = 0;
    };

    /// "Check the draft" (task 7b.1): the user's commit message compared with the staged changes.
    ///
    /// GitFlux splits the draft into numbered statements and the model judges each one, in order: "shown", with the
    /// evidence, or "unsupported", with the reason. A small model asked to pick problems out of a whole message
    /// quoted the subject and missed an invented sentence; a verdict per statement does not let it skip one
    /// (docs/performance/phase7-review.md). Then at most kMaxMissing important changes the draft leaves out, each
    /// kept only if it names a staged file the draft and the cited evidence do not already cover. Files the draft
    /// names but the staging does not contain are found by GitFlux itself, before and without any model. The
    /// correction is GitFlux's too: the draft without the unsupported statements.
    class DraftReviewer
    {
    public:
        /// The statements a draft is split into: the subject, then each sentence or list item of the body.
        [[nodiscard]] static std::vector<DraftStatement> statements(const bo::CommitProposal& draft);

        /// Instructions and data, as for a commit message. The draft goes in the data, between markers.
        [[nodiscard]] static CommitPrompt buildPrompt(const bo::EvidencePack& pack, const bo::CommitStyleProfile& style,
                                                      const bo::CommitProposal& draft, std::string_view note,
                                                      std::string_view language);

        /// GBNF grammar that bounds a local answer to the review format: one verdict per statement of `draft`.
        [[nodiscard]] static std::string grammar(const bo::CommitProposal& draft);

        /// Files the draft names (words that look like file names or paths) that no staged file matches.
        [[nodiscard]] static std::vector<bo::DraftFinding> unknownFiles(const bo::CommitProposal& draft, const bo::EvidencePack& pack);

        /// Reads the model's answer and checks every finding against the draft and the pack. GitFlux's own findings
        /// come first. EmptyAnswer when nothing in it follows the format.
        [[nodiscard]] static std::expected<bo::DraftReview, bo::ProviderError>
        parse(std::string_view answer, const bo::CommitProposal& draft, const bo::EvidencePack& pack);

        /// Answer budget: a verdict and a short reason for every statement, then the omissions.
        static constexpr std::size_t kMaxAnswerTokens = 768;
        /// Context a local review needs beyond the model's own for a message: up to 16 statements and 512 more
        /// answer tokens. With the full 3,072 token pack the measured prompts reached about 3,520 tokens.
        static constexpr std::size_t kExtraContextTokens = 512;
        /// Statements judged; a longer draft's later statements are counted as unchecked.
        static constexpr std::size_t kMaxStatements = 16;
        /// At most this many omissions of the model are read.
        static constexpr std::size_t kMaxMissing = 3;
    };
} // namespace gf::ai::bl
