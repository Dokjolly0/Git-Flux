#include "core/modules/ai/bl/token_estimator.hpp"

#include <array>

namespace gf::ai::bl
{
    namespace
    {
        [[nodiscard]] constexpr bool isLetter(const unsigned char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
        }

        [[nodiscard]] constexpr bool isDigit(const unsigned char c) noexcept { return c >= '0' && c <= '9'; }

        [[nodiscard]] constexpr bool isNewline(const unsigned char c) noexcept { return c == '\n' || c == '\r'; }

        [[nodiscard]] constexpr bool isSpace(const unsigned char c) noexcept
        {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
        }

        [[nodiscard]] constexpr bool isSymbol(const unsigned char c) noexcept
        {
            return !isSpace(c) && !isLetter(c) && !isDigit(c);
        }

        [[nodiscard]] constexpr unsigned char lower(const unsigned char c) noexcept
        {
            return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : c;
        }

        /// Characters, not bytes: UTF-8 continuation bytes are not counted.
        [[nodiscard]] std::size_t characters(const std::string_view piece) noexcept
        {
            std::size_t n = 0;
            for (const char ch : piece)
            {
                n += (static_cast<unsigned char>(ch) & 0xC0U) != 0x80U;
            }
            return n;
        }

        /// Length of a contraction ('s 't 're 've 'm 'll 'd, any case) at `i`, or 0.
        [[nodiscard]] std::size_t contraction(const std::string_view text, const std::size_t i) noexcept
        {
            if (text[i] != '\'') return 0;
            constexpr std::array<std::string_view, 7> kSuffixes{"s", "t", "re", "ve", "m", "ll", "d"};
            for (const auto suffix : kSuffixes)
            {
                if (i + 1 + suffix.size() > text.size()) continue;
                bool match = true;
                for (std::size_t k = 0; k < suffix.size(); ++k)
                {
                    match = match && lower(static_cast<unsigned char>(text[i + 1 + k])) == static_cast<unsigned char>(suffix[k]);
                }
                if (match) return 1 + suffix.size();
            }
            return 0;
        }

        enum class Piece
        {
            Word,
            Digit,
            Symbols,
            Space
        };

        [[nodiscard]] std::size_t cost(const Piece kind, const std::size_t length) noexcept
        {
            switch (kind)
            {
            case Piece::Word: return 1 + (length > 3 ? (length - 3) / 5 : 0);
            case Piece::Digit: return 1;
            case Piece::Symbols: return length == 1 ? 1 : 1 + length / 4;
            case Piece::Space: return 1 + length / 64;
            }
            return length;
        }
    } // namespace

    std::size_t TokenEstimator::estimate(const std::string_view text) noexcept
    {
        const auto at = [text](const std::size_t i) { return static_cast<unsigned char>(text[i]); };
        const std::size_t size = text.size();
        std::size_t tokens = 0;
        std::size_t i = 0;
        while (i < size)
        {
            const std::size_t start = i;
            const unsigned char c = at(i);
            Piece kind = Piece::Word;

            if (const std::size_t n = contraction(text, i); n > 0)
            {
                i += n;
            }
            else if (isLetter(c) || (!isNewline(c) && !isDigit(c) && i + 1 < size && isLetter(at(i + 1))))
            {
                // A word, with at most one leading space or symbol
                i += isLetter(c) ? 0 : 1;
                while (i < size && isLetter(at(i))) ++i;
            }
            else if (isDigit(c))
            {
                kind = Piece::Digit;
                ++i;
            }
            else if (isSymbol(c) || (c == ' ' && i + 1 < size && isSymbol(at(i + 1))))
            {
                // A symbol run, with at most one leading space and the newlines that follow it
                kind = Piece::Symbols;
                i += c == ' ' ? 1 : 0;
                while (i < size && isSymbol(at(i))) ++i;
                while (i < size && isNewline(at(i))) ++i;
            }
            else
            {
                kind = Piece::Space;
                std::size_t end = i;
                std::size_t lastNewline = size;
                while (end < size && isSpace(at(end)))
                {
                    if (isNewline(at(end))) lastNewline = end;
                    ++end;
                }
                if (lastNewline != size)
                {
                    i = lastNewline + 1; // whitespace up to its last newline
                }
                else if (end < size && end - i >= 2)
                {
                    i = end - 1; // leave the last space to the word or symbols that follow
                }
                else
                {
                    i = end;
                }
            }
            tokens += cost(kind, characters(text.substr(start, i - start)));
        }
        return tokens;
    }
} // namespace gf::ai::bl
