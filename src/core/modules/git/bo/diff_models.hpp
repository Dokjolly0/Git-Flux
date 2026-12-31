#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gf::git::bo
{
    enum class DiffScope
    {
        Staged,
        Unstaged,
        Untracked
    };

    enum class PartialStagingAction
    {
        Stage,
        Unstage,
        Discard
    };

    /// Target lines for partial (hunk or line-level) staging, unstaging, or discarding.
    /// Deleted lines are identified by their 1-based old-side line numbers; added lines
    /// by their 1-based new-side line numbers. Both are invariant to diff context size.
    struct PartialPatchSelection
    {
        std::string filePath{};
        DiffScope scope = DiffScope::Unstaged;
        PartialStagingAction action = PartialStagingAction::Stage;
        std::vector<int> oldLineNumbers{};
        std::vector<int> newLineNumbers{};

        [[nodiscard]] bool hasSelectedLines() const noexcept
        {
            return !oldLineNumbers.empty() || !newLineNumbers.empty();
        }
    };

    enum class DiffLineKind
    {
        Context,
        Addition,
        Deletion,
        Header,
        NoNewline
    };

    struct DiffLine
    {
        DiffLineKind kind = DiffLineKind::Context;
        std::optional<int> oldLineNumber = std::nullopt;
        std::optional<int> newLineNumber = std::nullopt;
        std::string content;

        bool operator==(const DiffLine&) const = default;
    };

    struct DiffHunk
    {
        int oldStartLine = 0;
        int oldCount = 0;
        int newStartLine = 0;
        int newCount = 0;
        std::string header;
        std::vector<DiffLine> lines;

        bool operator==(const DiffHunk&) const = default;
    };

    struct FileDiff
    {
        std::string oldPath{};
        std::string newPath{};
        bool isBinary = false;
        bool isNewFile = false;
        bool isDeletedFile = false;
        bool isRenamed = false;
        int additionsCount = 0;
        int deletionsCount = 0;
        std::vector<DiffHunk> hunks{};

        bool operator==(const FileDiff&) const = default;

        [[nodiscard]] bool empty() const noexcept
        {
            return !isBinary && hunks.empty() && !isNewFile && !isDeletedFile && !isRenamed;
        }

        [[nodiscard]] const std::string& displayPath() const noexcept
        {
            return newPath.empty() ? oldPath : newPath;
        }
    };

    enum class FileChangeStatus
    {
        Modified,
        Added,
        Deleted,
        Renamed,
        Copied,
        Unknown
    };

    struct CommitFileChange
    {
        std::string path{};
        std::string oldPath{};
        FileChangeStatus status{FileChangeStatus::Modified};
        int additions = 0;
        int deletions = 0;
        bool isBinary = false;
    };

    struct CommitFileAttribution
    {
        std::string commitSha{};
        std::string shortSha{};
        std::string subject{};
        std::string authorName{};
        FileChangeStatus status{FileChangeStatus::Modified};
        int additions = 0;
        int deletions = 0;
        bool isBinary = false;
    };

    struct MultiCommitFileChange
    {
        std::string path{};
        std::string oldPath{};
        FileChangeStatus status{FileChangeStatus::Modified};
        int additions = 0;
        int deletions = 0;
        bool isBinary = false;
        std::vector<CommitFileAttribution> commits{};
    };

    struct CommitChangesGroup
    {
        std::string commitSha{};
        std::string shortSha{};
        std::string subject{};
        std::string authorName{};
        std::string authorDateIso{};
        std::vector<CommitFileChange> files{};
        int totalAdditions = 0;
        int totalDeletions = 0;
    };

    struct MultiCommitChangesSummary
    {
        bool isContiguousRange = false;
        std::string rangeBaseRevision{};
        std::string rangeHeadSha{};
        std::vector<MultiCommitFileChange> aggregatedFiles{};
        std::vector<CommitChangesGroup> perCommitGroups{};
        int totalAdditions = 0;
        int totalDeletions = 0;
    };

    struct BlameLine
    {
        std::string commitSha{};
        std::string shortSha{};
        std::string author{};
        std::string authorEmail{};
        std::string date{};
        int lineNumber = 0;
        std::string content{};
    };

    /// Binary-safe snapshot of a file at a Git revision, index, or working tree.
    /// If the file exceeds the requested byte limit, `bytes` holds a prefix (or empty for
    /// oversized Git objects) while `totalSize` reports the true byte size and `truncated` is true.
    struct FileBlob
    {
        std::string bytes{};
        std::uint64_t totalSize = 0;
        bool truncated = false;
    };
} // namespace gf::git::bo
