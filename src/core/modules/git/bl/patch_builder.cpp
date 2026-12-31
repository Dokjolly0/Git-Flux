#include "core/modules/git/bl/patch_builder.hpp"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace gf::git::bl
{
    namespace
    {
        struct RawLine
        {
            std::string_view text; // exact bytes before '\n' (preserves trailing '\r' on CRLF)
        };

        [[nodiscard]] std::string_view stripCr(std::string_view line) noexcept
        {
            while (!line.empty() && line.back() == '\r')
            {
                line.remove_suffix(1);
            }
            return line;
        }

        [[nodiscard]] bool parsePositiveInt(std::string_view sv, int& out) noexcept
        {
            if (sv.empty()) return false;
            int value = 0;
            const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), value);
            if (ec != std::errc{} || ptr != sv.data() + sv.size() || value < 0) return false;
            out = value;
            return true;
        }

        struct HunkRange
        {
            int oldStart = 0;
            int oldCount = 0;
            int newStart = 0;
            int newCount = 0;
        };

        [[nodiscard]] bool parseHunkRange(const std::string_view rawLine, HunkRange& out) noexcept
        {
            const std::string_view line = stripCr(rawLine);
            if (!line.starts_with("@@ -")) return false;
            const auto endMarker = line.find(" @@", 4);
            if (endMarker == std::string_view::npos) return false;

            const std::string_view rangeSpec = line.substr(4, endMarker - 4);
            const auto plusPos = rangeSpec.find(" +");
            if (plusPos == std::string_view::npos) return false;

            const auto parseSide = [](const std::string_view side, int& start, int& count) -> bool
            {
                const auto comma = side.find(',');
                if (comma == std::string_view::npos)
                {
                    if (!parsePositiveInt(side, start)) return false;
                    count = 1;
                    return true;
                }
                return parsePositiveInt(side.substr(0, comma), start) &&
                       parsePositiveInt(side.substr(comma + 1), count);
            };

            return parseSide(rangeSpec.substr(0, plusPos), out.oldStart, out.oldCount) &&
                   parseSide(rangeSpec.substr(plusPos + 2), out.newStart, out.newCount);
        }

        [[nodiscard]] std::string swapFileHeaderSide(const std::string_view sourceHeader,
                                                     const std::string_view srcMarker,
                                                     const std::string_view dstMarker,
                                                     const char srcDirChar,
                                                     const char dstDirChar)
        {
            const std::string_view clean = stripCr(sourceHeader);
            if (!clean.starts_with(srcMarker)) return {};
            const std::string_view rest = clean.substr(srcMarker.size());
            std::string out(dstMarker);
            if (rest.size() >= 2 && rest[0] == srcDirChar && rest[1] == '/')
            {
                out.push_back(dstDirChar);
                out.append(rest.substr(1));
            }
            else if (rest.size() >= 3 && rest[0] == '"' && rest[1] == srcDirChar && rest[2] == '/')
            {
                out.push_back('"');
                out.push_back(dstDirChar);
                out.append(rest.substr(2));
            }
            else
            {
                out.append(rest);
            }
            return out;
        }

        struct EmittedHunk
        {
            int oldStart = 0;
            int oldCount = 0;
            int newStart = 0;
            int newCount = 0;
            std::string body;
        };

        struct HunkEntry
        {
            std::string_view raw;
            int lineNumber = 0; // old line number for '-', new line number for '+'
            bool selected = false;
            std::string_view noNewlineMarker{}; // optional "\ No newline..." attached to this line
        };

        void emitChangeBlock(const std::vector<HunkEntry>& deletions,
                             const std::vector<HunkEntry>& additions,
                             const bool reverse,
                             std::string& body,
                             int& outOld,
                             int& outNew,
                             int& hunkSelected)
        {
            const auto emitDeletion = [&](const HunkEntry& d)
            {
                if (d.selected)
                {
                    body.append(d.raw);
                    body.push_back('\n');
                    ++outOld;
                    ++hunkSelected;
                    if (!d.noNewlineMarker.empty())
                    {
                        body.append(d.noNewlineMarker);
                        body.push_back('\n');
                    }
                }
                else if (!reverse)
                {
                    // Forward apply (stage): unselected '-' stays in index as context.
                    body.push_back(' ');
                    body.append(d.raw.substr(1));
                    body.push_back('\n');
                    ++outOld;
                    ++outNew;
                    if (!d.noNewlineMarker.empty())
                    {
                        body.append(d.noNewlineMarker);
                        body.push_back('\n');
                    }
                }
            };

            const auto emitAddition = [&](const HunkEntry& a)
            {
                if (a.selected)
                {
                    body.append(a.raw);
                    body.push_back('\n');
                    ++outNew;
                    ++hunkSelected;
                    if (!a.noNewlineMarker.empty())
                    {
                        body.append(a.noNewlineMarker);
                        body.push_back('\n');
                    }
                }
                else if (reverse)
                {
                    // Reverse apply (unstage/discard): unselected '+' stays in target as context.
                    body.push_back(' ');
                    body.append(a.raw.substr(1));
                    body.push_back('\n');
                    ++outOld;
                    ++outNew;
                    if (!a.noNewlineMarker.empty())
                    {
                        body.append(a.noNewlineMarker);
                        body.push_back('\n');
                    }
                }
            };

            const bool anyDelSelected = std::ranges::any_of(deletions, [](const HunkEntry& e) { return e.selected; });
            const bool anyDelUnselected = std::ranges::any_of(deletions, [](const HunkEntry& e) { return !e.selected; });
            const bool anyAddSelected = std::ranges::any_of(additions, [](const HunkEntry& e) { return e.selected; });
            const bool anyAddUnselected = std::ranges::any_of(additions, [](const HunkEntry& e) { return !e.selected; });

            // When a contiguous (-...+...) replacement block is split partially (some lines kept as context
            // and some changed), interleave paired positions so each replacement stays at its own line
            // rather than sliding past unselected neighbor lines.
            const bool partialSplit = (!reverse && anyDelSelected && anyDelUnselected && anyAddSelected) ||
                                      (reverse && anyAddSelected && anyAddUnselected && anyDelSelected);
            if (partialSplit)
            {
                const std::size_t count = std::max(deletions.size(), additions.size());
                for (std::size_t k = 0; k < count; ++k)
                {
                    if (k < deletions.size()) emitDeletion(deletions[k]);
                    if (k < additions.size()) emitAddition(additions[k]);
                }
                return;
            }

            for (const auto& d : deletions) emitDeletion(d);
            for (const auto& a : additions) emitAddition(a);
        }

        [[nodiscard]] std::vector<RawLine> splitRawLines(const std::string_view input)
        {
            std::vector<RawLine> lines;
            std::size_t pos = 0;
            while (pos < input.size())
            {
                const auto nl = input.find('\n', pos);
                if (nl == std::string_view::npos)
                {
                    lines.push_back(RawLine{input.substr(pos)});
                    break;
                }
                lines.push_back(RawLine{input.substr(pos, nl - pos)});
                pos = nl + 1;
            }
            return lines;
        }
    } // namespace

    std::expected<PatchBuildResult, std::string>
    buildPartialPatch(const std::string_view rawUnifiedDiff, const bo::PartialPatchSelection& selection)
    {
        if (rawUnifiedDiff.empty())
        {
            return std::unexpected("No diff content available for this file");
        }
        if (!selection.hasSelectedLines())
        {
            return std::unexpected("No changed lines selected");
        }

        const std::unordered_set<int> selectedOld(selection.oldLineNumbers.begin(), selection.oldLineNumbers.end());
        const std::unordered_set<int> selectedNew(selection.newLineNumbers.begin(), selection.newLineNumbers.end());
        const bool reverse = (selection.action == bo::PartialStagingAction::Unstage ||
                              selection.action == bo::PartialStagingAction::Discard);

        const auto lines = splitRawLines(rawUnifiedDiff);
        std::vector<std::string_view> headerLines;
        bool isNewFileHeader = false;
        bool isDeletedFileHeader = false;
        std::string_view oldHeaderLine;
        std::string_view newHeaderLine;

        std::size_t idx = 0;
        while (idx < lines.size())
        {
            const std::string_view clean = stripCr(lines[idx].text);
            if (clean.starts_with("@@ -"))
            {
                break;
            }
            if (clean.starts_with("Binary files ") || clean == "GIT binary patch")
            {
                return std::unexpected("Partial staging is not supported for binary files");
            }
            if (clean.starts_with("new file mode ")) isNewFileHeader = true;
            if (clean.starts_with("deleted file mode ")) isDeletedFileHeader = true;
            if (clean.starts_with("--- "))
            {
                oldHeaderLine = lines[idx].text;
                if (clean == "--- /dev/null") isNewFileHeader = true;
            }
            else if (clean.starts_with("+++ "))
            {
                newHeaderLine = lines[idx].text;
                if (clean == "+++ /dev/null") isDeletedFileHeader = true;
            }
            headerLines.push_back(lines[idx].text);
            ++idx;
        }

        if (idx >= lines.size() || oldHeaderLine.empty() || newHeaderLine.empty())
        {
            return std::unexpected("The diff has no patchable hunks");
        }

        std::vector<EmittedHunk> emittedHunks;
        int totalChangedInDiff = 0;
        int totalSelectedLines = 0;
        int anyOutOld = 0;
        int anyOutNew = 0;
        int cumulativeForwardDelta = 0;
        int cumulativeReverseDelta = 0;

        while (idx < lines.size())
        {
            HunkRange hunk{};
            if (!parseHunkRange(lines[idx].text, hunk))
            {
                ++idx;
                continue;
            }
            ++idx;

            int curOld = hunk.oldStart;
            int curNew = hunk.newStart;
            int outOld = 0;
            int outNew = 0;
            int hunkSelected = 0;
            std::string body;

            std::vector<HunkEntry> blockDeletions;
            std::vector<HunkEntry> blockAdditions;
            enum class LastKind { None, Context, Deletion, Addition };
            LastKind lastKind = LastKind::None;

            const auto flushBlock = [&]()
            {
                if (blockDeletions.empty() && blockAdditions.empty()) return;
                emitChangeBlock(blockDeletions, blockAdditions, reverse, body, outOld, outNew, hunkSelected);
                blockDeletions.clear();
                blockAdditions.clear();
            };

            while (idx < lines.size())
            {
                const std::string_view raw = lines[idx].text;
                const std::string_view clean = stripCr(raw);
                if (clean.starts_with("@@ -") || clean.starts_with("diff --git "))
                {
                    break;
                }

                if (raw.empty())
                {
                    flushBlock();
                    body.append(" \n");
                    ++outOld;
                    ++outNew;
                    ++curOld;
                    ++curNew;
                    lastKind = LastKind::Context;
                    ++idx;
                    continue;
                }

                const char prefix = raw[0];
                if (prefix == ' ')
                {
                    flushBlock();
                    body.append(raw);
                    body.push_back('\n');
                    ++outOld;
                    ++outNew;
                    ++curOld;
                    ++curNew;
                    lastKind = LastKind::Context;
                }
                else if (prefix == '-')
                {
                    if (!blockAdditions.empty())
                    {
                        flushBlock();
                    }
                    ++totalChangedInDiff;
                    blockDeletions.push_back(HunkEntry{
                        .raw = raw,
                        .lineNumber = curOld,
                        .selected = selectedOld.contains(curOld)
                    });
                    ++curOld;
                    lastKind = LastKind::Deletion;
                }
                else if (prefix == '+')
                {
                    ++totalChangedInDiff;
                    blockAdditions.push_back(HunkEntry{
                        .raw = raw,
                        .lineNumber = curNew,
                        .selected = selectedNew.contains(curNew)
                    });
                    ++curNew;
                    lastKind = LastKind::Addition;
                }
                else if (prefix == '\\')
                {
                    if (lastKind == LastKind::Deletion && !blockDeletions.empty())
                    {
                        blockDeletions.back().noNewlineMarker = raw;
                    }
                    else if (lastKind == LastKind::Addition && !blockAdditions.empty())
                    {
                        blockAdditions.back().noNewlineMarker = raw;
                    }
                    else if (lastKind == LastKind::Context)
                    {
                        body.append(raw);
                        body.push_back('\n');
                    }
                }
                ++idx;
            }
            flushBlock();

            if (hunkSelected > 0)
            {
                EmittedHunk eh;
                eh.oldCount = outOld;
                eh.newCount = outNew;
                eh.body = std::move(body);

                if (!reverse)
                {
                    eh.oldStart = hunk.oldStart;
                    if (outOld == 0)
                    {
                        eh.newStart = (outNew == 0)
                                          ? 0
                                          : (hunk.oldStart == 0 ? 1 : hunk.oldStart + 1 + cumulativeForwardDelta);
                    }
                    else
                    {
                        eh.newStart = (outNew == 0)
                                          ? std::max(0, hunk.oldStart - 1 + cumulativeForwardDelta)
                                          : (hunk.oldStart + cumulativeForwardDelta);
                    }
                    cumulativeForwardDelta += (outNew - outOld);
                }
                else
                {
                    eh.newStart = hunk.newStart;
                    if (outNew == 0)
                    {
                        eh.oldStart = (outOld == 0)
                                          ? 0
                                          : (hunk.newStart == 0 ? 1 : hunk.newStart + 1 + cumulativeReverseDelta);
                    }
                    else
                    {
                        eh.oldStart = (outOld == 0)
                                          ? std::max(0, hunk.newStart - 1 + cumulativeReverseDelta)
                                          : (hunk.newStart + cumulativeReverseDelta);
                    }
                    cumulativeReverseDelta += (outOld - outNew);
                }

                anyOutOld += outOld;
                anyOutNew += outNew;
                totalSelectedLines += hunkSelected;
                emittedHunks.push_back(std::move(eh));
            }
        }

        if (totalSelectedLines == 0 || emittedHunks.empty())
        {
            return std::unexpected("None of the selected lines exist in the current diff");
        }

        const bool convertNewToModify = isNewFileHeader && reverse && anyOutOld > 0;
        const bool convertDeletedToModify = isDeletedFileHeader && !reverse && anyOutNew > 0;

        std::string patch;
        patch.reserve(rawUnifiedDiff.size() + 64);

        if (convertNewToModify)
        {
            const std::string synthOld = swapFileHeaderSide(newHeaderLine, "+++ ", "--- ", 'b', 'a');
            if (synthOld.empty())
            {
                return std::unexpected("Unable to construct file header for partial patch");
            }
            patch.append(synthOld);
            patch.push_back('\n');
            patch.append(stripCr(newHeaderLine));
            patch.push_back('\n');
        }
        else if (convertDeletedToModify)
        {
            const std::string synthNew = swapFileHeaderSide(oldHeaderLine, "--- ", "+++ ", 'a', 'b');
            if (synthNew.empty())
            {
                return std::unexpected("Unable to construct file header for partial patch");
            }
            patch.append(stripCr(oldHeaderLine));
            patch.push_back('\n');
            patch.append(synthNew);
            patch.push_back('\n');
        }
        else
        {
            for (const auto hLine : headerLines)
            {
                const std::string_view clean = stripCr(hLine);
                if (clean.starts_with("index "))
                {
                    continue;
                }
                patch.append(clean);
                patch.push_back('\n');
            }
        }

        for (const auto& eh : emittedHunks)
        {
            patch.append("@@ -");
            patch.append(std::to_string(eh.oldStart));
            patch.push_back(',');
            patch.append(std::to_string(eh.oldCount));
            patch.append(" +");
            patch.append(std::to_string(eh.newStart));
            patch.push_back(',');
            patch.append(std::to_string(eh.newCount));
            patch.append(" @@\n");
            patch.append(eh.body);
        }

        return PatchBuildResult{
            .patch = std::move(patch),
            .appliesToWholeFile = (totalChangedInDiff > 0 && totalSelectedLines == totalChangedInDiff),
            .selectedLinesCount = totalSelectedLines
        };
    }
} // namespace gf::git::bl
