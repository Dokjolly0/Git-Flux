#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bo
{
    enum class CodeStatsSortBy
    {
        Code,
        Lines,
        Files,
        Name
    };

    [[nodiscard]] constexpr std::string_view toCode(const CodeStatsSortBy sortBy) noexcept
    {
        switch (sortBy)
        {
        case CodeStatsSortBy::Code: return "code";
        case CodeStatsSortBy::Lines: return "lines";
        case CodeStatsSortBy::Files: return "files";
        case CodeStatsSortBy::Name: return "name";
        }
        return "code";
    }

    [[nodiscard]] inline std::optional<CodeStatsSortBy> parseCodeStatsSortBy(const std::string_view text) noexcept
    {
        if (text == "code") return CodeStatsSortBy::Code;
        if (text == "lines") return CodeStatsSortBy::Lines;
        if (text == "files") return CodeStatsSortBy::Files;
        if (text == "name") return CodeStatsSortBy::Name;
        return std::nullopt;
    }

    struct CodeStatsOptions
    {
        std::vector<std::string> excludePatterns;
        bool includeHidden = false;
        CodeStatsSortBy sortBy = CodeStatsSortBy::Code;

        [[nodiscard]] bool operator==(const CodeStatsOptions&) const = default;
    };

    struct LanguageCodeStats
    {
        std::string language;
        std::uint64_t files = 0;
        std::uint64_t lines = 0;
        std::uint64_t code = 0;
        std::uint64_t comments = 0;
        std::uint64_t blanks = 0;
        double codeSharePercent = 0.0;

        [[nodiscard]] bool operator==(const LanguageCodeStats&) const = default;
    };

    struct CodeStatsReport
    {
        std::string repositoryPath;
        std::string providerPluginId;
        std::string providerVersion;
        std::int64_t elapsedMs = 0;
        std::uint64_t totalFiles = 0;
        std::uint64_t totalLines = 0;
        std::uint64_t totalCode = 0;
        std::uint64_t totalComments = 0;
        std::uint64_t totalBlanks = 0;
        std::vector<LanguageCodeStats> languages;
    };
} // namespace gf::plugins::bo
