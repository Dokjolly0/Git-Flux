#include "core/modules/syntax/syntax_highlighter.hpp"
#include "core/modules/syntax/markdown_scan_utils.hpp"
#include "core/modules/syntax/syntax_keywords.hpp"
#include "core/shared/html_utils.hpp"
#include "core/shared/string_utils.hpp"

#include <algorithm>
#include <string_view>

namespace gf::core::syntax
{
    namespace
    {
        using namespace detail;
        // ==============================================================================
        // ASCII & UTF-8 SAFE HELPERS
        // ==============================================================================

        [[nodiscard]] constexpr bool asciiIsSpace(const char c) noexcept
        {
            return isAsciiWhitespace(c);
        }

        [[nodiscard]] constexpr bool asciiIsDigit(const char c) noexcept
        {
            return c >= '0' && c <= '9';
        }

        [[nodiscard]] constexpr bool asciiIsXDigit(const char c) noexcept
        {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        }

        [[nodiscard]] constexpr char asciiToLower(const char c) noexcept
        {
            return core::toLowerAsciiChar(c);
        }

        [[nodiscard]] std::size_t clampUtf8Boundary(const std::string_view text, const std::size_t maxBytes) noexcept
        {
            if (text.size() <= maxBytes)
            {
                return text.size();
            }
            std::size_t end = maxBytes;
            while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
            {
                --end;
            }
            return end;
        }

        // ==============================================================================
        // KEYWORD & TYPE DICTIONARIES
        // ==============================================================================

        bool isIdentStart(const char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
        }

        bool isIdentChar(const char c) noexcept
        {
            return isIdentStart(c) || (c >= '0' && c <= '9');
        }

        bool isPascalCase(const std::string_view sv) noexcept
        {
            if (sv.empty() || sv[0] < 'A' || sv[0] > 'Z') return false;
            bool hasLower = false;
            for (const char c : sv)
            {
                if (c >= 'a' && c <= 'z')
                {
                    hasLower = true;
                    break;
                }
            }
            return hasLower;
        }

        bool isAllCapsConstant(const std::string_view sv) noexcept
        {
            if (sv.size() < 2) return false;
            for (const char c : sv)
            {
                if (c >= 'a' && c <= 'z') return false;
            }
            return sv[0] >= 'A' && sv[0] <= 'Z';
        }

        [[nodiscard]] std::string_view tokenColor(const TokenType type) noexcept
        {
            switch (type)
            {
            case TokenType::Keyword: return "#C678DD";
            case TokenType::Type: return "#E5C07B";
            case TokenType::Function: return "#61AFEF";
            case TokenType::Variable: return "#E06C75";
            case TokenType::String: return "#98C379";
            case TokenType::Number: return "#D19A66";
            case TokenType::Comment: return "#7F848E";
            case TokenType::Preprocessor: return "#E06C75";
            case TokenType::Property: return "#E5C07B";
            case TokenType::Constant: return "#D19A66";
            case TokenType::Operator: return "#56B6C2";
            case TokenType::Punctuation: return "#ABB2BF";
            case TokenType::MarkdownHeading: return "#79C0FF";
            case TokenType::MarkdownMarker: return "#FF7B72";
            case TokenType::MarkdownBold: return "#F0F6FC";
            case TokenType::MarkdownItalic: return "#D2A8FF";
            case TokenType::MarkdownCode: return "#A5D6FF";
            case TokenType::MarkdownLink: return "#58A6FF";
            case TokenType::MarkdownQuote: return "#8B949E";
            case TokenType::PlainText:
            case TokenType::Whitespace:
            default: return "#ABB2BF";
            }
        }

        void appendStyledTokenSpan(std::string& html,
                                   const TokenType type,
                                   const std::string_view escaped)
        {
            if (type == TokenType::Whitespace || type == TokenType::PlainText)
            {
                html.append(escaped);
                return;
            }

            html.append("<span style=\"color:");
            html.append(tokenColor(type));

            if (type == TokenType::Keyword ||
                type == TokenType::MarkdownHeading ||
                type == TokenType::MarkdownMarker ||
                type == TokenType::MarkdownBold)
            {
                html.append(";font-weight:bold");
            }
            else if (type == TokenType::Type)
            {
                html.append(";font-weight:600");
            }
            else if (type == TokenType::Comment ||
                type == TokenType::MarkdownItalic ||
                type == TokenType::MarkdownQuote)
            {
                html.append(";font-style:italic");
            }
            html.append(";\">");
            html.append(escaped);
            html.append("</span>");
        }

        void appendStyledTokenFont(std::string& html,
                                   const TokenType type,
                                   const std::string_view escaped)
        {
            if (type == TokenType::Whitespace || type == TokenType::PlainText)
            {
                html.append(escaped);
                return;
            }

            const bool isBold = (type == TokenType::Keyword ||
                                 type == TokenType::Type ||
                                 type == TokenType::MarkdownHeading ||
                                 type == TokenType::MarkdownMarker ||
                                 type == TokenType::MarkdownBold);
            const bool isItalic = (type == TokenType::Comment ||
                                   type == TokenType::MarkdownItalic ||
                                   type == TokenType::MarkdownQuote);

            html.append("<font color=\"");
            html.append(tokenColor(type));
            html.append("\">");
            if (isBold) html.append("<b>");
            if (isItalic) html.append("<i>");
            html.append(escaped);
            if (isItalic) html.append("</i>");
            if (isBold) html.append("</b>");
            html.append("</font>");
        }

        std::string renderTokensToStyledText(const std::vector<Token>& tokens) noexcept
        {
            std::string html;
            std::size_t estSize = 0;
            for (const auto& [type, text] : tokens) estSize += text.size() * 2;
            html.reserve(estSize + 32);

            bool atLineStart = true;
            for (const auto& [type, text] : tokens)
            {
                const std::string escaped = core::escapeHtmlWrapFriendly(text, atLineStart);
                if (!text.empty()) atLineStart = false;
                appendStyledTokenFont(html, type, escaped);
            }
            return html;
        }

        std::string renderTokensToHtml(const std::vector<Token>& tokens) noexcept
        {
            std::string html;
            std::size_t estSize = 0;
            for (const auto& [type, text] : tokens) estSize += text.size() * 2;
            html.reserve(estSize + 16);

            bool isFirstToken = true;
            for (const auto& [type, text] : tokens)
            {
                const bool atLineStart = isFirstToken;
                isFirstToken = false;

                appendStyledTokenSpan(html, type, core::escapeHtmlWrapFriendly(text, atLineStart));
            }

            return html;
        }
    } // namespace

    std::string SyntaxHighlighter::escapeHtml(const std::string_view text) noexcept
    {
        return core::escapeHtmlStrictSpaces(text);
    }

    namespace
    {
        [[nodiscard]] std::vector<Token> tokenizePlainTextUtf8(const std::string_view line) noexcept
        {
            std::vector<Token> tokens;
            const std::size_t n = line.size();
            std::size_t i = 0;
            while (i < n)
            {
                if (line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n')
                {
                    const std::size_t start = i;
                    while (i < n && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n')) ++i;
                    tokens.push_back({.type = TokenType::Whitespace, .text = std::string(line.substr(start, i - start))});
                }
                else
                {
                    const std::size_t start = i;
                    while (i < n && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' && line[i] != '\n')
                    {
                        const auto uc = static_cast<unsigned char>(line[i]);
                        i = uc >= 0x80 ? std::min(n, i + core::utf8SeqLen(uc)) : (i + 1);
                    }
                    tokens.push_back({.type = TokenType::PlainText, .text = std::string(line.substr(start, i - start))});
                }
            }
            return tokens;
        }

        [[nodiscard]] bool isLineCommentStart(const std::string_view line,
                                              const std::size_t i,
                                              const Language lang) noexcept
        {
            const char c = line[i];
            const std::size_t n = line.size();
            if (c == '/' && i + 1 < n && line[i + 1] == '/') return true;
            if (c == '#' && (lang == Language::Python || lang == Language::Shell ||
                             lang == Language::Ruby || lang == Language::Yaml ||
                             lang == Language::Docker || lang == Language::CMake ||
                             lang == Language::Makefile || lang == Language::Git))
            {
                return true;
            }
            return c == '-' && i + 1 < n && line[i + 1] == '-' && lang == Language::Sql;
        }

        [[nodiscard]] bool tryConsumeInlineComment(const std::string_view line,
                                                   std::size_t& i,
                                                   std::vector<Token>& tokens,
                                                   bool& reachedLineEnd) noexcept
        {
            const std::size_t n = line.size();
            const char c = line[i];
            if (c == '/' && i + 1 < n && line[i + 1] == '*')
            {
                if (auto endPos = line.find("*/", i + 2); endPos != std::string_view::npos)
                {
                    endPos += 2;
                    tokens.push_back({.type = TokenType::Comment, .text = std::string(line.substr(i, endPos - i))});
                    i = endPos;
                    return true;
                }
                tokens.push_back({.type = TokenType::Comment, .text = std::string(line.substr(i))});
                reachedLineEnd = true;
                return true;
            }
            if (c == '<' && line.substr(i).starts_with("<!--"))
            {
                if (auto endPos = line.find("-->", i + 4); endPos != std::string_view::npos)
                {
                    endPos += 3;
                    tokens.push_back({.type = TokenType::Comment, .text = std::string(line.substr(i, endPos - i))});
                    i = endPos;
                    return true;
                }
                tokens.push_back({.type = TokenType::Comment, .text = std::string(line.substr(i))});
                reachedLineEnd = true;
                return true;
            }
            return false;
        }

        [[nodiscard]] bool tryConsumePreprocessorOrMarkupDelimiter(const std::string_view line,
                                                                 std::size_t& i,
                                                                 const bool isMarkup,
                                                                 const Language lang,
                                                                 std::vector<Token>& tokens,
                                                                 char& prevNonWhitespaceChar) noexcept
        {
            const std::size_t n = line.size();
            const char c = line[i];
            if (isMarkup && c == '<' && (line.substr(i).starts_with("<?") || line.substr(i).starts_with("<!")) &&
                !line.substr(i).starts_with("<!--"))
            {
                if (auto endPos = line.find('>', i); endPos != std::string_view::npos)
                {
                    ++endPos;
                    tokens.push_back({.type = TokenType::Preprocessor, .text = std::string(line.substr(i, endPos - i))});
                    i = endPos;
                    prevNonWhitespaceChar = '>';
                    return true;
                }
            }
            if (isMarkup)
            {
                if (c == '<' && i + 1 < n && line[i + 1] == '/')
                {
                    tokens.push_back({.type = TokenType::Punctuation, .text = "</"});
                    i += 2;
                    prevNonWhitespaceChar = '/';
                    return true;
                }
                if (c == '/' && i + 1 < n && line[i + 1] == '>')
                {
                    tokens.push_back({.type = TokenType::Punctuation, .text = "/>"});
                    i += 2;
                    prevNonWhitespaceChar = '>';
                    return true;
                }
            }
            const bool isCppDirective = c == '#' && (lang == Language::Cpp || lang == Language::C || lang == Language::CSharp);
            const bool isDecorator = c == '@' && (lang == Language::Python || lang == Language::Java ||
                                                  lang == Language::TypeScript || lang == Language::Kotlin);
            if (isCppDirective || isDecorator)
            {
                const std::size_t start = i++;
                while (i < n && isIdentChar(line[i])) ++i;
                tokens.push_back({.type = TokenType::Preprocessor, .text = std::string(line.substr(start, i - start))});
                prevNonWhitespaceChar = c;
                return true;
            }
            return false;
        }

        [[nodiscard]] std::size_t scanStringLiteralEnd(const std::string_view line, const std::size_t start) noexcept
        {
            const char quote = line[start];
            std::size_t i = start + 1;
            const std::size_t n = line.size();
            while (i < n)
            {
                if (line[i] == '\\' && i + 1 < n) i += 2;
                else if (line[i] == quote) { ++i; break; }
                else ++i;
            }
            return i;
        }

        [[nodiscard]] std::size_t scanNumericLiteralEnd(const std::string_view line, const std::size_t start) noexcept
        {
            std::size_t i = start;
            const std::size_t n = line.size();
            const char c = line[i];
            if (c == '0' && i + 1 < n &&
                (line[i + 1] == 'x' || line[i + 1] == 'X' || line[i + 1] == 'b' || line[i + 1] == 'B'))
            {
                i += 2;
                while (i < n && (asciiIsXDigit(line[i]) || line[i] == '_')) ++i;
                return i;
            }
            // A leading '.' (".5", "*.7z") is part of the literal: consume it here, otherwise the
            // loop below stops on it and returns `start`, which never advances the tokenizer.
            bool hasDot = false;
            if (c == '.')
            {
                hasDot = true;
                ++i;
            }
            while (i < n && (asciiIsDigit(line[i]) || (!hasDot && line[i] == '.') || line[i] == '_'))
            {
                if (line[i] == '.') hasDot = true;
                ++i;
            }
            if (i < n && (line[i] == 'e' || line[i] == 'E'))
            {
                ++i;
                if (i < n && (line[i] == '+' || line[i] == '-')) ++i;
                while (i < n && asciiIsDigit(line[i])) ++i;
            }
            while (i < n && (line[i] == 'f' || line[i] == 'F' || line[i] == 'u' ||
                             line[i] == 'U' || line[i] == 'l' || line[i] == 'L'))
            {
                ++i;
            }
            return i;
        }

        void lookupLanguageKeywordAndType(const std::string& ident,
                                          const Language lang,
                                          bool& isKeyword,
                                          bool& isBuiltinType) noexcept
        {
            isKeyword = false;
            isBuiltinType = false;
            switch (lang)
            {
            case Language::Cpp:
            case Language::C:
                isKeyword = kCppKeywords.contains(ident);
                isBuiltinType = kCppBuiltinTypes.contains(ident);
                break;
            case Language::JavaScript:
            case Language::TypeScript:
                isKeyword = kJsTsKeywords.contains(ident);
                break;
            case Language::Python:
                isKeyword = kPythonKeywords.contains(ident);
                break;
            case Language::Rust:
                isKeyword = kRustKeywords.contains(ident);
                isBuiltinType = kRustBuiltinTypes.contains(ident);
                break;
            case Language::Go:
                isKeyword = kGoKeywords.contains(ident);
                isBuiltinType = kGoBuiltinTypes.contains(ident);
                break;
            case Language::Java:
            case Language::CSharp:
            case Language::Kotlin:
            case Language::Swift:
                isKeyword = kJavaCSharpKeywords.contains(ident);
                break;
            case Language::Qml:
                isKeyword = kQmlKeywords.contains(ident) || kJsTsKeywords.contains(ident);
                isBuiltinType = kQmlElements.contains(ident);
                break;
            case Language::Sql:
                {
                    std::string lowerIdent;
                    lowerIdent.reserve(ident.size());
                    for (const char ch : ident) lowerIdent.push_back(asciiToLower(ch));
                    isKeyword = kSqlKeywords.contains(lowerIdent);
                    break;
                }
            case Language::Shell:
            case Language::PowerShell:
                isKeyword = kShellKeywords.contains(ident);
                break;
            case Language::CMake:
                isKeyword = kCMakeKeywords.contains(ident);
                break;
            default:
                isKeyword = kCppKeywords.contains(ident) || kJsTsKeywords.contains(ident) ||
                            kPythonKeywords.contains(ident);
                break;
            }
        }

        [[nodiscard]] TokenType classifyIdentifierToken(const std::string& ident,
                                                        const std::string_view line,
                                                        const std::size_t start,
                                                        const char nextChar,
                                                        const bool isMarkup,
                                                        const Language lang,
                                                        const char prevNonWhitespaceChar,
                                                        const std::string& prevIdentifier,
                                                        const TokenType prevTokenType) noexcept
        {
            if (isMarkup)
            {
                return (prevNonWhitespaceChar == '<' || prevNonWhitespaceChar == '/' ||
                        (nextChar != '=' && isPascalCase(ident)))
                    ? TokenType::Type
                    : TokenType::Property;
            }

            const bool isProperty = prevNonWhitespaceChar == '.' ||
                (prevNonWhitespaceChar == '>' && start >= 2 && line.substr(start - 2, 2) == "->");

            bool isKeyword = false;
            bool isBuiltinType = false;
            lookupLanguageKeywordAndType(ident, lang, isKeyword, isBuiltinType);

            const bool isTypeDeclTarget = prevIdentifier == "class" || prevIdentifier == "struct" ||
                prevIdentifier == "enum" || prevIdentifier == "interface" ||
                prevIdentifier == "type" || prevIdentifier == "extends" ||
                prevIdentifier == "implements";
            const bool isVarLike = ident.starts_with('$') || ident.starts_with("m_") ||
                ident.starts_with("s_") || (ident.starts_with('_') && ident.size() > 1) ||
                prevTokenType == TokenType::Type || prevIdentifier == "let" ||
                prevIdentifier == "const" || prevIdentifier == "var" ||
                prevIdentifier == "auto" || prevIdentifier == "val";

            if (isBuiltinType ||
                (!isKeyword && (isTypeDeclTarget || (!isProperty && nextChar != '(' && isPascalCase(ident)))))
            {
                return TokenType::Type;
            }
            if (isKeyword) return TokenType::Keyword;
            if (nextChar == '(') return TokenType::Function;
            if (isProperty) return TokenType::Property;
            if (isAllCapsConstant(ident)) return TokenType::Constant;
            if (isVarLike) return TokenType::Variable;
            return TokenType::PlainText;
        }
        [[nodiscard]] bool tryConsumeLiteralOrUtf8Token(const std::string_view line,
                                                        std::size_t& i,
                                                        std::vector<Token>& tokens,
                                                        char& prevNonWhitespaceChar,
                                                        TokenType& prevTokenType) noexcept
        {
            const std::size_t n = line.size();
            const char c = line[i];

            if (c == '"' || c == '\'' || c == '`')
            {
                const std::size_t start = i;
                i = scanStringLiteralEnd(line, start);
                tokens.push_back({.type = TokenType::String, .text = std::string(line.substr(start, i - start))});
                prevNonWhitespaceChar = c;
                return true;
            }

            if (asciiIsDigit(c) || (c == '.' && i + 1 < n && asciiIsDigit(line[i + 1])))
            {
                const std::size_t start = i;
                i = scanNumericLiteralEnd(line, start);
                tokens.push_back({.type = TokenType::Number, .text = std::string(line.substr(start, i - start))});
                prevNonWhitespaceChar = '0';
                return true;
            }

            // Keep complete UTF-8 sequences together in a single PlainText token so multi-byte
            // characters are never sliced across separate HTML <span> elements.
            if (static_cast<unsigned char>(c) >= 0x80)
            {
                const std::size_t start = i;
                i = detail::scanUtf8RunEnd(line, i);
                tokens.push_back({.type = TokenType::PlainText, .text = std::string(line.substr(start, i - start))});
                prevTokenType = TokenType::PlainText;
                prevNonWhitespaceChar = '\0';
                return true;
            }

            return false;
        }

        void consumeCodeIdentifierToken(const std::string_view line,
                                        std::size_t& i,
                                        const bool isMarkup,
                                        const Language lang,
                                        std::vector<Token>& tokens,
                                        char& prevNonWhitespaceChar,
                                        std::string& prevIdentifier,
                                        TokenType& prevTokenType)
        {
            const std::size_t n = line.size();
            const std::size_t start = i;
            while (i < n &&
                   (isIdentChar(line[i]) || (isMarkup && (line[i] == ':' || line[i] == '-' || line[i] == '.'))))
            {
                ++i;
            }
            const auto ident = std::string(line.substr(start, i - start));
            std::size_t nextIdx = i;
            while (nextIdx < n && asciiIsSpace(line[nextIdx])) ++nextIdx;
            const char nextChar = nextIdx < n ? line[nextIdx] : '\0';

            const TokenType type = classifyIdentifierToken(
                ident, line, start, nextChar, isMarkup, lang,
                prevNonWhitespaceChar, prevIdentifier, prevTokenType);
            tokens.push_back({.type = type, .text = ident});
            prevTokenType = type;
            prevIdentifier = ident;
            prevNonWhitespaceChar = i > 0 ? line[i - 1] : '\0';
        }
    } // namespace

    std::vector<Token> SyntaxHighlighter::tokenize(const std::string_view line, const Language lang) noexcept
    {
        if (lang == Language::Markdown)
        {
            MarkdownLineState localState{};
            return tokenizeMarkdownLine(line, localState);
        }
        if (lang == Language::Unknown)
        {
            return tokenizePlainTextUtf8(line);
        }

        std::vector<Token> tokens;
        const std::size_t n = line.size();
        const bool isMarkup = lang == Language::Xml || lang == Language::Xaml || lang == Language::Html;
        char prevNonWhitespaceChar = '\0';
        std::string prevIdentifier;
        TokenType prevTokenType = TokenType::PlainText;

        std::size_t i = 0;
        std::size_t lastIterationStart = std::string_view::npos;
        while (i < n)
        {
            const char c = line[i];

            // Progress guard: if the previous iteration consumed nothing, emit this byte as an
            // operator and move on. A scanner returning an empty match must never loop forever
            // (an unbounded token vector once grew to 17 GB on a ".gitignore" line).
            if (i == lastIterationStart)
            {
                while (!tokens.empty() && tokens.back().text.empty()) tokens.pop_back();
                tokens.push_back({.type = TokenType::Operator, .text = std::string(1, c)});
                prevTokenType = TokenType::Operator;
                prevNonWhitespaceChar = c;
                ++i;
                lastIterationStart = std::string_view::npos;
                continue;
            }
            lastIterationStart = i;

            if (asciiIsSpace(c))
            {
                const std::size_t start = i;
                while (i < n && asciiIsSpace(line[i])) ++i;
                tokens.push_back({.type = TokenType::Whitespace, .text = std::string(line.substr(start, i - start))});
                continue;
            }

            if (isMarkup && prevNonWhitespaceChar == '>' && c != '<')
            {
                std::size_t endPos = line.find('<', i);
                if (endPos == std::string_view::npos) endPos = n;
                tokens.push_back({.type = TokenType::PlainText, .text = std::string(line.substr(i, endPos - i))});
                i = endPos;
                prevNonWhitespaceChar = '\0';
                continue;
            }

            if (isLineCommentStart(line, i, lang))
            {
                tokens.push_back({.type = TokenType::Comment, .text = std::string(line.substr(i))});
                break;
            }

            bool reachedLineEnd = false;
            if (tryConsumeInlineComment(line, i, tokens, reachedLineEnd))
            {
                if (reachedLineEnd) break;
                continue;
            }

            if (tryConsumePreprocessorOrMarkupDelimiter(line, i, isMarkup, lang, tokens, prevNonWhitespaceChar))
            {
                continue;
            }

            if (tryConsumeLiteralOrUtf8Token(line, i, tokens, prevNonWhitespaceChar, prevTokenType))
            {
                continue;
            }

            if (isIdentStart(c) || (isMarkup && (c == ':' || isIdentChar(c))))
            {
                consumeCodeIdentifierToken(
                    line, i, isMarkup, lang, tokens, prevNonWhitespaceChar, prevIdentifier, prevTokenType);
                continue;
            }

            const bool isPunc = c == ';' || c == ',' || c == '(' || c == ')' || c == '{' || c == '}' ||
                                c == '[' || c == ']' || (isMarkup && (c == '<' || c == '>'));
            const TokenType opType = isPunc ? TokenType::Punctuation : TokenType::Operator;
            tokens.push_back({.type = opType, .text = std::string(1, c)});
            prevTokenType = opType;
            if (c == ';' || c == '{' || c == '}') prevIdentifier.clear();
            prevNonWhitespaceChar = c;
            ++i;
        }

        return tokens;
    }

    std::string SyntaxHighlighter::highlightLine(const std::string_view line, const Language lang) noexcept
    {
        MarkdownLineState localState{};
        return highlightLine(line, lang, localState);
    }

    std::string SyntaxHighlighter::highlightLine(const std::string_view line,
                                                 const Language lang,
                                                 MarkdownLineState& mdState) noexcept
    {
        if (line.empty())
        {
            if (lang == Language::Markdown)
            {
                (void)tokenizeMarkdownLine(line, mdState);
            }
            return "";
        }

        if (constexpr std::size_t kMaxHighlightLineChars = 1024; line.size() > kMaxHighlightLineChars)
        {
            if (lang == Language::Markdown)
            {
                (void)tokenizeMarkdownLine(line, mdState);
            }
            if (constexpr std::size_t kMaxRenderLineChars = 4096; line.size() > kMaxRenderLineChars)
            {
                const std::size_t safeLen = clampUtf8Boundary(line, kMaxRenderLineChars);
                return core::escapeHtmlWrapFriendly(line.substr(0, safeLen), true) + " &hellip;";
            }
            return core::escapeHtmlWrapFriendly(line, true);
        }

        const auto tokens = lang == Language::Markdown
                                ? tokenizeMarkdownLine(line, mdState)
                                : tokenize(line, lang);

        return renderTokensToHtml(tokens);
    }

    std::string SyntaxHighlighter::highlightLineStyled(const std::string_view line, const Language lang) noexcept
    {
        MarkdownLineState localState{};
        return highlightLineStyled(line, lang, localState);
    }

    std::string SyntaxHighlighter::highlightLineStyled(const std::string_view line,
                                                       const Language lang,
                                                       MarkdownLineState& mdState) noexcept
    {
        if (line.empty())
        {
            if (lang == Language::Markdown)
            {
                (void)tokenizeMarkdownLine(line, mdState);
            }
            return "";
        }

        if (constexpr std::size_t kMaxHighlightLineChars = 1024; line.size() > kMaxHighlightLineChars)
        {
            if (lang == Language::Markdown)
            {
                (void)tokenizeMarkdownLine(line, mdState);
            }
            if (constexpr std::size_t kMaxRenderLineChars = 4096; line.size() > kMaxRenderLineChars)
            {
                const std::size_t safeLen = clampUtf8Boundary(line, kMaxRenderLineChars);
                return core::escapeHtmlWrapFriendly(line.substr(0, safeLen), true) + " \xE2\x80\xA6";
            }
            return core::escapeHtmlWrapFriendly(line, true);
        }

        const auto tokens = lang == Language::Markdown
                                ? tokenizeMarkdownLine(line, mdState)
                                : tokenize(line, lang);

        return renderTokensToStyledText(tokens);
    }

    std::string SyntaxHighlighter::highlightCodeBlockHtml(const std::string_view codeText, const Language lang) noexcept
    {
        std::string html;
        html.reserve(codeText.size() * 2 + 32);
        html.append("<pre style=\"margin:0;white-space:pre;\">");

        std::size_t pos = 0;
        bool firstLine = true;
        while (pos < codeText.size())
        {
            if (!firstLine)
            {
                html.push_back('\n');
            }
            firstLine = false;

            const auto nl = codeText.find('\n', pos);
            std::string_view line = nl == std::string_view::npos
                                        ? codeText.substr(pos)
                                        : codeText.substr(pos, nl - pos);
            if (!line.empty() && line.back() == '\r')
            {
                line.remove_suffix(1);
            }

            if (constexpr std::size_t kMaxPreLineHighlight = 1024;
                lang == Language::Unknown || line.size() > kMaxPreLineHighlight)
            {
                html.append(core::escapeHtmlForPre(line));
            }
            else
            {
                for (const auto tokens = tokenize(line, lang); const auto& [type, text] : tokens)
                {
                    appendStyledTokenSpan(html, type, core::escapeHtmlForPre(text));
                }
            }

            if (nl == std::string_view::npos)
            {
                break;
            }
            pos = nl + 1;
        }

        html.append("</pre>");
        return html;
    }
} // namespace gf::core::syntax
