#pragma once

#include "core/modules/ai/bo/revision_range.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// What "Explain selection" reads (task 7b.2): one hunk the user chose, or a commit against one of its
    /// parents. Never the rest of the staging or of the worktree.
    struct ExplainSelection
    {
        enum class Kind
        {
            Commit,
            Hunk,
            /// "Summarize before push" (task 7b.3): the commits of a branch after a base, `parent` being where the
            /// branch left the base and `commit` the branch's tip.
            Range
        };
        /// Where a hunk comes from.
        enum class Source
        {
            Commit,
            Staged,
            Unstaged
        };

        Kind kind = Kind::Commit;
        Source source = Source::Commit;
        /// The commit (full id) for a commit, or for a hunk of a commit.
        std::string commit{};
        /// The parent it is compared with (full id); empty for a root commit.
        std::string parent{};
        /// A hunk: its file (the new path) and its "@@ -oldStart,oldCount +newStart,newCount @@" ranges.
        std::string path{};
        std::uint32_t oldStart = 0;
        std::uint32_t oldCount = 0;
        std::uint32_t newStart = 0;
        std::uint32_t newCount = 0;
        /// A range: the branch, the base it is compared with (origin/feature) and its commits, oldest first (at most
        /// RevisionRange::kMaxListedCommits, the most recent), of `totalCommits`.
        std::string branch{};
        std::string baseName{};
        std::vector<RangeCommit> commits{};
        std::size_t totalCommits = 0;

        auto operator<=>(const ExplainSelection&) const = default;
    };

    /// A line of the explanation, tied by GitFlux to an excerpt of the selection: the link to the diff line.
    struct ExplanationItem
    {
        enum class Kind
        {
            Change, // what the selection changes
            Check   // what a reviewer should verify
        };

        Kind kind = Kind::Change;
        std::string text;
        /// The excerpt the model cited (1-based, as labelled in the prompt) and where it is.
        std::size_t excerpt = 0;
        std::string path;
        std::uint32_t line = 0;
        /// The line is on the old side (an excerpt that only removes lines).
        bool oldSide = false;
        /// New-side line to show in the diff: `line`, or for removed lines the line they come before.
        std::uint32_t newLine = 0;

        auto operator<=>(const ExplanationItem&) const = default;
    };

    /// A test file the selection adds or changes, found by GitFlux from its path. Never a test that ran: GitFlux
    /// runs no test, and a diff cannot say whether one passed.
    struct TestChange
    {
        std::string path;
        std::uint64_t added = 0;
        std::uint64_t removed = 0;

        auto operator<=>(const TestChange&) const = default;
    };

    /// The answer to "Explain selection", checked by GitFlux.
    struct SelectionExplanation
    {
        /// One sentence on what the selection does; empty when the model's own was dropped.
        std::string summary;
        std::vector<ExplanationItem> items;
        /// Test files of the selection, from the inventory: tests added, never tests run.
        std::vector<TestChange> tests;
        /// Lines dropped because they did not check out: an excerpt the selection lacks, or a claim that tests
        /// ran or passed, which no diff can show.
        std::size_t discarded = 0;
        /// Of those, the claims about tests that ran.
        std::size_t testClaims = 0;
    };
} // namespace gf::ai::bo
