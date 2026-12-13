#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <variant>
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

    // ==========================================================================================
    // Rewrite plans: typed operations only. There is deliberately no way to express filter-repo's
    // `--*-callback` options (arbitrary Python code) or any free-form argument.
    // ==========================================================================================

    enum class PathMatchKind
    {
        /// Exact file path, or directory when it ends with '/'.
        Literal,
        /// Shell-style glob matched against the full path ("*.zip", "build/**").
        Glob
    };

    struct PathPattern
    {
        PathMatchKind kind = PathMatchKind::Literal;
        std::string pattern;

        [[nodiscard]] bool operator==(const PathPattern&) const = default;
    };

    /// Deletes matching paths from every commit (`--invert-paths --paths-from-file`).
    struct RemovePaths
    {
        std::vector<PathPattern> patterns;
        [[nodiscard]] bool operator==(const RemovePaths&) const = default;
    };

    /// Keeps only matching paths in every commit (`--paths-from-file`).
    struct KeepOnlyPaths
    {
        std::vector<PathPattern> patterns;
        [[nodiscard]] bool operator==(const KeepOnlyPaths&) const = default;
    };

    /// Drops every blob larger than `bytes` (`--strip-blobs-bigger-than`).
    struct StripBlobsBiggerThan
    {
        std::uint64_t bytes = 0;
        [[nodiscard]] bool operator==(const StripBlobsBiggerThan&) const = default;
    };

    /// Literal text replaced in every file of every commit. Empty replacement = "***REMOVED***".
    struct TextReplacement
    {
        std::string literal;
        std::string replacement;
        [[nodiscard]] bool operator==(const TextReplacement&) const = default;
    };

    /// Replaces text in file contents (`--replace-text`); typically leaked secrets.
    struct ReplaceText
    {
        std::vector<TextReplacement> replacements;
        [[nodiscard]] bool operator==(const ReplaceText&) const = default;
    };

    /// Moves a file or directory everywhere in history (`--path-rename from:to`).
    struct RenamePath
    {
        std::string from;
        std::string to;
        [[nodiscard]] bool operator==(const RenamePath&) const = default;
    };

    using RewriteOperation = std::variant<RemovePaths, KeepOnlyPaths, StripBlobsBiggerThan, ReplaceText, RenamePath>;

    struct RewritePlan
    {
        std::vector<RewriteOperation> operations;
        [[nodiscard]] bool operator==(const RewritePlan&) const = default;
    };

    inline constexpr std::string_view kDefaultTextReplacement = "***REMOVED***";

    /// What a filter-repo run needs from the host besides the plugin itself.
    struct FilterRepoEnvironment
    {
        /// Directory of the git executable GitFlux uses: put first in the child's PATH so filter-repo
        /// runs the same git. Empty = the inherited PATH.
        std::filesystem::path gitExecutableDirectory;
        std::chrono::seconds timeout{std::chrono::minutes(60)};
    };
} // namespace gf::plugins::bo
