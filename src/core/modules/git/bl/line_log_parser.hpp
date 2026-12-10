#pragma once

#include "core/modules/git/bo/diff_models.hpp"
#include "core/modules/git/bo/history_models.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::git::bl
{
    /// Splits a `git log` output whose commit headers are framed by explicit markers (see `kFormat`) into
    /// records: the parsed header and the text that follows it up to the next header (a patch, a list of
    /// file names...). Incremental: chunks of any size are fed as they arrive, and only the record being
    /// received is buffered, never the whole output.
    class MarkedLogStream
    {
    public:
        /// `git log --format=` value producing the framed headers (same fields as the commit log).
        static constexpr std::string_view kFormat =
            "%x1f%x1fGFC%H%x00%h%x00%P%x00%an%x00%ae%x00%aI%x00%cn%x00%ce%x00%cI%x00%D%x00%s%x00%b%x1f%x1fGFE";

        using RecordCallback = std::function<void(bo::GitCommitLogItem&&, std::string_view trailer)>;

        explicit MarkedLogStream(RecordCallback onRecord);

        void feed(std::string_view chunk);
        /// Emits the last record (its trailer ends with the output).
        void finish();

    private:
        void drain(bool final);

        RecordCallback m_onRecord;
        std::string m_buffer;
        std::size_t m_scanFrom{0}; // where to resume looking for the next header
    };

    /// What a `git log -L` patch says about the tracked block in one commit.
    struct LineRangePatchStats
    {
        std::string path{};
        int startLine{0};
        int endLine{0};
        int additions{0};
        int deletions{0};
        bool blockDeleted{false};
        bool found{false}; // a hunk was found
    };

    /// Parses the output of `git log -L s,e:path --format=<MarkedLogStream::kFormat>` commit by commit,
    /// keeping only line numbers and counts: patch text is dropped as soon as a commit is complete.
    class LineLogParser
    {
    public:
        using CommitCallback = std::function<void(bo::LineHistoryCommit&&)>;

        /// `requestedPath` is used when a patch does not name the file.
        LineLogParser(std::string requestedPath, CommitCallback onCommit);
        // m_stream's callback captures `this`: a copy or a move would call into the old object
        LineLogParser(const LineLogParser&) = delete;
        LineLogParser& operator=(const LineLogParser&) = delete;
        LineLogParser(LineLogParser&&) = delete;
        LineLogParser& operator=(LineLogParser&&) = delete;

        void feed(std::string_view chunk) { m_stream.feed(chunk); }
        void finish() { m_stream.finish(); }

        /// Unified (`diff --git`, `@@ -a,b +c,d @@`) and combined (`diff --cc`, `@@@ -a,b -c,d +e,f @@@`)
        /// patches; the block is the new side of the hunks.
        [[nodiscard]] static LineRangePatchStats parsePatch(std::string_view patch);

    private:
        std::string m_requestedPath;
        CommitCallback m_onCommit;
        MarkedLogStream m_stream;
    };

    /// Parses `git log --follow --name-only --format=<MarkedLogStream::kFormat> -- path` (newest first).
    /// A commit printed without a file name (merges, with --follow) takes the path of the commit above it.
    [[nodiscard]] std::vector<bo::FileHistoryCommit> parseFileHistoryWithPaths(std::string_view output,
                                                                             const std::string& requestedPath);

    /// Moves a line number of the index version of a file to the HEAD version, given the staged diff of the
    /// file (`git diff --cached`, HEAD → index). nullopt: the line was added in the index (no HEAD line).
    [[nodiscard]] std::optional<int> mapIndexLineToHead(const bo::FileDiff& stagedDiff, int indexLine);

    /// Same for a block: the HEAD lines of its index lines that exist in HEAD, as [first, last];
    /// nullopt when none does.
    [[nodiscard]] std::optional<std::pair<int, int>> mapIndexRangeToHead(const bo::FileDiff& stagedDiff,
                                                                         int startLine,
                                                                         int endLine);
} // namespace gf::git::bl
