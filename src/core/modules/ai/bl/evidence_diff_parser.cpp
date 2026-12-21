#include "core/modules/ai/bl/evidence_diff_parser.hpp"

#include <charconv>
#include <format>

namespace gf::ai::bl
{
    namespace
    {
        /// Next NUL-terminated field of `raw` from `pos`; nullopt at the end or for an unterminated field.
        [[nodiscard]] std::optional<std::string_view> nextField(const std::string_view raw, std::size_t& pos)
        {
            if (pos >= raw.size()) return std::nullopt;
            const std::size_t end = raw.find('\0', pos);
            if (end == std::string_view::npos) return std::nullopt;
            const std::string_view field = raw.substr(pos, end - pos);
            pos = end + 1;
            return field;
        }

        [[nodiscard]] std::optional<std::uint64_t> parseCount(const std::string_view text)
        {
            std::uint64_t value = 0;
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc{} || end != text.data() + text.size()) return std::nullopt;
            return value;
        }

        [[nodiscard]] std::size_t characters(const std::string_view text) noexcept
        {
            std::size_t n = 0;
            for (const char ch : text)
            {
                n += (static_cast<unsigned char>(ch) & 0xC0U) != 0x80U;
            }
            return n;
        }

        /// "@@ -12,3 +14,5 @@ ..." -> {12, 14}
        [[nodiscard]] std::optional<std::pair<std::uint32_t, std::uint32_t>> hunkStarts(const std::string_view line)
        {
            const auto number = [line](const char marker) -> std::optional<std::uint32_t>
            {
                const std::size_t at = line.find(marker, 3);
                if (at == std::string_view::npos) return std::nullopt;
                std::uint32_t value = 0;
                const auto [end, ec] = std::from_chars(line.data() + at + 1, line.data() + line.size(), value);
                if (ec != std::errc{}) return std::nullopt;
                return value;
            };
            const auto oldStart = number('-');
            const auto newStart = number('+');
            if (!oldStart || !newStart) return std::nullopt;
            return std::pair{*oldStart, *newStart};
        }
    } // namespace

    std::expected<std::vector<bo::ChangedFile>, std::string> EvidenceDiffParser::parseNumstat(const std::string_view raw)
    {
        std::vector<bo::ChangedFile> files;
        std::size_t pos = 0;
        while (const auto field = nextField(raw, pos))
        {
            const std::size_t tab1 = field->find('\t');
            const std::size_t tab2 = tab1 == std::string_view::npos ? tab1 : field->find('\t', tab1 + 1);
            if (tab2 == std::string_view::npos) return std::unexpected("Unexpected numstat record");

            bo::ChangedFile file;
            const std::string_view added = field->substr(0, tab1);
            const std::string_view removed = field->substr(tab1 + 1, tab2 - tab1 - 1);
            if (added != "-" || removed != "-")
            {
                file.added = parseCount(added);
                file.removed = parseCount(removed);
                if (!file.added || !file.removed) return std::unexpected("Unexpected numstat counts");
            }
            const std::string_view name = field->substr(tab2 + 1);
            if (name.empty())
            {
                // Rename or copy: the two paths follow as separate fields
                const auto from = nextField(raw, pos);
                const auto to = nextField(raw, pos);
                if (!from || !to) return std::unexpected("Unexpected numstat rename");
                file.oldPath = std::string(*from);
                file.path = std::string(*to);
                file.displayPath = file.oldPath + " -> " + file.path;
            }
            else
            {
                file.path = std::string(name);
                file.displayPath = file.path;
            }
            files.push_back(std::move(file));
        }
        if (pos < raw.size()) return std::unexpected("Unterminated numstat record");
        return files;
    }

    std::expected<std::vector<RawDiffEntry>, std::string> EvidenceDiffParser::parseRaw(const std::string_view raw)
    {
        std::vector<RawDiffEntry> entries;
        std::size_t pos = 0;
        while (const auto meta = nextField(raw, pos))
        {
            // ":<old mode> <new mode> <old id> <new id> <status>[score]"
            const std::size_t space = meta->rfind(' ');
            if (meta->empty() || meta->front() != ':' || space == std::string_view::npos || space + 1 >= meta->size())
            {
                return std::unexpected("Unexpected raw diff record");
            }
            RawDiffEntry entry;
            entry.status = (*meta)[space + 1];
            const auto path = nextField(raw, pos);
            if (!path) return std::unexpected("Unexpected raw diff path");
            entry.path = std::string(*path);
            if (entry.status == 'R' || entry.status == 'C')
            {
                const auto to = nextField(raw, pos);
                if (!to) return std::unexpected("Unexpected raw diff rename");
                entry.path = std::string(*to);
            }
            entries.push_back(std::move(entry));
        }
        if (pos < raw.size()) return std::unexpected("Unterminated raw diff record");
        return entries;
    }

    std::vector<std::string_view> EvidenceDiffParser::splitSections(const std::string_view patch)
    {
        constexpr std::string_view kMarker = "diff --git ";
        std::vector<std::size_t> starts;
        for (std::size_t lineStart = 0; lineStart < patch.size();)
        {
            if (patch.substr(lineStart, kMarker.size()) == kMarker) starts.push_back(lineStart);
            const std::size_t newline = patch.find('\n', lineStart);
            if (newline == std::string_view::npos) break;
            lineStart = newline + 1;
        }
        std::vector<std::string_view> sections;
        sections.reserve(starts.size());
        for (std::size_t i = 0; i < starts.size(); ++i)
        {
            const std::size_t end = i + 1 < starts.size() ? starts[i + 1] : patch.size();
            sections.push_back(patch.substr(starts[i], end - starts[i]));
        }
        return sections;
    }

    std::vector<bo::EvidenceExcerpt> EvidenceDiffParser::excerpts(const std::string_view section, const std::size_t fileIndex)
    {
        std::vector<bo::EvidenceExcerpt> result;
        const std::size_t firstHunk = section.find("\n@@ ");
        if (firstHunk == std::string_view::npos) return result;

        bo::EvidenceExcerpt run;
        std::size_t runCharacters = 0;
        bool open = false;
        const auto flush = [&]
        {
            if (!open) return;
            run.id = static_cast<std::uint32_t>(result.size());
            run.fileIndex = fileIndex;
            result.push_back(std::move(run));
            run = bo::EvidenceExcerpt{};
            runCharacters = 0;
            open = false;
        };

        std::uint32_t oldLine = 0;
        std::uint32_t newLine = 0;
        std::size_t lineStart = firstHunk + 1;
        while (lineStart < section.size())
        {
            std::size_t lineEnd = section.find('\n', lineStart);
            if (lineEnd == std::string_view::npos) lineEnd = section.size();
            std::string_view line = section.substr(lineStart, lineEnd - lineStart);
            lineStart = lineEnd + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

            if (line.starts_with("@@ "))
            {
                flush();
                if (const auto starts = hunkStarts(line))
                {
                    oldLine = starts->first;
                    newLine = starts->second;
                }
                continue;
            }

            const char marker = line.empty() ? '\0' : line.front();
            const std::size_t length = characters(line);
            const bool change = (marker == '+' || marker == '-') && length > 1 && length <= kMaxExcerptCharacters;
            if (!change || runCharacters + length > kMaxExcerptCharacters) flush();
            if (change)
            {
                if (run.text.empty()) run.newAnchor = newLine;
                if (!run.text.empty()) run.text.push_back('\n');
                run.text.append(line);
                runCharacters += length;
                open = true;
                if (marker == '+')
                {
                    if (run.addedLines++ == 0) run.newLine = newLine;
                }
                else if (run.removedLines++ == 0)
                {
                    run.oldLine = oldLine;
                }
            }
            // Advance the line counters of both sides
            if (marker == '+') ++newLine;
            else if (marker == '-') ++oldLine;
            else if (marker == ' ')
            {
                ++oldLine;
                ++newLine;
            }
        }
        flush();
        return result;
    }

    std::optional<HunkSlice> EvidenceDiffParser::keepHunk(const std::string_view section, const bo::HunkSelector& hunk)
    {
        const std::size_t firstHunk = section.find("\n@@ ");
        if (firstHunk == std::string_view::npos) return std::nullopt;
        const auto inside = [](const std::uint32_t line, const std::uint32_t start, const std::uint32_t count)
        {
            return line >= start && line - start < count;
        };

        HunkSlice slice;
        slice.section.assign(section.substr(0, firstHunk + 1)); // diff --git, index, ---, +++ lines
        std::uint32_t oldLine = 0;
        std::uint32_t newLine = 0;
        bool open = false; // a run of kept lines is open: its "@@" line is written
        std::size_t lineStart = firstHunk + 1;
        while (lineStart < section.size())
        {
            std::size_t lineEnd = section.find('\n', lineStart);
            if (lineEnd == std::string_view::npos) lineEnd = section.size();
            std::string_view line = section.substr(lineStart, lineEnd - lineStart);
            lineStart = lineEnd + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.starts_with("@@ "))
            {
                open = false;
                if (const auto starts = hunkStarts(line))
                {
                    oldLine = starts->first;
                    newLine = starts->second;
                }
                continue;
            }
            const char marker = line.empty() ? '\0' : line.front();
            const bool keep = (marker == '-' && inside(oldLine, hunk.oldStart, hunk.oldCount))
                || (marker == '+' && inside(newLine, hunk.newStart, hunk.newCount));
            if (keep)
            {
                if (!open) slice.section += std::format("@@ -{} +{} @@\n", oldLine, newLine);
                open = true;
                slice.section.append(line);
                slice.section.push_back('\n');
                ++(marker == '+' ? slice.added : slice.removed);
            }
            else if (marker != '\\')
            {
                open = false; // "\ No newline" belongs to the line before it
            }
            if (marker == '+') ++newLine;
            else if (marker == '-') ++oldLine;
            else if (marker == ' ')
            {
                ++oldLine;
                ++newLine;
            }
        }
        if (slice.added + slice.removed == 0) return std::nullopt;
        return slice;
    }
} // namespace gf::ai::bl
