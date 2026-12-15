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
        /// Identity of the change the pack describes (staged index or commit); see StagedEvidenceService.
        std::string fingerprint;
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

    struct EvidenceRequest
    {
        std::filesystem::path repository;
        /// Empty: the staged changes of the worktree. Otherwise the commit against its first parent (the empty
        /// tree for a root commit), as the benchmark harness uses it.
        std::string commit;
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
            GitFailed,
            Cancelled
        };

        Kind kind = Kind::GitFailed;
        std::string message;
    };
} // namespace gf::ai::bo
