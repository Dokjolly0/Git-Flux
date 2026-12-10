#include "core/modules/git/bl/unified_diff_parser.hpp"
#include "core/modules/git/bl/git_path_quoting.hpp"
#include "core/shared/string_utils.hpp"

#include <charconv>
#include <string_view>

namespace gf::git::bl
{
    namespace
    {
        /// Path of a "diff --git" / "---" / "+++" line: unquoted first (git quotes the whole "a/name"),
        /// then without its "a/" or "b/" side prefix.
        [[nodiscard]] std::string stripPrefix(const std::string_view raw)
        {
            std::string path = unquoteGitPath(raw);
            if (path.starts_with("a/") || path.starts_with("b/"))
            {
                path.erase(0, 2);
            }
            return path;
        }

        /// Index of the '"' closing the quoted path that opens at `open`, skipping escaped characters.
        [[nodiscard]] std::size_t findClosingQuote(const std::string_view text, const std::size_t open)
        {
            for (std::size_t i = open + 1; i < text.size(); ++i)
            {
                if (text[i] == '\\') ++i;
                else if (text[i] == '"') return i;
            }
            return std::string_view::npos;
        }

        void parseDiffGitHeader(const std::string_view line, bo::FileDiff& file)
        {
            // line: "diff --git a/path b/path" (either or both sides may be C-quoted by git)
            constexpr std::string_view prefix = "diff --git ";
            if (!line.starts_with(prefix))
            {
                return;
            }
            const std::string_view rest = line.substr(prefix.size());
            // Case 1: first path is quoted ("a/..." "b/..." or "a/..." b/...)
            if (rest.starts_with('"'))
            {
                if (const auto closeQuote = findClosingQuote(rest, 0); closeQuote != std::string_view::npos)
                {
                    file.oldPath = stripPrefix(rest.substr(0, closeQuote + 1));
                    std::size_t nextPos = closeQuote + 1;
                    while (nextPos < rest.size() && rest[nextPos] == ' ') ++nextPos;
                    const std::string_view second = rest.substr(nextPos);
                    if (second.starts_with('"'))
                    {
                        if (const auto secondClose = findClosingQuote(second, 0);
                            secondClose != std::string_view::npos)
                        {
                            file.newPath = stripPrefix(second.substr(0, secondClose + 1));
                            return;
                        }
                    }
                    else if (!second.empty())
                    {
                        file.newPath = stripPrefix(second);
                        return;
                    }
                }
            }
            // Case 2: first path is unquoted, second path is quoted (a/plain.txt "b/caf\303\251.txt").
            // Git always quotes paths containing '"', so the first " \"" unambiguously starts the second path.
            else if (const auto qPos = rest.find(" \""); qPos != std::string_view::npos)
            {
                if (const auto qClose = findClosingQuote(rest, qPos + 1); qClose != std::string_view::npos)
                {
                    file.oldPath = stripPrefix(rest.substr(0, qPos));
                    file.newPath = stripPrefix(rest.substr(qPos + 1, qClose - qPos));
                    return;
                }
            }

            // Case 3: both paths unquoted (a/old b/new)
            if (const auto spacePos = rest.find(" b/"); spacePos != std::string_view::npos)
            {
                file.oldPath = stripPrefix(rest.substr(0, spacePos));
                file.newPath = stripPrefix(rest.substr(spacePos + 1));
            }
        }

        bool parseHunkHeader(const std::string_view line, bo::DiffHunk& hunk)
        {
            // Format: @@ -oldStart[,oldCount] +newStart[,newCount] @@ [heading]
            if (!line.starts_with("@@ -"))
            {
                return false;
            }

            hunk.header = std::string(line);

            std::size_t idx = 4; // after "@@ -"
            int oldStart = 0;
            auto [p1, ec1] = std::from_chars(line.data() + idx, line.data() + line.size(), oldStart);
            if (ec1 != std::errc{})
            {
                return false;
            }
            idx = p1 - line.data();

            int oldCount = 1;
            if (idx < line.size() && line[idx] == ',')
            {
                ++idx;
                auto [p2, ec2] = std::from_chars(line.data() + idx, line.data() + line.size(), oldCount);
                if (ec2 != std::errc{})
                {
                    return false;
                }
                idx = p2 - line.data();
            }

            // Skip spaces before '+'
            while (idx < line.size() && line[idx] == ' ')
            {
                ++idx;
            }
            if (idx >= line.size() || line[idx] != '+')
            {
                return false;
            }
            ++idx; // after '+'

            int newStart = 0;
            auto [p3, ec3] = std::from_chars(line.data() + idx, line.data() + line.size(), newStart);
            if (ec3 != std::errc{})
            {
                return false;
            }
            idx = p3 - line.data();

            int newCount = 1;
            if (idx < line.size() && line[idx] == ',')
            {
                ++idx;
                if (auto [p4, ec4] = std::from_chars(line.data() + idx, line.data() + line.size(), newCount);
                    ec4 != std::errc{})
                {
                    return false;
                }
            }

            hunk.oldStartLine = oldStart;
            hunk.oldCount = oldCount;
            hunk.newStartLine = newStart;
            hunk.newCount = newCount;
            return true;
        }

        bool applyFileMetadataLine(const std::string_view line, bo::FileDiff& file)
        {
            if (line.starts_with("new file mode "))
            {
                file.isNewFile = true;
                return true;
            }
            if (line.starts_with("deleted file mode "))
            {
                file.isDeletedFile = true;
                return true;
            }
            if (line.starts_with("similarity index "))
            {
                file.isRenamed = true;
                return true;
            }
            if (line.starts_with("rename from "))
            {
                file.oldPath = unquoteGitPath(line.substr(12));
                file.isRenamed = true;
                return true;
            }
            if (line.starts_with("rename to "))
            {
                file.newPath = unquoteGitPath(line.substr(10));
                file.isRenamed = true;
                return true;
            }
            if (line.starts_with("Binary files ") && line.ends_with(" differ"))
            {
                file.isBinary = true;
                return true;
            }
            // Git ends the name with a TAB when it contains a space ("+++ b/my file.txt\t")
            const auto headerPath = [&line]()
            {
                std::string_view p = line.substr(4);
                while (!p.empty() && p.back() == '\t') p.remove_suffix(1);
                return p;
            };
            if (line.starts_with("--- "))
            {
                if (const std::string_view pathPart = headerPath(); pathPart != "/dev/null")
                {
                    file.oldPath = stripPrefix(pathPart);
                }
                return true;
            }
            if (line.starts_with("+++ "))
            {
                if (const std::string_view pathPart = headerPath(); pathPart != "/dev/null")
                {
                    file.newPath = stripPrefix(pathPart);
                }
                return true;
            }
            return false;
        }

        void appendHunkContentLine(const std::string_view line,
                                   bo::DiffHunk& hunk,
                                   bo::FileDiff& file,
                                   int& currentOldLine,
                                   int& currentNewLine)
        {
            if (line.starts_with('+'))
            {
                hunk.lines.push_back(bo::DiffLine{
                    .kind = bo::DiffLineKind::Addition,
                    .oldLineNumber = std::nullopt,
                    .newLineNumber = currentNewLine++,
                    .content = std::string(line.substr(1))
                });
                ++file.additionsCount;
            }
            else if (line.starts_with('-'))
            {
                hunk.lines.push_back(bo::DiffLine{
                    .kind = bo::DiffLineKind::Deletion,
                    .oldLineNumber = currentOldLine++,
                    .newLineNumber = std::nullopt,
                    .content = std::string(line.substr(1))
                });
                ++file.deletionsCount;
            }
            else if (line.starts_with(' '))
            {
                hunk.lines.push_back(bo::DiffLine{
                    .kind = bo::DiffLineKind::Context,
                    .oldLineNumber = currentOldLine++,
                    .newLineNumber = currentNewLine++,
                    .content = std::string(line.substr(1))
                });
            }
            else if (line.starts_with('\\'))
            {
                hunk.lines.push_back(bo::DiffLine{
                    .kind = bo::DiffLineKind::NoNewline,
                    .oldLineNumber = std::nullopt,
                    .newLineNumber = std::nullopt,
                    .content = std::string(line)
                });
            }
            else if (line.empty())
            {
                // Empty line inside a hunk treated as context
                hunk.lines.push_back(bo::DiffLine{
                    .kind = bo::DiffLineKind::Context,
                    .oldLineNumber = currentOldLine++,
                    .newLineNumber = currentNewLine++,
                    .content = {}
                });
            }
        }
    } // namespace

    std::vector<bo::FileDiff> UnifiedDiffParser::parse(const std::string_view diffOutput)
    {
        std::vector<bo::FileDiff> result;
        if (diffOutput.empty())
        {
            return result;
        }

        bo::FileDiff currentFile;
        std::optional<bo::DiffHunk> currentHunk;
        int currentOldLine = 0;
        int currentNewLine = 0;
        bool inHunk = false;
        bool hasActiveFile = false;

        auto flushHunk = [&]
        {
            if (currentHunk)
            {
                currentFile.hunks.push_back(std::move(*currentHunk));
                currentHunk.reset();
            }
            inHunk = false;
        };

        auto flushFile = [&]
        {
            flushHunk();
            if (hasActiveFile)
            {
                result.push_back(std::move(currentFile));
                currentFile = bo::FileDiff{};
                hasActiveFile = false;
            }
        };

        std::size_t startPos = 0;
        while (startPos < diffOutput.size())
        {
            const auto endPos = diffOutput.find('\n', startPos);
            const std::string_view rawLine = endPos == std::string_view::npos
                                                 ? diffOutput.substr(startPos)
                                                 : diffOutput.substr(startPos, endPos - startPos);
            startPos = endPos == std::string_view::npos ? diffOutput.size() : endPos + 1;

            const std::string_view line = core::trimTrailingNewlines(rawLine);

            if (line.starts_with("diff --git "))
            {
                flushFile();
                hasActiveFile = true;
                parseDiffGitHeader(line, currentFile);
                continue;
            }
            // Metadata ("--- a/x", "+++ b/x", "rename from"...) only precede the first hunk of a file:
            // inside a hunk, "--- x" is a removed line starting with "--" (YAML / Markdown "---", SQL
            // comments) and "+++ x" an added one starting with "++".
            if (!inHunk && applyFileMetadataLine(line, currentFile))
            {
                continue;
            }
            if (line.starts_with("@@ -"))
            {
                flushHunk();
                if (bo::DiffHunk hunk; parseHunkHeader(line, hunk))
                {
                    currentOldLine = hunk.oldStartLine;
                    currentNewLine = hunk.newStartLine;
                    currentHunk = std::move(hunk);
                    inHunk = true;
                    hasActiveFile = true;
                }
                continue;
            }
            if (inHunk && currentHunk)
            {
                appendHunkContentLine(line, *currentHunk, currentFile, currentOldLine, currentNewLine);
            }
        }

        flushFile();
        return result;
    }

    std::optional<bo::FileDiff> UnifiedDiffParser::parseSingle(std::string_view diffOutput)
    {
        auto all = parse(diffOutput);
        if (all.empty())
        {
            return std::nullopt;
        }
        return std::move(all.front());
    }
} // namespace gf::git::bl
