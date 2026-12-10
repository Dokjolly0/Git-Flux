#pragma once

#include <string>
#include <string_view>

namespace gf::git::bl
{
    /// Decodes a path as git prints it. Git wraps a path in double quotes and C-escapes it when it contains
    /// '"', '\', control characters (tab, newline...) or, with core.quotepath=true, bytes >= 0x80 (written
    /// as octal "\303\250" for "è"). Unquoted input is returned unchanged; escapes are decoded to the raw
    /// bytes, so UTF-8 names come back as UTF-8.
    [[nodiscard]] inline std::string unquoteGitPath(std::string_view path)
    {
        if (path.size() < 2 || path.front() != '"' || path.back() != '"')
        {
            return std::string(path);
        }
        path.remove_prefix(1);
        path.remove_suffix(1);

        std::string out;
        out.reserve(path.size());
        for (std::size_t i = 0; i < path.size(); ++i)
        {
            const char c = path[i];
            if (c != '\\' || i + 1 >= path.size())
            {
                out.push_back(c);
                continue;
            }
            const char e = path[++i];
            switch (e)
            {
            case 'a': out.push_back('\a'); break;
            case 'b': out.push_back('\b'); break;
            case 't': out.push_back('\t'); break;
            case 'n': out.push_back('\n'); break;
            case 'v': out.push_back('\v'); break;
            case 'f': out.push_back('\f'); break;
            case 'r': out.push_back('\r'); break;
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            default:
                if (e >= '0' && e <= '3' && i + 2 < path.size() && path[i + 1] >= '0' && path[i + 1] <= '7' &&
                    path[i + 2] >= '0' && path[i + 2] <= '7')
                {
                    const int value = (e - '0') * 64 + (path[i + 1] - '0') * 8 + (path[i + 2] - '0');
                    out.push_back(static_cast<char>(static_cast<unsigned char>(value)));
                    i += 2;
                }
                else
                {
                    out.push_back('\\'); // unknown escape: keep it as written
                    out.push_back(e);
                }
            }
        }
        return out;
    }
} // namespace gf::git::bl
