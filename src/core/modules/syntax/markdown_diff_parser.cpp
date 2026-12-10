#include "core/modules/syntax/markdown_parser.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gf::core::syntax
{
    namespace
    {
        [[nodiscard]] MarkdownBlock makeDeletedSnippetBlock(std::vector<std::string> deletedLines,
                                                            const int lineNumber) noexcept
        {
            MarkdownBlock delSnippet;
            delSnippet.kind = MarkdownBlockKind::DeletedSnippet;
            delSnippet.changeStatus = MarkdownChangeStatus::Deleted;
            delSnippet.deletedLineCount = static_cast<int>(deletedLines.size());
            delSnippet.deletedLines = std::move(deletedLines);
            delSnippet.startLine = lineNumber;
            delSnippet.endLine = lineNumber;
            return delSnippet;
        }

        void collectDiffChanges(const git::bo::FileDiff& diff,
                                std::set<int>& addedLines,
                                std::map<int, std::vector<std::string>>& deletionsBeforeNewLine,
                                std::vector<std::string>& trailingDeletions) noexcept
        {
            for (const auto& hunk : diff.hunks)
            {
                std::vector<std::string> pendingDels;
                // New-file line that follows what the hunk has covered so far. A hunk with no new lines
                // ("@@ -5,2 +4,0 @@", e.g. -U0) removes text after new line `newStart`.
                int nextNewLine = hunk.newCount == 0 ? hunk.newStartLine + 1 : hunk.newStartLine;
                for (const auto& line : hunk.lines)
                {
                    if (line.newLineNumber.has_value()) nextNewLine = *line.newLineNumber + 1;
                    if (line.kind == git::bo::DiffLineKind::Deletion)
                    {
                        pendingDels.push_back(line.content);
                    }
                    else if (line.kind == git::bo::DiffLineKind::Addition)
                    {
                        if (line.newLineNumber.has_value())
                        {
                            addedLines.insert(*line.newLineNumber);
                            if (!pendingDels.empty())
                            {
                                auto& vec = deletionsBeforeNewLine[*line.newLineNumber];
                                vec.insert(vec.end(), pendingDels.begin(), pendingDels.end());
                                pendingDels.clear();
                            }
                        }
                    }
                    else if (line.kind == git::bo::DiffLineKind::Context &&
                             !pendingDels.empty() && line.newLineNumber.has_value())
                    {
                        auto& vec = deletionsBeforeNewLine[*line.newLineNumber];
                        vec.insert(vec.end(), pendingDels.begin(), pendingDels.end());
                        pendingDels.clear();
                    }
                }
                if (!pendingDels.empty())
                {
                    // Removed lines that end a hunk sit before the next new line, where they were; only a
                    // removal past the last line of the file ends up at the end of the document
                    auto& vec = deletionsBeforeNewLine[nextNewLine];
                    vec.insert(vec.end(), pendingDels.begin(), pendingDels.end());
                }
                (void)trailingDeletions;
            }
        }
    } // namespace

    MarkdownDocument MarkdownParser::parseWithDiff(const std::string_view markdownText,
                                                   const git::bo::FileDiff* diff) noexcept
    {
        MarkdownDocument doc = parse(markdownText);
        if (diff == nullptr || diff->hunks.empty())
        {
            return doc;
        }

        if (diff->isDeletedFile)
        {
            for (auto& b : doc.blocks)
            {
                b.changeStatus = MarkdownChangeStatus::Deleted;
                b.deletedLineCount = std::max(1, b.endLine - b.startLine + 1);
            }
            return doc;
        }

        std::set<int> addedLines;
        std::map<int, std::vector<std::string>> deletionsBeforeNewLine;
        std::vector<std::string> trailingDeletions;
        collectDiffChanges(*diff, addedLines, deletionsBeforeNewLine, trailingDeletions);

        std::vector<MarkdownBlock> finalBlocks;
        finalBlocks.reserve(doc.blocks.size() + 4);
        std::unordered_map<int, int> oldToNewBlockIndex;
        auto delIt = deletionsBeforeNewLine.begin();

        for (std::size_t bIdx = 0; bIdx < doc.blocks.size(); ++bIdx)
        {
            MarkdownBlock block = doc.blocks[bIdx];

            std::vector<std::string> pureBeforeDels;
            while (delIt != deletionsBeforeNewLine.end() && delIt->first < block.startLine)
            {
                pureBeforeDels.insert(pureBeforeDels.end(), delIt->second.begin(), delIt->second.end());
                ++delIt;
            }
            if (!pureBeforeDels.empty())
            {
                finalBlocks.push_back(makeDeletedSnippetBlock(std::move(pureBeforeDels), block.startLine));
            }

            int addedInBlock = 0;
            for (int lineNum = block.startLine; lineNum <= block.endLine; ++lineNum)
            {
                if (addedLines.contains(lineNum)) ++addedInBlock;
            }

            std::vector<std::string> blockDels;
            while (delIt != deletionsBeforeNewLine.end() && delIt->first <= block.endLine)
            {
                blockDels.insert(blockDels.end(), delIt->second.begin(), delIt->second.end());
                ++delIt;
            }

            if (addedInBlock > 0 && !blockDels.empty())
            {
                block.changeStatus = MarkdownChangeStatus::Modified;
                block.addedLineCount = addedInBlock;
                block.deletedLineCount = static_cast<int>(blockDels.size());
                block.deletedLines = std::move(blockDels);
            }
            else if (addedInBlock > 0)
            {
                block.changeStatus = MarkdownChangeStatus::Added;
                block.addedLineCount = addedInBlock;
            }
            else if (!blockDels.empty())
            {
                finalBlocks.push_back(makeDeletedSnippetBlock(std::move(blockDels), block.startLine));
            }

            oldToNewBlockIndex[static_cast<int>(bIdx)] = static_cast<int>(finalBlocks.size());
            finalBlocks.push_back(std::move(block));
        }

        std::vector<std::string> eofDels;
        while (delIt != deletionsBeforeNewLine.end())
        {
            eofDels.insert(eofDels.end(), delIt->second.begin(), delIt->second.end());
            ++delIt;
        }
        eofDels.insert(eofDels.end(), trailingDeletions.begin(), trailingDeletions.end());
        if (!eofDels.empty())
        {
            const int trailingLine = doc.blocks.empty() ? 1 : doc.blocks.back().endLine + 1;
            finalBlocks.push_back(makeDeletedSnippetBlock(std::move(eofDels), trailingLine));
        }

        for (auto& tocEntry : doc.toc)
        {
            if (const auto it = oldToNewBlockIndex.find(tocEntry.blockIndex); it != oldToNewBlockIndex.end())
            {
                tocEntry.blockIndex = it->second;
            }
        }

        doc.blocks = std::move(finalBlocks);
        return doc;
    }
} // namespace gf::core::syntax
