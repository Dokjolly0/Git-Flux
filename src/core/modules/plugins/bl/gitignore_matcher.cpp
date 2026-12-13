#include "core/modules/plugins/bl/gitignore_matcher.hpp"

namespace gf::plugins::bl
{
    namespace
    {
        /// `[...]` at the start of `pattern` against `c`. `consumed` = length of the class; false when malformed.
        [[nodiscard]] bool matchClass(const std::string_view pattern, const char c, std::size_t& consumed, bool& matched)
        {
            std::size_t i = 1;
            bool negate = false;
            if (i < pattern.size() && (pattern[i] == '!' || pattern[i] == '^'))
            {
                negate = true;
                ++i;
            }
            bool found = false;
            bool first = true;
            while (i < pattern.size() && (first || pattern[i] != ']'))
            {
                first = false;
                char lo = pattern[i];
                if (lo == '\\' && i + 1 < pattern.size()) lo = pattern[++i];
                char hi = lo;
                if (i + 2 < pattern.size() && pattern[i + 1] == '-' && pattern[i + 2] != ']')
                {
                    hi = pattern[i + 2];
                    if (hi == '\\' && i + 3 < pattern.size())
                    {
                        hi = pattern[i + 3];
                        ++i;
                    }
                    i += 2;
                }
                if (static_cast<unsigned char>(c) >= static_cast<unsigned char>(lo)
                    && static_cast<unsigned char>(c) <= static_cast<unsigned char>(hi))
                {
                    found = true;
                }
                ++i;
            }
            if (i >= pattern.size()) return false; // no closing ']'
            consumed = i + 1;
            matched = found != negate;
            return true;
        }
    } // namespace

    bool GitignoreMatcher::wildmatch(std::string_view pattern, std::string_view text)
    {
        while (!pattern.empty())
        {
            const char p = pattern.front();
            if (p == '*')
            {
                const bool doubleStar = pattern.size() >= 2 && pattern[1] == '*';
                if (doubleStar)
                {
                    // "**" only crosses folders as a whole segment: at the start or after '/', and at the end or
                    // before '/'. Elsewhere it is a plain '*'.
                    std::size_t stars = 2;
                    while (stars < pattern.size() && pattern[stars] == '*') ++stars;
                    const std::string_view rest = pattern.substr(stars);
                    if (rest.empty()) return true;
                    if (rest.front() == '/')
                    {
                        const std::string_view after = rest.substr(1);
                        // Zero folders, or any number of whole folders.
                        if (wildmatch(after, text)) return true;
                        for (std::size_t i = 0; i < text.size(); ++i)
                        {
                            if (text[i] == '/' && wildmatch(after, text.substr(i + 1))) return true;
                        }
                        return false;
                    }
                }
                std::size_t stars = 1;
                while (stars < pattern.size() && pattern[stars] == '*') ++stars;
                const std::string_view rest = pattern.substr(stars);
                for (std::size_t i = 0; i <= text.size(); ++i)
                {
                    if (wildmatch(rest, text.substr(i))) return true;
                    if (i < text.size() && text[i] == '/') return false;
                }
                return false;
            }
            if (text.empty()) return false;
            if (p == '?')
            {
                if (text.front() == '/') return false;
                pattern.remove_prefix(1);
                text.remove_prefix(1);
                continue;
            }
            if (p == '[')
            {
                std::size_t consumed = 0;
                bool matched = false;
                if (matchClass(pattern, text.front(), consumed, matched))
                {
                    if (!matched || text.front() == '/') return false;
                    pattern.remove_prefix(consumed);
                    text.remove_prefix(1);
                    continue;
                }
                // Malformed class: a literal '['.
            }
            char literal = p;
            if (p == '\\' && pattern.size() >= 2)
            {
                literal = pattern[1];
                pattern.remove_prefix(1);
            }
            if (literal != text.front()) return false;
            pattern.remove_prefix(1);
            text.remove_prefix(1);
        }
        return text.empty();
    }

    bool GitignoreMatcher::addLine(std::string_view line, const std::string_view baseDirectory, const int tag)
    {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        // Trailing spaces are dropped unless escaped.
        while (!line.empty() && line.back() == ' ' && !(line.size() >= 2 && line[line.size() - 2] == '\\')) line.remove_suffix(1);
        if (line.empty() || line.front() == '#') return false;

        Rule rule;
        rule.tag = tag;
        rule.baseDirectory = std::string(baseDirectory);
        while (!rule.baseDirectory.empty() && rule.baseDirectory.back() == '/') rule.baseDirectory.pop_back();
        if (line.front() == '!')
        {
            rule.negated = true;
            line.remove_prefix(1);
        }
        else if (line.size() >= 2 && line.front() == '\\' && (line[1] == '!' || line[1] == '#'))
        {
            line.remove_prefix(1);
        }
        if (!line.empty() && line.back() == '/')
        {
            rule.directoryOnly = true;
            while (!line.empty() && line.back() == '/') line.remove_suffix(1);
        }
        if (line.empty()) return false;
        if (line.find('/') != std::string_view::npos) rule.anchored = true;
        while (!line.empty() && line.front() == '/') line.remove_prefix(1);
        if (line.empty()) return false;
        rule.pattern = std::string(line);
        rules_.push_back(std::move(rule));
        return true;
    }

    std::size_t GitignoreMatcher::addLines(const std::string_view text, const std::string_view baseDirectory, const int tag)
    {
        std::size_t added = 0;
        std::size_t start = 0;
        while (start <= text.size())
        {
            const auto end = text.find('\n', start);
            const auto line = text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
            if (addLine(line, baseDirectory, tag)) ++added;
            if (end == std::string_view::npos) break;
            start = end + 1;
        }
        return added;
    }

    int GitignoreMatcher::lastMatch(const std::string_view path, const bool isDirectory) const
    {
        for (std::size_t r = rules_.size(); r-- > 0;)
        {
            const Rule& rule = rules_[r];
            if (rule.directoryOnly && !isDirectory) continue;
            std::string_view relative = path;
            if (!rule.baseDirectory.empty())
            {
                if (path.size() <= rule.baseDirectory.size() || !path.starts_with(rule.baseDirectory)
                    || path[rule.baseDirectory.size()] != '/')
                {
                    continue;
                }
                relative = path.substr(rule.baseDirectory.size() + 1);
            }
            if (rule.anchored)
            {
                if (wildmatch(rule.pattern, relative)) return static_cast<int>(r);
            }
            else
            {
                const auto slash = relative.rfind('/');
                const auto name = slash == std::string_view::npos ? relative : relative.substr(slash + 1);
                if (wildmatch(rule.pattern, name)) return static_cast<int>(r);
            }
        }
        return -1;
    }

    bool GitignoreMatcher::isIgnored(const std::string_view path, const bool isDirectory) const
    {
        const int rule = lastMatch(path, isDirectory);
        return rule >= 0 && !rules_[static_cast<std::size_t>(rule)].negated;
    }
} // namespace gf::plugins::bl
