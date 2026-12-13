#pragma once

#include "core/modules/git/bo/https_credential_models.hpp"
#include "core/modules/git/ports/git_command_executor.hpp"
#include "core/modules/plugins/bl/history_rewrite_safety.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/ports/history_rewriter_provider.hpp"

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    struct HistoryRewriteServiceConfig
    {
        /// Directory of GitFlux's git executable (first in the PATH of filter-repo).
        std::filesystem::path gitExecutableDirectory;
        /// Backup folder used when the user did not choose one.
        std::filesystem::path defaultBackupRoot;
    };

    /// Force-push of rewritten branches, each protected by a lease on the value the remote had before the
    /// rewrite: if anyone pushed in the meantime, that branch is rejected instead of overwritten.
    struct ForcePushRequest
    {
        std::string remote;
        /// Short branch names ("main"); each must exist locally.
        std::vector<std::string> branches;
        /// The repository before the rewrite (its refs/remotes/<remote>/* give the leases).
        bo::RepositorySnapshot before;
        git::bo::HttpsCredentialLoader httpsCredential{};
    };

    struct ForcePushRefResult
    {
        std::string branch;
        bool pushed = false;
        /// Git's summary ("+ abc...def (forced update)", "[rejected] (stale info)").
        std::string summary;

        [[nodiscard]] bool operator==(const ForcePushRefResult&) const = default;
    };

    /// Application service for history analysis and rewriting through the enabled HistoryRewriter plugin.
    /// Without a git executor only the read-only analysis is available.
    class HistoryRewriteService
    {
    public:
        HistoryRewriteService(const PluginManagerService& pluginManager,
                              std::vector<const ports::IHistoryRewriterProvider*> providers,
                              git::ports::IGitCommandExecutor* git = nullptr,
                              HistoryRewriteServiceConfig config = {});

        [[nodiscard]] std::expected<bool, bo::PluginError> isAvailable() const;

        /// Read-only analysis of the whole history (sizes by path, directory, extension and blob).
        [[nodiscard]] std::expected<bo::RepoAnalysisReport, bo::PluginError>
        analyze(const std::filesystem::path& repositoryPath,
                std::stop_token stopToken = {},
                bo::HistoryRewriteProgressCallback onProgress = {}) const;

        /// Every path, identity and tag of the history, read with git (no plugin needed).
        [[nodiscard]] std::expected<bo::HistoryInventory, bo::PluginError>
        inventory(const std::filesystem::path& repositoryPath, std::stop_token stopToken = {}) const;

        /// Cleanup presets: the built-in ones, then the user's (plugin option `cleanup_presets`; unreadable = none).
        [[nodiscard]] std::vector<bo::CleanupPreset> cleanupPresets() const;
        /// Saves the user's presets (built-in ones in the list are skipped).
        [[nodiscard]] std::expected<void, bo::PluginError> setUserCleanupPresets(const std::vector<bo::CleanupPreset>& presets) const;

        /// Checks that the repository can be rewritten and takes the snapshot used afterwards.
        [[nodiscard]] std::expected<bo::RewritePreflight, bo::PluginError>
        preflight(const std::filesystem::path& repositoryPath, std::stop_token stopToken = {}) const;

        /// Rewrites the history of `repositoryPath`, all under the repository lock:
        /// validate the plan, preflight, verified backup, filter-repo, then remotes and upstreams restored
        /// and old backups pruned. If filter-repo fails or is cancelled, the repository is restored from the
        /// backup before returning the error (whose message then says so).
        [[nodiscard]] std::expected<bo::RewriteOutcome, bo::PluginError>
        rewrite(const std::filesystem::path& repositoryPath,
                const bo::RewritePlan& plan,
                std::stop_token stopToken = {},
                bo::HistoryRewriteProgressCallback onProgress = {}) const;

        /// Force-pushes rewritten branches with explicit leases (`--force-with-lease=<ref>:<old value>`),
        /// never a plain `--force`. A branch never pushed before is leased as "must not exist".
        [[nodiscard]] std::expected<std::vector<ForcePushRefResult>, bo::PluginError>
        forcePush(const std::filesystem::path& repositoryPath,
                  const ForcePushRequest& request,
                  std::stop_token stopToken = {}) const;

        /// `git push --porcelain` output -> one result per branch.
        [[nodiscard]] static std::vector<ForcePushRefResult> parsePushPorcelain(std::string_view output);

        /// Folder of the backups: the user's choice when absolute, else the default one.
        [[nodiscard]] std::filesystem::path backupRoot() const;

        [[nodiscard]] std::vector<bo::BackupInfo> listBackups(const std::filesystem::path& repositoryPath) const;

        /// Puts the repository back as recorded in `backup`, holding the repository lock.
        [[nodiscard]] std::expected<void, bo::PluginError>
        restoreBackup(const std::filesystem::path& repositoryPath,
                      const bo::BackupInfo& backup,
                      std::stop_token stopToken = {}) const;

        [[nodiscard]] static std::string formatAnalysisAsMarkdown(const bo::RepoAnalysisReport& report,
                                                                  std::string_view repositoryDisplayName = {},
                                                                  std::size_t maxRows = 20);

        /// "1.5 MiB", "820 B" (binary units).
        [[nodiscard]] static std::string formatBytes(std::uint64_t bytes);

    protected:
        struct ActiveProvider
        {
            const ports::IHistoryRewriterProvider* provider = nullptr;
            bo::PluginState state;
            bo::PluginLaunchSpec launch;
        };

        [[nodiscard]] std::expected<ActiveProvider, bo::PluginError> requireProvider() const;
        [[nodiscard]] bo::FilterRepoEnvironment environment(std::chrono::seconds timeout) const;
        [[nodiscard]] std::expected<const HistoryRewriteSafety*, bo::PluginError> requireSafety() const;
        [[nodiscard]] bo::HistoryRewriteOptions options() const;

        const PluginManagerService& pluginManager_;
        std::vector<const ports::IHistoryRewriterProvider*> providers_;
        HistoryRewriteServiceConfig config_;
        git::ports::IGitCommandExecutor* git_ = nullptr;
        std::optional<HistoryRewriteSafety> safety_;
    };
} // namespace gf::plugins::bl
