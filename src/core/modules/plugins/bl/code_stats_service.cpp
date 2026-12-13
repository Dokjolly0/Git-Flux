#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"

#include <cstdio>
#include <sstream>

namespace gf::plugins::bl
{
    namespace
    {
        void applyRepositorySettings(bo::CodeStatsOptions& options, const bo::RepositoryCodeStatsSettings& settings)
        {
            options.repositoryExcludePatterns = settings.excludePatterns;
            options.respectIgnoreFiles = settings.respectIgnoreFiles;
            options.respectVcsIgnore = settings.respectVcsIgnore;
        }

        /// The settings of the repositories belong to the Tokei plugin, the only code statistics provider.
        constexpr std::string_view kSettingsPluginId = bo::kTokeiPluginId;

        void appendCsvField(std::string& out, const std::string_view field)
        {
            if (field.find_first_of(",\"\r\n") == std::string_view::npos)
            {
                out.append(field);
                return;
            }
            out.push_back('"');
            for (const char c : field)
            {
                if (c == '"') out.push_back('"');
                out.push_back(c);
            }
            out.push_back('"');
        }

        [[nodiscard]] std::string formatPercent(const double value)
        {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.1f", value);
            return buffer;
        }
    } // namespace

    CodeStatsService::CodeStatsService(const PluginManagerService& pluginManager,
                                       std::vector<const ports::ICodeStatsProvider*> providers)
        : pluginManager_(pluginManager)
        , providers_(std::move(providers))
    {
    }

    const ports::ICodeStatsProvider* CodeStatsService::findProvider(const std::string_view pluginId) const noexcept
    {
        for (const auto* provider : providers_)
        {
            if (provider != nullptr && provider->pluginId() == pluginId)
            {
                return provider;
            }
        }
        return nullptr;
    }

    std::expected<bool, bo::PluginError> CodeStatsService::isAvailable() const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::CodeStats);
        if (!active) return std::unexpected(active.error());
        if (!active->has_value()) return false;
        return findProvider((*active)->descriptor.id) != nullptr;
    }

    std::expected<bo::CodeStatsReport, bo::PluginError>
    CodeStatsService::analyzeRepository(const std::filesystem::path& repositoryPath,
                                        const std::optional<bo::CodeStatsOptions>& overrideOptions,
                                        const std::stop_token stopToken) const
    {
        auto active = pluginManager_.resolveActiveProvider(bo::PluginCapability::CodeStats);
        if (!active) return std::unexpected(active.error());

        if (!active->has_value())
        {
            // Distinguish between "disabled" and "enabled but missing binary" for actionable UI feedback.
            auto all = pluginManager_.listPlugins();
            if (all)
            {
                for (const auto& state : *all)
                {
                    if (state.descriptor.capability == bo::PluginCapability::CodeStats && state.config.enabled
                        && !state.isReady())
                    {
                        return std::unexpected(bo::PluginError{
                            .code = bo::PluginErrorCode::BinaryNotFound,
                            .message = state.lastError.empty()
                                           ? "Code statistics plugin binary is not available."
                                           : state.lastError
                        });
                    }
                }
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::PluginDisabled,
                .message = "No code statistics plugin is currently enabled."
            });
        }

        const bo::PluginState& pluginState = **active;
        const auto* provider = findProvider(pluginState.descriptor.id);
        if (provider == nullptr)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::NotFound,
                .message = "No provider adapter registered for plugin: " + pluginState.descriptor.id
            });
        }

        bo::CodeStatsOptions options;
        if (overrideOptions)
        {
            options = *overrideOptions;
        }
        else
        {
            options = PluginSettingsCodec::extractCodeStatsOptions(pluginState.config);
            applyRepositorySettings(
                options, PluginSettingsCodec::extractRepositoryCodeStatsSettings(pluginState.config, repositoryPath));
        }

        auto report = provider->analyzeRepository(pluginState.resolvedBinaryPath, repositoryPath, options, stopToken);
        if (!report) return report;

        if (!pluginState.detectedVersion.empty())
        {
            report->providerVersion = pluginState.detectedVersion;
        }
        else if (!stopToken.stop_requested())
        {
            if (auto detected = provider->detectVersion(pluginState.resolvedBinaryPath, stopToken))
            {
                report->providerVersion = std::move(*detected);
            }
        }
        return report;
    }

    bo::CodeStatsOptions CodeStatsService::loadGlobalOptions() const
    {
        const auto state = pluginManager_.getPluginState(kSettingsPluginId);
        if (!state) return {};
        return PluginSettingsCodec::extractCodeStatsOptions(state->config);
    }

    bo::CodeStatsOptions CodeStatsService::loadOptionsFor(const std::filesystem::path& repositoryPath) const
    {
        auto options = loadGlobalOptions();
        applyRepositorySettings(options, loadRepositorySettings(repositoryPath));
        return options;
    }

    bo::RepositoryCodeStatsSettings
    CodeStatsService::loadRepositorySettings(const std::filesystem::path& repositoryPath) const
    {
        const auto state = pluginManager_.getPluginState(kSettingsPluginId);
        if (!state) return {};
        return PluginSettingsCodec::extractRepositoryCodeStatsSettings(state->config, repositoryPath);
    }

    std::expected<void, bo::PluginError>
    CodeStatsService::saveRepositorySettings(const std::filesystem::path& repositoryPath,
                                             const bo::RepositoryCodeStatsSettings& settings) const
    {
        const std::string key = PluginSettingsCodec::normalizeRepositoryKey(repositoryPath);
        if (key.empty())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Repository path cannot be empty."
            });
        }

        const auto state = pluginManager_.getPluginState(kSettingsPluginId);
        if (!state) return std::unexpected(state.error());

        RepositoryCodeStatsSettingsMap map;
        if (const auto it = state->config.options.find(option_keys::kTokeiRepositorySettings);
            it != state->config.options.end())
        {
            // Unreadable stored settings are replaced rather than blocking every later change.
            map = PluginSettingsCodec::decodeRepositoryCodeStatsSettings(it->second).value_or(RepositoryCodeStatsSettingsMap{});
        }

        if (settings.isDefault()) map.erase(key);
        else map[key] = settings;

        auto saved = pluginManager_.setPluginOption(kSettingsPluginId, option_keys::kTokeiRepositorySettings,
                                                    PluginSettingsCodec::encodeRepositoryCodeStatsSettings(map));
        if (!saved) return std::unexpected(saved.error());
        return {};
    }

    const std::vector<bo::CodeStatsExclusionPreset>& CodeStatsService::builtInExclusionPresets()
    {
        static const std::vector<bo::CodeStatsExclusionPreset> presets = {
            {.id = "build-output", .name = "Build output", .patterns = {"build/", "out/", "dist/", "target/", "bin/", "obj/"}},
            {.id = "dependencies", .name = "Dependencies",
             .patterns = {"node_modules/", "vendor/", "third_party/", "3rdparty/", ".venv/", "venv/"}},
            {.id = "generated", .name = "Minified and generated files",
             .patterns = {"*.min.js", "*.min.css", "*.generated.*", "*_pb2.py", "*.pb.go", "*.pb.cc", "*.pb.h"}},
            {.id = "lockfiles", .name = "Lockfiles",
             .patterns = {"package-lock.json", "yarn.lock", "pnpm-lock.yaml", "Cargo.lock", "poetry.lock", "composer.lock"}},
        };
        return presets;
    }

    std::string CodeStatsService::formatReportAsMarkdown(const bo::CodeStatsReport& report,
                                                         const std::string_view repositoryDisplayName)
    {
        std::ostringstream oss;
        if (!repositoryDisplayName.empty())
        {
            oss << "### Code Statistics — " << repositoryDisplayName << "\n\n";
        }
        else
        {
            oss << "### Code Statistics\n\n";
        }

        oss << "| Language | Files | Code | Comments | Blanks | Total | Share |\n";
        oss << "| :--- | ---: | ---: | ---: | ---: | ---: | ---: |\n";

        char pctBuf[32];
        for (const auto& lang : report.languages)
        {
            std::snprintf(pctBuf, sizeof(pctBuf), "%.1f%%", lang.codeSharePercent);
            oss << "| " << lang.language
                << " | " << lang.files
                << " | " << lang.code
                << " | " << lang.comments
                << " | " << lang.blanks
                << " | " << lang.lines
                << " | " << pctBuf << " |\n";
        }

        oss << "| **Total** | **" << report.totalFiles
            << "** | **" << report.totalCode
            << "** | **" << report.totalComments
            << "** | **" << report.totalBlanks
            << "** | **" << report.totalLines
            << "** | **100.0%** |\n";

        if (!report.appliedExcludePatterns.empty())
        {
            oss << "\nExcluded:";
            for (std::size_t i = 0; i < report.appliedExcludePatterns.size(); ++i)
            {
                oss << (i == 0 ? " `" : ", `") << report.appliedExcludePatterns[i] << '`';
            }
            oss << '\n';
        }
        return oss.str();
    }

    std::string CodeStatsService::formatReportAsCsv(const bo::CodeStatsReport& report)
    {
        std::string out = "Language,Files,Code,Comments,Blanks,Total,Share\r\n";
        const auto appendRow = [&out](const std::string_view name, const std::uint64_t files, const std::uint64_t code,
                                      const std::uint64_t comments, const std::uint64_t blanks,
                                      const std::uint64_t lines, const double share)
        {
            appendCsvField(out, name);
            for (const auto value : {files, code, comments, blanks, lines})
            {
                out.push_back(',');
                out.append(std::to_string(value));
            }
            out.push_back(',');
            out.append(formatPercent(share));
            out.append("\r\n");
        };
        for (const auto& lang : report.languages)
        {
            appendRow(lang.language, lang.files, lang.code, lang.comments, lang.blanks, lang.lines,
                      lang.codeSharePercent);
        }
        appendRow("Total", report.totalFiles, report.totalCode, report.totalComments, report.totalBlanks,
                  report.totalLines, report.languages.empty() ? 0.0 : 100.0);
        return out;
    }

    std::string CodeStatsService::formatReportAsJson(const bo::CodeStatsReport& report,
                                                     const std::string_view repositoryDisplayName,
                                                     const bool withFiles)
    {
        using detail::appendJsonString;
        std::string out = "{\n  \"repository\": ";
        appendJsonString(out, repositoryDisplayName);
        out.append(",\n  \"provider\": ");
        appendJsonString(out, report.providerPluginId);
        out.append(",\n  \"providerVersion\": ");
        appendJsonString(out, report.providerVersion);
        out.append(",\n  \"embeddedIncluded\": ");
        out.append(report.embeddedIncluded ? "true" : "false");
        out.append(",\n  \"excluded\": [");
        for (std::size_t i = 0; i < report.appliedExcludePatterns.size(); ++i)
        {
            if (i > 0) out.append(", ");
            appendJsonString(out, report.appliedExcludePatterns[i]);
        }
        out.append("],\n  \"total\": {\"files\": " + std::to_string(report.totalFiles)
                   + ", \"code\": " + std::to_string(report.totalCode)
                   + ", \"comments\": " + std::to_string(report.totalComments)
                   + ", \"blanks\": " + std::to_string(report.totalBlanks)
                   + ", \"lines\": " + std::to_string(report.totalLines) + "},\n  \"languages\": [");
        for (std::size_t i = 0; i < report.languages.size(); ++i)
        {
            const auto& lang = report.languages[i];
            out.append(i == 0 ? "\n    {\"name\": " : ",\n    {\"name\": ");
            appendJsonString(out, lang.language);
            out.append(", \"files\": " + std::to_string(lang.files)
                       + ", \"code\": " + std::to_string(lang.code)
                       + ", \"comments\": " + std::to_string(lang.comments)
                       + ", \"blanks\": " + std::to_string(lang.blanks)
                       + ", \"lines\": " + std::to_string(lang.lines)
                       + ", \"embeddedCode\": " + std::to_string(lang.embeddedCode)
                       + ", \"share\": " + formatPercent(lang.codeSharePercent) + "}");
        }
        out.append(report.languages.empty() ? "]" : "\n  ]");
        if (withFiles)
        {
            out.append(",\n  \"filesTruncated\": ");
            out.append(report.filesTruncated ? "true" : "false");
            out.append(",\n  \"files\": [");
            for (std::size_t i = 0; i < report.files.size(); ++i)
            {
                const auto& file = report.files[i];
                out.append(i == 0 ? "\n    {\"path\": " : ",\n    {\"path\": ");
                appendJsonString(out, file.path);
                out.append(", \"language\": ");
                appendJsonString(out, file.language);
                out.append(", \"code\": " + std::to_string(file.code)
                           + ", \"comments\": " + std::to_string(file.comments)
                           + ", \"blanks\": " + std::to_string(file.blanks)
                           + ", \"embeddedCode\": " + std::to_string(file.embeddedCode) + "}");
            }
            out.append(report.files.empty() ? "]" : "\n  ]");
        }
        out.append("\n}\n");
        return out;
    }
} // namespace gf::plugins::bl
