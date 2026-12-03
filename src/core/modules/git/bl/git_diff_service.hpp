#pragma once

#include "core/modules/git/bo/diff_models.hpp"
#include "core/modules/git/ports/repository_git_ops.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace gf::git::bl
{
    class GitDiffService
    {
    public:
        explicit GitDiffService(ports::IRepositoryGitOps& gitOps) noexcept;
        ~GitDiffService() = default;

        /// Extracts the diff for a single file within the specified scope.
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getFileDiff(const std::filesystem::path& repoPath,
                    const std::string& filePath,
                    bo::DiffScope scope) const;

        /// Extracts the diff for a single file within the specified scope using configurable context lines (`-U<n>`, or full file if < 0).
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getFileDiff(const std::filesystem::path& repoPath,
                    const std::string& filePath,
                    bo::DiffScope scope,
                    int contextLines) const;

        /// Shortcut for diff of a staged file.
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getStagedFileDiff(const std::filesystem::path& repoPath, const std::string& filePath) const
        {
            return getFileDiff(repoPath, filePath, bo::DiffScope::Staged);
        }

        /// Shortcut for diff of a tracked unstaged file.
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getUnstagedFileDiff(const std::filesystem::path& repoPath, const std::string& filePath) const
        {
            return getFileDiff(repoPath, filePath, bo::DiffScope::Unstaged);
        }

        /// Shortcut for diff of an untracked file.
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getUntrackedFileDiff(const std::filesystem::path& repoPath, const std::string& filePath) const
        {
            return getFileDiff(repoPath, filePath, bo::DiffScope::Untracked);
        }

        /// Extracts all diffs for the specified scope (staged or unstaged).
        [[nodiscard]] std::expected<std::vector<bo::FileDiff>, ports::GitOpsError>
        getAllDiffs(const std::filesystem::path& repoPath, bo::DiffScope scope) const;

        /// Extracts the diff for a single file in a specific commit.
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getCommitFileDiff(const std::filesystem::path& repoPath,
                          const std::string& commitSha,
                          const std::string& filePath) const;

        /// Extracts the diff for a single file in a specific commit with configurable context lines (`-U<n>`, or full file if < 0).
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getCommitFileDiff(const std::filesystem::path& repoPath,
                          const std::string& commitSha,
                          const std::string& filePath,
                          int contextLines) const;

        /// Diff of a commit restricted to the block `startLine`-`endLine` of `filePath` in that commit
        /// (`git log -L -n 1`; exact block, no context lines).
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getCommitLineRangeDiff(const std::filesystem::path& repoPath,
                               const std::string& commitSha,
                               const std::string& filePath,
                               int startLine,
                               int endLine) const;

        /// Extracts the cumulative diff for a single file across a revision range (`baseRevision..headSha`).
        [[nodiscard]] std::expected<bo::FileDiff, ports::GitOpsError>
        getCommitRangeFileDiff(const std::filesystem::path& repoPath,
                               const std::string& baseRevision,
                               const std::string& headSha,
                               const std::string& filePath,
                               int contextLines = 3) const;

        /// Extracts UTF-8 file content from working tree (empty / "WORKTREE"), index (":0" / "INDEX"), or a Git revision.
        [[nodiscard]] std::expected<std::string, ports::GitOpsError>
        getFileContent(const std::filesystem::path& repoPath,
                       const std::string& revision,
                       const std::string& filePath) const;

        /// Extracts raw binary-safe file bytes from working tree (empty / "WORKTREE"), index (":0" / "INDEX"), or a Git revision.
        [[nodiscard]] std::expected<bo::FileBlob, ports::GitOpsError>
        getFileBlob(const std::filesystem::path& repoPath,
                    const std::string& revision,
                    const std::string& filePath,
                    std::size_t maxBytes = 16 * 1024 * 1024) const;

        /// Extracts blame line annotations for a file at a specific revision.
        [[nodiscard]] std::expected<std::vector<bo::BlameLine>, ports::GitOpsError>
        getFileBlame(const std::filesystem::path& repoPath,
                     const std::string& revision,
                     const std::string& filePath) const;

    private:
        ports::IRepositoryGitOps& m_gitOps;
    };
} // namespace gf::git::bl
