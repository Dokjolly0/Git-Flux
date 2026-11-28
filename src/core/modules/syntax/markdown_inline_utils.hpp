#pragma once

#include "core/modules/syntax/markdown_scan_utils.hpp"
#include "core/shared/html_utils.hpp"
#include "core/shared/string_utils.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace gf::core::syntax::detail
{
    [[nodiscard]] inline std::string escapeInlineText(const std::string_view text)
    {
        return core::escapeHtmlBasic(text);
    }

    [[nodiscard]] inline std::string escapeHrefAttr(const std::string_view url)
    {
        std::string out;
        out.reserve(url.size() + 8);
        for (const char c : url)
        {
            if (c == '"') out.append("%22");
            else if (c == '&') out.append("&amp;");
            else if (c == '<') out.append("%3C");
            else if (c == '>') out.append("%3E");
            else out.push_back(c);
        }
        return out;
    }

    struct BracketLink
    {
        bool isImage = false;
        std::string_view label;
        std::string_view url;
        std::size_t endPos = 0;
    };

    [[nodiscard]] inline std::optional<BracketLink> parseBracketLink(const std::string_view sv,
                                                                     const std::size_t startPos) noexcept
    {
        const auto span = scanBracketLinkSpan(sv, startPos);
        if (!span) return std::nullopt;

        std::string_view urlPart = core::trim(span->rawUrl);
        // Strip optional link title `url "title"`
        if (!urlPart.empty() && urlPart.front() == '<')
        {
            if (const auto gt = urlPart.find('>'); gt != std::string_view::npos)
            {
                urlPart = urlPart.substr(1, gt - 1);
            }
        }
        else if (const auto sp = urlPart.find(' '); sp != std::string_view::npos)
        {
            urlPart = core::trim(urlPart.substr(0, sp));
        }

        return BracketLink{
            .isImage = span->isImage,
            .label = span->label,
            .url = urlPart,
            .endPos = span->parenClose + 1
        };
    }

    [[nodiscard]] inline std::string stripMarkupToPlainText(const std::string_view text)
    {
        std::string out;
        out.reserve(text.size());
        std::size_t i = 0;
        const std::size_t n = text.size();

        while (i < n)
        {
            const char c = text[i];
            if (c == '\\' && i + 1 < n)
            {
                out.push_back(text[i + 1]);
                i += 2;
                continue;
            }
            if (c == '<')
            {
                if (const auto gt = text.find('>', i + 1); gt != std::string_view::npos && gt - i < 80)
                {
                    i = gt + 1;
                    continue;
                }
            }
            if (c == '`')
            {
                ++i;
                continue;
            }
            if ((c == '*' || c == '~') && i + 1 < n && text[i + 1] == c)
            {
                i += 2;
                continue;
            }
            if (c == '*')
            {
                ++i;
                continue;
            }
            if (c == '[' || (c == '!' && i + 1 < n && text[i + 1] == '['))
            {
                if (const auto link = parseBracketLink(text, i))
                {
                    out.append(stripMarkupToPlainText(link->label));
                    i = link->endPos;
                    continue;
                }
            }
            out.push_back(c);
            ++i;
        }
        return out;
    }
} // namespace gf::core::syntax::detail
