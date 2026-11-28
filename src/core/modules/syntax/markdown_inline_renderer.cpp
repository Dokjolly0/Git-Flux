#include "core/modules/syntax/markdown_parser.hpp"
#include "core/modules/syntax/markdown_inline_utils.hpp"
#include "core/modules/syntax/markdown_scan_utils.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace gf::core::syntax
{
    namespace
    {
        [[nodiscard]] std::string formatInlineCodeHtml(const std::string_view code)
        {
            std::string html =
                R"(<span style="background-color:#26303D;color:#A5D6FF;font-family:'Cascadia Mono','Consolas','JetBrains Mono','Courier New',monospace;">)";
            html.append("&nbsp;");
            html.append(detail::escapeInlineText(code));
            html.append("&nbsp;</span>");
            return html;
        }

        void appendAutolinkHtml(std::string& out, const std::string_view url)
        {
            out.append("<a href=\"");
            out.append(detail::escapeHrefAttr(url));
            out.append(R"(" style="color:#58A6FF;text-decoration:none;">)");
            out.append(detail::escapeInlineText(url));
            out.append("</a>");
        }

        void appendEscapedPlainChar(std::string& out, const char c)
        {
            switch (c)
            {
            case '&': out.append("&amp;"); break;
            case '<': out.append("&lt;"); break;
            case '>': out.append("&gt;"); break;
            case '"': out.append("&quot;"); break;
            default: out.push_back(c); break;
            }
        }

        bool tryRenderInlineHtmlTag(std::string& out, const std::string_view text, std::size_t& i)
        {
            const auto gt = text.find('>', i + 1);
            if (gt == std::string_view::npos || gt - i >= 120)
            {
                return false;
            }

            static constexpr std::array<std::pair<std::string_view, std::string_view>, 18> kInlineTagReplacements = {{
                {"<br>", "<br/>"},
                {"<br/>", "<br/>"},
                {"<br />", "<br/>"},
                {"<b>", "<b>"},
                {"<strong>", "<b>"},
                {"</b>", "</b>"},
                {"</strong>", "</b>"},
                {"<i>", "<i>"},
                {"<em>", "<i>"},
                {"</i>", "</i>"},
                {"</em>", "</i>"},
                {"<s>", "<s>"},
                {"<del>", "<s>"},
                {"</s>", "</s>"},
                {"</del>", "</s>"},
                {"<code>", R"(<span style="background-color:#26303D;color:#A5D6FF;font-family:'Cascadia Mono','Consolas','JetBrains Mono','Courier New',monospace;">&nbsp;)"},
                {"<kbd>", R"(<span style="background-color:#26303D;color:#A5D6FF;font-family:'Cascadia Mono','Consolas','JetBrains Mono','Courier New',monospace;">&nbsp;)"},
                {"</code>", "&nbsp;</span>"},
            }};

            const std::string tagLower = core::toLowerAscii(text.substr(i, gt - i + 1));
            for (const auto& [tag, replacement] : kInlineTagReplacements)
            {
                if (tagLower == tag)
                {
                    out.append(replacement);
                    i = gt + 1;
                    return true;
                }
            }
            if (tagLower == "</kbd>")
            {
                out.append("&nbsp;</span>");
                i = gt + 1;
                return true;
            }
            if (tagLower == "</div>" || tagLower == "</center>" || tagLower == "<center>" ||
                tagLower.starts_with("<div") || tagLower.starts_with("<summary") || tagLower == "</summary>")
            {
                i = gt + 1;
                return true;
            }
            return false;
        }

        /// Handles `<...>` tokens (HTML comments, angle autolinks, inline HTML tags). Sets `stopScan` on unterminated comment.
        bool tryRenderAngleToken(std::string& out,
                                 const std::string_view text,
                                 std::size_t& i,
                                 bool& stopScan)
        {
            if (const auto comment = detail::scanHtmlCommentSpan(text, i))
            {
                if (!comment->terminated)
                {
                    stopScan = true;
                    return true;
                }
                i = comment->endPos;
                return true;
            }

            if (const auto gt = detail::scanAngleHttpAutolinkGt(text, i))
            {
                appendAutolinkHtml(out, text.substr(i + 1, *gt - (i + 1)));
                i = *gt + 1;
                return true;
            }

            return tryRenderInlineHtmlTag(out, text, i);
        }

        [[nodiscard]] std::string renderInlineHtmlImpl(std::string_view text) noexcept;

        /// Handles `[label](url)`, `![alt](url)`, `**bold**` / `__bold__`, `*italic*`, and `~~strike~~`.
        bool tryRenderBracketOrStyledSpan(std::string& out, const std::string_view text, std::size_t& i)
        {
            const std::size_t n = text.size();
            const char c = text[i];

            if (c == '[' || (c == '!' && i + 1 < n && text[i + 1] == '['))
            {
                if (const auto link = detail::parseBracketLink(text, i))
                {
                    if (link->isImage)
                    {
                        out.append(R"(<span style="background-color:#1F6FEB;color:#FFFFFF;font-weight:bold;">&nbsp;)");
                        out.append(detail::escapeInlineText(link->label.empty() ? std::string_view("image") : link->label));
                        out.append("&nbsp;</span>");
                    }
                    else
                    {
                        out.append("<a href=\"");
                        out.append(detail::escapeHrefAttr(link->url));
                        out.append(R"(" style="color:#58A6FF;text-decoration:none;">)");
                        out.append(renderInlineHtmlImpl(link->label));
                        out.append("</a>");
                    }
                    i = link->endPos;
                    return true;
                }
            }

            if (c == '*' || c == '_')
            {
                const char delim[2] = {c, c};
                if (const auto closePos = detail::scanDelimitedDoubleSpan(text, i, std::string_view(delim, 2), true))
                {
                    out.append(R"(<b style="color:#F0F6FC;">)");
                    out.append(renderInlineHtmlImpl(text.substr(i + 2, *closePos - (i + 2))));
                    out.append("</b>");
                    i = *closePos + 2;
                    return true;
                }
            }

            if (c == '*' && !(i + 1 < n && text[i + 1] == '*') && i + 1 < n && !isAsciiWhitespace(text[i + 1]))
            {
                if (const auto closePos = detail::findClosingItalicAsterisk(text, i);
                    closePos != std::string_view::npos)
                {
                    out.append("<i>");
                    out.append(renderInlineHtmlImpl(text.substr(i + 1, closePos - (i + 1))));
                    out.append("</i>");
                    i = closePos + 1;
                    return true;
                }
            }

            if (const auto closePos = detail::scanDelimitedDoubleSpan(text, i, "~~", false))
            {
                out.append(R"(<s style="color:#8B949E;">)");
                out.append(renderInlineHtmlImpl(text.substr(i + 2, *closePos - (i + 2))));
                out.append("</s>");
                i = *closePos + 2;
                return true;
            }

            return false;
        }

        [[nodiscard]] std::string renderInlineHtmlImpl(const std::string_view text) noexcept
        {
            std::string out;
            out.reserve(text.size() * 2 + 16);

            const std::size_t n = text.size();
            std::size_t i = 0;

            while (i < n)
            {
                const auto uc = static_cast<unsigned char>(text[i]);
                const char c = text[i];

                if (uc >= 0x80)
                {
                    const std::size_t start = i;
                    i = detail::scanUtf8RunEnd(text, i);
                    out.append(text.substr(start, i - start));
                    continue;
                }

                if (c == '\\' && i + 1 < n)
                {
                    out.append(detail::escapeInlineText(text.substr(i + 1, 1)));
                    i += 2;
                    continue;
                }

                if (c == '`')
                {
                    if (const auto span = detail::scanInlineCodeSpan(text, i); span.found)
                    {
                        out.append(formatInlineCodeHtml(text.substr(span.contentStart, span.contentEnd - span.contentStart)));
                        i = span.closeEnd;
                    }
                    else
                    {
                        out.append(text.substr(i, span.tickLen));
                        i = span.contentStart;
                    }
                    continue;
                }

                if (c == '<')
                {
                    bool stopScan = false;
                    if (tryRenderAngleToken(out, text, i, stopScan))
                    {
                        if (stopScan) break;
                        continue;
                    }
                }

                if (c == 'h' && (text.substr(i).starts_with("https://") || text.substr(i).starts_with("http://")) &&
                    (i == 0 || isAsciiWhitespace(text[i - 1]) || text[i - 1] == '('))
                {
                    const std::size_t start = i;
                    i = detail::scanBareHttpUrlEnd(text, i, false);
                    appendAutolinkHtml(out, text.substr(start, i - start));
                    continue;
                }

                if (tryRenderBracketOrStyledSpan(out, text, i))
                {
                    continue;
                }

                appendEscapedPlainChar(out, c);
                ++i;
            }

            return out;
        }
    } // namespace

    std::string MarkdownParser::toGithubSlug(const std::string_view headingText) noexcept
    {
        const std::string plain = detail::stripMarkupToPlainText(headingText);
        const std::string_view sv = core::trim(plain);

        std::string slug;
        slug.reserve(sv.size());

        std::size_t i = 0;
        const std::size_t n = sv.size();
        bool started = false;
        while (i < n)
        {
            if (const auto uc = static_cast<unsigned char>(sv[i]); uc >= 0x80)
            {
                const std::size_t seqLen = core::utf8SeqLen(uc);
                const std::size_t clampedLen = std::min(seqLen, n - i);
                if (clampedLen == 2)
                {
                    // Keep 2-byte UTF-8 letters (e.g. accented Latin characters)
                    const unsigned char b1 = uc;
                    if (const unsigned char b2 = i + 1 < n ? static_cast<unsigned char>(sv[i + 1]) : 0;
                        b1 == 0xC3 && b2 >= 0x80 && b2 <= 0x9E && b2 != 0x97)
                    {
                        slug.push_back(static_cast<char>(b1));
                        slug.push_back(static_cast<char>(b2 + 0x20));
                    }
                    else
                    {
                        slug.append(sv.substr(i, clampedLen));
                    }
                    started = true;
                }
                // Skip 3-byte / 4-byte symbols & emojis (e.g. ⚡, 🏛️) like GitHub anchors do
                i += clampedLen;
                continue;
            }

            if (const char c = sv[i]; (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')
            {
                slug.push_back(c);
                started = true;
            }
            else if (c >= 'A' && c <= 'Z')
            {
                slug.push_back(core::toLowerAsciiChar(c));
                started = true;
            }
            else if (c == ' ')
            {
                if (started)
                {
                    slug.push_back('-');
                }
            }
            ++i;
        }

        while (!slug.empty() && slug.back() == '-')
        {
            slug.pop_back();
        }
        return slug;
    }

    std::string MarkdownParser::renderInlineHtml(const std::string_view text) noexcept
    {
        return renderInlineHtmlImpl(text);
    }
} // namespace gf::core::syntax
