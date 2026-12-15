#pragma once

#include "core/modules/ai/bo/evidence_models.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// One record of `git diff --raw -z --no-abbrev`.
    struct RawDiffEntry
    {
        char status = 'M'; // A C D M R T U X, without the similarity score
        std::string path;
    };

    /// Pure parsing of the Git outputs the evidence engine reads. Nothing here runs Git.
    class EvidenceDiffParser
    {
    public:
        /// Changed lines longer than this many characters are never evidence, and an excerpt never grows past it.
        static constexpr std::size_t kMaxExcerptCharacters = 320;

        /// `--numstat -z` records. Kinds are left to EvidencePathPolicy.
        [[nodiscard]] static std::expected<std::vector<bo::ChangedFile>, std::string> parseNumstat(std::string_view raw);

        [[nodiscard]] static std::expected<std::vector<RawDiffEntry>, std::string> parseRaw(std::string_view raw);

        /// Splits a patch at each "diff --git " line, in the order of the patch.
        [[nodiscard]] static std::vector<std::string_view> splitSections(std::string_view patch);

        /// Candidate excerpts of one file section: contiguous runs of changed lines (not "\ No newline..."
        /// markers, not empty changed lines, none longer than kMaxExcerptCharacters), cut so that a run never
        /// passes kMaxExcerptCharacters characters. A new hunk starts a new run. Lines before the first hunk
        /// (headers, mode and rename lines) are ignored. Ids are the positions in the returned list.
        [[nodiscard]] static std::vector<bo::EvidenceExcerpt> excerpts(std::string_view section, std::size_t fileIndex);
    };
} // namespace gf::ai::bl
