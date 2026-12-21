#pragma once

#include "core/modules/ai/bo/evidence_models.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace gf::ai::bl
{
    /// Builds the pack from the inventory and the candidate excerpts, within a token budget (TokenEstimator).
    ///
    /// The header lists every changed file with its counts, unless that takes more than a third of the budget:
    /// then it gives the totals and, within a twelfth of the budget, the busiest top-level folders with their
    /// three busiest files. Excluded files never appear, only their number.
    ///
    /// Excerpts rotate across files in diff order (the first excerpt of every file, then the second...), each
    /// kept when it still fits. A file's path is written once, before its first excerpt; later excerpts of the
    /// same file are separated by "--". This "rotation with the path once per file" is the baseline of task
    /// 7.2a: 29 of the 36 annotated facts at 3,072 tokens (docs/performance/phase7-evidence.md).
    ///
    /// Excerpts the user pinned go first, in the order given, as long as each fits; the rotation then fills
    /// the rest. Candidates left out are kept in EvidencePack::omittedExcerpts.
    class EvidenceSelector
    {
    public:
        /// `candidates[i]` holds the excerpts of `files[i]` (empty for files that give none).
        [[nodiscard]] static bo::EvidencePack select(std::vector<bo::ChangedFile> files,
                                                     const std::vector<std::vector<bo::EvidenceExcerpt>>& candidates,
                                                     std::size_t budgetTokens,
                                                     const std::vector<bo::ExcerptRef>& pinned = {});

        /// Header of `files` within `maxTokens`; `summarized` tells whether it aggregates.
        [[nodiscard]] static std::string header(const std::vector<bo::ChangedFile>& files, std::size_t budgetTokens,
                                                bool& summarized);
    };
} // namespace gf::ai::bl
