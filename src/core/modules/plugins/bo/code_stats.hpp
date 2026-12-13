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
        /// Global patterns from the plugin settings (`plugins.tokei.opt.exclude_patterns`).
        std::vector<std::string> excludePatterns;
        /// Patterns of the analyzed repository only, passed after the global ones.
        std::vector<std::string> repositoryExcludePatterns;
        bool includeHidden = false;
        /// false adds `--no-ignore`: `.gitignore`, `.ignore` and `.tokeignore` files are not honoured.
        bool respectIgnoreFiles = true;
        /// false adds `--no-ignore-vcs`: only the VCS ignore files (`.gitignore`) are not honoured.
        bool respectVcsIgnore = true;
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
        /// Part of `code` that comes from blocks embedded in files of other languages
        /// (e.g. Bash in Markdown); non-zero only when the embedded code is included.
        std::uint64_t embeddedCode = 0;
        /// Tokei could not count this language exactly.
        bool inaccurate = false;

        [[nodiscard]] bool operator==(const LanguageCodeStats&) const = default;
    };

    /// One file of the report. Its own lines exclude the blocks of other languages embedded in it.
    struct FileCodeStats
    {
        /// Relative to the repository root, '/' separated.
        std::string path;
        std::string language;
        std::uint64_t code = 0;
        std::uint64_t comments = 0;
        std::uint64_t blanks = 0;
        std::uint64_t embeddedCode = 0;
        std::uint64_t embeddedComments = 0;
        std::uint64_t embeddedBlanks = 0;

        [[nodiscard]] std::uint64_t lines(const bool withEmbedded) const noexcept
        {
            return code + comments + blanks
                   + (withEmbedded ? embeddedCode + embeddedComments + embeddedBlanks : 0);
        }

        [[nodiscard]] bool operator==(const FileCodeStats&) const = default;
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
        /// Rows shown: `ownLanguages`, plus `embeddedLanguages` when `embeddedIncluded`.
        std::vector<LanguageCodeStats> languages;
        /// Each language as Tokei counts it, without the blocks embedded in other languages.
        std::vector<LanguageCodeStats> ownLanguages;
        /// Code embedded in files of another language, by embedded language (`files` = host files).
        std::vector<LanguageCodeStats> embeddedLanguages;
        bool embeddedIncluded = false;
        std::vector<FileCodeStats> files;
        /// More files than the parser keeps: `files` is partial, the language totals are not.
        bool filesTruncated = false;
        /// Exclusion patterns Tokei received (global, then repository).
        std::vector<std::string> appliedExcludePatterns;
    };

    /// The code statistics settings of one repository, kept in the app settings.
    struct RepositoryCodeStatsSettings
    {
        std::vector<std::string> excludePatterns;
        bool respectIgnoreFiles = true;
        bool respectVcsIgnore = true;

        [[nodiscard]] bool isDefault() const noexcept
        {
            return excludePatterns.empty() && respectIgnoreFiles && respectVcsIgnore;
        }

        [[nodiscard]] bool operator==(const RepositoryCodeStatsSettings&) const = default;
    };

    /// A named group of exclusion patterns offered with one click.
    struct CodeStatsExclusionPreset
    {
        std::string id;
        std::string name;
        std::vector<std::string> patterns;
    };
} // namespace gf::plugins::bo
