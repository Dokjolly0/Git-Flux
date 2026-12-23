#pragma once
#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

#include "viewmodel_test_prelude.hpp"

// In-memory IRepositoryGitOps used by the ViewModel tests.


class MockFullGitOps : public gf::git::ports::IRepositoryGitOps
{
public:
    std::atomic<int> listBranchesCalls{0};
    std::mutex threadMutex;
    std::thread::id lastListBranchesThread{};
    std::vector<gf::git::bo::GitBranch> branchesToReturn{};
    std::vector<std::string> deletedBranches{};
    std::optional<gf::git::ports::GitOpsError> commitError{}; // createCommit fails with it when set
    std::optional<gf::git::ports::GitOpsError> rebaseError{}; // startRebase fails with it when set
    std::mutex commitLogMutex;
    std::vector<gf::git::bo::GitCommitLogItem> commitLogToReturn{};
    // When set, returned instead of commitLogToReturn for a path-filtered log (file history)
    std::optional<std::vector<gf::git::bo::GitCommitLogItem>> pathFilteredCommitLog{};
    gf::git::bo::RepoWorkingTreeStatus statusToReturn;
    gf::git::bo::FileDiff diffToReturn;
    std::vector<gf::git::bo::BlameLine> blameToReturn;
    std::string fileContentToReturn;
    int lastContextLinesRequested = -999;
    std::string lastFileContentRevision;
    // Set from the viewmodels' git worker threads, read by the test thread.
    std::atomic<bool> getStatusCalled{false};
    std::atomic<int> getStatusCalls{0};
    std::atomic<bool> stageCalled{false};
    std::atomic<bool> unstageCalled{false};
    std::atomic<bool> discardCalled{false};
    std::atomic<bool> commitCalled{false};
    // Execution order of stageAll / createCommit (1, 2, ...), and an optional stageAll delay.
    std::atomic<int> operationCounter{0};
    std::atomic<int> stageAllOrder{0};
    std::atomic<int> commitOrder{0};
    std::atomic<int> stageAllDelayMs{0};
    std::atomic<bool> mergeConflicts{false};
    std::atomic<bool> lastMergeNoFastForward{false};
    // Selection reads: call counters and an optional delay (to make requests overlap)
    std::atomic<int> commitFileDiffCalls{0};
    std::atomic<int> commitFilesCalls{0};
    std::atomic<int> readDelayMs{0};
    std::atomic<bool> echoCommitDiffPath{false};
    std::atomic<int> mergeDelayMs{0};
    std::atomic<int> remoteDelayMs{0};
    std::atomic<int> conflictFileCalls{0};
    std::atomic<bool> echoConflictFilePath{false};
    std::atomic<int> fastForwardChecks{0};
    std::atomic<bool> pushNeedsUpstream{false}; // push fails with "no upstream branch" unless setUpstream
    std::atomic<bool> fetchFailsAuth{false};
    std::atomic<int> pushCalls{0};
    std::atomic<bool> lastPushSetUpstream{false};
    std::atomic<bool> lastPushForce{false};
    std::atomic<bool> lastPushForceUnconditional{false};
    std::atomic<bool> lastPushTags{false};
    std::mutex remoteOptsMutex;
    std::vector<std::string> remoteOpsLog;
    std::function<std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>(
        const gf::git::bo::RemoteOperationOptions&)> pushOverride;

    std::expected<gf::git::bo::RepoWorkingTreeStatus, gf::git::ports::GitOpsError>
    getWorkingTreeStatus(const std::filesystem::path&) override
    {
        getStatusCalled = true;
        ++getStatusCalls;
        return statusToReturn;
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stageFiles(const std::filesystem::path&, const std::vector<std::string>&) override
    {
        stageCalled = true;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stageAll(const std::filesystem::path&) override
    {
        if (stageAllDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(stageAllDelayMs.load()));
        }
        stageCalled = true;
        stageAllOrder = ++operationCounter;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    unstageFiles(const std::filesystem::path&, const std::vector<std::string>&) override
    {
        unstageCalled = true;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    unstageAll(const std::filesystem::path&) override
    {
        unstageCalled = true;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    discardFiles(const std::filesystem::path&, const std::vector<std::string>&) override
    {
        discardCalled = true;
        return {};
    }

    int partialStagingCalls = 0;
    gf::git::bo::PartialPatchSelection lastPartialSelection{};

    std::expected<void, gf::git::ports::GitOpsError>
    applyPartialStaging(const std::filesystem::path&, const gf::git::bo::PartialPatchSelection& selection) override
    {
        ++partialStagingCalls;
        lastPartialSelection = selection;
        return {};
    }

    std::expected<gf::git::bo::CommitResult, gf::git::ports::GitOpsError>
    createCommit(const std::filesystem::path&, const gf::git::bo::CommitOptions&) override
    {
        commitCalled = true;
        commitOrder = ++operationCounter;
        if (commitError) return std::unexpected(*commitError);
        return gf::git::bo::CommitResult{
            .commitSha = "1234567890123456789012345678901234567890",
            .shortSha = "12345678",
            .summary = "Commit test",
            .branch = "main"
        };
    }

    std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
    getFileDiff(const std::filesystem::path&, const std::string&, gf::git::bo::DiffScope) override
    {
        return diffToReturn;
    }

    std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
    getFileDiffWithContext(const std::filesystem::path& p, const std::string& f, gf::git::bo::DiffScope s,
                           int contextLines) override
    {
        lastContextLinesRequested = contextLines;
        return getFileDiff(p, f, s);
    }

    std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
    getCommitFileDiffWithContext(const std::filesystem::path&, const std::string&, const std::string& filePath,
                                 int contextLines) override
    {
        ++commitFileDiffCalls;
        if (readDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(readDelayMs.load()));
        }
        lastContextLinesRequested = contextLines;
        if (echoCommitDiffPath)
        {
            auto diff = diffToReturn;
            diff.newPath = filePath;
            diff.oldPath = filePath;
            return diff;
        }
        return diffToReturn;
    }

    std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
    getCommitRangeFileDiffWithContext(const std::filesystem::path&, const std::string&, const std::string&,
                                      const std::string&, int) override
    {
        return diffToReturn;
    }

    std::atomic<int> lineRangeDiffCalls{0};
    std::atomic<int> lastLineRangeStart{0};
    std::atomic<int> lastLineRangeEnd{0};

    std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
    getCommitLineRangeDiff(const std::filesystem::path&, const std::string&, const std::string&,
                           const int startLine, const int endLine) override
    {
        ++lineRangeDiffCalls;
        lastLineRangeStart = startLine;
        lastLineRangeEnd = endLine;
        return diffToReturn;
    }

    std::expected<std::vector<gf::git::bo::CommitFileChange>, gf::git::ports::GitOpsError>
    getCommitFiles(const std::filesystem::path&, const std::string& commitSha) override
    {
        ++commitFilesCalls;
        if (readDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(readDelayMs.load()));
        }
        // One file named after the commit, so a test can tell which request produced the result
        return std::vector<gf::git::bo::CommitFileChange>{
            gf::git::bo::CommitFileChange{.path = "file-of-" + commitSha, .additions = 1}
        };
    }

    std::expected<std::string, gf::git::ports::GitOpsError>
    getFileContent(const std::filesystem::path&, const std::string& rev, const std::string&) override
    {
        lastFileContentRevision = rev;
        return fileContentToReturn;
    }

    std::expected<std::vector<gf::git::bo::FileDiff>, gf::git::ports::GitOpsError>
    getAllDiffs(const std::filesystem::path&, gf::git::bo::DiffScope) override
    {
        return std::vector<gf::git::bo::FileDiff>{diffToReturn};
    }

    std::expected<std::vector<gf::git::bo::BlameLine>, gf::git::ports::GitOpsError>
    getFileBlame(const std::filesystem::path&, const std::string&, const std::string&) override
    {
        return blameToReturn;
    }

    std::expected<std::vector<gf::git::bo::GitBranch>, gf::git::ports::GitOpsError>
    listBranches(const std::filesystem::path&) override
    {
        ++listBranchesCalls;
        {
            std::scoped_lock lock(threadMutex);
            lastListBranchesThread = std::this_thread::get_id();
        }
        return branchesToReturn;
    }

    std::expected<void, gf::git::ports::GitOpsError>
    createBranch(const std::filesystem::path&, const gf::git::bo::CreateBranchOptions&) override
    {
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    checkoutBranch(const std::filesystem::path&, const gf::git::bo::CheckoutOptions&) override
    {
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    deleteBranch(const std::filesystem::path&, const std::string& name, bool) override
    {
        deletedBranches.push_back(name);
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    renameBranch(const std::filesystem::path&, const std::string&, const std::string&) override
    {
        return {};
    }

    std::expected<std::vector<gf::git::bo::GitCommitLogItem>, gf::git::ports::GitOpsError>
    getCommitLog(const std::filesystem::path&, const gf::git::bo::CommitLogOptions& options) override
    {
        std::lock_guard lock(commitLogMutex);
        if (pathFilteredCommitLog && options.pathFilter.has_value() && !options.pathFilter->empty())
        {
            return *pathFilteredCommitLog;
        }
        return commitLogToReturn;
    }

    // Line history (git log -L) and the file history with paths ("all file commits")
    std::mutex lineHistoryMutex;
    std::vector<gf::git::bo::LineHistoryCommit> lineHistoryToReturn{};
    std::vector<gf::git::bo::FileHistoryCommit> fileHistoryWithPathsToReturn{};
    gf::git::bo::LineHistoryOptions lastLineHistoryOptions{};
    std::atomic<int> lineHistoryCalls{0};
    std::atomic<int> fileHistoryWithPathsCalls{0};
    std::atomic<int> lineHistoryDelayMs{0};       // waits, stopping early if the token is stopped
    std::atomic<bool> lineHistoryWasStopped{false};

    std::expected<void, gf::git::ports::GitOpsError>
    getLineHistory(const std::filesystem::path&, const gf::git::bo::LineHistoryOptions& options,
                   const std::function<void(gf::git::bo::LineHistoryCommit&&)>& onCommit,
                   std::stop_token stopToken) override
    {
        ++lineHistoryCalls;
        const int delayMs = lineHistoryDelayMs; // read once: a later change applies to the next call
        for (int waited = 0; waited < delayMs; waited += 5)
        {
            if (stopToken.stop_requested()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (stopToken.stop_requested())
        {
            lineHistoryWasStopped = true;
            return std::unexpected(gf::git::ports::GitOpsError{.message = "cancelled"});
        }
        std::vector<gf::git::bo::LineHistoryCommit> commits;
        {
            std::lock_guard lock(lineHistoryMutex);
            lastLineHistoryOptions = options;
            commits = lineHistoryToReturn;
        }
        for (auto& c : commits) onCommit(std::move(c));
        return {};
    }

    std::expected<std::vector<gf::git::bo::FileHistoryCommit>, gf::git::ports::GitOpsError>
    getFileHistoryWithPaths(const std::filesystem::path&, const std::string&, const std::string&,
                            std::stop_token) override
    {
        ++fileHistoryWithPathsCalls;
        std::lock_guard lock(lineHistoryMutex);
        return fileHistoryWithPathsToReturn;
    }

    void setCommitLog(std::vector<gf::git::bo::GitCommitLogItem> log)
    {
        std::lock_guard lock(commitLogMutex);
        commitLogToReturn = std::move(log);
    }

    std::expected<std::vector<gf::git::bo::GitTag>, gf::git::ports::GitOpsError>
    listTags(const std::filesystem::path&) override
    {
        return std::vector<gf::git::bo::GitTag>{};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    createTag(const std::filesystem::path&, const gf::git::bo::CreateTagOptions&) override
    {
        return {};
    }

    std::string rewordedSha = "reworded0000";
    std::atomic<int> rewordCalls{0};

    std::expected<std::string, gf::git::ports::GitOpsError>
    rewordCommit(const std::filesystem::path&, const std::string&, const std::string&) override
    {
        ++rewordCalls;
        return rewordedSha;
    }

    std::expected<void, gf::git::ports::GitOpsError>
    deleteTag(const std::filesystem::path&, const std::string&) override
    {
        return {};
    }

    std::expected<std::vector<gf::git::bo::GitRemote>, gf::git::ports::GitOpsError>
    listRemotes(const std::filesystem::path&) override
    {
        return remotesToReturn; // set before the repository is opened (read on the worker)
    }

    std::vector<gf::git::bo::GitRemote> remotesToReturn{};

    // What the HTTPS credential loader of the last network operation produced (worker thread).
    void recordCredential(const char* operation, const gf::git::bo::RemoteOperationOptions& options)
    {
        std::string seen = std::string(operation) + ":";
        if (options.httpsCredential)
        {
            if (auto c = options.httpsCredential()) seen += c->username + "/" + c->password + "@" + c->host;
        }
        std::lock_guard lock(credentialMutex);
        credentialsSeen.push_back(std::move(seen));
    }

    std::vector<std::string> takeCredentialsSeen()
    {
        std::lock_guard lock(credentialMutex);
        return std::exchange(credentialsSeen, {});
    }

    std::mutex credentialMutex;
    std::vector<std::string> credentialsSeen;

    std::expected<void, gf::git::ports::GitOpsError>
    addRemote(const std::filesystem::path&, const std::string&, const std::string&) override
    {
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    removeRemote(const std::filesystem::path&, const std::string&) override
    {
        return {};
    }

    std::vector<std::string> takeRemoteOpsLog()
    {
        std::lock_guard lock(remoteOptsMutex);
        return std::exchange(remoteOpsLog, {});
    }

    void recordRemoteOp(const char* kind, const gf::git::bo::RemoteOperationOptions& options)
    {
        std::lock_guard lock(remoteOptsMutex);
        remoteOpsLog.push_back(std::string(kind) + ":" + options.remoteName + ":" + options.branchName.value_or(""));
    }

    std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
    fetchRemote(const std::filesystem::path&, const gf::git::bo::RemoteOperationOptions& options) override
    {
        simulateNetwork();
        recordCredential("fetch", options);
        recordRemoteOp("fetch", options);
        if (fetchFailsAuth)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                gf::git::ports::GitOpsError::Kind::ExecutionFailed, 1, "git@github.com: Permission denied (publickey)."});
        }
        return gf::git::bo::RemoteOperationResult{.success = true};
    }

    std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
    pullRemote(const std::filesystem::path&, const gf::git::bo::RemoteOperationOptions& options) override
    {
        simulateNetwork();
        recordCredential("pull", options);
        recordRemoteOp("pull", options);
        return gf::git::bo::RemoteOperationResult{.success = true};
    }

    std::expected<gf::git::bo::RemoteOperationResult, gf::git::ports::GitOpsError>
    pushRemote(const std::filesystem::path&, const gf::git::bo::RemoteOperationOptions& options) override
    {
        simulateNetwork();
        recordCredential("push", options);
        recordRemoteOp("push", options);
        ++pushCalls;
        lastPushSetUpstream = options.setUpstream;
        lastPushForce = options.force;
        lastPushForceUnconditional = options.forceUnconditional;
        lastPushTags = options.tags;
        if (pushNeedsUpstream && !options.setUpstream)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                gf::git::ports::GitOpsError::Kind::ExecutionFailed, 1, "fatal: The current branch has no upstream branch."});
        }
        if (pushOverride)
        {
            return pushOverride(options);
        }
        return gf::git::bo::RemoteOperationResult{.success = true};
    }

    void simulateNetwork() const
    {
        if (remoteDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(remoteDelayMs.load()));
        }
    }

    std::expected<gf::git::bo::MergeResult, gf::git::ports::GitOpsError>
    mergeBranch(const std::filesystem::path&, const gf::git::bo::MergeOptions& options) override
    {
        lastMergeNoFastForward = options.noFastForward;
        if (mergeDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(mergeDelayMs.load()));
        }
        if (mergeConflicts)
        {
            return gf::git::bo::MergeResult{
                .status = gf::git::bo::MergeStatus::Conflict,
                .conflictedFiles = {"src/a.cpp", "src/b.cpp"}
            };
        }
        return gf::git::bo::MergeResult{.status = gf::git::bo::MergeStatus::Merged};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    abortMerge(const std::filesystem::path&) override
    {
        return {};
    }

    std::vector<gf::git::bo::GitStashItem> stashesToReturn;
    std::atomic<bool> stashPushCalled{false};
    std::atomic<bool> stashPopCalled{false};
    std::atomic<bool> stashApplyCalled{false};
    std::atomic<bool> stashDropCalled{false};
    std::atomic<bool> stashClearCalled{false};
    std::atomic<bool> stashPopFails{false};

    bool rebaseInProgressToReturn = false;
    std::atomic<bool> startRebaseCalled{false};
    std::atomic<bool> continueRebaseCalled{false};
    std::atomic<bool> skipRebaseCalled{false};
    std::atomic<bool> abortRebaseCalled{false};

    gf::git::bo::ConflictFile conflictFileToReturn;
    std::atomic<bool> applyConflictResolutionCalled{false};

    std::expected<std::vector<gf::git::bo::GitStashItem>, gf::git::ports::GitOpsError>
    listStashes(const std::filesystem::path&) override
    {
        return stashesToReturn;
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stashPush(const std::filesystem::path&, const gf::git::bo::StashPushOptions&) override
    {
        stashPushCalled = true;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stashPop(const std::filesystem::path&, const gf::git::bo::StashApplyOptions&) override
    {
        stashPopCalled = true;
        if (stashPopFails)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = 1,
                .message = "conflict while popping"
            });
        }
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stashApply(const std::filesystem::path&, const gf::git::bo::StashApplyOptions&) override
    {
        stashApplyCalled = true;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stashDrop(const std::filesystem::path&, std::size_t) override
    {
        stashDropCalled = true;
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    stashClear(const std::filesystem::path&) override
    {
        stashClearCalled = true;
        return {};
    }

    std::expected<gf::git::bo::RebaseResult, gf::git::ports::GitOpsError>
    startRebase(const std::filesystem::path&, const gf::git::bo::RebaseOptions&) override
    {
        startRebaseCalled = true;
        if (rebaseError) return std::unexpected(*rebaseError);
        return gf::git::bo::RebaseResult{.status = gf::git::bo::RebaseStatus::Applied, .message = "Rebase started"};
    }

    std::expected<gf::git::bo::RebaseResult, gf::git::ports::GitOpsError>
    continueRebase(const std::filesystem::path&) override
    {
        continueRebaseCalled = true;
        return gf::git::bo::RebaseResult{.status = gf::git::bo::RebaseStatus::Finished, .message = "Rebase finished"};
    }

    std::expected<gf::git::bo::RebaseResult, gf::git::ports::GitOpsError>
    skipRebase(const std::filesystem::path&) override
    {
        skipRebaseCalled = true;
        return gf::git::bo::RebaseResult{.status = gf::git::bo::RebaseStatus::Skipped, .message = "Rebase skipped"};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    abortRebase(const std::filesystem::path&) override
    {
        abortRebaseCalled = true;
        return {};
    }

    std::expected<bool, gf::git::ports::GitOpsError>
    isRebaseInProgress(const std::filesystem::path&) override
    {
        return rebaseInProgressToReturn;
    }

    std::expected<gf::git::bo::CherryPickResult, gf::git::ports::GitOpsError>
    cherryPick(const std::filesystem::path&, const gf::git::bo::CherryPickOptions&) override
    {
        return gf::git::bo::CherryPickResult{.success = true};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    abortCherryPick(const std::filesystem::path&) override
    {
        return {};
    }

    std::expected<gf::git::bo::ConflictFile, gf::git::ports::GitOpsError>
    getConflictFile(const std::filesystem::path&, const std::string& filePath) override
    {
        ++conflictFileCalls;
        if (readDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(readDelayMs.load()));
        }
        if (echoConflictFilePath)
        {
            auto file = conflictFileToReturn;
            file.filePath = filePath;
            return file;
        }
        return conflictFileToReturn;
    }

    std::expected<bool, gf::git::ports::GitOpsError>
    canFastForwardBranch(const std::filesystem::path&, const std::string& targetBranch,
                         const std::string& sourceRef) override
    {
        ++fastForwardChecks;
        if (readDelayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(readDelayMs.load()));
        }
        // "main" can be fast-forwarded to "feature" only
        return targetBranch == "main" && sourceRef == "feature";
    }

    std::expected<std::string, gf::git::ports::GitOpsError>
    getFileStageContent(const std::filesystem::path&, const std::string&, int) override
    {
        return std::string{};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    applyConflictResolution(const std::filesystem::path&, const gf::git::bo::ApplyConflictResolutionOptions&) override
    {
        applyConflictResolutionCalled = true;
        return {};
    }
};

