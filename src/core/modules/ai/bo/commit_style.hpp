#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace gf::ai::bo
{
    /// Aggregated conventions of the recent history. Holds no message, author, hash or issue reference.
    struct CommitStyleProfile
    {
        /// Non-merge commits used, newest first, fixup!/squash! left out (at most the window).
        std::size_t sampledCommits = 0;
        /// Subjects shaped "type: text" or "type(scope): text".
        std::size_t conventionalCommits = 0;
        /// Weighted majority of the window (weight 50 for the newest commit down to 1).
        bool expectBody = false;
        bool expectScope = false;
        /// Scope the change most likely uses, voted with its paths: empty when no scope is expected or known.
        std::string suggestedScope;
        /// suggestedScope was used on the same files or folders as the change, not only on the same top-level
        /// folder: without that it is the habit of the moment, not the name of this change's area (task 7.8).
        bool scopeMatchesPaths = false;
        /// Most frequent scope of the window, without paths (for comparison and diagnostics).
        std::string frequentScope;
        /// Conventional types by weighted frequency, highest first.
        std::vector<std::pair<std::string, std::size_t>> types;
        std::size_t medianSubjectLength = 0;
        /// "en", "it" or "" when the words do not tell.
        std::string language;
        /// The type every changed path implies (EvidencePathPolicy::impliedType: ci, docs, test, build), when the
        /// repository uses that type; empty otherwise (task 7.9). The local grammar then allows only this type.
        std::string pathType;

        auto operator<=>(const CommitStyleProfile&) const = default;
    };
} // namespace gf::ai::bo
