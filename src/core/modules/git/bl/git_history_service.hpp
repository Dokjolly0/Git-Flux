#pragma once

#include "core/modules/git/bo/history_models.hpp"
#include "core/modules/git/ports/repository_git_ops.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace gf::git::bl
{
    class GitHistoryService
    {
    public:
        explicit GitHistoryService(ports::IRepositoryGitOps& gitOps) noexcept;
        ~GitHistoryService() = default;

        /// Checks if a tag name conforms to git-check-ref-format specifications.
        [[nodiscard]] static bool isValidTagName(std::string_view name) noexcept;

        /// Returns commit history with pagination and filtering options.
        [[nodiscard]] std::expected<std::vector<bo::GitCommitLogItem>, ports::GitOpsError>
        getCommitHistory(const std::filesystem::path& repoPath, const bo::CommitLogOptions& options = {}) const;

        /// History of a block of lines (`git log -L`), streamed to `onCommit` newest first (see the port).
        [[nodiscard]] std::expected<void, ports::GitOpsError>
        getLineHistory(const std::filesystem::path& repoPath,
                       const bo::LineHistoryOptions& options,
                       const std::function<void(bo::LineHistoryCommit&&)>& onCommit,
                       std::stop_token stopToken = {}) const;

        /// Lines `startLine`-`endLine` of the index version of `filePath`, as lines of the HEAD version (through
        /// the staged diff). nullopt: none of them exists in HEAD (added in the index or the working tree).
        [[nodiscard]] std::expected<std::optional<std::pair<int, int>>, ports::GitOpsError>
        mapIndexRangeToHead(const std::filesystem::path& repoPath,
                            const std::string& filePath,
                            int startLine,
                            int endLine) const;

        /// File history from `startRevision` with the file's path in each commit (renames followed).
        [[nodiscard]] std::expected<std::vector<bo::FileHistoryCommit>, ports::GitOpsError>
        getFileHistoryWithPaths(const std::filesystem::path& repoPath,
                                const std::string& startRevision,
                                const std::string& filePath,
                                std::stop_token stopToken = {}) const;

        /// Returns the list of files modified, added, deleted, or renamed by a commit.
        [[nodiscard]] std::expected<std::vector<bo::CommitFileChange>, ports::GitOpsError>
        getCommitFiles(const std::filesystem::path& repoPath, const std::string& commitSha) const;

        /// Returns aggregated and per-commit file changes across multiple selected commits.
        [[nodiscard]] std::expected<bo::MultiCommitChangesSummary, ports::GitOpsError>
        getMultiCommitChanges(const std::filesystem::path& repoPath,
                              const std::vector<std::string>& commitShas,
                              bool isContiguousRange = false,
                              const std::string& baseRevision = {},
                              const std::string& headSha = {}) const;

        /// Returns the list of tracked files in the repository (`git ls-files`).
        [[nodiscard]] std::expected<std::vector<std::string>, ports::GitOpsError>
        listTrackedFiles(const std::filesystem::path& repoPath) const;

        /// Returns all repository tags (lightweight and annotated).
        [[nodiscard]] std::expected<std::vector<bo::GitTag>, ports::GitOpsError>
        listTags(const std::filesystem::path& repoPath) const;

        /// Creates a new tag after validating the name and acquiring per-repo lock.
        [[nodiscard]] std::expected<void, ports::GitOpsError>
        createTag(const std::filesystem::path& repoPath, const bo::CreateTagOptions& options) const;

        /// Deletes a local tag acquiring per-repo lock.
        [[nodiscard]] std::expected<void, ports::GitOpsError>
        deleteTag(const std::filesystem::path& repoPath, const std::string& tagName) const;

    private:
        ports::IRepositoryGitOps& m_gitOps;
    };
} // namespace gf::git::bl
