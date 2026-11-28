#include "core/modules/syntax/syntax_highlighter.hpp"
#include "core/modules/syntax/markdown_scan_utils.hpp"
#include "core/shared/string_utils.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace gf::core::syntax
{
    namespace
    {
        [[nodiscard]] constexpr bool asciiIsDigit(const char c) noexcept
        {
            return c >= '0' && c <= '9';
        }

        [[nodiscard]] constexpr bool isMarkdownUrlBoundaryIdent(const char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '_' || c == '$';
        }

        void pushMergedToken(std::vector<Token>& tokens, const TokenType type, const std::string_view slice)
        {
            if (slice.empty()) return;
            if (!tokens.empty() && tokens.back().type == type && type != TokenType::Whitespace)
            {
                tokens.back().text.append(slice);
            }
            else
            {
                tokens.push_back({.type = type, .text = std::string(slice)});
            }
        }

        void appendMarkdownInlineTokens(std::vector<Token>& tokens,
                                        std::string_view text,
                                        TokenType defaultType,
                                        bool highlightTablePipes);

        /// Consumes HTML comments (`<!-- ... -->`) and angle or bare HTTP(S) autolinks.
        bool tryConsumeMarkdownCommentOrAutolink(std::vector<Token>& tokens,
                                                 const std::string_view text,
                                                 std::size_t& i)
        {
            if (const auto comment = detail::scanHtmlCommentSpan(text, i))
            {
                tokens.push_back({
                    .type = TokenType::Comment,
                    .text = std::string(text.substr(i, comment->endPos - i))
                });
                i = comment->endPos;
                return true;
            }

            if (const auto gt = detail::scanAngleHttpAutolinkGt(text, i))
            {
                tokens.push_back({.type = TokenType::Punctuation, .text = "<"});
                tokens.push_back({
                    .type = TokenType::MarkdownLink,
                    .text = std::string(text.substr(i + 1, *gt - (i + 1)))
                });
                tokens.push_back({.type = TokenType::Punctuation, .text = ">"});
                i = *gt + 1;
                return true;
            }

            if (text[i] == 'h' &&
                (text.substr(i).starts_with("https://") || text.substr(i).starts_with("http://")) &&
                (i == 0 || !isMarkdownUrlBoundaryIdent(text[i - 1])))
            {
                const std::size_t start = i;
                i = detail::scanBareHttpUrlEnd(text, i, true);
                tokens.push_back({
                    .type = TokenType::MarkdownLink,
                    .text = std::string(text.substr(start, i - start))
                });
                return true;
            }

            return false;
        }

        /// Consumes links/images, bold (`**...**`), italic (`*...*`), strikethrough, and short inline HTML tags.
        bool tryConsumeMarkdownLinkOrStyledSpan(std::vector<Token>& tokens,
                                                const std::string_view text,
                                                std::size_t& i)
        {
            const std::size_t n = text.size();
            const char c = text[i];

            if ((c == '!' && i + 1 < n && text[i + 1] == '[') || c == '[')
            {
                if (const auto span = detail::scanBracketLinkSpan(text, i))
                {
                    tokens.push_back({.type = TokenType::Punctuation, .text = span->isImage ? "![" : "["});
                    if (span->label.find("![") != std::string_view::npos)
                    {
                        appendMarkdownInlineTokens(tokens, span->label, TokenType::MarkdownLink, false);
                    }
                    else
                    {
                        tokens.push_back({.type = TokenType::MarkdownLink, .text = std::string(span->label)});
                    }
                    tokens.push_back({.type = TokenType::Punctuation, .text = "]("});
                    tokens.push_back({.type = TokenType::Comment, .text = std::string(span->rawUrl)});
                    tokens.push_back({.type = TokenType::Punctuation, .text = ")"});
                    i = span->parenClose + 1;
                    return true;
                }
            }

            if (const auto endPos = detail::scanDelimitedDoubleSpan(text, i, "**", true))
            {
                tokens.push_back({
                    .type = TokenType::MarkdownBold,
                    .text = std::string(text.substr(i, *endPos + 2 - i))
                });
                i = *endPos + 2;
                return true;
            }

            if (c == '*' && !(i + 1 < n && text[i + 1] == '*') && i + 1 < n && !isAsciiWhitespace(text[i + 1]))
            {
                if (const auto endPos = detail::findClosingItalicAsterisk(text, i);
                    endPos != std::string_view::npos)
                {
                    tokens.push_back({
                        .type = TokenType::MarkdownItalic,
                        .text = std::string(text.substr(i, endPos + 1 - i))
                    });
                    i = endPos + 1;
                    return true;
                }
            }

            if (const auto endPos = detail::scanDelimitedDoubleSpan(text, i, "~~", false))
            {
                tokens.push_back({
                    .type = TokenType::Comment,
                    .text = std::string(text.substr(i, *endPos + 2 - i))
                });
                i = *endPos + 2;
                return true;
            }

            if (c == '<' && i + 1 < n &&
                ((text[i + 1] >= 'a' && text[i + 1] <= 'z') || (text[i + 1] >= 'A' && text[i + 1] <= 'Z') ||
                 text[i + 1] == '/'))
            {
                if (const auto gt = text.find('>', i + 1); gt != std::string_view::npos && gt - i < 80)
                {
                    tokens.push_back({
                        .type = TokenType::Comment,
                        .text = std::string(text.substr(i, gt + 1 - i))
                    });
                    i = gt + 1;
                    return true;
                }
            }

            return false;
        }

        void consumeMarkdownPlainProseRun(std::vector<Token>& tokens,
                                          const std::string_view text,
                                          const TokenType defaultType,
                                          const bool highlightTablePipes,
                                          std::size_t& i)
        {
            const std::size_t n = text.size();
            const std::size_t plainStart = i;
            ++i;
            while (i < n)
            {
                if (static_cast<unsigned char>(text[i]) >= 0x80)
                {
                    i = detail::scanUtf8RunEnd(text, i);
                    continue;
                }
                if (const char nc = text[i];
                    nc == ' ' || nc == '\t' || nc == '\\' || nc == '`' || nc == '*' ||
                    nc == '~' || nc == '<' || nc == '[' || (nc == '!' && i + 1 < n && text[i + 1] == '[') ||
                    (highlightTablePipes && nc == '|') ||
                    (nc == 'h' && (text.substr(i).starts_with("https://") || text.substr(i).starts_with("http://"))))
                {
                    break;
                }
                ++i;
            }
            pushMergedToken(tokens, defaultType, text.substr(plainStart, i - plainStart));
        }

        void appendMarkdownInlineTokens(std::vector<Token>& tokens,
                                        const std::string_view text,
                                        const TokenType defaultType,
                                        const bool highlightTablePipes)
        {
            const std::size_t n = text.size();
            std::size_t i = 0;

            while (i < n)
            {
                const auto uc = static_cast<unsigned char>(text[i]);
                const char c = text[i];

                if (uc < 0x80 && (c == ' ' || c == '\t'))
                {
                    const std::size_t start = i;
                    while (i < n && (text[i] == ' ' || text[i] == '\t')) ++i;
                    tokens.push_back({.type = TokenType::Whitespace, .text = std::string(text.substr(start, i - start))});
                    continue;
                }

                if (uc >= 0x80)
                {
                    const std::size_t start = i;
                    i = detail::scanUtf8RunEnd(text, i);
                    pushMergedToken(tokens, defaultType, text.substr(start, i - start));
                    continue;
                }

                if (c == '\\' && i + 1 < n)
                {
                    pushMergedToken(tokens, defaultType, text.substr(i, 2));
                    i += 2;
                    continue;
                }

                if (highlightTablePipes && c == '|')
                {
                    tokens.push_back({.type = TokenType::MarkdownMarker, .text = "|"});
                    ++i;
                    continue;
                }

                if (c == '`')
                {
                    if (const auto span = detail::scanInlineCodeSpan(text, i); span.found)
                    {
                        tokens.push_back({
                            .type = TokenType::MarkdownCode,
                            .text = std::string(text.substr(i, span.closeEnd - i))
                        });
                        i = span.closeEnd;
                    }
                    else
                    {
                        pushMergedToken(tokens, defaultType, text.substr(i, span.tickLen));
                        i = span.contentStart;
                    }
                    continue;
                }

                if (tryConsumeMarkdownCommentOrAutolink(tokens, text, i) ||
                    tryConsumeMarkdownLinkOrStyledSpan(tokens, text, i))
                {
                    continue;
                }

                consumeMarkdownPlainProseRun(tokens, text, defaultType, highlightTablePipes, i);
            }
        }

        void tokenizeMarkdownFenceBody(const std::string_view line,
                                       const std::size_t wsEnd,
                                       const std::string_view trimmed,
                                       MarkdownLineState& state,
                                       std::vector<Token>& tokens) noexcept
        {
            if (const auto closeFence = detail::matchFenceClose(line, state.fenceChar, state.fenceLength))
            {
                if (closeFence->wsEnd > 0)
                {
                    tokens.push_back({.type = TokenType::Whitespace, .text = std::string(line.substr(0, closeFence->wsEnd))});
                }
                tokens.push_back({
                    .type = TokenType::MarkdownMarker,
                    .text = std::string(trimmed.substr(0, closeFence->fenceLen))
                });
                if (closeFence->fenceLen < trimmed.size())
                {
                    tokens.push_back({
                        .type = TokenType::Whitespace,
                        .text = std::string(trimmed.substr(closeFence->fenceLen))
                    });
                }
                state.inCodeFence = false;
                state.fenceLength = 0;
                state.fenceLanguage = Language::Unknown;
                return;
            }

            if (state.fenceLanguage != Language::Unknown)
            {
                tokens = SyntaxHighlighter::tokenize(line, state.fenceLanguage);
                return;
            }

            // Plain code fence / tree diagram / ASCII art -> keep UTF-8 plain text completely intact
            if (wsEnd > 0)
            {
                tokens.push_back({.type = TokenType::Whitespace, .text = std::string(line.substr(0, wsEnd))});
            }
            if (!trimmed.empty())
            {
                tokens.push_back({.type = TokenType::PlainText, .text = std::string(trimmed)});
            }
        }

        void tokenizeMarkdownBlockquote(const std::string_view trimmed, std::vector<Token>& tokens) noexcept
        {
            std::size_t qIdx = 0;
            while (qIdx < trimmed.size() && trimmed[qIdx] == '>')
            {
                tokens.push_back({.type = TokenType::MarkdownMarker, .text = ">"});
                ++qIdx;
                if (qIdx < trimmed.size() && trimmed[qIdx] == ' ')
                {
                    tokens.push_back({.type = TokenType::Whitespace, .text = " "});
                    ++qIdx;
                }
            }
            std::string_view qRest = trimmed.substr(qIdx);
            for (const std::string_view alert : {"[!NOTE]", "[!TIP]", "[!IMPORTANT]", "[!WARNING]", "[!CAUTION]"})
            {
                if (qRest.starts_with(alert))
                {
                    tokens.push_back({.type = TokenType::Preprocessor, .text = std::string(alert)});
                    qRest.remove_prefix(alert.size());
                    break;
                }
            }
            appendMarkdownInlineTokens(tokens, qRest, TokenType::MarkdownQuote, false);
        }

        void tokenizeMarkdownListMarkerAndBody(const std::string_view trimmed,
                                               const std::size_t markerEnd,
                                               const bool allowTaskCheckbox,
                                               std::vector<Token>& tokens) noexcept
        {
            tokens.push_back({.type = TokenType::MarkdownMarker, .text = std::string(trimmed.substr(0, markerEnd))});
            std::size_t afterMarker = markerEnd;
            while (afterMarker < trimmed.size() && (trimmed[afterMarker] == ' ' || trimmed[afterMarker] == '\t'))
            {
                ++afterMarker;
            }
            tokens.push_back({
                .type = TokenType::Whitespace,
                .text = std::string(trimmed.substr(markerEnd, afterMarker - markerEnd))
            });
            std::string_view itemRest = trimmed.substr(afterMarker);
            if (allowTaskCheckbox && itemRest.size() >= 4 && itemRest[0] == '[' && itemRest[2] == ']' &&
                (itemRest[1] == ' ' || itemRest[1] == 'x' || itemRest[1] == 'X') &&
                (itemRest[3] == ' ' || itemRest[3] == '\t'))
            {
                tokens.push_back({.type = TokenType::Preprocessor, .text = std::string(itemRest.substr(0, 3))});
                itemRest.remove_prefix(3);
            }
            appendMarkdownInlineTokens(tokens, itemRest, TokenType::PlainText, false);
        }
    } // namespace

    std::vector<Token> SyntaxHighlighter::tokenizeMarkdownLine(const std::string_view line,
                                                               MarkdownLineState& state) noexcept
    {
        std::vector<Token> tokens;
        if (line.empty()) return tokens;

        const auto [wsEnd, wsColumns] = detail::scanLeadingIndent(line);
        const std::string_view trimmed = line.substr(wsEnd);

        if (state.inCodeFence)
        {
            tokenizeMarkdownFenceBody(line, wsEnd, trimmed, state, tokens);
            return tokens;
        }

        if (const auto openFence = detail::matchFenceOpen(line))
        {
            if (openFence->wsEnd > 0)
            {
                tokens.push_back({.type = TokenType::Whitespace, .text = std::string(line.substr(0, openFence->wsEnd))});
            }
            tokens.push_back({.type = TokenType::MarkdownMarker, .text = std::string(trimmed.substr(0, openFence->fenceLen))});
            if (!openFence->infoRaw.empty())
            {
                tokens.push_back({.type = TokenType::Type, .text = std::string(openFence->infoRaw)});
            }
            state.inCodeFence = true;
            state.fenceChar = openFence->fenceChar;
            state.fenceLength = openFence->fenceLen;
            state.fenceLanguage = LanguageDetector::fromCodeFenceInfo(openFence->infoRaw);
            return tokens;
        }

        if (wsEnd > 0)
        {
            tokens.push_back({.type = TokenType::Whitespace, .text = std::string(line.substr(0, wsEnd))});
        }
        if (trimmed.empty()) return tokens;

        if (wsColumns <= 3)
        {
            if (const auto hashCount = detail::matchAtxHeadingHashes(trimmed))
            {
                tokens.push_back({.type = TokenType::MarkdownMarker, .text = std::string(trimmed.substr(0, *hashCount))});
                appendMarkdownInlineTokens(tokens, trimmed.substr(*hashCount), TokenType::MarkdownHeading, false);
                return tokens;
            }
            if (detail::isThematicBreakLine(trimmed))
            {
                tokens.push_back({.type = TokenType::Comment, .text = std::string(trimmed)});
                return tokens;
            }
            if (trimmed[0] == '>')
            {
                tokenizeMarkdownBlockquote(trimmed, tokens);
                return tokens;
            }
        }

        if (trimmed.size() >= 2 && (trimmed[0] == '-' || trimmed[0] == '*' || trimmed[0] == '+') &&
            (trimmed[1] == ' ' || trimmed[1] == '\t'))
        {
            tokenizeMarkdownListMarkerAndBody(trimmed, 1, true, tokens);
            return tokens;
        }

        if (asciiIsDigit(trimmed[0]))
        {
            std::size_t d = 0;
            while (d < trimmed.size() && d < 9 && asciiIsDigit(trimmed[d])) ++d;
            if (d < trimmed.size() && (trimmed[d] == '.' || trimmed[d] == ')') &&
                d + 1 < trimmed.size() && (trimmed[d + 1] == ' ' || trimmed[d + 1] == '\t'))
            {
                tokenizeMarkdownListMarkerAndBody(trimmed, d + 1, false, tokens);
                return tokens;
            }
        }

        const bool isTableRow = trimmed[0] == '|';
        appendMarkdownInlineTokens(tokens, trimmed, TokenType::PlainText, isTableRow);
        return tokens;
    }

    std::vector<MarkdownLineState> SyntaxHighlighter::computeMarkdownLineStates(const std::string_view content) noexcept
    {
        std::vector<MarkdownLineState> preLineStates;
        if (content.empty())
        {
            return preLineStates;
        }

        MarkdownLineState state{};
        std::size_t pos = 0;
        while (pos <= content.size())
        {
            preLineStates.push_back(state);
            if (pos == content.size())
            {
                break;
            }
            const auto nl = content.find('\n', pos);
            std::string_view rawLine = nl == std::string_view::npos
                                           ? content.substr(pos)
                                           : content.substr(pos, nl - pos);
            if (!rawLine.empty() && rawLine.back() == '\r')
            {
                rawLine.remove_suffix(1);
            }
            (void)tokenizeMarkdownLine(rawLine, state);
            if (nl == std::string_view::npos)
            {
                break;
            }
            pos = nl + 1;
        }
        return preLineStates;
    }
} // namespace gf::core::syntax
