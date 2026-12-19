#pragma once

#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// One part of a staged change, summarized on its own.
    struct DigestPart
    {
        /// Indices into EvidencePack::files, in the order they appear in `text`.
        std::vector<std::size_t> files;
        /// The part's changed lines, rendered like EvidencePack::render: each file's path once, excerpts by "--".
        std::string text;
        std::size_t estimatedTokens = 0;
    };

    struct DigestPlan
    {
        std::vector<DigestPart> parts;
        /// Translation catalogs described by GitFlux without a model (TranslationCatalog::describe).
        std::vector<std::string> catalogLines;
    };

    /// Commit message for a change larger than one pack, with the local engine (task 7.8). The pack holds about
    /// a sixth of an 18,000 token change; a longer context costs minutes on a CPU and small models lose the middle
    /// of a long prompt. Instead every changed line is read once, in parts that fit the same context: each part
    /// gets a few summary lines, then a last request writes the message from the inventory and the summaries.
    ///
    /// Parts keep related files together (a header with its source, a test with the file it checks) and never
    /// cut an excerpt unless one alone exceeds a part. Translation catalogs are described by GitFlux, unless the
    /// change has nothing else. Parallel workers were slower on a hybrid CPU (docs/performance/phase7-digest.md):
    /// the parts run one after the other.
    class CommitDigest
    {
    public:
        /// Changed-line tokens per part; with the inventory (at most a third of the pack) and the instructions, a
        /// part stays within the 4,608 token context of the catalog's model.
        static constexpr std::size_t kPartTokens = 2400;
        /// Above this the wait (about 15 s a part on 8 threads) is not worth it: one pack as before.
        static constexpr std::size_t kMaxParts = 16;
        static constexpr std::size_t kPartAnswerTokens = 160;
        /// Summary lines kept per part, so that the last request fits the context with 16 parts.
        static constexpr std::size_t kLinesPerPart = 3;

        /// The parts of every candidate excerpt of `pack` (selected and omitted).
        [[nodiscard]] static DigestPlan plan(const bo::EvidencePack& pack, std::size_t partTokens = kPartTokens);

        /// Worth it: the pack left out a real share of the change, and the plan has 2 to kMaxParts parts.
        [[nodiscard]] static bool applies(const bo::EvidencePack& pack, const DigestPlan& plan);

        /// Request for part `index`: the inventory of the whole change, the note and the part, as data.
        [[nodiscard]] static CommitPrompt partPrompt(const bo::EvidencePack& pack, const DigestPlan& plan, std::size_t index,
                                                     std::string_view note);

        /// 1 to kLinesPerPart lines starting with "- ", Latin script only: Qwen3 slipped into Chinese words in
        /// long English summaries (3 of 11 parts in the first measure).
        [[nodiscard]] static std::string partGrammar();

        /// LocalEngineProtocol::commitGrammar in Latin script, with at most 6 body lines: the message from the
        /// summaries slipped into a Chinese word in 1 of 5 measured cases.
        [[nodiscard]] static std::string messageGrammar(const bo::CommitStyleProfile& style);
        /// Body line limit of messageGrammar, in characters: the same as the single pass.
        static constexpr std::size_t kMessageLineChars = LocalEngineProtocol::kBodyLineChars;

        /// The answer's body with each paragraph's lines joined, then wrapped at 72 between words (task 7.9). A line
        /// the grammar ended at `lineChars` characters may stop inside a word: it is joined without a space. Lines
        /// starting with "- " stay items; the subject is left as it is.
        [[nodiscard]] static std::string reflowBody(std::string_view answer, std::size_t lineChars);

        /// The summary lines of a part's answer. A line naming a staged file that is not in the part is dropped:
        /// the model wrote about something it did not read.
        [[nodiscard]] static std::vector<std::string> parsePart(std::string_view answer, const bo::EvidencePack& pack,
                                                                const DigestPart& part);

        /// The commit message request: the same instructions as CommitPromptBuilder, the inventory, the summaries
        /// part by part and the catalog lines.
        [[nodiscard]] static CommitPrompt finalPrompt(const bo::EvidencePack& pack, const DigestPlan& plan,
                                                      const std::vector<std::vector<std::string>>& summaries,
                                                      const bo::CommitStyleProfile& style, std::string_view note,
                                                      std::string_view language);
    };
} // namespace gf::ai::bl
