#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// A commit of the range, as `git log` gives it: the full id and the subject line only.
    struct RangeCommit
    {
        std::string id;
        std::string subject;

        auto operator<=>(const RangeCommit&) const = default;
    };

    /// A revision the branch can be compared with, all of them local refs: GitFlux never fetches to find one.
    struct RangeBase
    {
        enum class Kind
        {
            /// The local copy of the branch's upstream, as of the last fetch.
            Upstream,
            /// The default branch of the remote, as of the last fetch (`origin/HEAD`, else `origin/main`).
            RemoteDefault,
            /// The local `main` or `master`.
            LocalDefault
        };

        Kind kind = Kind::Upstream;
        /// The full ref name (refs/remotes/origin/feature) and its short form (origin/feature).
        std::string ref;
        std::string name;
        std::string id;

        auto operator<=>(const RangeBase&) const = default;
    };

    /// "Summarize before push" (task 7b.3): the commits of a local branch after a base, shown before any analysis.
    struct RevisionRange
    {
        /// Whether the branch's upstream can be compared with, without a fetch.
        enum class Upstream
        {
            /// Configured, and its local copy exists.
            Present,
            /// Configured, but there is no local copy of it: never fetched, or the remote branch does not exist yet.
            NotFetched,
            /// The branch tracks nothing.
            NotSet
        };

        std::string branch;
        std::string head;
        Upstream upstream = Upstream::NotSet;
        /// The upstream as configured (origin/feature), empty when NotSet.
        std::string upstreamName;
        /// What the branch can be compared with, the upstream first; `chosen` indexes it.
        std::vector<RangeBase> bases;
        std::size_t chosen = 0;
        /// Where the branch left the chosen base: the commits after it are the range.
        std::string mergeBase;
        /// The range's commits, oldest first, at most kMaxListedCommits (the most recent ones).
        std::vector<RangeCommit> commits;
        std::size_t totalCommits = 0;

        static constexpr std::size_t kMaxListedCommits = 50;
    };
} // namespace gf::ai::bo
