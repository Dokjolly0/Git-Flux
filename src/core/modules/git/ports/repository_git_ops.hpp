#pragma once

#include "core/modules/git/bo/branch_models.hpp"
#include "core/modules/git/bo/clone_models.hpp"
#include "core/modules/git/bo/commit_options.hpp"
#include "core/modules/git/bo/diff_models.hpp"
#include "core/modules/git/bo/history_models.hpp"
#include "core/modules/git/bo/remote_merge_models.hpp"
#include "core/modules/git/bo/repo_working_tree_status.hpp"
#include "core/modules/git/bo/stash_models.hpp"
#include "core/modules/git/bo/rebase_models.hpp"
#include "core/modules/git/bo/conflict_models.hpp"

#include <expected>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <vector>

namespace gf::git::ports
{
    struct GitOpsError
    {
        enum class Kind
        {
            InvalidRepositoryPath,
            PathNotFound,
            ExecutionFailed,
            IndexLocked,
            EmptyCommitMessage,
            NothingToCommit,
            BranchAlreadyExists,
            BranchNotFound,
            InvalidBranchName,
            DirtyWorkingTree,
            InvalidOperation,
            TagAlreadyExists,
            TagNotFound,
            InvalidTagName,
            RemoteNotFound,
            RemoteAlreadyExists,
            NetworkAuthenticationFailed,
            RemoteRejected,
            MergeConflict,
            StashNotFound,
            NothingToStash,
            RebaseInProgress,
            NoRebaseInProgress,
            CommitNotFound,
            DestinationAlreadyExists,
            InvalidRemoteUrl,
            StorageError
        };

        Kind kind = Kind::ExecutionFailed;
        int exitCode = -1;
        std::string message{};
        std::string command{};
    };

    class IRepositoryGitOps
    {
    public:
        virtual ~IRepositoryGitOps() = default;

        /// Returns the detailed, classified status of the repository working tree.
        [[nodiscard]] virtual std::expected<bo::RepoWorkingTreeStatus, GitOpsError>
        getWorkingTreeStatus(const std::filesystem::path& repoPath) = 0;

        /// Stages specific paths (`git add -- <paths>`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stageFiles(const std::filesystem::path& repoPath, const std::vector<std::string>& filePaths) = 0;

        /// Stages all working tree changes (`git add -A`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stageAll(const std::filesystem::path& repoPath) = 0;

        /// Unstages specific paths from the index.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        unstageFiles(const std::filesystem::path& repoPath, const std::vector<std::string>& filePaths) = 0;

        /// Unstages all changes from the index.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        unstageAll(const std::filesystem::path& repoPath) = 0;

        /// Discards unstaged local modifications, restoring tracked files or removing untracked files.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        discardFiles(const std::filesystem::path& repoPath, const std::vector<std::string>& filePaths) = 0;

        /// Applies a partial (hunk or line-level) staging, unstaging, or discard operation via `git apply`.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        applyPartialStaging(const std::filesystem::path& repoPath,
                            const bo::PartialPatchSelection& selection)
        {
            (void)repoPath;
            (void)selection;
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "Partial staging is not supported by this adapter",
                .command = "git apply"
            });
        }

        /// Creates a commit with the currently staged files.
        [[nodiscard]] virtual std::expected<bo::CommitResult, GitOpsError>
        createCommit(const std::filesystem::path& repoPath, const bo::CommitOptions& options) = 0;

        /// Retrieves the diff for a specific file within the specified scope (staged, unstaged, or untracked).
        [[nodiscard]] virtual std::expected<bo::FileDiff, GitOpsError>
        getFileDiff(const std::filesystem::path& repoPath,
                    const std::string& filePath,
                    bo::DiffScope scope) = 0;

        static constexpr std::size_t kDefaultMaxBlobBytes = 16 * 1024 * 1024;

        /// Retrieves the diff for a specific file with a configurable number of unified context lines (`-U<n>`, or full file if `contextLines < 0`).
        [[nodiscard]] virtual std::expected<bo::FileDiff, GitOpsError>
        getFileDiffWithContext(const std::filesystem::path& repoPath,
                               const std::string& filePath,
                               const bo::DiffScope scope,
                               const int contextLines)
        {
            (void)contextLines;
            return getFileDiff(repoPath, filePath, scope);
        }

        /// Retrieves all diffs for the specified scope (staged or unstaged).
        [[nodiscard]] virtual std::expected<std::vector<bo::FileDiff>, GitOpsError>
        getAllDiffs(const std::filesystem::path& repoPath,
                    bo::DiffScope scope) = 0;

        /// Retrieves the list of files modified, added, deleted or renamed by a commit.
        [[nodiscard]] virtual std::expected<std::vector<bo::CommitFileChange>, GitOpsError>
        getCommitFiles(const std::filesystem::path& repoPath,
                       const std::string& commitSha)
        {
            (void)repoPath;
            (void)commitSha;
            return std::vector<bo::CommitFileChange>{};
        }

        /// Retrieves the unified diff for a single file in a specific commit.
        [[nodiscard]] virtual std::expected<bo::FileDiff, GitOpsError>
        getCommitFileDiff(const std::filesystem::path& repoPath,
                          const std::string& commitSha,
                          const std::string& filePath)
        {
            (void)repoPath;
            (void)commitSha;
            (void)filePath;
            return bo::FileDiff{};
        }

        /// Retrieves the unified diff for a single file in a commit with configurable context lines (`-U<n>`, or full file if `contextLines < 0`).
        [[nodiscard]] virtual std::expected<bo::FileDiff, GitOpsError>
        getCommitFileDiffWithContext(const std::filesystem::path& repoPath,
                                     const std::string& commitSha,
                                     const std::string& filePath,
                                     const int contextLines)
        {
            (void)contextLines;
            return getCommitFileDiff(repoPath, commitSha, filePath);
        }

        /// Diff of `commitSha` restricted to the block `startLine`-`endLine` of `filePath` in that commit
        /// (`git log -L -n 1`). The block is exact: `-L` takes no context lines.
        [[nodiscard]] virtual std::expected<bo::FileDiff, GitOpsError>
        getCommitLineRangeDiff(const std::filesystem::path& repoPath,
                               const std::string& commitSha,
                               const std::string& filePath,
                               const int startLine,
                               const int endLine)
        {
            (void)repoPath;
            (void)commitSha;
            (void)startLine;
            (void)endLine;
            return bo::FileDiff{.oldPath = filePath, .newPath = filePath};
        }

        /// Retrieves aggregated and per-commit file changes across multiple selected commits.
        /// When `isContiguousRange` is true and `baseRevision`/`headSha` are non-empty, aggregated
        /// files reflect the net diff `baseRevision..headSha` while still populating per-commit attribution.
        [[nodiscard]] virtual std::expected<bo::MultiCommitChangesSummary, GitOpsError>
        getMultiCommitChanges(const std::filesystem::path& repoPath,
                              const std::vector<std::string>& commitShas,
                              const bool isContiguousRange,
                              const std::string& baseRevision,
                              const std::string& headSha)
        {
            (void)repoPath;
            (void)commitShas;
            (void)isContiguousRange;
            (void)baseRevision;
            (void)headSha;
            return bo::MultiCommitChangesSummary{};
        }

        /// Retrieves the unified diff for a single file across a revision range (`baseRevision..headSha`).
        [[nodiscard]] virtual std::expected<bo::FileDiff, GitOpsError>
        getCommitRangeFileDiffWithContext(const std::filesystem::path& repoPath,
                                          const std::string& baseRevision,
                                          const std::string& headSha,
                                          const std::string& filePath,
                                          const int contextLines)
        {
            (void)repoPath;
            (void)baseRevision;
            (void)headSha;
            (void)filePath;
            (void)contextLines;
            return bo::FileDiff{};
        }

        /// Retrieves UTF-8 text content of a file from working tree (empty / "WORKTREE"), index (":0" / "INDEX"), or a commit/revision.
        [[nodiscard]] virtual std::expected<std::string, GitOpsError>
        getFileContent(const std::filesystem::path& repoPath,
                       const std::string& revision,
                       const std::string& filePath)
        {
            (void)repoPath;
            (void)revision;
            (void)filePath;
            return std::string{};
        }

        /// Retrieves raw binary-safe file bytes using the default maximum byte limit.
        [[nodiscard]] std::expected<bo::FileBlob, GitOpsError>
        getFileBlob(const std::filesystem::path& repoPath,
                    const std::string& revision,
                    const std::string& filePath)
        {
            return getFileBlob(repoPath, revision, filePath, kDefaultMaxBlobBytes);
        }

        /// Retrieves raw binary-safe file bytes from working tree (empty / "WORKTREE"), index (":0" / "INDEX"), or a Git revision.
        [[nodiscard]] virtual std::expected<bo::FileBlob, GitOpsError>
        getFileBlob(const std::filesystem::path& repoPath,
                    const std::string& revision,
                    const std::string& filePath,
                    const std::size_t maxBytes)
        {
            (void)repoPath;
            (void)revision;
            (void)filePath;
            (void)maxBytes;
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "Binary reading not supported by this adapter",
                .command = "git show"
            });
        }

        /// Retrieves the line-by-line blame annotation for a file at a specific revision (or HEAD if empty).
        [[nodiscard]] virtual std::expected<std::vector<bo::BlameLine>, GitOpsError>
        getFileBlame(const std::filesystem::path& repoPath,
                     const std::string& revision,
                     const std::string& filePath)
        {
            (void)repoPath;
            (void)revision;
            (void)filePath;
            return std::vector<bo::BlameLine>{};
        }

        /// Returns the list of local and remote branches in the repository.
        [[nodiscard]] virtual std::expected<std::vector<bo::GitBranch>, GitOpsError>
        listBranches(const std::filesystem::path& repoPath) = 0;

        /// Creates a new branch from an optional starting point.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        createBranch(const std::filesystem::path& repoPath,
                     const bo::CreateBranchOptions& options) = 0;

        /// Checks out / switches to a branch or commit.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        checkoutBranch(const std::filesystem::path& repoPath,
                       const bo::CheckoutOptions& options) = 0;

        /// Deletes an existing branch (with force flag for unmerged branches).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        deleteBranch(const std::filesystem::path& repoPath,
                     const std::string& branchName,
                     bool force) = 0;

        /// Renames an existing branch.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        renameBranch(const std::filesystem::path& repoPath,
                     const std::string& oldName,
                     const std::string& newName) = 0;

        /// Returns the commit log history with advanced filters and topological ordering.
        [[nodiscard]] virtual std::expected<std::vector<bo::GitCommitLogItem>, GitOpsError>
        getCommitLog(const std::filesystem::path& repoPath,
                     const bo::CommitLogOptions& options) = 0;

        /// History of a block of lines (`git log -L`), newest first. `onCommit` runs on the calling thread
        /// as each commit is parsed: the patches are never held in memory. Stopping `stopToken` ends git
        /// (the result is then an error of kind ExecutionFailed, which callers that stopped ignore).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        getLineHistory(const std::filesystem::path& repoPath,
                       const bo::LineHistoryOptions& options,
                       const std::function<void(bo::LineHistoryCommit&&)>& onCommit,
                       std::stop_token stopToken)
        {
            (void)repoPath;
            (void)options;
            (void)onCommit;
            (void)stopToken;
            return {};
        }

        /// File history from `startRevision` (`git log --follow --date-order --name-only`), newest first,
        /// with the file's path in each commit.
        [[nodiscard]] virtual std::expected<std::vector<bo::FileHistoryCommit>, GitOpsError>
        getFileHistoryWithPaths(const std::filesystem::path& repoPath,
                                const std::string& startRevision,
                                const std::string& filePath,
                                std::stop_token stopToken)
        {
            (void)repoPath;
            (void)startRevision;
            (void)filePath;
            (void)stopToken;
            return std::vector<bo::FileHistoryCommit>{};
        }

        /// Returns the list of tracked files in the repository (`git ls-files`).
        [[nodiscard]] virtual std::expected<std::vector<std::string>, GitOpsError>
        listTrackedFiles(const std::filesystem::path& repoPath)
        {
            (void)repoPath;
            return std::vector<std::string>{};
        }

        /// Returns the list of local tags (lightweight and annotated).
        [[nodiscard]] virtual std::expected<std::vector<bo::GitTag>, GitOpsError>
        listTags(const std::filesystem::path& repoPath) = 0;

        /// Creates a new tag (lightweight if message is empty/null, annotated if provided).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        createTag(const std::filesystem::path& repoPath,
                  const bo::CreateTagOptions& options) = 0;

        /// Deletes a local tag.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        deleteTag(const std::filesystem::path& repoPath,
                  const std::string& tagName) = 0;

        /// Returns the list of configured remotes (`git remote -v`).
        [[nodiscard]] virtual std::expected<std::vector<bo::GitRemote>, GitOpsError>
        listRemotes(const std::filesystem::path& repoPath) = 0;

        /// Adds a new remote (`git remote add <name> <url>`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        addRemote(const std::filesystem::path& repoPath,
                  const std::string& name,
                  const std::string& url) = 0;

        /// Removes a configured remote (`git remote remove <name>`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        removeRemote(const std::filesystem::path& repoPath,
                     const std::string& name) = 0;

        /// Updates the URL of an existing remote (`git remote set-url <name> <url>`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        setRemoteUrl(const std::filesystem::path& repoPath,
                     const std::string& name,
                     const std::string& url)
        {
            (void)repoPath;
            (void)name;
            (void)url;
            return {};
        }

        /// Fetches updates from a remote (`git fetch`).
        [[nodiscard]] virtual std::expected<bo::RemoteOperationResult, GitOpsError>
        fetchRemote(const std::filesystem::path& repoPath,
                    const bo::RemoteOperationOptions& options) = 0;

        /// Pulls changes from a remote (`git pull`).
        [[nodiscard]] virtual std::expected<bo::RemoteOperationResult, GitOpsError>
        pullRemote(const std::filesystem::path& repoPath,
                   const bo::RemoteOperationOptions& options) = 0;

        /// Pushes commits to a remote (`git push`).
        [[nodiscard]] virtual std::expected<bo::RemoteOperationResult, GitOpsError>
        pushRemote(const std::filesystem::path& repoPath,
                   const bo::RemoteOperationOptions& options) = 0;

        /// Merges a branch or commit into the active branch (`git merge`).
        [[nodiscard]] virtual std::expected<bo::MergeResult, GitOpsError>
        mergeBranch(const std::filesystem::path& repoPath,
                    const bo::MergeOptions& options) = 0;

        /// Aborts an in-progress merge (`git merge --abort`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        abortMerge(const std::filesystem::path& repoPath) = 0;

        /// Returns the list of available stashes (`git stash list`).
        [[nodiscard]] virtual std::expected<std::vector<bo::GitStashItem>, GitOpsError>
        listStashes(const std::filesystem::path& repoPath) = 0;

        /// Saves the current state into a new stash (`git stash push`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stashPush(const std::filesystem::path& repoPath,
                  const bo::StashPushOptions& options) = 0;

        /// Applies and drops a stash (`git stash pop`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stashPop(const std::filesystem::path& repoPath,
                 const bo::StashApplyOptions& options) = 0;

        /// Applies a stash while retaining it in the list (`git stash apply`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stashApply(const std::filesystem::path& repoPath,
                   const bo::StashApplyOptions& options) = 0;

        /// Drops a specific stash (`git stash drop`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stashDrop(const std::filesystem::path& repoPath,
                  std::size_t stashIndex) = 0;

        /// Clears all stashes (`git stash clear`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        stashClear(const std::filesystem::path& repoPath) = 0;

        /// Starts a rebase session (`git rebase`).
        [[nodiscard]] virtual std::expected<bo::RebaseResult, GitOpsError>
        startRebase(const std::filesystem::path& repoPath,
                    const bo::RebaseOptions& options) = 0;

        /// Continues an in-progress rebase after resolving conflicts (`git rebase --continue`).
        [[nodiscard]] virtual std::expected<bo::RebaseResult, GitOpsError>
        continueRebase(const std::filesystem::path& repoPath) = 0;

        /// Skips the current commit during a rebase (`git rebase --skip`).
        [[nodiscard]] virtual std::expected<bo::RebaseResult, GitOpsError>
        skipRebase(const std::filesystem::path& repoPath) = 0;

        /// Aborts an in-progress rebase, restoring the previous state (`git rebase --abort`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        abortRebase(const std::filesystem::path& repoPath) = 0;

        /// Checks if a rebase is currently in progress (`.git/rebase-merge` or `.git/rebase-apply`).
        [[nodiscard]] virtual std::expected<bool, GitOpsError>
        isRebaseInProgress(const std::filesystem::path& repoPath) = 0;

        /// Cherry-picks a commit (`git cherry-pick`).
        [[nodiscard]] virtual std::expected<bo::CherryPickResult, GitOpsError>
        cherryPick(const std::filesystem::path& repoPath,
                   const bo::CherryPickOptions& options) = 0;

        /// Aborts an in-progress cherry-pick (`git cherry-pick --abort`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        abortCherryPick(const std::filesystem::path& repoPath) = 0;

        /// Inspects a conflicted file and parses hunks with markers and stages.
        [[nodiscard]] virtual std::expected<bo::ConflictFile, GitOpsError>
        getConflictFile(const std::filesystem::path& repoPath,
                        const std::string& filePath) = 0;

        /// Retrieves the content of a specific stage for a file (1=base, 2=ours, 3=theirs) via `git show :<stage>:<path>`.
        [[nodiscard]] virtual std::expected<std::string, GitOpsError>
        getFileStageContent(const std::filesystem::path& repoPath,
                            const std::string& filePath,
                            int stage) = 0;

        /// Saves the resolved content of a file and optionally stages it (`git add`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        applyConflictResolution(const std::filesystem::path& repoPath,
                                const bo::ApplyConflictResolutionOptions& options) = 0;

        /// Resets the current HEAD to a specified commit with the given mode (soft, mixed, hard).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        resetCommit(const std::filesystem::path& repoPath,
                    const std::string& commitSha,
                    const std::string& mode)
        {
            (void)repoPath;
            (void)commitSha;
            (void)mode;
            return {};
        }

        /// Reverts a commit (`git revert --no-edit <sha>`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        revertCommit(const std::filesystem::path& repoPath,
                     const std::string& commitSha)
        {
            (void)repoPath;
            (void)commitSha;
            return {};
        }

        /// Rewrites the message of a commit reachable from HEAD and replays every descendant commit
        /// on top of it (equivalent to an interactive "reword" rebase, but conflict-free since trees
        /// are reused as-is). Moves HEAD (and its branch) to the rewritten tip; the working tree and
        /// the index are left untouched. Returns the new SHA of the reworded commit.
        [[nodiscard]] virtual std::expected<std::string, GitOpsError>
        rewordCommit(const std::filesystem::path& repoPath,
                     const std::string& commitSha,
                     const std::string& newMessage)
        {
            (void)repoPath;
            (void)commitSha;
            (void)newMessage;
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "rewordCommit not supported by this implementation",
                .command = "reword"
            });
        }

        /// Returns true when local branch `targetBranch` can be fast-forwarded to `sourceRef`
        /// (target is a strict ancestor of source). Returns false when they already match or diverged.
        [[nodiscard]] virtual std::expected<bool, GitOpsError>
        canFastForwardBranch(const std::filesystem::path& repoPath,
                             const std::string& targetBranch,
                             const std::string& sourceRef)
        {
            (void)repoPath;
            (void)targetBranch;
            (void)sourceRef;
            return false;
        }

        /// Fast-forwards local branch `targetBranch` to `sourceRef`. When the target is the
        /// checked-out branch the working tree is updated (`git merge --ff-only`); otherwise only
        /// the ref is moved (`git update-ref`, guarded by its old value). Fails if not fast-forward.
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        fastForwardBranch(const std::filesystem::path& repoPath,
                          const std::string& targetBranch,
                          const std::string& sourceRef)
        {
            (void)repoPath;
            (void)targetBranch;
            (void)sourceRef;
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "fastForwardBranch not supported by this implementation",
                .command = "fast-forward"
            });
        }

        /// Creates a new git worktree (`git worktree add <worktreePath> <commitOrBranch>`).
        [[nodiscard]] virtual std::expected<void, GitOpsError>
        createWorktree(const std::filesystem::path& repoPath,
                       const std::filesystem::path& worktreePath,
                       const std::string& commitOrBranch)
        {
            (void)repoPath;
            (void)worktreePath;
            (void)commitOrBranch;
            return {};
        }

        /// Clones a remote repository into the specified destination (`git clone`).
        [[nodiscard]] virtual std::expected<bo::CloneRepositoryResult, GitOpsError>
        cloneRepository(const bo::CloneRepositoryOptions& options)
        {
            (void)options;
            return bo::CloneRepositoryResult{};
        }
    };
} // namespace gf::git::ports
