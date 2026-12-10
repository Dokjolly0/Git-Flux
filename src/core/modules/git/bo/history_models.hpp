#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace gf::git::bo
{
    struct GitCommitLogItem
    {
        std::string sha{};
        std::string shortSha{};
        std::vector<std::string> parents{};
        std::string authorName{};
        std::string authorEmail{};
        std::string authorDateIso{};
        std::string committerName{};
        std::string committerEmail{};
        std::string committerDateIso{};
        std::string subject{};
        std::string body{};
        std::vector<std::string> refDecorations{};
    };

    struct CommitLogOptions
    {
        std::size_t maxCount{100};
        std::size_t skip{0};
        std::optional<std::string> revisionRange{std::nullopt};
        std::optional<std::string> pathFilter{std::nullopt};
        bool followRenames{false};
        bool topoOrder{false};
        bool dateOrder{false};
    };

    /// History of a block of lines (`git log -L`), followed back from `startRevision`.
    struct LineHistoryOptions
    {
        std::string path{};
        int startLine{0}; // 1-based, inclusive, in the version of `path` at `startRevision`
        int endLine{0};
        std::string startRevision{}; // a commit sha or "HEAD"
    };

    /// One commit that changed the block, with where the block was right after it.
    struct LineHistoryCommit
    {
        GitCommitLogItem commit{};
        std::string path{};  // the file's path in this commit (renames are followed)
        int startLine{0};    // block lines in this commit's version of the file
        int endLine{0};
        int additions{0};
        int deletions{0};
        bool blockDeleted{false}; // the commit removed every line of the block

        [[nodiscard]] bool isMerge() const noexcept { return commit.parents.size() > 1; }
    };

    /// One commit of a file history with the file's path in that commit (`git log --follow --name-only`).
    struct FileHistoryCommit
    {
        GitCommitLogItem commit{};
        std::string path{};
    };

    enum class TagType
    {
        Lightweight,
        Annotated
    };

    struct GitTag
    {
        std::string name{};
        std::string targetSha{};
        std::string taggerName{};
        std::string taggerEmail{};
        std::string tagDateIso{};
        std::string message{};
        TagType type{TagType::Lightweight};
    };

    struct CreateTagOptions
    {
        std::string name{};
        std::optional<std::string> targetCommit{std::nullopt};
        std::optional<std::string> message{std::nullopt};
        bool force{false};
    };
} // namespace gf::git::bo
