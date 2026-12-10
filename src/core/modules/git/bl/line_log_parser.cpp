#include "core/modules/git/bl/line_log_parser.hpp"

#include "core/modules/git/bl/commit_log_parser.hpp"
#include "core/modules/git/bl/git_path_quoting.hpp"
#include "core/modules/git/bl/unified_diff_parser.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <charconv>
#include <climits>
#include <utility>

namespace gf::git::bl
{
    namespace
    {
        constexpr std::string_view kHeaderStart = "\x1f\x1fGFC";
        constexpr std::string_view kHeaderEnd = "\x1f\x1fGFE";

        /// Calls `fn` for each line of `text` (without the line break).
        template <typename Fn>
        void forEachLine(const std::string_view text, Fn&& fn)
        {
            std::size_t pos = 0;
            while (pos < text.size())
            {
                const auto end = text.find('\n', pos);
                const auto raw = end == std::string_view::npos ? text.substr(pos) : text.substr(pos, end - pos);
                pos = end == std::string_view::npos ? text.size() : end + 1;
                if (!fn(core::trimTrailingNewlines(raw))) return;
            }
        }

        [[nodiscard]] std::string unquotePath(const std::string_view path)
        {
            return unquoteGitPath(path);
        }

        /// "start[,count]" → {start, count}; count defaults to 1.
        [[nodiscard]] std::optional<std::pair<int, int>> parseRangeToken(const std::string_view token)
        {
            int start = 0;
            const auto* const begin = token.data();
            const auto* const end = token.data() + token.size();
            auto [p, ec] = std::from_chars(begin, end, start);
            if (ec != std::errc{}) return std::nullopt;
            int count = 1;
            if (p < end && *p == ',')
            {
                auto [p2, ec2] = std::from_chars(p + 1, end, count);
                if (ec2 != std::errc{}) return std::nullopt;
            }
            return std::pair{start, count};
        }

        /// Adds a hunk's new side ([start, start + count)) to the block bounds.
        void addNewSide(LineRangePatchStats& stats, const int start, const int count, bool& anyLines)
        {
            if (count <= 0)
            {
                if (!stats.found)
                {
                    stats.startLine = start;
                    stats.endLine = start;
                }
                stats.found = true;
                return;
            }
            const int last = start + count - 1;
            if (!anyLines)
            {
                stats.startLine = start;
                stats.endLine = last;
                anyLines = true;
            }
            else
            {
                stats.startLine = std::min(stats.startLine, start);
                stats.endLine = std::max(stats.endLine, last);
            }
            stats.found = true;
        }

        /// `diff --cc`: one prefix column per parent; the new side is the last "+start,count" of the header.
        [[nodiscard]] LineRangePatchStats parseCombinedPatch(const std::string_view patch)
        {
            LineRangePatchStats stats;
            bool anyLines = false;
            std::size_t prefixColumns = 0;
            forEachLine(patch, [&](const std::string_view line)
            {
                if (line.starts_with("diff --cc "))
                {
                    stats.path = unquotePath(line.substr(10));
                    prefixColumns = 0;
                    return true;
                }
                // Before the first hunk only: inside one, "+++ x" is an added line starting with "++"
                if (prefixColumns == 0 && line.starts_with("+++ "))
                {
                    auto p = unquotePath(line.substr(4));
                    if (p != "/dev/null")
                    {
                        if (p.starts_with("b/")) p.erase(0, 2);
                        stats.path = std::move(p);
                    }
                    return true;
                }
                if (line.starts_with("@@@"))
                {
                    const auto ats = line.find_first_not_of('@');
                    if (ats == std::string_view::npos) return true;
                    prefixColumns = ats - 1;
                    const auto close = line.find(std::string_view(line.data(), ats), ats);
                    const auto ranges = line.substr(ats, close == std::string_view::npos ? std::string_view::npos : close - ats);
                    std::optional<std::pair<int, int>> newSide;
                    std::size_t pos = 0;
                    while (pos < ranges.size())
                    {
                        const auto sp = ranges.find(' ', pos);
                        const auto token = ranges.substr(pos, sp == std::string_view::npos ? std::string_view::npos : sp - pos);
                        pos = sp == std::string_view::npos ? ranges.size() : sp + 1;
                        if (token.starts_with('+')) newSide = parseRangeToken(token.substr(1));
                    }
                    if (newSide) addNewSide(stats, newSide->first, newSide->second, anyLines);
                    return true;
                }
                if (prefixColumns == 0 || line.size() < prefixColumns || line.starts_with('\\')) return true;
                const auto prefix = line.substr(0, prefixColumns);
                if (prefix.find('+') != std::string_view::npos) ++stats.additions;
                else if (prefix.find('-') != std::string_view::npos) ++stats.deletions;
                return true;
            });
            stats.blockDeleted = stats.found && !anyLines;
            return stats;
        }
    } // namespace

    // ---- MarkedLogStream -------------------------------------------------------------------------------

    MarkedLogStream::MarkedLogStream(RecordCallback onRecord)
        : m_onRecord(std::move(onRecord))
    {
    }

    void MarkedLogStream::feed(const std::string_view chunk)
    {
        if (chunk.empty()) return;
        m_buffer.append(chunk);
        drain(false);
    }

    void MarkedLogStream::finish()
    {
        drain(true);
        m_buffer.clear();
        m_buffer.shrink_to_fit();
        m_scanFrom = 0;
    }

    void MarkedLogStream::drain(const bool final)
    {
        std::size_t consumed = 0;
        while (true)
        {
            const auto start = m_buffer.find(kHeaderStart, consumed);
            if (start == std::string::npos)
            {
                // Nothing framed yet: keep only a possible partial marker at the end.
                if (m_buffer.size() > kHeaderStart.size()) consumed = m_buffer.size() - kHeaderStart.size();
                if (final) consumed = m_buffer.size();
                break;
            }
            const auto headerBegin = start + kHeaderStart.size();
            const auto headerEnd = m_buffer.find(kHeaderEnd, headerBegin);
            if (headerEnd == std::string::npos)
            {
                consumed = start;
                if (final) consumed = m_buffer.size(); // truncated header: dropped
                break;
            }
            const auto trailerBegin = headerEnd + kHeaderEnd.size();
            const auto next = m_buffer.find(kHeaderStart, std::max(trailerBegin, m_scanFrom));
            if (next == std::string::npos && !final)
            {
                consumed = start;
                // Resume the search where it stopped (minus a partial marker), not from the trailer start.
                m_scanFrom = m_buffer.size() > kHeaderStart.size() ? m_buffer.size() - kHeaderStart.size() : 0;
                break;
            }
            const auto trailerEnd = next == std::string::npos ? m_buffer.size() : next;
            const std::string_view view(m_buffer);
            auto items = CommitLogParser::parse(view.substr(headerBegin, headerEnd - headerBegin));
            if (!items.empty())
            {
                m_onRecord(std::move(items.front()), view.substr(trailerBegin, trailerEnd - trailerBegin));
            }
            consumed = trailerEnd;
            m_scanFrom = 0;
            if (next == std::string::npos) break;
        }
        if (consumed > 0)
        {
            m_buffer.erase(0, consumed);
            m_scanFrom = m_scanFrom > consumed ? m_scanFrom - consumed : 0;
        }
    }

    // ---- LineLogParser ---------------------------------------------------------------------------------

    LineLogParser::LineLogParser(std::string requestedPath, CommitCallback onCommit)
        : m_requestedPath(std::move(requestedPath))
        , m_onCommit(std::move(onCommit))
        , m_stream([this](bo::GitCommitLogItem&& item, const std::string_view patch)
        {
            const auto stats = parsePatch(patch);
            bo::LineHistoryCommit commit{
                .commit = std::move(item),
                .path = stats.path.empty() ? m_requestedPath : stats.path,
                .startLine = stats.startLine,
                .endLine = stats.endLine,
                .additions = stats.additions,
                .deletions = stats.deletions,
                .blockDeleted = stats.blockDeleted
            };
            m_onCommit(std::move(commit));
        })
    {
    }

    LineRangePatchStats LineLogParser::parsePatch(const std::string_view patch)
    {
        bool combined = false;
        forEachLine(patch, [&](const std::string_view line)
        {
            if (line.starts_with("diff --cc ") || line.starts_with("@@@"))
            {
                combined = true;
                return false;
            }
            return !line.starts_with("diff --git ");
        });
        if (combined) return parseCombinedPatch(patch);

        LineRangePatchStats stats;
        const auto diff = UnifiedDiffParser::parseSingle(patch);
        if (!diff) return stats;
        stats.path = diff->isDeletedFile && !diff->oldPath.empty() ? diff->oldPath : diff->displayPath();
        stats.additions = diff->additionsCount;
        stats.deletions = diff->deletionsCount;
        bool anyLines = false;
        for (const auto& hunk : diff->hunks)
        {
            addNewSide(stats, hunk.newStartLine, hunk.newCount, anyLines);
        }
        stats.blockDeleted = stats.found && !anyLines;
        return stats;
    }

    // ---- File history with paths -----------------------------------------------------------------------

    std::vector<bo::FileHistoryCommit> parseFileHistoryWithPaths(const std::string_view output,
                                                                 const std::string& requestedPath)
    {
        std::vector<bo::FileHistoryCommit> commits;
        std::string lastPath = requestedPath;
        MarkedLogStream stream([&](bo::GitCommitLogItem&& item, const std::string_view names)
        {
            std::string path;
            forEachLine(names, [&](const std::string_view line)
            {
                if (const auto name = core::trim(line); !name.empty()) path = unquotePath(name);
                return true;
            });
            if (path.empty()) path = lastPath;
            lastPath = path;
            commits.push_back({.commit = std::move(item), .path = std::move(path)});
        });
        stream.feed(output);
        stream.finish();
        return commits;
    }

    // ---- Index → HEAD line numbers ---------------------------------------------------------------------

    std::optional<int> mapIndexLineToHead(const bo::FileDiff& stagedDiff, const int indexLine)
    {
        int delta = 0;
        for (const auto& hunk : stagedDiff.hunks)
        {
            for (const auto& line : hunk.lines)
            {
                if (line.newLineNumber && *line.newLineNumber == indexLine)
                {
                    if (line.kind == bo::DiffLineKind::Context && line.oldLineNumber) return *line.oldLineNumber;
                    return std::nullopt;
                }
            }
            // A hunk entirely above the line shifts it by what it removed minus what it added
            const bool above = hunk.newCount == 0 ? hunk.newStartLine < indexLine
                                                  : hunk.newStartLine + hunk.newCount - 1 < indexLine;
            if (!above) break;
            delta += hunk.oldCount - hunk.newCount;
        }
        return indexLine + delta;
    }

    std::optional<std::pair<int, int>> mapIndexRangeToHead(const bo::FileDiff& stagedDiff,
                                                           const int startLine,
                                                           const int endLine)
    {
        int first = INT_MAX;
        int last = INT_MIN;
        for (int line = startLine; line <= endLine; ++line)
        {
            if (const auto head = mapIndexLineToHead(stagedDiff, line))
            {
                first = std::min(first, *head);
                last = std::max(last, *head);
            }
        }
        if (first == INT_MAX) return std::nullopt;
        return std::pair{first, last};
    }
} // namespace gf::git::bl
