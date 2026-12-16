#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// What an AI request asks for. Every task shares the privacy rules of the commit flow: the same consent and the
    /// same checks before a send (task 7b). CommitMessage, DraftReview and Split read the staged changes; Explain reads
    /// only a selection.
    enum class AiTask
    {
        CommitMessage, // write a message for the staging (tasks 7.3, 7.5c)
        DraftReview,   // "Check the draft": compare the user's message with the staging (task 7b.1)
        Explain,       // "Explain selection": one chosen hunk, or a commit against a parent (task 7b.2)
        Split          // "Assess two commits": independent groups of staged files (task 7b.4)
    };

    /// One problem of the draft. A finding from the model is kept only when GitFlux can check it: it judges a
    /// statement of the draft, or names a staged file.
    struct DraftFinding
    {
        enum class Kind
        {
            Unsupported, // the draft says something the staged changes do not show
            Missing,     // a staged file with an important change the draft does not mention
            UnknownFile  // the draft names a file that is not staged (found by GitFlux, no model)
        };

        Kind kind = Kind::Unsupported;
        /// Unsupported: the statement of the draft. UnknownFile: the name as the draft writes it.
        std::string quote;
        /// Missing: the staged path. UnknownFile: empty.
        std::string path;
        /// The model's explanation, as written; empty for checks of GitFlux.
        std::string reason;
        /// Found by GitFlux's own check, without a model.
        bool fromGitFlux = false;

        auto operator<=>(const DraftFinding&) const = default;
    };

    /// The answer to "Check the draft". The draft itself is never changed: a suggestion is only offered.
    struct DraftReview
    {
        std::vector<DraftFinding> findings;
        /// The draft without its unsupported statements, built by GitFlux; none when the subject is unsupported.
        std::optional<CommitProposal> suggestion;
        /// Parts of the answer dropped because they did not check out (a statement not asked, a path not staged or
        /// already covered): shown as a count, so the user knows the model was not taken at its word.
        std::size_t discarded = 0;
        /// Statements of the draft with no verdict GitFlux can rely on: past DraftReviewer::kMaxStatements, skipped
        /// by the model, or "shown" without naming a staged file.
        std::size_t unchecked = 0;

        [[nodiscard]] bool clean() const noexcept { return findings.empty(); }
    };
} // namespace gf::ai::bo
