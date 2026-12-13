#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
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

    /// One author/committer/tagger identity to rewrite: commits with `oldEmail` (and `oldName` when set) get
    /// `newName` / `newEmail` (an empty field is kept as it was).
    struct IdentityMapping
    {
        std::string oldName;
        std::string oldEmail;
        std::string newName;
        std::string newEmail;
        [[nodiscard]] bool operator==(const IdentityMapping&) const = default;
    };

    /// Rewrites names and emails with a mailmap (`--mailmap`).
    struct RewriteIdentities
    {
        std::vector<IdentityMapping> mappings;
        [[nodiscard]] bool operator==(const RewriteIdentities&) const = default;
    };

    /// Replaces literal texts in commit and tag messages (`--replace-message`).
    struct ReplaceMessageText
    {
        std::vector<TextReplacement> replacements;
        [[nodiscard]] bool operator==(const ReplaceMessageText&) const = default;
    };

    /// Keeps only the history of one directory and makes it the root (`--subdirectory-filter`).
    struct ExtractSubdirectory
    {
        std::string directory;
        [[nodiscard]] bool operator==(const ExtractSubdirectory&) const = default;
    };

    /// Moves the whole repository into a directory (`--to-subdirectory-filter`).
    struct MoveToSubdirectory
    {
        std::string directory;
        [[nodiscard]] bool operator==(const MoveToSubdirectory&) const = default;
    };

    /// Renames tags starting with `oldPrefix` to start with `newPrefix` (`--tag-rename`).
    struct RenameTags
    {
        std::string oldPrefix;
        std::string newPrefix;
        [[nodiscard]] bool operator==(const RenameTags&) const = default;
    };

    using RewriteOperation = std::variant<RemovePaths, KeepOnlyPaths, StripBlobsBiggerThan, ReplaceText, RenamePath,
                                          RewriteIdentities, ReplaceMessageText, ExtractSubdirectory,
                                          MoveToSubdirectory, RenameTags>;

    struct RewritePlan
    {
        std::vector<RewriteOperation> operations;
        [[nodiscard]] bool operator==(const RewritePlan&) const = default;
    };

    inline constexpr std::string_view kDefaultTextReplacement = "***REMOVED***";

    // ==========================================================================================
    // Inventory: what the history contains, to pick from instead of typing
    // ==========================================================================================

    /// A path that exists in at least one commit (directories without the trailing '/').
    struct HistoryPathEntry
    {
        std::string path;
        bool isDirectory = false;
        /// Still present in HEAD.
        bool inHead = false;
        /// Distinct file versions first seen at this path (files), files below (directories).
        std::uint32_t versions = 0;
        std::uint32_t fileCount = 0;
        /// Space taken in the object store by every version (packed when packed).
        std::uint64_t diskBytes = 0;
        /// Largest single version (what --strip-blobs-bigger-than compares).
        std::uint64_t maxBlobBytes = 0;
        /// Files: authors of the commits that changed it, as indexes into HistoryInventory::identities (sorted).
        std::vector<std::uint32_t> authors;

        [[nodiscard]] bool operator==(const HistoryPathEntry&) const = default;
    };

    /// A .gitignore of HEAD.
    struct HistoryGitignore
    {
        /// Folder holding it, without '/' ("" = the root).
        std::string directory;
        std::string text;

        [[nodiscard]] bool operator==(const HistoryGitignore&) const = default;
    };

    struct HistoryIdentity
    {
        std::string name;
        std::string email;
        /// Commits authored or committed with this identity.
        std::uint64_t commits = 0;

        [[nodiscard]] bool operator==(const HistoryIdentity&) const = default;
    };

    struct HistoryInventory
    {
        /// Sorted by path, '/' before any other character (parents right before their content).
        std::vector<HistoryPathEntry> paths;
        /// Most commits first.
        std::vector<HistoryIdentity> identities;
        std::vector<std::string> tags;
        /// The .gitignore files of HEAD, parents first.
        std::vector<HistoryGitignore> gitignores;
        bool truncated = false;
    };

    // ==========================================================================================
    // Cleanup presets: .gitignore-style rules for files usually committed by mistake
    // ==========================================================================================

    struct CleanupPresetRule
    {
        /// One .gitignore line, matched from the root of the repository.
        std::string pattern;
        /// Often legitimate (`bin/`, `build/`): what it matches is shown but not selected by default.
        bool review = false;

        [[nodiscard]] bool operator==(const CleanupPresetRule&) const = default;
    };

    struct CleanupPreset
    {
        /// Stable key: "python", "user-1"...
        std::string id;
        std::string name;
        /// File types (fileTypeOf keys) the preset is about: suggested when the history has such files.
        std::vector<std::string> fileTypes;
        std::vector<CleanupPresetRule> rules;
        /// Shipped with GitFlux: read-only, can be duplicated.
        bool builtIn = false;

        [[nodiscard]] bool operator==(const CleanupPreset&) const = default;
    };

    // ==========================================================================================
    // Safety net: preflight checks, repository snapshot and verified backups
    // ==========================================================================================

    enum class PreflightIssueCode
    {
        // Blockers
        NotARepository,
        BareRepository,
        ShallowRepository,
        NoCommits,
        UncommittedChanges,
        OperationInProgress,
        GitTooOld,
        // Warnings
        UntrackedFiles,
        LinkedWorktrees,
        Submodules,
        RemotesConfigured,
        DetachedHead
    };

    [[nodiscard]] constexpr std::string_view toCode(const PreflightIssueCode code) noexcept
    {
        switch (code)
        {
        case PreflightIssueCode::NotARepository: return "not_a_repository";
        case PreflightIssueCode::BareRepository: return "bare_repository";
        case PreflightIssueCode::ShallowRepository: return "shallow_repository";
        case PreflightIssueCode::NoCommits: return "no_commits";
        case PreflightIssueCode::UncommittedChanges: return "uncommitted_changes";
        case PreflightIssueCode::OperationInProgress: return "operation_in_progress";
        case PreflightIssueCode::GitTooOld: return "git_too_old";
        case PreflightIssueCode::UntrackedFiles: return "untracked_files";
        case PreflightIssueCode::LinkedWorktrees: return "linked_worktrees";
        case PreflightIssueCode::Submodules: return "submodules";
        case PreflightIssueCode::RemotesConfigured: return "remotes_configured";
        case PreflightIssueCode::DetachedHead: return "detached_head";
        }
        return "not_a_repository";
    }

    struct PreflightIssue
    {
        PreflightIssueCode code = PreflightIssueCode::NotARepository;
        std::string message;
        /// Dynamic detail (an operation name, a count, a list of remotes...).
        std::string detail;

        [[nodiscard]] bool operator==(const PreflightIssue&) const = default;
    };

    struct RefSnapshot
    {
        std::string name;
        std::string objectId;
        [[nodiscard]] bool operator==(const RefSnapshot&) const = default;
    };

    struct BranchUpstream
    {
        std::string branch;      // "main"
        std::string remote;      // "origin"
        std::string mergeRef;    // "refs/heads/main"
        [[nodiscard]] bool operator==(const BranchUpstream&) const = default;
    };

    /// Everything needed to put a repository back as it was and to push its rewrite safely.
    struct RepositorySnapshot
    {
        std::string headRef;       // "refs/heads/main", empty when detached
        std::string headCommit;
        std::vector<RefSnapshot> refs;
        /// `remote.*` configuration entries, in order (filter-repo deletes the origin remote).
        std::vector<std::pair<std::string, std::string>> remoteConfig;
        std::vector<BranchUpstream> upstreams;

        [[nodiscard]] bool isDetached() const noexcept { return headRef.empty(); }
        [[nodiscard]] std::vector<std::string> remoteNames() const;
        [[nodiscard]] std::string refObjectId(std::string_view refName) const;
    };

    struct RewritePreflight
    {
        std::string gitVersion;
        std::vector<PreflightIssue> blockers;
        std::vector<PreflightIssue> warnings;
        RepositorySnapshot snapshot;

        [[nodiscard]] bool canProceed() const noexcept { return blockers.empty(); }
    };

    /// A `git bundle --all` of the repository plus a manifest, taken before every rewrite.
    struct BackupInfo
    {
        std::filesystem::path directory;
        std::filesystem::path bundlePath;
        std::filesystem::path manifestPath;
        std::string repositoryPath;
        std::int64_t createdAtUnixMs = 0;
        std::string headRef;
        std::string headCommit;
        std::uint64_t bundleBytes = 0;
        std::vector<std::string> planSummary;
        std::vector<RefSnapshot> refs;
        std::vector<std::pair<std::string, std::string>> remoteConfig;
        std::vector<BranchUpstream> upstreams;

        [[nodiscard]] bool operator==(const BackupInfo&) const = default;
    };

    /// What one filter-repo run changed, from its commit-map and ref-map.
    struct RewriteRunResult
    {
        std::size_t commitsSeen = 0;
        std::size_t commitsRewritten = 0;
        /// Commits that became empty and were pruned.
        std::size_t commitsRemoved = 0;
        std::vector<std::string> changedRefs;
        std::int64_t elapsedMs = 0;

        [[nodiscard]] bool operator==(const RewriteRunResult&) const = default;
    };

    /// A completed rewrite: the backup that protects it and the repository before and after.
    struct RewriteOutcome
    {
        BackupInfo backup;
        RepositorySnapshot before;
        RepositorySnapshot after;
        RewriteRunResult run;
        std::vector<std::string> restoredRemotes;
        std::size_t prunedBackups = 0;
    };

    /// User options of the history rewriter plugin (`plugins.git-filter-repo.opt.*`).
    struct HistoryRewriteOptions
    {
        /// Absolute folder for backups; empty = GitFlux's default (next to its settings).
        std::string backupDirectory;
        /// Backups kept per repository after a rewrite (0 = keep all).
        int keepBackups = 5;

        [[nodiscard]] bool operator==(const HistoryRewriteOptions&) const = default;
    };

    /// What a filter-repo run needs from the host besides the plugin itself.
    struct FilterRepoEnvironment
    {
        /// Directory of the git executable GitFlux uses: put first in the child's PATH so filter-repo
        /// runs the same git. Empty = the inherited PATH.
        std::filesystem::path gitExecutableDirectory;
        std::chrono::seconds timeout{std::chrono::minutes(60)};
        /// Absolute git directory of the repository (`git rev-parse --absolute-git-dir`); empty = `<repo>/.git`.
        std::filesystem::path gitDirectory;
    };

    inline std::vector<std::string> RepositorySnapshot::remoteNames() const
    {
        std::vector<std::string> names;
        for (const auto& [key, value] : remoteConfig)
        {
            // remote.<name>.<variable>: the name may itself contain dots.
            if (!key.starts_with("remote.")) continue;
            const auto lastDot = key.rfind('.');
            if (lastDot <= 7) continue;
            std::string name = key.substr(7, lastDot - 7);
            bool known = false;
            for (const auto& n : names) known = known || n == name;
            if (!known) names.push_back(std::move(name));
        }
        return names;
    }

    inline std::string RepositorySnapshot::refObjectId(const std::string_view refName) const
    {
        for (const auto& ref : refs)
        {
            if (ref.name == refName) return ref.objectId;
        }
        return {};
    }
} // namespace gf::plugins::bo
