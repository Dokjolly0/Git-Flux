#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// How GitFlux treats a changed path when it builds the evidence.
    enum class EvidencePathKind
    {
        Evidence,     // excerpts may be selected
        MetadataOnly, // generated files, vendored dependencies, lockfiles: counts only
        Excluded      // secrets by name (.env, private keys): neither excerpts nor the name
    };

    /// One changed file, as `--numstat -z` reports it.
    struct ChangedFile
    {
        /// Path shown to the model: the new path, or "old -> new" for a rename or a copy.
        std::string displayPath;
        std::string path;    // new path
        std::string oldPath; // set for renames and copies
        /// Changed lines; nullopt for a binary file.
        std::optional<std::uint64_t> added;
        std::optional<std::uint64_t> removed;
        EvidencePathKind kind = EvidencePathKind::Evidence;

        [[nodiscard]] bool isBinary() const noexcept { return !added.has_value(); }
        [[nodiscard]] std::uint64_t changedLines() const noexcept { return added.value_or(0) + removed.value_or(0); }

        auto operator<=>(const ChangedFile&) const = default;
    };

    /// A contiguous run of changed lines (each keeps its '+' or '-' marker). Only changed lines are evidence:
    /// hunk context and captions never are.
    struct EvidenceExcerpt
    {
        /// Local identifier, stable for one pack: the position among the file's candidate excerpts.
        std::uint32_t id = 0;
        std::size_t fileIndex = 0; // into EvidencePack::files
        /// Line of the first changed line on each side of the diff, counted from 1 (0 when the side is empty).
        std::uint32_t oldLine = 0;
        std::uint32_t newLine = 0;
        /// New-side line where the excerpt starts, also when it only removes lines (the line the removal comes
        /// before): where a diff viewer shows it.
        std::uint32_t newAnchor = 0;
        std::uint32_t addedLines = 0;
        std::uint32_t removedLines = 0;
        std::string text;

        auto operator<=>(const EvidenceExcerpt&) const = default;
    };

    /// An excerpt the user asked to include: the file's display path and the excerpt id. Ids hold as long as the
    /// change does not move (same fingerprint).
    struct ExcerptRef
    {
        std::string path;
        std::uint32_t id = 0;

        auto operator<=>(const ExcerptRef&) const = default;
    };

    /// What reached the model, for the "14 files staged, 6 with excerpts, 8 metadata only" indicator.
    struct EvidenceCoverage
    {
        std::size_t changedFiles = 0;
        std::size_t filesWithExcerpts = 0;
        /// Changed files shown only through their counts (no excerpt selected, binary, generated...).
        std::size_t metadataOnlyFiles = 0;
        /// Files left out entirely, name included.
        std::size_t excludedFiles = 0;
        std::size_t candidateExcerpts = 0;
        std::size_t selectedExcerpts = 0;
        /// The per-file inventory did not fit: the header aggregates by component.
        bool inventorySummarized = false;
        /// Too many files, lines or bytes to read the patch: no excerpt at all.
        bool massChange = false;

        auto operator<=>(const EvidenceCoverage&) const = default;
    };

    struct EvidencePack
    {
        /// What was read, for the secret scan, which must look at the same content.
        enum class Source
        {
            Staged,
            /// The worktree against the index (a hunk not staged).
            Worktree,
            /// The commits after `base` up to `head`: one commit against its parent, or a range.
            Commits
        };

        /// Identity of the change the pack describes (staged index or commit); see StagedEvidenceService.
        std::string fingerprint;
        Source source = Source::Staged;
        /// With Commits: full ids; `base` is empty for a root commit.
        std::string head{};
        std::string base{};
        std::vector<ChangedFile> files;
        std::string header;
        /// Selected excerpts grouped by file, files in the order of their first selected excerpt.
        std::vector<EvidenceExcerpt> excerpts;
        /// Candidate excerpts left out for lack of space, in diff order: the user may include one.
        std::vector<EvidenceExcerpt> omittedExcerpts;
        /// Excerpts included at the user's request (a subset of `excerpts`).
        std::vector<ExcerptRef> pinned;
        EvidenceCoverage coverage;
        std::size_t budgetTokens = 0;
        /// Estimate of render() (TokenEstimator), never above budgetTokens.
        std::size_t estimatedTokens = 0;

        /// Text handed to the model: the header, then each file's path once and its excerpts separated by "--".
        [[nodiscard]] std::string render() const
        {
            std::string out = header;
            for (std::size_t i = 0; i < excerpts.size(); ++i)
            {
                const bool first = i == 0 || excerpts[i - 1].fileIndex != excerpts[i].fileIndex;
                out += first ? files[excerpts[i].fileIndex].displayPath : std::string("--");
                out += '\n';
                out += excerpts[i].text;
                out += '\n';
            }
            return out;
        }
    };

    /// Ceilings checked before the patch is read (files, lines) and while it is read (bytes).
    struct EvidenceLimits
    {
        std::size_t maxFiles = 1000;
        std::uint64_t maxChangedLines = 50'000;
        std::size_t maxPatchBytes = 8U * 1024U * 1024U;
        std::chrono::milliseconds gitTimeout{30'000};
    };

    /// One hunk of a diff as the user saw it, by its "@@ -oldStart,oldCount +newStart,newCount @@" line. The viewer
    /// may show more context than the evidence diff (3 lines), so GitFlux keeps the changed lines inside these
    /// ranges, whichever hunks of its own diff they fall in.
    struct HunkSelector
    {
        std::uint32_t oldStart = 0;
        std::uint32_t oldCount = 0;
        std::uint32_t newStart = 0;
        std::uint32_t newCount = 0;

        auto operator<=>(const HunkSelector&) const = default;
    };

    struct EvidenceRequest
    {
        std::filesystem::path repository;
        /// Empty: the staged changes of the worktree. Otherwise the commit (an object id) against `parent`.
        std::string commit;
        /// With `commit`: the parent to compare with, an object id (a merge has several). Empty: the first parent,
        /// or the empty tree for a root commit.
        std::string parent{};
        /// With `commit`: compare with this ancestor (an object id) instead of a parent, the range base..commit of
        /// "Summarize before push" (task 7b.3). Not with `parent` or `hunk`.
        std::string base{};
        /// Without `commit`: the worktree against the index (changes not staged) instead of the index against
        /// HEAD. Used only for a hunk the user chose ("Explain selection", task 7b.2).
        bool unstaged = false;
        /// Only these paths, taken literally (a file and its old name). Empty: every path.
        std::vector<std::string> paths{};
        /// Only this hunk of the diff: what the user chose, not the whole staging or commit.
        std::optional<HunkSelector> hunk{};
        /// Tokens for inventory and excerpts, without instructions, chat format or answer.
        std::size_t budgetTokens = 3072;
        /// Excerpts to take first, within the budget (unknown ones are ignored).
        std::vector<ExcerptRef> pinned{};
        EvidenceLimits limits{};
    };

    struct EvidenceError
    {
        enum class Kind
        {
            NothingStaged,
            UnresolvedConflicts,
            /// The staged changes moved while they were read: nothing is returned.
            StagingChanged,
            /// The chosen hunk or commit is no longer in the diff (it was staged, edited or rewritten meanwhile).
            SelectionNotFound,
            /// "Summarize before push": the branch has no commit after the base.
            EmptyRange,
            /// "Summarize before push": no local revision to compare the branch with, or none it shares history with.
            NoRangeBase,
            GitFailed,
            Cancelled
        };

        Kind kind = Kind::GitFailed;
        std::string message;
    };
} // namespace gf::ai::bo
