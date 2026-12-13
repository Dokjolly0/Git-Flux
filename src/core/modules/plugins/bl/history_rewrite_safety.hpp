#pragma once

#include "core/modules/git/ports/git_command_executor.hpp"
#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// The safety net around a history rewrite, built on plain git commands:
    ///  - preflight: blockers (uncommitted changes, operation in progress, bare/shallow/empty repository,
    ///    git too old) and warnings (untracked files, worktrees, submodules, remotes, detached HEAD);
    ///  - snapshot: HEAD, every ref, the `remote.*` configuration and branch upstreams;
    ///  - backup: `git bundle create --all`, checked with `git bundle verify`, plus a JSON manifest;
    ///  - restore: every ref back from the bundle (refs created by the rewrite pruned), HEAD, work tree
    ///    and remotes.
    class HistoryRewriteSafety
    {
    public:
        /// filter-repo itself needs git 2.24 or newer (fast-export/fast-import features).
        static constexpr std::string_view kMinimumGitVersion = "2.24";
        static constexpr std::string_view kBundleFileName = "repository.bundle";
        static constexpr std::string_view kManifestFileName = "manifest.json";

        explicit HistoryRewriteSafety(git::ports::IGitCommandExecutor& git) noexcept;

        [[nodiscard]] std::expected<bo::RewritePreflight, bo::PluginError>
        preflight(const std::filesystem::path& repositoryPath, std::stop_token stopToken = {}) const;

        [[nodiscard]] std::expected<bo::RepositorySnapshot, bo::PluginError>
        snapshot(const std::filesystem::path& repositoryPath, std::stop_token stopToken = {}) const;

        /// Writes `<backupRoot>/<repository key>/<timestamp>/{repository.bundle,manifest.json}` and verifies
        /// the bundle before returning. A failed backup leaves nothing behind.
        [[nodiscard]] std::expected<bo::BackupInfo, bo::PluginError>
        createBackup(const std::filesystem::path& repositoryPath,
                     const bo::RepositorySnapshot& snapshot,
                     const std::filesystem::path& backupRoot,
                     const std::vector<std::string>& planSummary,
                     std::stop_token stopToken = {}) const;

        /// Puts every ref, HEAD, the work tree and missing remotes back as recorded in `backup`.
        [[nodiscard]] std::expected<void, bo::PluginError>
        restoreBackup(const std::filesystem::path& repositoryPath,
                      const bo::BackupInfo& backup,
                      std::stop_token stopToken = {}) const;

        /// Re-adds the `remote.*` entries of remotes that disappeared (filter-repo removes `origin`, and
        /// `git remote rm` also drops the upstream of every branch tracking it), then the missing
        /// `branch.<name>.remote/merge` entries. Returns the names of the remotes restored.
        [[nodiscard]] std::expected<std::vector<std::string>, bo::PluginError>
        restoreRemotes(const std::filesystem::path& repositoryPath,
                       const std::vector<std::pair<std::string, std::string>>& remoteConfig,
                       const std::vector<bo::BranchUpstream>& upstreams = {}) const;

        /// Backups of `repositoryPath`, newest first (unreadable manifests are skipped).
        [[nodiscard]] static std::vector<bo::BackupInfo>
        listBackups(const std::filesystem::path& backupRoot, const std::filesystem::path& repositoryPath);

        /// Deletes the oldest backups of `repositoryPath` beyond `keep` (0 = keep all). Returns how many.
        static std::size_t pruneBackups(const std::filesystem::path& backupRoot,
                                        const std::filesystem::path& repositoryPath,
                                        std::size_t keep);

        /// `<backupRoot>/<folder name>-<hash of the canonical path>`.
        [[nodiscard]] static std::filesystem::path repositoryBackupDirectory(const std::filesystem::path& backupRoot,
                                                                             const std::filesystem::path& repositoryPath);

        [[nodiscard]] static std::string writeManifestJson(const bo::BackupInfo& backup);
        [[nodiscard]] static std::expected<bo::BackupInfo, bo::PluginError>
        readManifestJson(std::string_view json, const std::filesystem::path& backupDirectory);

        [[nodiscard]] std::expected<std::filesystem::path, bo::PluginError>
        gitDirectory(const std::filesystem::path& repositoryPath) const;

        /// "git version 2.43.0.windows.1" -> "2.43.0".
        [[nodiscard]] static std::optional<std::string> parseGitVersion(std::string_view output);

    private:
        struct GitRun
        {
            int exitCode = -1;
            std::string out;
            std::string err;
        };

        [[nodiscard]] std::expected<GitRun, bo::PluginError>
        run(const std::filesystem::path& cwd,
            std::vector<std::string> args,
            std::stop_token stopToken = {},
            bool write = false,
            std::chrono::milliseconds timeout = std::chrono::milliseconds{60'000}) const;

        [[nodiscard]] std::expected<std::string, bo::PluginError>
        runChecked(const std::filesystem::path& cwd,
                   std::vector<std::string> args,
                   std::string_view action,
                   std::stop_token stopToken = {},
                   bool write = false,
                   std::chrono::milliseconds timeout = std::chrono::milliseconds{60'000}) const;

        git::ports::IGitCommandExecutor& git_;
    };
} // namespace gf::plugins::bl
