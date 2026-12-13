#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"
#include "core/modules/plugins/bl/history_rewrite_plan.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/shared/utf8_path.hpp"

#include <array>
#include <cstdio>
#include <sstream>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr auto kAnalyzeTimeout = std::chrono::minutes(30);

        [[nodiscard]] std::string escapeMarkdownCell(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size());
            for (const char c : text)
            {
                if (c == '|' || c == '`') out.push_back('\\');
                out.push_back(c);
            }
            return out;
        }
    } // namespace

    HistoryRewriteService::HistoryRewriteService(const PluginManagerService& pluginManager,
                                                 std::vector<const ports::IHistoryRewriterProvider*> providers,
                                                 git::ports::IGitCommandExecutor* git,
                                                 HistoryRewriteServiceConfig config)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
        , config_(std::move(config))
    {
        if (git != nullptr) safety_.emplace(*git);
    }

    bo::FilterRepoEnvironment HistoryRewriteService::environment(const std::chrono::seconds timeout) const
    {
        return bo::FilterRepoEnvironment{.gitExecutableDirectory = config_.gitExecutableDirectory, .timeout = timeout};
    }

    std::expected<const HistoryRewriteSafety*, bo::PluginError> HistoryRewriteService::requireSafety() const
    {
        if (!safety_)
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument,
                                                   "History rewriting is not available in this build."});
        }
        return &*safety_;
    }

    bo::HistoryRewriteOptions HistoryRewriteService::options() const
    {
        if (auto state = pluginManager_.getPluginState(bo::kGitFilterRepoPluginId))
        {
            return PluginSettingsCodec::extractHistoryRewriteOptions(state->config);
        }
        return {};
    }

    std::filesystem::path HistoryRewriteService::backupRoot() const
    {
        const auto opts = options();
        if (!opts.backupDirectory.empty())
        {
            auto chosen = core::utf8ToPath(opts.backupDirectory);
            if (chosen.is_absolute()) return chosen;
        }
        return config_.defaultBackupRoot;
    }

    std::expected<bo::RewritePreflight, bo::PluginError>
    HistoryRewriteService::preflight(const std::filesystem::path& repositoryPath, const std::stop_token stopToken) const
    {
        auto safety = requireSafety();
        if (!safety) return std::unexpected(safety.error());
        return (*safety)->preflight(repositoryPath, stopToken);
    }

    std::expected<bo::RewriteOutcome, bo::PluginError>
    HistoryRewriteService::rewrite(const std::filesystem::path& repositoryPath,
                                   const bo::RewritePlan& plan,
                                   const std::stop_token stopToken,
                                   bo::HistoryRewriteProgressCallback onProgress) const
    {
        const auto progress = [&onProgress](std::string message)
        {
            if (onProgress) onProgress(bo::HistoryRewriteProgress{std::move(message)});
        };
        const auto cancelled = []
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, "Cancelled."});
        };

        if (auto valid = HistoryRewritePlanBuilder::validate(plan); !valid) return std::unexpected(valid.error());
        auto active = requireProvider();
        if (!active) return std::unexpected(active.error());
        auto safetyRes = requireSafety();
        if (!safetyRes) return std::unexpected(safetyRes.error());
        const HistoryRewriteSafety& safety = **safetyRes;
        const auto root = backupRoot();
        if (root.empty() || !root.is_absolute())
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument,
                                                   "The backup folder must be an absolute path."});
        }

        // Nothing else touches the repository until the rewrite is complete or undone.
        auto lock = git::bl::RepositoryLockCoordinator::instance().acquire(repositoryPath);

        progress("Checking the repository...");
        auto checks = safety.preflight(repositoryPath, stopToken);
        if (!checks) return std::unexpected(checks.error());
        if (!checks->canProceed())
        {
            const auto& blocker = checks->blockers.front();
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument,
                                                   blocker.message + (blocker.detail.empty() ? "" : " " + blocker.detail)});
        }
        auto gitDir = safety.gitDirectory(repositoryPath);
        if (!gitDir) return std::unexpected(gitDir.error());
        if (stopToken.stop_requested()) return cancelled();

        progress("Creating backup...");
        std::vector<std::string> summary;
        summary.reserve(plan.operations.size());
        for (const auto& op : plan.operations) summary.push_back(HistoryRewritePlanBuilder::describe(op));
        auto backup = safety.createBackup(repositoryPath, checks->snapshot, root, summary, stopToken);
        if (!backup) return std::unexpected(backup.error());
        if (stopToken.stop_requested())
        {
            std::error_code ec;
            std::filesystem::remove_all(backup->directory, ec);
            return cancelled();
        }

        auto env = environment(std::chrono::hours(4));
        env.gitDirectory = *gitDir;
        auto run = active->provider->rewrite(active->launch, repositoryPath, plan, env, stopToken, onProgress);
        if (!run)
        {
            // Cancelled or failed half-way: put everything back. The restore itself is never cancelled.
            progress("Restoring the repository from the backup...");
            if (auto restored = safety.restoreBackup(repositoryPath, *backup, {}); !restored)
            {
                return std::unexpected(bo::PluginError{
                    bo::PluginErrorCode::ExecutionFailed,
                    "The rewrite failed and the automatic restore failed too. Restore manually from: "
                        + core::pathToUtf8(backup->bundlePath) + " (" + restored.error().message + ")"});
            }
            if (run.error().code == bo::PluginErrorCode::Cancelled)
            {
                return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled,
                                                       "Rewrite cancelled: the repository was restored from the backup."});
            }
            return std::unexpected(bo::PluginError{
                run.error().code,
                "The repository was restored from the backup after this error: " + run.error().message});
        }

        bo::RewriteOutcome outcome;
        outcome.run = std::move(*run);
        outcome.before = checks->snapshot;

        progress("Restoring remotes...");
        if (auto remotes = safety.restoreRemotes(repositoryPath, outcome.before.remoteConfig, outcome.before.upstreams))
        {
            outcome.restoredRemotes = std::move(*remotes);
        }
        if (auto after = safety.snapshot(repositoryPath)) outcome.after = std::move(*after);

        const auto keep = options().keepBackups;
        outcome.prunedBackups = HistoryRewriteSafety::pruneBackups(root, repositoryPath,
                                                                   static_cast<std::size_t>(std::max(keep, 0)));
        outcome.backup = std::move(*backup);
        return outcome;
    }

    std::vector<bo::BackupInfo> HistoryRewriteService::listBackups(const std::filesystem::path& repositoryPath) const
    {
        const auto root = backupRoot();
        if (root.empty()) return {};
        return HistoryRewriteSafety::listBackups(root, repositoryPath);
    }

    std::expected<void, bo::PluginError>
    HistoryRewriteService::restoreBackup(const std::filesystem::path& repositoryPath,
                                         const bo::BackupInfo& backup,
                                         const std::stop_token stopToken) const
    {
        auto safety = requireSafety();
        if (!safety) return std::unexpected(safety.error());
        auto lock = git::bl::RepositoryLockCoordinator::instance().acquire(repositoryPath);
        return (*safety)->restoreBackup(repositoryPath, backup, stopToken);
    }

    std::expected<HistoryRewriteService::ActiveProvider, bo::PluginError> HistoryRewriteService::requireProvider() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::HistoryRewriter);
        if (!active) return std::unexpected(active.error());

        if (!active->has_value())
        {
            if (auto all = pluginManager_.listPlugins())
            {
                for (const auto& state : *all)
                {
                    if (state.descriptor.capability == bo::PluginCapability::HistoryRewriter && state.config.enabled
                        && !state.isReady())
                    {
                        return std::unexpected(bo::PluginError{
                            .code = bo::PluginErrorCode::BinaryNotFound,
                            .message = state.lastError.empty()
                                           ? "History rewriter plugin is not available."
                                           : state.lastError
                        });
                    }
                }
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::PluginDisabled,
                .message = "No history rewriter plugin is currently enabled."
            });
        }

        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == (*active)->descriptor.id)
            {
                ActiveProvider out{.provider = provider, .state = std::move(**active), .launch = {}};
                out.launch = PluginManagerService::launchSpecFor(out.state);
                return out;
            }
        }
        return std::unexpected(bo::PluginError{
            .code = bo::PluginErrorCode::NotFound,
            .message = "No provider adapter registered for plugin: " + (*active)->descriptor.id
        });
    }

    std::expected<bool, bo::PluginError> HistoryRewriteService::isAvailable() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::HistoryRewriter);
        if (!active) return std::unexpected(active.error());
        if (!active->has_value()) return false;
        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == (*active)->descriptor.id) return true;
        }
        return false;
    }

    std::expected<bo::RepoAnalysisReport, bo::PluginError>
    HistoryRewriteService::analyze(const std::filesystem::path& repositoryPath,
                                   const std::stop_token stopToken,
                                   bo::HistoryRewriteProgressCallback onProgress) const
    {
        auto active = requireProvider();
        if (!active) return std::unexpected(active.error());

        auto report = active->provider->analyze(active->launch, repositoryPath, environment(kAnalyzeTimeout),
                                                stopToken, std::move(onProgress));
        if (!report) return report;
        report->providerVersion = !active->state.detectedVersion.empty() ? active->state.detectedVersion
                                                                         : active->state.descriptor.latestVersion;
        return report;
    }

    std::string HistoryRewriteService::formatBytes(const std::uint64_t bytes)
    {
        constexpr std::array<const char*, 5> kUnits{"B", "KiB", "MiB", "GiB", "TiB"};
        if (bytes < 1024) return std::to_string(bytes) + " B";
        double value = static_cast<double>(bytes);
        std::size_t unit = 0;
        while (value >= 1024.0 && unit + 1 < kUnits.size())
        {
            value /= 1024.0;
            ++unit;
        }
        std::array<char, 32> buffer{};
        std::snprintf(buffer.data(), buffer.size(), "%.1f %s", value, kUnits[unit]);
        return std::string(buffer.data());
    }

    std::string HistoryRewriteService::formatAnalysisAsMarkdown(const bo::RepoAnalysisReport& report,
                                                                const std::string_view repositoryDisplayName,
                                                                const std::size_t maxRows)
    {
        std::ostringstream oss;
        oss << "### History Analysis";
        if (!repositoryDisplayName.empty()) oss << " — " << repositoryDisplayName;
        oss << "\n\n";
        oss << "| Commits | Files | Packed size | Unpacked size |\n";
        oss << "| ---: | ---: | ---: | ---: |\n";
        oss << "| " << report.commitCount << " | " << report.fileCount << " | " << formatBytes(report.totalPackedBytes)
            << " | " << formatBytes(report.totalUnpackedBytes) << " |\n\n";

        const auto sizeTable = [&](const char* title, const std::vector<bo::AnalysisSizeEntry>& rows)
        {
            if (rows.empty()) return;
            oss << "#### " << title << "\n\n";
            oss << "| Name | Packed | Unpacked | Deleted |\n";
            oss << "| :--- | ---: | ---: | :--- |\n";
            for (std::size_t i = 0; i < rows.size() && i < maxRows; ++i)
            {
                const auto& r = rows[i];
                oss << "| `" << escapeMarkdownCell(r.name) << "` | " << formatBytes(r.packedBytes) << " | "
                    << formatBytes(r.unpackedBytes) << " | " << (r.isDeleted() ? r.deletedOn : "-") << " |\n";
            }
            oss << "\n";
        };
        sizeTable("Largest paths", report.paths);
        sizeTable("Deleted paths still in history", report.deletedPaths);
        sizeTable("Extensions", report.extensions);
        return oss.str();
    }
} // namespace gf::plugins::bl
