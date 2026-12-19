#include "core/modules/ai/bl/translation_catalog.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>

namespace gf::ai::bl
{
    namespace
    {
        // ISO 639-1
        constexpr std::string_view kLanguages =
            " aa ab ae af ak am an ar as av ay az ba be bg bh bi bm bn bo br bs ca ce ch co cr cs cu cv cy da de dv dz"
            " ee el en eo es et eu fa ff fi fj fo fr fy ga gd gl gn gu gv ha he hi ho hr ht hu hy hz ia id ie ig ii ik"
            " io is it iu ja jv ka kg ki kj kk kl km kn ko kr ks ku kv kw ky la lb lg li ln lo lt lu lv mg mh mi mk ml"
            " mn mr ms mt my na nb nd ne ng nl nn no nr nv ny oc oj om or os pa pi pl ps pt qu rm rn ro ru rw sa sc sd"
            " se sg si sk sl sm sn so sq sr ss st su sv sw ta te tg th ti tk tl tn to tr ts tt tw ty ug uk ur uz ve vi"
            " vo wa wo xh yi yo za zh zu ";

        bool isLanguage(const std::string_view token)
        {
            if (token.size() != 2 || !std::ranges::all_of(token, [](const char c) { return c >= 'a' && c <= 'z'; })) return false;
            return kLanguages.find(std::string(" ") + std::string(token) + " ") != std::string_view::npos;
        }

        /// "BR", "IT", "Hans", "419"
        bool isRegion(const std::string_view token)
        {
            const bool upper2 = token.size() == 2 && std::ranges::all_of(token, [](const char c) { return c >= 'A' && c <= 'Z'; });
            const bool script = token.size() == 4 && token[0] >= 'A' && token[0] <= 'Z'
                && std::ranges::all_of(token.substr(1), [](const char c) { return c >= 'a' && c <= 'z'; });
            const bool digits = token.size() == 3 && std::ranges::all_of(token, [](const char c) { return c >= '0' && c <= '9'; });
            return upper2 || script || digits;
        }

        std::vector<std::string_view> split(const std::string_view text, const std::string_view separators)
        {
            std::vector<std::string_view> out;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= text.size(); ++i)
            {
                if (i == text.size() || separators.find(text[i]) != std::string_view::npos)
                {
                    if (i > start) out.push_back(text.substr(start, i - start));
                    start = i + 1;
                }
            }
            return out;
        }

        /// Language in one path segment, scanning its tokens from the end.
        std::string languageInSegment(const std::string_view segment)
        {
            const auto tokens = split(segment, "_-.@");
            for (std::size_t i = tokens.size(); i-- > 0;)
            {
                if (!isLanguage(tokens[i])) continue;
                std::string code(tokens[i]);
                if (i + 1 < tokens.size() && isRegion(tokens[i + 1])) code += "-" + std::string(tokens[i + 1]);
                return code;
            }
            return {};
        }

        std::string_view fileName(const std::string_view path)
        {
            const auto slash = path.rfind('/');
            return slash == std::string_view::npos ? path : path.substr(slash + 1);
        }

        std::string lowerExtension(const std::string_view path)
        {
            const auto name = fileName(path);
            const auto dot = name.rfind('.');
            if (dot == std::string_view::npos || dot == 0) return {};
            std::string ext(name.substr(dot));
            std::ranges::transform(ext, ext.begin(), [](const char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; });
            return ext;
        }

        std::string_view trim(std::string_view text)
        {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) text.remove_prefix(1);
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
            return text;
        }

        struct ChangedLine
        {
            bool added = false;
            std::string_view text; // trimmed, without the marker
        };

        std::vector<ChangedLine> changedLines(const std::vector<std::string_view>& excerpts)
        {
            std::vector<ChangedLine> out;
            for (const auto excerpt : excerpts)
            {
                for (const auto line : split(excerpt, "\n"))
                {
                    if (line.empty() || (line[0] != '+' && line[0] != '-')) continue;
                    out.push_back({.added = line[0] == '+', .text = trim(line.substr(1))});
                }
            }
            return out;
        }

        bool startsWithAny(const std::string_view text, const std::initializer_list<std::string_view> prefixes)
        {
            return std::ranges::any_of(prefixes, [text](const std::string_view p) { return text.starts_with(p); });
        }

        enum class Format
        {
            Qt,
            Gettext,
            Xliff,
            Android,
            AppleStrings,
            AppleOther,
            Arb,
            Properties,
            Resx,
            Json,
            Yaml
        };

        std::string_view formatName(const Format format)
        {
            switch (format)
            {
                case Format::Qt: return "Qt Linguist";
                case Format::Gettext: return "gettext";
                case Format::Xliff: return "XLIFF";
                case Format::Android: return "Android strings";
                case Format::AppleStrings:
                case Format::AppleOther: return "Apple strings";
                case Format::Arb: return "Flutter ARB";
                case Format::Properties: return "Java properties";
                case Format::Resx: return ".NET resources";
                case Format::Json: return "JSON";
                case Format::Yaml: return "YAML";
            }
            return "";
        }

        std::optional<Format> formatFromName(const std::string_view format)
        {
            constexpr std::array<Format, 10> kAll{Format::Qt, Format::Gettext, Format::Xliff, Format::Android, Format::AppleStrings,
                                                  Format::Arb, Format::Properties, Format::Resx, Format::Json, Format::Yaml};
            for (const auto f : kAll)
            {
                if (formatName(f) == format) return f;
            }
            return std::nullopt;
        }

        /// The line reads as the catalog's syntax.
        bool matches(const Format format, const std::string_view line)
        {
            if (line.empty()) return true;
            switch (format)
            {
                case Format::Qt:
                    return startsWithAny(line, {"<message", "</message", "<location", "<source", "</source", "<translation",
                                                "</translation", "<comment", "</comment", "<extracomment", "</extracomment",
                                                "<translatorcomment", "</translatorcomment", "<context", "</context", "<name",
                                                "<numerusform", "</numerusform", "<oldsource", "<oldcomment", "<?xml",
                                                "<!DOCTYPE TS", "<TS", "</TS", "<dependenc", "</dependenc", "<lengthvariant",
                                                "</lengthvariant", "<byte", "<userdata", "<extra-"});
                case Format::Gettext:
                    return startsWithAny(line, {"msgid", "msgstr", "msgctxt", "#", "\""});
                case Format::Xliff:
                    return line.starts_with("<") || line.starts_with("</");
                case Format::Android:
                    return startsWithAny(line, {"<string", "</string", "<plurals", "</plurals", "<item", "</item", "<resources",
                                                "</resources", "<!--", "-->", "<?xml"});
                case Format::AppleStrings:
                    return line.starts_with("\"") || startsWithAny(line, {"/*", "*/", "*", "//"});
                case Format::AppleOther:
                case Format::Arb:
                    return true; // the extension is theirs alone
                case Format::Properties:
                    return line.find('=') != std::string_view::npos || line.find(':') != std::string_view::npos
                        || startsWithAny(line, {"#", "!"});
                case Format::Resx:
                    return startsWithAny(line, {"<data", "</data", "<value", "</value", "<comment", "</comment"});
                case Format::Json:
                    return line.starts_with("\"") || line == "{" || line == "}" || line == "}," || line == "[" || line == "]"
                        || line == "],";
                case Format::Yaml:
                    return line.find(':') != std::string_view::npos || startsWithAny(line, {"#", "- ", "---"});
            }
            return false;
        }

        /// A line that holds an entry, for the check that there is at least one.
        bool isEntry(const Format format, const std::string_view line)
        {
            switch (format)
            {
                case Format::Qt: return startsWithAny(line, {"<source", "<translation", "<numerusform"});
                case Format::Gettext: return startsWithAny(line, {"msgid", "msgstr"});
                case Format::Xliff: return startsWithAny(line, {"<source", "<target"});
                case Format::Android: return startsWithAny(line, {"<string", "<item", "<plurals"});
                case Format::AppleStrings: return line.starts_with("\"") && line.find('=') != std::string_view::npos;
                case Format::AppleOther:
                case Format::Arb: return !line.empty();
                case Format::Properties: return !startsWithAny(line, {"#", "!"}) && line.find_first_of("=:") != std::string_view::npos;
                case Format::Resx: return startsWithAny(line, {"<data", "<value"});
                case Format::Json: return line.starts_with("\"") && line.find(':') != std::string_view::npos;
                case Format::Yaml: return !line.starts_with("#") && line.find(':') != std::string_view::npos;
            }
            return false;
        }

        bool inLocaleFolder(const std::string_view path)
        {
            constexpr std::array<std::string_view, 9> kFolders{"locales", "locale", "i18n", "l10n", "lang", "langs",
                                                               "languages", "translations", "messages"};
            const auto segments = split(path, "/");
            for (std::size_t i = 0; i + 1 < segments.size(); ++i)
            {
                std::string lower(segments[i]);
                std::ranges::transform(lower, lower.begin(), [](const char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; });
                if (std::ranges::find(kFolders, lower) != kFolders.end()) return true;
            }
            return false;
        }

        std::optional<Format> candidate(const std::string_view path)
        {
            const std::string ext = lowerExtension(path);
            if (ext == ".ts") return Format::Qt;
            if (ext == ".po" || ext == ".pot") return Format::Gettext;
            if (ext == ".xlf" || ext == ".xliff") return Format::Xliff;
            if (ext == ".strings") return Format::AppleStrings;
            if (ext == ".stringsdict" || ext == ".xcstrings") return Format::AppleOther;
            if (ext == ".arb") return Format::Arb;
            if (ext == ".xml")
            {
                const auto segments = split(path, "/");
                const bool values = segments.size() >= 3 && segments[segments.size() - 3] == "res"
                    && segments[segments.size() - 2].starts_with("values");
                return values ? std::optional(Format::Android) : std::nullopt;
            }
            const bool namedLanguage = !languageInSegment(fileName(path).substr(0, fileName(path).rfind('.'))).empty();
            if (ext == ".properties") return namedLanguage ? std::optional(Format::Properties) : std::nullopt;
            if (ext == ".resx") return namedLanguage ? std::optional(Format::Resx) : std::nullopt;
            if (ext == ".json" || ext == ".yml" || ext == ".yaml")
            {
                if (!inLocaleFolder(path) || TranslationCatalog::languageOf(path).empty()) return std::nullopt;
                return ext == ".json" ? Format::Json : Format::Yaml;
            }
            return std::nullopt;
        }

        std::string unescape(std::string_view text)
        {
            std::string out;
            while (!text.empty())
            {
                constexpr std::array<std::pair<std::string_view, char>, 5> kEntities{
                    {{"&apos;", '\''}, {"&quot;", '"'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&amp;", '&'}}};
                bool replaced = false;
                for (const auto& [entity, c] : kEntities)
                {
                    if (text.starts_with(entity))
                    {
                        out += c;
                        text.remove_prefix(entity.size());
                        replaced = true;
                        break;
                    }
                }
                if (!replaced)
                {
                    out += text.front();
                    text.remove_prefix(1);
                }
            }
            return out;
        }

        /// The text an entry line carries: the element's content, the quoted string or the value.
        std::string entryText(const Format format, const std::string_view line)
        {
            switch (format)
            {
                case Format::Qt:
                case Format::Xliff:
                case Format::Android:
                case Format::Resx:
                {
                    const auto open = line.find('>');
                    if (open == std::string_view::npos) return {};
                    const auto rest = line.substr(open + 1);
                    return unescape(rest.substr(0, rest.find('<')));
                }
                case Format::Gettext:
                case Format::AppleStrings:
                case Format::Json:
                case Format::Arb:
                case Format::AppleOther:
                {
                    // The last quoted string: msgid "x", "key" = "x";, "key": "x"
                    const auto close = line.rfind('"');
                    if (close == std::string_view::npos || close == 0) return {};
                    const auto open = line.rfind('"', close - 1);
                    if (open == std::string_view::npos) return {};
                    return std::string(line.substr(open + 1, close - open - 1));
                }
                case Format::Properties:
                case Format::Yaml:
                {
                    const auto at = line.find_first_of(format == Format::Yaml ? ":" : "=:");
                    return at == std::string_view::npos ? std::string() : std::string(trim(line.substr(at + 1)));
                }
            }
            return {};
        }

        /// What identifies an entry across - and + lines: its source text, or its key.
        std::string entryKey(const Format format, const std::string_view line)
        {
            switch (format)
            {
                case Format::Qt:
                case Format::Xliff:
                case Format::Gettext: return entryText(format, line);
                case Format::Android:
                case Format::Resx:
                {
                    const auto name = line.find("name=\"");
                    if (name == std::string_view::npos) return std::string(line);
                    const auto rest = line.substr(name + 6);
                    return std::string(rest.substr(0, rest.find('"')));
                }
                case Format::AppleStrings:
                case Format::Json:
                case Format::Arb:
                case Format::AppleOther:
                case Format::Properties:
                case Format::Yaml:
                {
                    const auto at = line.find_first_of(format == Format::AppleStrings ? "=" : format == Format::Properties ? "=:" : ":");
                    return std::string(trim(line.substr(0, at)));
                }
            }
            return {};
        }
    } // namespace

    std::string TranslationCatalog::languageOf(const std::string_view path)
    {
        const auto segments = split(path, "/");
        for (std::size_t i = segments.size(); i-- > 0;)
        {
            std::string_view segment = segments[i];
            if (i + 1 == segments.size())
            {
                const auto dot = segment.rfind('.');
                if (dot != std::string_view::npos && dot > 0) segment = segment.substr(0, dot);
            }
            if (auto code = languageInSegment(segment); !code.empty()) return code;
        }
        return {};
    }

    std::optional<CatalogInfo> TranslationCatalog::detect(const std::string_view path, const std::vector<std::string_view>& excerpts)
    {
        const auto format = candidate(path);
        if (!format) return std::nullopt;
        const auto lines = changedLines(excerpts);
        std::size_t nonEmpty = 0;
        std::size_t matching = 0;
        bool entry = false;
        std::string declared;
        for (const auto& line : lines)
        {
            if (line.text.empty()) continue;
            ++nonEmpty;
            if (matches(*format, line.text)) ++matching;
            entry = entry || isEntry(*format, line.text);
            if (*format == Format::Qt && line.text.starts_with("<TS") && declared.empty())
            {
                const auto at = line.text.find("language=\"");
                if (at != std::string_view::npos)
                {
                    const auto rest = line.text.substr(at + 10);
                    declared = std::string(rest.substr(0, rest.find('"')));
                    std::ranges::replace(declared, '_', '-');
                }
            }
        }
        // Every changed line but a few continuation lines (multi-line texts) reads as the catalog
        if (nonEmpty == 0 || !entry || matching * 10 < nonEmpty * 9) return std::nullopt;
        std::string language = languageOf(path);
        if (language.empty()) language = declared;
        return CatalogInfo{.format = std::string(formatName(*format)), .language = std::move(language)};
    }

    std::string TranslationCatalog::describe(const std::string_view displayPath, const CatalogInfo& info,
                                             const std::vector<std::string_view>& excerpts)
    {
        const auto format = formatFromName(info.format).value_or(Format::Json);
        const bool sourceAndTranslation = format == Format::Qt || format == Format::Gettext || format == Format::Xliff;
        const auto isSource = [format](const std::string_view line)
        {
            return format == Format::Qt     ? line.starts_with("<source")
                : format == Format::Gettext ? line.starts_with("msgid ")
                                            : line.starts_with("<source");
        };
        const auto isTranslation = [format](const std::string_view line)
        {
            return format == Format::Qt     ? line.starts_with("<translation")
                : format == Format::Gettext ? line.starts_with("msgstr")
                                            : line.starts_with("<target");
        };

        // Entries by key, counting + and - occurrences; an entry on both sides is changed (or moved)
        std::map<std::string, std::pair<int, int>> keys;
        std::vector<std::string> order;
        std::size_t addedTranslations = 0;
        std::map<std::string, std::string> texts;
        for (const auto& line : changedLines(excerpts))
        {
            if (sourceAndTranslation)
            {
                if (isTranslation(line.text) && line.added) ++addedTranslations;
                if (!isSource(line.text)) continue;
            }
            else if (!isEntry(format, line.text))
            {
                continue;
            }
            std::string key = entryKey(format, line.text);
            if (key.empty()) continue; // the PO header, msgid ""
            auto& [plus, minus] = keys[key];
            if (plus == 0 && minus == 0) order.push_back(key);
            (line.added ? plus : minus) += 1;
            if (line.added && !texts.contains(key)) texts[key] = sourceAndTranslation ? key : entryText(format, line.text);
        }
        std::size_t added = 0;
        std::size_t removed = 0;
        std::size_t changed = 0;
        std::vector<std::string> fresh;
        for (const auto& key : order)
        {
            const auto [plus, minus] = keys[key];
            const int both = std::min(plus, minus);
            if (!sourceAndTranslation) changed += static_cast<std::size_t>(both);
            added += static_cast<std::size_t>(plus - both);
            removed += static_cast<std::size_t>(minus - both);
            if (plus > both && texts.contains(key) && !texts[key].empty()) fresh.push_back(texts[key]);
        }
        if (sourceAndTranslation)
        {
            // Every new entry brings one translation line; the others changed an existing translation
            std::size_t sources = 0;
            for (const auto& entry : keys) sources += static_cast<std::size_t>(entry.second.first);
            changed = addedTranslations > sources ? addedTranslations - sources : 0;
        }

        std::string out = std::format("{}: {} translations", displayPath, info.format);
        if (!info.language.empty()) out += std::format(" ({})", info.language);
        std::vector<std::string> counts;
        if (added) counts.push_back(std::format("{} {} added", added, added == 1 ? "entry" : "entries"));
        if (changed) counts.push_back(std::format("{} changed", changed));
        if (removed) counts.push_back(std::format("{} removed", removed));
        if (counts.empty()) out += ", only positions or formatting changed";
        for (const auto& c : counts) out += ", " + c;
        out += '.';
        if (!fresh.empty())
        {
            out += " New texts:";
            std::size_t shown = 0;
            for (const auto& text : fresh)
            {
                if (shown == 5) break;
                std::string t = text.size() > 60 ? text.substr(0, 57) + "..." : text;
                out += std::format("{} \"{}\"", shown ? "," : "", t);
                ++shown;
            }
            if (fresh.size() > shown) out += std::format(" and {} more", fresh.size() - shown);
            out += '.';
        }
        return out;
    }
} // namespace gf::ai::bl
