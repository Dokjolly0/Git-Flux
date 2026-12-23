#pragma once

#include "core/modules/git/ports/repository_git_ops.hpp"
#include "core/modules/git/ports/git_command_executor.hpp"

namespace gf::infra::git
{
    class NativeRepositoryGitOps final : public gf::git::ports::IRepositoryGitOps
    {
    public:
        explicit NativeRepositoryGitOps(gf::git::ports::IGitCommandExecutor& executor) noexcept;
        ~NativeRepositoryGitOps() override = default;

        [[nodiscard]] std::expected<gf::git::bo::RepoWorkingTreeStatus, gf::git::ports::GitOpsError>
        getWorkingTreeStatus(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stageFiles(const std::filesystem::path& repoPath, const std::vector<std::string>& filePaths) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stageAll(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        unstageFiles(const std::filesystem::path& repoPath, const std::vector<std::string>& filePaths) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        unstageAll(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        discardFiles(const std::filesystem::path& repoPath, const std::vector<std::string>& filePaths) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        applyPartialStaging(const std::filesystem::path& repoPath,
                            const gf::git::bo::PartialPatchSelection& selection) override;

        [[nodiscard]] std::expected<gf::git::bo::CommitResult, gf::git::ports::GitOpsError>
        createCommit(const std::filesystem::path& repoPath, const gf::git::bo::CommitOptions& options) override;

        [[nodiscard]] std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
        getFileDiff(const std::filesystem::path& repoPath,
                    const std::string& filePath,
                    gf::git::bo::DiffScope scope) override;

        [[nodiscard]] std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
        getFileDiffWithContext(const std::filesystem::path& repoPath,
                               const std::string& filePath,
                               gf::git::bo::DiffScope scope,
                               int contextLines) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::FileDiff>, gf::git::ports::GitOpsError>
        getAllDiffs(const std::filesystem::path& repoPath,
                    gf::git::bo::DiffScope scope) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::CommitFileChange>, gf::git::ports::GitOpsError>
        getCommitFiles(const std::filesystem::path& repoPath,
                       const std::string& commitSha) override;

        [[nodiscard]] std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
        getCommitFileDiff(const std::filesystem::path& repoPath,
                          const std::string& commitSha,
                          const std::string& filePath) override;

        [[nodiscard]] std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
        getCommitFileDiffWithContext(const std::filesystem::path& repoPath,
                                     const std::string& commitSha,
                                     const std::string& filePath,
                                     int contextLines) override;

        [[nodiscard]] std::expected<gf::git::bo::MultiCommitChangesSummary, gf::git::ports::GitOpsError>
        getMultiCommitChanges(const std::filesystem::path& repoPath,
                              const std::vector<std::string>& commitShas,
                              bool isContiguousRange,
                              const std::string& baseRevision,
                              const std::string& headSha) override;

        [[nodiscard]] std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
        getCommitLineRangeDiff(const std::filesystem::path& repoPath,
                               const std::string& commitSha,
                               const std::string& filePath,
                               int startLine,
                               int endLine) override;

        [[nodiscard]] std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
        getCommitRangeFileDiffWithContext(const std::filesystem::path& repoPath,
                                          const std::string& baseRevision,
                                          const std::string& headSha,
                                          const std::string& filePath,
                                          int contextLines) override;

        [[nodiscard]] std::expected<std::string, gf::git::ports::GitOpsError>
        getFileContent(const std::filesystem::path& repoPath,
                       const std::string& revision,
                       const std::string& filePath) override;

        using gf::git::ports::IRepositoryGitOps::getFileBlob;

        [[nodiscard]] std::expected<gf::git::bo::FileBlob, gf::git::ports::GitOpsError>
        getFileBlob(const std::filesystem::path& repoPath,
                    const std::string& revision,
                    const std::string& filePath,
                    std::size_t maxBytes) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::BlameLine>, gf::git::ports::GitOpsError>
        getFileBlame(const std::filesystem::path& repoPath,
                     const std::string& revision,
                     const std::string& filePath) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::GitBranch>, gf::git::ports::GitOpsError>
        listBranches(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        createBranch(const std::filesystem::path& repoPath,
                     const gf::git::bo::CreateBranchOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        checkoutBranch(const std::filesystem::path& repoPath,
                       const gf::git::bo::CheckoutOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        deleteBranch(const std::filesystem::path& repoPath,
                     const std::string& branchName,
                     bool force) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        renameBranch(const std::filesystem::path& repoPath,
                     const std::string& oldName,
                     const std::string& newName) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::GitCommitLogItem>, gf::git::ports::GitOpsError>
        getCommitLog(const std::filesystem::path& repoPath,
                     const gf::git::bo::CommitLogOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        getLineHistory(const std::filesystem::path& repoPath,
                       const gf::git::bo::LineHistoryOptions& options,
                       const std::function<void(gf::git::bo::LineHistoryCommit&&)>& onCommit,
                       std::stop_token stopToken) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::FileHistoryCommit>, gf::git::ports::GitOpsError>
        getFileHistoryWithPaths(const std::filesystem::path& repoPath,
                                const std::string& startRevision,
                                const std::string& filePath,
                                std::stop_token stopToken) override;

        [[nodiscard]] std::expected<std::vector<std::string>, gf::git::ports::GitOpsError>
        listTrackedFiles(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::GitTag>, gf::git::ports::GitOpsError>
        listTags(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        createTag(const std::filesystem::path& repoPath,
                  const gf::git::bo::CreateTagOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        deleteTag(const std::filesystem::path& repoPath,
                  const std::string& tagName) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::GitRemote>, gf::git::ports::GitOpsError>
        listRemotes(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        addRemote(const std::filesystem::path& repoPath,
                  const std::string& name,
                  const std::string& url) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        removeRemote(const std::filesystem::path& repoPath,
                     const std::string& name) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        setRemoteUrl(const std::filesystem::path& repoPath,
                     const std::string& name,
                     const std::string& url) override;

        [[nodiscard]] std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        fetchRemote(const std::filesystem::path& repoPath,
                    const gf::git::bo::RemoteOperationOptions& options) override;

        [[nodiscard]] std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        pullRemote(const std::filesystem::path& repoPath,
                   const gf::git::bo::RemoteOperationOptions& options) override;

        [[nodiscard]] std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
        pushRemote(const std::filesystem::path& repoPath,
                   const gf::git::bo::RemoteOperationOptions& options) override;

        [[nodiscard]] std::expected<gf::git::bo::MergeResult, gf::git::ports::GitOpsError>
        mergeBranch(const std::filesystem::path& repoPath,
                    const gf::git::bo::MergeOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        abortMerge(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<std::vector<gf::git::bo::GitStashItem>, gf::git::ports::GitOpsError>
        listStashes(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stashPush(const std::filesystem::path& repoPath,
                  const gf::git::bo::StashPushOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stashPop(const std::filesystem::path& repoPath,
                 const gf::git::bo::StashApplyOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stashApply(const std::filesystem::path& repoPath,
                   const gf::git::bo::StashApplyOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stashDrop(const std::filesystem::path& repoPath,
                  std::size_t stashIndex) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        stashClear(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<gf::git::bo::RebaseResult, gf::git::ports::GitOpsError>
        startRebase(const std::filesystem::path& repoPath,
                    const gf::git::bo::RebaseOptions& options) override;

        [[nodiscard]] std::expected<gf::git::bo::RebaseResult, gf::git::ports::GitOpsError>
        continueRebase(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<gf::git::bo::RebaseResult, gf::git::ports::GitOpsError>
        skipRebase(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        abortRebase(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<bool, gf::git::ports::GitOpsError>
        isRebaseInProgress(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<gf::git::bo::CherryPickResult, gf::git::ports::GitOpsError>
        cherryPick(const std::filesystem::path& repoPath,
                   const gf::git::bo::CherryPickOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        abortCherryPick(const std::filesystem::path& repoPath) override;

        [[nodiscard]] std::expected<gf::git::bo::ConflictFile, gf::git::ports::GitOpsError>
        getConflictFile(const std::filesystem::path& repoPath,
                        const std::string& filePath) override;

        [[nodiscard]] std::expected<std::string, gf::git::ports::GitOpsError>
        getFileStageContent(const std::filesystem::path& repoPath,
                            const std::string& filePath,
                            int stage) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        applyConflictResolution(const std::filesystem::path& repoPath,
                                const gf::git::bo::ApplyConflictResolutionOptions& options) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        resetCommit(const std::filesystem::path& repoPath,
                    const std::string& commitSha,
                    const std::string& mode) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        revertCommit(const std::filesystem::path& repoPath,
                     const std::string& commitSha) override;

        [[nodiscard]] std::expected<std::string, gf::git::ports::GitOpsError>
        rewordCommit(const std::filesystem::path& repoPath,
                     const std::string& commitSha,
                     const std::string& newMessage) override;

        [[nodiscard]] std::expected<bool, gf::git::ports::GitOpsError>
        canFastForwardBranch(const std::filesystem::path& repoPath,
                             const std::string& targetBranch,
                             const std::string& sourceRef) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        fastForwardBranch(const std::filesystem::path& repoPath,
                          const std::string& targetBranch,
                          const std::string& sourceRef) override;

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        createWorktree(const std::filesystem::path& repoPath,
                       const std::filesystem::path& worktreePath,
                       const std::string& commitOrBranch) override;

        [[nodiscard]] std::expected<gf::git::bo::CloneRepositoryResult, gf::git::ports::GitOpsError>
        cloneRepository(const gf::git::bo::CloneRepositoryOptions& options) override;

    private:
        /// Fills the empty bases of `hunks` from the index stages (git merge-file --diff3).
        void fillBasesFromStages(const std::filesystem::path& repoPath, const std::string& filePath,
                                 std::vector<gf::git::bo::ConflictHunk>& hunks);

        gf::git::ports::IGitCommandExecutor& m_executor;
    };
} // namespace gf::infra::git
