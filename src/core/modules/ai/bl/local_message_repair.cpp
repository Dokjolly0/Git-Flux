#include "core/modules/ai/bl/local_message_repair.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <vector>

namespace gf::ai::bl
{
    namespace
    {
        /// Words that never end an English or Italian subject: a sentence cut after them.
        constexpr std::array<std::string_view, 31> kDangling{
            "and", "or", "but", "to", "with", "for", "of", "in", "on", "at", "by", "from", "into", "via", "as", "the",
            "a", "an", "its", "their", "e", "o", "per", "con", "di", "da", "su", "il", "la", "le", "dei"};

        [[nodiscard]] std::string_view trimmed(std::string_view s)
        {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
            return s;
        }

        [[nodiscard]] std::string lower(std::string_view s)
        {
            std::string out(s);
            std::ranges::transform(out, out.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        /// "feat(ai): text" -> "text"; a subject without a header stays whole.
        [[nodiscard]] std::string_view withoutHeader(const std::string_view subject)
        {
            const std::size_t colon = subject.find(": ");
            if (colon == std::string_view::npos || colon == 0) return subject;
            const std::string_view head = subject.substr(0, colon);
            const bool header = std::ranges::all_of(head, [](const char c)
            {
                return std::islower(static_cast<unsigned char>(c)) != 0 || std::isdigit(static_cast<unsigned char>(c)) != 0
                    || c == '(' || c == ')' || c == '-' || c == '_' || c == '.' || c == '/' || c == ',' || c == '!';
            });
            return header ? subject.substr(colon + 2) : subject;
        }

        [[nodiscard]] bool looksLikeHeader(const std::string_view line)
        {
            const std::size_t colon = line.find(':');
            if (colon == std::string_view::npos || colon == 0 || colon > 40) return false;
            std::string_view type = trimmed(line.substr(0, colon)); // the 1.7B wrote a space before the colon
            if (type.ends_with('!')) type.remove_suffix(1);
            if (const std::size_t open = type.find('('); open != std::string_view::npos)
            {
                if (!type.ends_with(')')) return false;
                type = type.substr(0, open);
            }
            return !type.empty() && std::ranges::all_of(type, [](const char c) { return c >= 'a' && c <= 'z'; });
        }

        [[nodiscard]] bool looksLikePath(const std::string_view line)
        {
            return line.find(' ') == std::string_view::npos && line.find('/') != std::string_view::npos;
        }

        /// A statement or a brace, not a sentence: a line ending with ";", "{" or "}", or starting with "}".
        [[nodiscard]] bool looksLikeCode(const std::string_view line)
        {
            return line.ends_with(';') || line.ends_with('{') || line.ends_with('}') || line.starts_with('}');
        }

        [[nodiscard]] std::size_t characters(const std::string_view s)
        {
            return static_cast<std::size_t>(std::ranges::count_if(s, [](const char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
        }
    } // namespace

    std::string LocalMessageRepair::repair(const std::string_view message, const std::size_t subjectChars)
    {
        std::vector<std::string> lines;
        for (std::size_t start = 0; start <= message.size();)
        {
            const std::size_t end = std::min(message.find('\n', start), message.size());
            lines.emplace_back(message.substr(start, end - start));
            start = end + 1;
        }
        if (lines.empty()) return std::string(message);
        std::string subject = lines.front();
        while (!subject.empty() && subject.back() == ' ') subject.pop_back();
        std::vector<std::string> body(lines.begin() + 1, lines.end());

        // "ci: feat: update": the type the paths fixed comes first, the model's own header goes
        const std::size_t headerEnd = subject.size() - withoutHeader(subject).size();
        if (headerEnd > 0 && looksLikeHeader(withoutHeader(subject)))
        {
            const std::string_view rest = withoutHeader(subject);
            subject = subject.substr(0, headerEnd) + std::string(trimmed(rest.substr(rest.find(':') + 1)));
        }

        // A subject cut at its limit: drop the dangling words; the body's first words finished the sentence
        bool cut = false;
        if (subjectChars > 0 && characters(withoutHeader(subject)) >= subjectChars)
        {
            // The grammar stopped it: the last word may be half of one ("FluxSegmentedCo")
            if (const std::size_t space = subject.rfind(' '); space != std::string::npos && space > headerEnd)
            {
                subject.resize(space);
                cut = true;
            }
        }
        for (;;)
        {
            const std::string_view text = withoutHeader(subject);
            const std::size_t space = text.rfind(' ');
            if (space == std::string_view::npos) break;
            const std::string last = lower(text.substr(space + 1));
            if (std::ranges::find(kDangling, last) == kDangling.end()) break;
            subject.resize(subject.size() - (text.size() - space));
            while (!subject.empty() && (subject.back() == ',' || subject.back() == ';' || subject.back() == ' ')) subject.pop_back();
            cut = true;
        }
        while (!subject.empty() && (subject.back() == ',' || subject.back() == ';' || subject.back() == ' ')) subject.pop_back();
        // "feat: Add" -> "feat: add"; a name stays ("feat: GPU probe", "feat: Qwen3 8B", "feat: FluxButton")
        if (headerEnd > 0 && headerEnd + 1 < subject.size() && std::isupper(static_cast<unsigned char>(subject[headerEnd])) != 0)
        {
            const std::size_t space = subject.find(' ', headerEnd);
            const std::string_view word = std::string_view(subject).substr(headerEnd, space == std::string::npos ? std::string::npos : space - headerEnd);
            const bool name = std::ranges::any_of(word.substr(1), [](const char c)
            {
                return std::isupper(static_cast<unsigned char>(c)) != 0 || std::isdigit(static_cast<unsigned char>(c)) != 0;
            });
            if (!name) subject[headerEnd] = static_cast<char>(std::tolower(static_cast<unsigned char>(subject[headerEnd])));
        }
        if (cut)
        {
            auto first = std::ranges::find_if(body, [](const std::string& line) { return !trimmed(line).empty(); });
            if (first != body.end() && std::islower(static_cast<unsigned char>(trimmed(*first).front())) != 0)
            {
                const std::string_view line = trimmed(*first);
                const std::size_t stop = line.find(". ");
                if (stop != std::string_view::npos && stop < 80) *first = std::string(line.substr(stop + 2));
                else if (line.ends_with('.') || std::ranges::count(line, ' ') < 4) first->clear();
            }
        }

        // Lines that are no prose
        const std::string subjectText = lower(trimmed(withoutHeader(subject)));
        std::vector<std::string> kept;
        std::vector<std::string> seen;
        for (auto& line : body)
        {
            const std::string_view t = trimmed(line);
            if (t.empty())
            {
                kept.push_back({});
                continue;
            }
            const std::string key = lower(trimmed(withoutHeader(t)));
            if (t == "--" || looksLikePath(t) || looksLikeHeader(t) || looksLikeCode(t) || key == subjectText
                || std::ranges::find(seen, key) != seen.end())
            {
                continue;
            }
            seen.push_back(key);
            kept.push_back(line);
        }
        // No blank line at the start or the end, at most one in a row
        std::vector<std::string> clean;
        for (auto& line : kept)
        {
            if (line.empty() && (clean.empty() || clean.back().empty())) continue;
            clean.push_back(std::move(line));
        }
        while (!clean.empty() && clean.back().empty()) clean.pop_back();

        std::string out = subject;
        if (!clean.empty())
        {
            out += "\n\n";
            for (std::size_t i = 0; i < clean.size(); ++i) out += (i ? "\n" : "") + clean[i];
        }
        return out;
    }
} // namespace gf::ai::bl
