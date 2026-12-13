#include "core/modules/plugins/bl/history_rewrite_service.hpp"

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
                                                 std::filesystem::path gitExecutableDirectory)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
        , gitExecutableDirectory_(std::move(gitExecutableDirectory))
    {
    }

    bo::FilterRepoEnvironment HistoryRewriteService::environment(const std::chrono::seconds timeout) const
    {
        return bo::FilterRepoEnvironment{.gitExecutableDirectory = gitExecutableDirectory_, .timeout = timeout};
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
