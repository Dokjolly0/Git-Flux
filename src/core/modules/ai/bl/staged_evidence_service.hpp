#pragma once

#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/revision_range.hpp"
#include "core/modules/git/ports/git_command_executor.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

namespace gf::ai::bl
{
    /// Reads a change with Git and turns it into an EvidencePack. Read-only: it never writes the index, the
    /// worktree or refs, never reads worktree files, and asks for no remote objects (GIT_NO_LAZY_FETCH).
    ///
    /// For the staged changes:
    /// 1. fingerprint: HEAD (or its absence) and `git diff --cached --raw -z --no-abbrev`, which names every
    ///    staged path, mode and full blob id. Unmerged entries stop the analysis; an empty result means
    ///    nothing is staged.
    /// 2. inventory: `--numstat -z`. Too many files or changed lines: the pack keeps only the inventory.
    /// 3. patch: `-p -U3`, read in chunks and stopped past the byte ceiling (then inventory only).
    /// 4. fingerprint again: if it moved, the result is discarded (StagingChanged).
    ///
    /// Every diff disables external diff drivers and text conversion and uses the same rename detection, so
    /// inventory and patch list the same files in the same order.
    ///
    /// For a commit: `diff-tree` of the commit against the chosen parent (the first by default), both resolved to
    /// full ids, which are the fingerprint. For a selection ("Explain selection", task 7b.2): only the given paths
    /// and only the chosen hunk, which may come from the staging, the changes not staged or a commit. The hunk's
    /// text is part of the fingerprint; a hunk no longer in the diff is SelectionNotFound. For a range ("Summarize
    /// before push", task 7b.3): `diff-tree` of the commit against an ancestor, the base.
    ///
    /// AI entry points call it only after ai::bl::AiAccessPolicy allowed LocalAnalysis for the repository.
    class StagedEvidenceService
    {
    public:
        explicit StagedEvidenceService(git::ports::IGitCommandExecutor& git) noexcept;

        [[nodiscard]] std::expected<bo::EvidencePack, bo::EvidenceError>
        build(const bo::EvidenceRequest& request, std::stop_token stopToken = {}) const;

        /// The parents of `commit` (an object id), full ids, first parent first; empty for a root commit.
        /// SelectionNotFound when the repository has no such commit.
        [[nodiscard]] std::expected<std::vector<std::string>, bo::EvidenceError>
        parents(const std::filesystem::path& repository, const std::string& commit, std::stop_token stopToken = {}) const;

        /// "Summarize before push" (task 7b.3): the commits of local `branch` after a base, read from local refs only
        /// (no fetch). The bases offered are the local copy of the upstream, the remote's default branch as last
        /// fetched and the local main or master; `baseRef` (a full ref name among them) chooses one, empty the
        /// first. The range starts where the branch left the base (merge-base).
        /// SelectionNotFound for an unknown branch or base, NoRangeBase without any base or common history,
        /// EmptyRange when the branch has no commit after the base.
        [[nodiscard]] std::expected<bo::RevisionRange, bo::EvidenceError>
        range(const std::filesystem::path& repository, const std::string& branch, const std::string& baseRef = {},
              std::stop_token stopToken = {}) const;

    private:
        git::ports::IGitCommandExecutor& git_;
    };
} // namespace gf::ai::bl
