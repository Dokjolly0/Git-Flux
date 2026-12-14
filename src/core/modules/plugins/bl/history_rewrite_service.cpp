#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/plugins/bl/history_cleanup_presets.hpp"
#include "core/modules/git/bl/https_credential.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"
#include "core/modules/plugins/bl/history_inventory_reader.hpp"
#include "core/modules/plugins/bl/history_rewrite_plan.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>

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
        , git_(git)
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

    std::vector<bo::CleanupPreset> HistoryRewriteService::cleanupPresets() const
    {
        std::vector<bo::CleanupPreset> presets = builtInCleanupPresets();
        if (auto state = pluginManager_.getPluginState(bo::kGitFilterRepoPluginId))
        {
            if (const auto it = state->config.options.find(option_keys::kFilterRepoCleanupPresets); it != state->config.options.end())
            {
                if (auto user = decodeCleanupPresets(it->second))
                {
                    for (auto& preset : *user) presets.push_back(std::move(preset));
                }
            }
        }
        return presets;
    }

    std::expected<void, bo::PluginError>
    HistoryRewriteService::setUserCleanupPresets(const std::vector<bo::CleanupPreset>& presets) const
    {
        std::vector<bo::CleanupPreset> user;
        for (const auto& preset : presets)
        {
            if (!preset.builtIn) user.push_back(preset);
        }
        auto saved = pluginManager_.setPluginOption(bo::kGitFilterRepoPluginId, option_keys::kFilterRepoCleanupPresets,
                                                    encodeCleanupPresets(user));
        if (!saved) return std::unexpected(saved.error());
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

    std::expected<bo::HistoryInventory, bo::PluginError>
    HistoryRewriteService::inventory(const std::filesystem::path& repositoryPath, const std::stop_token stopToken) const
    {
        if (git_ == nullptr)
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument,
                                                   "History rewriting is not available in this build."});
        }
        return HistoryInventoryReader(*git_).read(repositoryPath, stopToken);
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

    std::vector<ForcePushRefResult> HistoryRewriteService::parsePushPorcelain(const std::string_view output)
    {
        // "<flag>\t<from>:<to>\t<summary>"; flag '!' = rejected, '=' = up to date, others = updated.
        std::vector<ForcePushRefResult> results;
        std::size_t pos = 0;
        while (pos < output.size())
        {
            const auto nl = output.find('\n', pos);
            std::string_view line = output.substr(pos, nl == std::string_view::npos ? output.size() - pos : nl - pos);
            pos = nl == std::string_view::npos ? output.size() : nl + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.size() < 3 || line[1] != '\t') continue;
            const auto secondTab = line.find('\t', 2);
            if (secondTab == std::string_view::npos) continue;
            const auto refspec = line.substr(2, secondTab - 2);
            const auto colon = refspec.rfind(':');
            std::string_view to = colon == std::string_view::npos ? refspec : refspec.substr(colon + 1);
            constexpr std::string_view kHeads = "refs/heads/";
            if (to.starts_with(kHeads)) to.remove_prefix(kHeads.size());
            results.push_back({std::string(to), line[0] != '!', std::string(core::trim(line.substr(secondTab + 1)))});
        }
        return results;
    }

    std::expected<std::vector<ForcePushRefResult>, bo::PluginError>
    HistoryRewriteService::forcePush(const std::filesystem::path& repositoryPath,
                                     const ForcePushRequest& request,
                                     const std::stop_token stopToken) const
    {
        const auto invalid = [](std::string message)
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::InvalidArgument, std::move(message)});
        };
        if (git_ == nullptr) return invalid("History rewriting is not available in this build.");
        const auto remotes = request.before.remoteNames();
        if (request.remote.empty() || request.remote.starts_with('-')
            || std::ranges::find(remotes, request.remote) == remotes.end())
        {
            return invalid("Unknown remote: " + request.remote);
        }
        if (request.branches.empty()) return invalid("Choose at least one branch to push.");

        std::vector<std::string> args{"push", "--porcelain", request.remote};
        std::vector<std::string> refspecs;
        for (const auto& branch : request.branches)
        {
            if (branch.empty() || branch.starts_with('-') || branch.find_first_of(" \t\r\n:~^?*[\\") != std::string::npos)
            {
                return invalid("Invalid branch name: " + branch);
            }
            const std::string ref = "refs/heads/" + branch;
            // Empty expected value = the branch must not exist on the remote yet.
            const std::string expected = request.before.refObjectId("refs/remotes/" + request.remote + "/" + branch);
            args.push_back("--force-with-lease=" + ref + ":" + expected);
            refspecs.push_back(ref + ":" + ref);
        }
        args.insert(args.end(), refspecs.begin(), refspecs.end());

        git::bo::GitCommand command{
            .args = std::move(args),
            .workingDirectory = repositoryPath,
            .lockPolicy = git::bo::GitLockPolicy::Standard,
            .timeout = std::chrono::milliseconds{10LL * 60 * 1000},
        };
        command.extraEnvironment.emplace_back("GIT_TERMINAL_PROMPT", "0");
        if (request.httpsCredential) git::bl::applyHttpsCredential(command, request.httpsCredential);

        auto lock = git::bl::RepositoryLockCoordinator::instance().acquire(repositoryPath);
        auto res = git_->execute(command, stopToken);
        if (!res)
        {
            const auto code = res.error().kind == git::bo::GitErrorKind::Cancelled ? bo::PluginErrorCode::Cancelled
                                                                                   : bo::PluginErrorCode::ExecutionFailed;
            return std::unexpected(bo::PluginError{code, res.error().message});
        }
        if (res->cancelled) return std::unexpected(bo::PluginError{bo::PluginErrorCode::Cancelled, "Cancelled."});
        if (res->timedOut) return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed, "Git command timed out."});

        auto results = parsePushPorcelain(res->stdoutBytes);
        if (results.empty())
        {
            std::string details(core::trim(res->stderrBytes));
            if (details.size() > 1500) details = details.substr(details.size() - 1500);
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed, "Force push failed: " + details});
        }
        return results;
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
