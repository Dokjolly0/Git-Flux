#include "core/modules/git/bl/conflict_marker_parser.hpp"
#include "core/shared/string_utils.hpp"

#include <vector>

namespace gf::git::bl
{
    namespace
    {
        enum class ParseState
        {
            Normal,
            InOurs,
            InBase,
            InTheirs
        };

        /// A git conflict marker: exactly seven `ch` followed by the end of the line or a space
        /// ("<<<<<<< HEAD"); "==========" or "<<<<<<<<" are ordinary content.
        [[nodiscard]] bool isMarker(const std::string_view line, const char ch, const bool allowLabel = true)
        {
            if (line.size() < 7) return false;
            for (std::size_t i = 0; i < 7; ++i)
            {
                if (line[i] != ch) return false;
            }
            if (line.size() == 7) return true;
            return allowLabel && line[7] == ' ';
        }

        struct BufferedLine
        {
            ParseState state;
            std::string_view text;
            bool isMarker;
        };

        /// Calls onHunkStart(startLine) then onContentLine(state, line, false) for the lines of every
        /// complete conflict, and onContentLine(Normal, line, closed) for everything else. A conflict
        /// is buffered until its ">>>>>>>": one still open at the end of the content is not a conflict,
        /// its lines (markers included) are passed on as plain content, so parsing and reconstruction
        /// agree and nothing after it is lost.
        template <typename OnMarkerLine, typename OnContentLine>
        std::expected<void, std::string> scanConflictLines(const std::string_view content,
                                                           OnMarkerLine&& onHunkStart,
                                                           OnContentLine&& onContentLine)
        {
            auto state = ParseState::Normal;
            std::size_t currentLineNum = 1;
            std::size_t hunkStartLine = 0;
            std::vector<BufferedLine> buffered;
            std::size_t startPos = 0;

            while (startPos < content.size())
            {
                const auto endPos = content.find('\n', startPos);
                const std::string_view fullLine = endPos == std::string_view::npos
                                                      ? content.substr(startPos)
                                                      : content.substr(startPos, endPos - startPos + 1);
                const std::string_view trimmedLine = core::trimTrailingNewlines(fullLine);

                if (state == ParseState::Normal && isMarker(trimmedLine, '<'))
                {
                    state = ParseState::InOurs;
                    hunkStartLine = currentLineNum;
                    buffered.clear();
                    buffered.push_back({state, fullLine, true});
                }
                else if (state == ParseState::InOurs && isMarker(trimmedLine, '|'))
                {
                    state = ParseState::InBase;
                    buffered.push_back({state, fullLine, true});
                }
                else if ((state == ParseState::InOurs || state == ParseState::InBase) &&
                         isMarker(trimmedLine, '=', false))
                {
                    state = ParseState::InTheirs;
                    buffered.push_back({state, fullLine, true});
                }
                else if (state == ParseState::InTheirs && isMarker(trimmedLine, '>'))
                {
                    if (auto res = onHunkStart(hunkStartLine); !res)
                    {
                        return res;
                    }
                    for (const auto& b : buffered)
                    {
                        if (!b.isMarker) onContentLine(b.state, b.text, false);
                    }
                    buffered.clear();
                    state = ParseState::Normal;
                    onContentLine(state, fullLine, true);
                }
                else if (state != ParseState::Normal)
                {
                    buffered.push_back({state, fullLine, false});
                }
                else
                {
                    onContentLine(state, fullLine, false);
                }

                if (endPos == std::string_view::npos)
                {
                    break;
                }
                startPos = endPos + 1;
                ++currentLineNum;
            }

            // Unterminated conflict: plain content
            for (const auto& b : buffered)
            {
                onContentLine(ParseState::Normal, b.text, false);
            }
            return {};
        }
    } // namespace

    std::vector<bo::ConflictHunk>
    ConflictMarkerParser::parseHunks(const std::string_view content)
    {
        std::vector<bo::ConflictHunk> hunks;
        if (content.empty())
        {
            return hunks;
        }

        bo::ConflictHunk currentHunk;
        (void)scanConflictLines(
            content,
            [&](const std::size_t lineNum) -> std::expected<void, std::string>
            {
                currentHunk = bo::ConflictHunk{};
                currentHunk.hunkIndex = hunks.size();
                currentHunk.startLine = lineNum;
                return {};
            },
            [&](const ParseState state, const std::string_view fullLine, const bool closedHunk)
            {
                if (closedHunk)
                {
                    hunks.push_back(std::move(currentHunk));
                    currentHunk = bo::ConflictHunk{};
                    return;
                }
                switch (state)
                {
                case ParseState::InOurs:
                    currentHunk.oursContent.append(fullLine);
                    break;
                case ParseState::InBase:
                    currentHunk.baseContent.append(fullLine);
                    break;
                case ParseState::InTheirs:
                    currentHunk.theirsContent.append(fullLine);
                    break;
                case ParseState::Normal:
                    break;
                }
            });

        return hunks;
    }

    std::expected<std::string, std::string>
    ConflictMarkerParser::reconstruct(const std::string_view originalContent,
                                      const std::vector<bo::ConflictHunk>& hunks)
    {
        std::string result;
        result.reserve(originalContent.size());
        std::size_t currentHunkIndex = 0;

        auto res = scanConflictLines(
            originalContent,
            [&](std::size_t) -> std::expected<void, std::string>
            {
                if (currentHunkIndex >= hunks.size())
                {
                    return std::unexpected("Unexpected conflict block found without an associated hunk");
                }
                const auto& hunk = hunks[currentHunkIndex];
                if (!hunk.isResolved)
                {
                    return std::unexpected(
                        "Conflict #" + std::to_string(currentHunkIndex) + " has not been resolved yet");
                }
                result.append(hunk.resolvedContent());
                ++currentHunkIndex;
                return {};
            },
            [&](const ParseState state, const std::string_view fullLine, const bool closedHunk)
            {
                if (!closedHunk && state == ParseState::Normal)
                {
                    result.append(fullLine);
                }
            });

        if (!res)
        {
            return std::unexpected(res.error());
        }
        return result;
    }
} // namespace gf::git::bl
