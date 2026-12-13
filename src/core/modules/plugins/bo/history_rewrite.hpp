#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace gf::plugins::bo
{
    // ==========================================================================================
    // Analysis (`git filter-repo --analyze`, read-only)
    // ==========================================================================================

    /// One row of a size report: a path, directory or extension and the space its blobs take.
    struct AnalysisSizeEntry
    {
        std::string name;
        std::uint64_t unpackedBytes = 0;
        std::uint64_t packedBytes = 0;
        /// Date ("YYYY-MM-DD") of the commit that deleted it; empty while it still exists.
        std::string deletedOn;

        [[nodiscard]] bool isDeleted() const noexcept { return !deletedOn.empty(); }
        [[nodiscard]] bool operator==(const AnalysisSizeEntry&) const = default;
    };

    /// One blob of the history with every path it was stored as.
    struct AnalysisBlobEntry
    {
        std::string objectId;
        std::uint64_t unpackedBytes = 0;
        std::uint64_t packedBytes = 0;
        std::vector<std::string> paths;

        [[nodiscard]] bool operator==(const AnalysisBlobEntry&) const = default;
    };

    struct RepoAnalysisReport
    {
        std::string repositoryPath;
        std::string providerPluginId;
        std::string providerVersion;
        std::int64_t elapsedMs = 0;

        std::uint64_t commitCount = 0;
        std::uint64_t fileCount = 0;
        std::uint64_t directoryCount = 0;
        std::uint64_t extensionCount = 0;
        std::uint64_t totalUnpackedBytes = 0;
        std::uint64_t totalPackedBytes = 0;

        /// Largest first, as filter-repo writes them (packed size), each list capped.
        std::vector<AnalysisSizeEntry> paths;
        std::vector<AnalysisSizeEntry> deletedPaths;
        std::vector<AnalysisSizeEntry> directories;
        std::vector<AnalysisSizeEntry> extensions;
        std::vector<AnalysisBlobEntry> blobs;
        /// True when a list was cut to its cap.
        bool truncated = false;
    };

    struct HistoryRewriteProgress
    {
        std::string message;
    };

    using HistoryRewriteProgressCallback = std::function<void(const HistoryRewriteProgress&)>;

    /// What a filter-repo run needs from the host besides the plugin itself.
    struct FilterRepoEnvironment
    {
        /// Directory of the git executable GitFlux uses: put first in the child's PATH so filter-repo
        /// runs the same git. Empty = the inherited PATH.
        std::filesystem::path gitExecutableDirectory;
        std::chrono::seconds timeout{std::chrono::minutes(60)};
    };
} // namespace gf::plugins::bo
