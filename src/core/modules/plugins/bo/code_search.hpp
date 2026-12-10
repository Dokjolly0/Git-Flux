#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace gf::plugins::bo
{
    struct CodeSearchTarget
    {
        std::filesystem::path repositoryPath;
        std::string repositoryName;
    };

    struct CodeSearchOptions
    {
        std::string query;
        bool caseSensitive = false;
        bool regex = false;
        bool wholeWord = false;
        bool includeHidden = false;
        std::vector<std::string> globFilters;
        std::size_t maxResults = 500;

        [[nodiscard]] bool operator==(const CodeSearchOptions&) const = default;
    };

    struct CodeSearchMatch
    {
        std::string repositoryPath;
        std::string repositoryName;
        std::string filePath; // relative to repositoryPath when possible
        std::uint64_t lineNumber = 0;
        std::uint64_t column = 0; // 1-based byte offset within line
        std::string lineText;
        std::size_t matchStart = 0;
        std::size_t matchLength = 0;

        [[nodiscard]] bool operator==(const CodeSearchMatch&) const = default;
    };

    struct CodeSearchReport
    {
        std::string query;
        std::string providerPluginId;
        std::string providerVersion;
        std::int64_t elapsedMs = 0;
        std::size_t searchedRepositories = 0;
        std::size_t matchedFiles = 0;
        bool truncated = false;
        std::vector<CodeSearchMatch> matches;
    };
} // namespace gf::plugins::bo
