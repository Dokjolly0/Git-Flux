#include "core/modules/plugins/bl/filter_repo_analysis_parser.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <system_error>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr std::string_view kReplacementChar = "\xEF\xBF\xBD";
        constexpr std::string_view kPresent = "<present>";

        [[nodiscard]] std::string_view stripCr(std::string_view line) noexcept
        {
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            return line;
        }

        [[nodiscard]] std::optional<std::uint64_t> parseUnsigned(const std::string_view token) noexcept
        {
            std::uint64_t value = 0;
            const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
            if (token.empty() || ec != std::errc{} || ptr != token.data() + token.size()) return std::nullopt;
            return value;
        }

        /// Next whitespace-separated token starting at `pos`; `pos` ends right after it.
        [[nodiscard]] std::string_view nextToken(const std::string_view line, std::size_t& pos) noexcept
        {
            while (pos < line.size() && line[pos] == ' ') ++pos;
            const std::size_t start = pos;
            while (pos < line.size() && line[pos] != ' ') ++pos;
            return line.substr(start, pos - start);
        }

        [[nodiscard]] bool isHexObjectId(const std::string_view text) noexcept
        {
            if (text.size() != 40 && text.size() != 64) return false;
            for (const char c : text)
            {
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
            }
            return true;
        }

        [[nodiscard]] bool isDate(const std::string_view text) noexcept
        {
            if (text.size() != 10 || text[4] != '-' || text[7] != '-') return false;
            for (std::size_t i = 0; i < text.size(); ++i)
            {
                if (i == 4 || i == 7) continue;
                if (text[i] < '0' || text[i] > '9') return false;
            }
            return true;
        }

        template <typename Entry, typename LineParser>
        [[nodiscard]] std::vector<Entry> parseTable(std::string_view text, const std::size_t maxEntries,
                                                    bool* truncated, LineParser parseLine)
        {
            std::vector<Entry> entries;
            std::size_t pos = 0;
            while (pos < text.size())
            {
                const std::size_t nl = text.find('\n', pos);
                const std::string_view line =
                    stripCr(text.substr(pos, nl == std::string_view::npos ? text.size() - pos : nl - pos));
                pos = nl == std::string_view::npos ? text.size() : nl + 1;
                // Headers ("=== ... ===", "Format: ...") never start with the two-space indent of a row.
                if (!line.starts_with("  ")) continue;
                if (auto entry = parseLine(line))
                {
                    if (entries.size() >= maxEntries)
                    {
                        if (truncated != nullptr) *truncated = true;
                        break;
                    }
                    entries.push_back(std::move(*entry));
                }
            }
            return entries;
        }

        [[nodiscard]] std::optional<std::string> readCapped(const std::filesystem::path& file)
        {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(file, ec) || ec) return std::nullopt;
            const auto size = std::filesystem::file_size(file, ec);
            if (ec) return std::nullopt;
            std::ifstream in(file, std::ios::binary);
            if (!in) return std::nullopt;
            const auto toRead = static_cast<std::size_t>(std::min<std::uintmax_t>(size, FilterRepoAnalysisParser::kMaxReportFileBytes));
            std::string data(toRead, '\0');
            in.read(data.data(), static_cast<std::streamsize>(toRead));
            data.resize(static_cast<std::size_t>(in.gcount()));
            // A capped file may end in the middle of a row: drop the partial last line.
            if (size > FilterRepoAnalysisParser::kMaxReportFileBytes)
            {
                if (const auto nl = data.rfind('\n'); nl != std::string::npos) data.resize(nl + 1);
            }
            return data;
        }
    } // namespace

    std::string FilterRepoAnalysisParser::toDisplayUtf8(const std::string_view bytes)
    {
        std::string out;
        out.reserve(bytes.size());
        std::size_t i = 0;
        while (i < bytes.size())
        {
            const auto lead = static_cast<unsigned char>(bytes[i]);
            if (lead < 0x80)
            {
                if (lead < 0x20 || lead == 0x7F) out.append(kReplacementChar);
                else out.push_back(static_cast<char>(lead));
                ++i;
                continue;
            }
            std::size_t len = 0;
            std::uint32_t cp = 0;
            if ((lead & 0xE0) == 0xC0) { len = 2; cp = lead & 0x1Fu; }
            else if ((lead & 0xF0) == 0xE0) { len = 3; cp = lead & 0x0Fu; }
            else if ((lead & 0xF8) == 0xF0) { len = 4; cp = lead & 0x07u; }
            bool valid = len != 0 && i + len <= bytes.size();
            for (std::size_t k = 1; valid && k < len; ++k)
            {
                const auto cont = static_cast<unsigned char>(bytes[i + k]);
                if ((cont & 0xC0) != 0x80) valid = false;
                else cp = (cp << 6) | (cont & 0x3Fu);
            }
            // Reject overlong forms, surrogates and values past U+10FFFF.
            if (valid)
            {
                const std::uint32_t minimum = len == 2 ? 0x80u : (len == 3 ? 0x800u : 0x10000u);
                valid = cp >= minimum && cp <= 0x10FFFFu && !(cp >= 0xD800u && cp <= 0xDFFFu);
            }
            if (valid)
            {
                out.append(bytes.substr(i, len));
                i += len;
            }
            else
            {
                out.append(kReplacementChar);
                ++i;
            }
        }
        return out;
    }

    std::optional<bo::AnalysisSizeEntry> FilterRepoAnalysisParser::parseSizeLine(const std::string_view rawLine)
    {
        // b"  %10d %10d %-10s %s\n" % (unpacked, packed, date-or-<present>, name)
        const std::string_view line = stripCr(rawLine);
        std::size_t pos = 0;
        const auto unpacked = parseUnsigned(nextToken(line, pos));
        const auto packed = parseUnsigned(nextToken(line, pos));
        if (!unpacked || !packed) return std::nullopt;

        while (pos < line.size() && line[pos] == ' ') ++pos;
        const std::size_t dateStart = pos;
        const std::string_view date = nextToken(line, pos);
        if (date != kPresent && !isDate(date)) return std::nullopt;

        // The date column is left-aligned in 10 characters, then one space: the name starts after it,
        // so names beginning with spaces survive.
        const std::size_t nameStart = dateStart + std::max<std::size_t>(10, date.size()) + 1;
        if (nameStart > line.size()) return std::nullopt;
        const std::string_view name = line.substr(nameStart);
        if (name.empty()) return std::nullopt;

        return bo::AnalysisSizeEntry{
            .name = toDisplayUtf8(name),
            .unpackedBytes = *unpacked,
            .packedBytes = *packed,
            .deletedOn = date == kPresent ? std::string() : std::string(date),
        };
    }

    std::optional<bo::AnalysisBlobEntry> FilterRepoAnalysisParser::parseBlobLine(const std::string_view rawLine)
    {
        // b"  %s %10d %10d %s\n" % (sha, unpacked, packed, name-or-[name, name...])
        const std::string_view line = stripCr(rawLine);
        std::size_t pos = 0;
        const std::string_view sha = nextToken(line, pos);
        if (!isHexObjectId(sha)) return std::nullopt;
        const auto unpacked = parseUnsigned(nextToken(line, pos));
        const auto packed = parseUnsigned(nextToken(line, pos));
        if (!unpacked || !packed || pos >= line.size()) return std::nullopt;

        std::string_view names = line.substr(pos + 1);
        if (names.empty()) return std::nullopt;

        bo::AnalysisBlobEntry entry{
            .objectId = std::string(sha),
            .unpackedBytes = *unpacked,
            .packedBytes = *packed,
            .paths = {},
        };
        if (names.size() >= 2 && names.front() == '[' && names.back() == ']')
        {
            names = names.substr(1, names.size() - 2);
            std::size_t start = 0;
            while (start <= names.size())
            {
                const std::size_t sep = names.find(", ", start);
                const std::string_view part =
                    names.substr(start, sep == std::string_view::npos ? names.size() - start : sep - start);
                if (!part.empty()) entry.paths.push_back(toDisplayUtf8(part));
                if (sep == std::string_view::npos) break;
                start = sep + 2;
            }
        }
        else
        {
            entry.paths.push_back(toDisplayUtf8(names));
        }
        if (entry.paths.empty()) return std::nullopt;
        return entry;
    }

    void FilterRepoAnalysisParser::parseReadme(const std::string_view text, bo::RepoAnalysisReport& report)
    {
        const struct
        {
            std::string_view label;
            std::uint64_t bo::RepoAnalysisReport::* field;
        } fields[] = {
            {"Number of commits", &bo::RepoAnalysisReport::commitCount},
            {"Number of filenames", &bo::RepoAnalysisReport::fileCount},
            {"Number of directories", &bo::RepoAnalysisReport::directoryCount},
            {"Number of file extensions", &bo::RepoAnalysisReport::extensionCount},
            {"Total unpacked size (bytes)", &bo::RepoAnalysisReport::totalUnpackedBytes},
            {"Total packed size (bytes)", &bo::RepoAnalysisReport::totalPackedBytes},
        };

        std::size_t pos = 0;
        while (pos < text.size())
        {
            const std::size_t nl = text.find('\n', pos);
            std::string_view line = stripCr(text.substr(pos, nl == std::string_view::npos ? text.size() - pos : nl - pos));
            pos = nl == std::string_view::npos ? text.size() : nl + 1;
            while (!line.empty() && line.front() == ' ') line.remove_prefix(1);
            const std::size_t colon = line.find(": ");
            if (colon == std::string_view::npos) continue;
            const std::string_view label = line.substr(0, colon);
            for (const auto& f : fields)
            {
                if (label == f.label)
                {
                    if (const auto value = parseUnsigned(line.substr(colon + 2))) report.*(f.field) = *value;
                    break;
                }
            }
        }
    }

    std::vector<bo::AnalysisSizeEntry>
    FilterRepoAnalysisParser::parseSizeTable(const std::string_view text, const std::size_t maxEntries, bool* truncated)
    {
        return parseTable<bo::AnalysisSizeEntry>(text, maxEntries, truncated, &parseSizeLine);
    }

    std::vector<bo::AnalysisBlobEntry>
    FilterRepoAnalysisParser::parseBlobTable(const std::string_view text, const std::size_t maxEntries, bool* truncated)
    {
        return parseTable<bo::AnalysisBlobEntry>(text, maxEntries, truncated, &parseBlobLine);
    }

    std::expected<bo::RepoAnalysisReport, bo::PluginError>
    FilterRepoAnalysisParser::parseReportDirectory(const std::filesystem::path& reportDir, const std::size_t maxEntries)
    {
        const auto readme = readCapped(reportDir / "README");
        if (!readme)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ParseError,
                .message = "git-filter-repo did not write an analysis report."
            });
        }

        bo::RepoAnalysisReport report;
        parseReadme(*readme, report);

        bool truncated = false;
        if (const auto text = readCapped(reportDir / "path-all-sizes.txt"))
            report.paths = parseSizeTable(*text, maxEntries, &truncated);
        if (const auto text = readCapped(reportDir / "path-deleted-sizes.txt"))
            report.deletedPaths = parseSizeTable(*text, maxEntries, &truncated);
        if (const auto text = readCapped(reportDir / "directories-all-sizes.txt"))
            report.directories = parseSizeTable(*text, maxEntries, &truncated);
        if (const auto text = readCapped(reportDir / "extensions-all-sizes.txt"))
            report.extensions = parseSizeTable(*text, maxEntries, &truncated);
        if (const auto text = readCapped(reportDir / "blob-shas-and-paths.txt"))
            report.blobs = parseBlobTable(*text, maxEntries, &truncated);
        report.truncated = truncated;
        return report;
    }
} // namespace gf::plugins::bl
