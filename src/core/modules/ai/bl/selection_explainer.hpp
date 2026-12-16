#pragma once

#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/selection_explanation.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// "Explain selection" (task 7b.2): what one chosen hunk, or a commit against one of its parents, changes and
    /// what a reviewer should verify. "Summarize before push" (task 7b.3) uses the same format for the commits of a
    /// branch after a base, with their subjects.
    ///
    /// The excerpts of the selection are labelled E1, E2, ... and every line of the answer must cite one: GitFlux
    /// turns the label into the file and line the user can open, and drops a line whose label the selection lacks.
    /// The test files of the selection are listed by GitFlux from their paths, as tests added or changed; no
    /// diff shows that a test ran or passed, so a summary or change that says so is dropped and counted.
    class SelectionExplainer
    {
    public:
        /// The selection in words, for the prompt: "commit 1a2b3c4 compared with its parent 5d6e7f8", "one hunk of
        /// src/a.cpp from the staged changes".
        [[nodiscard]] static std::string describe(const bo::ExplainSelection& selection);

        /// Instructions and data. Only the selection is data: no staging, no commit message, no note.
        /// `language` as for a commit message ("auto" follows the history's language, else English).
        [[nodiscard]] static CommitPrompt buildPrompt(const bo::EvidencePack& pack, const bo::ExplainSelection& selection,
                                                      const bo::CommitStyleProfile& style, std::string_view language);

        /// GBNF grammar that bounds a local answer to the format: a summary, 1 to kMaxChanges changes and up to
        /// kMaxChecks checks, each citing an excerpt.
        [[nodiscard]] static std::string grammar();

        /// Test files among the selection's files (by path: a tests folder, test_x, x_test, x.spec, XTest...).
        [[nodiscard]] static std::vector<bo::TestChange> testFiles(const bo::EvidencePack& pack);

        /// Whether a sentence says that tests ran, passed or failed: no diff can show it.
        [[nodiscard]] static bool claimsTestResults(std::string_view text);

        /// Reads the answer and ties every line to an excerpt of `pack`. MalformedResponse when nothing in it follows
        /// the format, EmptyAnswer when it is empty.
        [[nodiscard]] static std::expected<bo::SelectionExplanation, bo::ProviderError>
        parse(std::string_view answer, const bo::EvidencePack& pack);

        /// Context a local explanation needs beyond the model's own for a message: the longer answer and, for a
        /// range, the commits' subjects.
        [[nodiscard]] static std::size_t extraContextTokens(const bo::ExplainSelection& selection);

        static constexpr std::size_t kMaxChanges = 6;
        static constexpr std::size_t kMaxChecks = 4;
        /// A summary and up to ten lines of about 40 words.
        static constexpr std::size_t kMaxAnswerTokens = 640;
        static constexpr std::size_t kExtraContextTokens = 384;
    };
} // namespace gf::ai::bl
