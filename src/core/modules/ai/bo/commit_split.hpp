#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// One of the two commits "Assess two commits" proposes (task 7b.4): staged files, whole, and what they change.
    struct SplitGroup
    {
        /// New paths of the staged files, as `git diff --cached` names them, in the order of the staging.
        std::vector<std::string> paths;
        /// What this commit would change, as the model wrote it.
        std::string reason;
        /// Every file of the group is a test (by path, as SelectionExplainer::testFiles): tests usually go with the
        /// code they test, so GitFlux points it out. In the measures the 4B split tests from their code this way.
        bool onlyTests = false;

        auto operator<=>(const SplitGroup&) const = default;
    };

    /// The answer to "Assess two commits", checked by GitFlux against the staged files. Only a proposal: GitFlux never
    /// stages, unstages or commits for it.
    struct CommitSplit
    {
        enum class Verdict
        {
            /// The staged changes belong in one commit.
            Together,
            /// Two independent groups of files.
            Split,
            /// The model proposed a split that did not check out: fewer than two groups with known files left.
            Unclear
        };

        Verdict verdict = Verdict::Together;
        /// Together: why the changes belong together. Split: why the groups are independent. May be empty.
        std::string reason;
        /// Split: exactly two groups, no file in both.
        std::vector<SplitGroup> groups;
        /// Split: files the model saw but put in no group. The user decides where they go.
        std::vector<std::string> unassigned;
        /// Staged files the model never saw: excluded by name (secrets), or past CommitSplitter::kMaxFiles.
        std::vector<std::string> notShown;
        /// Parts of the answer dropped because they did not check out: a label the staging lacks, a file already in
        /// another group, a group past the second.
        std::size_t discarded = 0;
    };
} // namespace gf::ai::bo
