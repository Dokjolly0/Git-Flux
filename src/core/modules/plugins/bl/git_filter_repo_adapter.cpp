#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/filter_repo_analysis_parser.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <chrono>
#include <system_error>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr std::size_t kMaxErrorTailBytes = 2000;

        [[nodiscard]] bo::PluginError mapProcessError(const ports::ExternalProcessError& err)
        {
            switch (err.kind)
            {
            case ports::ExternalProcessErrorKind::NotFound:
                return bo::PluginError{bo::PluginErrorCode::BinaryNotFound, err.message};
            case ports::ExternalProcessErrorKind::Cancelled:
                return bo::PluginError{bo::PluginErrorCode::Cancelled, err.message};
            default:
                return bo::PluginError{bo::PluginErrorCode::ExecutionFailed, err.message};
            }
        }

        [[nodiscard]] std::string tail(const std::string_view text)
        {
            std::string_view t = core::trim(text);
            if (t.size() > kMaxErrorTailBytes) t = t.substr(t.size() - kMaxErrorTailBytes);
            return std::string(t);
        }

        struct TempDirGuard
        {
            std::filesystem::path path;
            ~TempDirGuard()
            {
                if (!path.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove_all(path, ec);
                }
            }
        };
    } // namespace

    GitFilterRepoAdapter::GitFilterRepoAdapter(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    std::vector<std::pair<std::string, std::string>>
    GitFilterRepoAdapter::buildEnvironment(const bo::FilterRepoEnvironment& environment)
    {
        std::vector<std::pair<std::string, std::string>> env{
            // Untranslated messages: GitFlux parses filter-repo's output and translates on its own.
            {"LANGUAGE", "C"},
            {"PYTHONUTF8", "1"},
            {"PYTHONIOENCODING", "utf-8"},
            {"PYTHONDONTWRITEBYTECODE", "1"},
            {"GIT_TERMINAL_PROMPT", "0"},
        };
        if (!environment.gitExecutableDirectory.empty())
        {
#ifdef _WIN32
            constexpr char kSeparator = ';';
#else
            constexpr char kSeparator = ':';
#endif
            std::string path = core::pathToUtf8(environment.gitExecutableDirectory);
            if (const auto inherited = core::getEnvVar("PATH"); inherited && !inherited->empty())
            {
                path.push_back(kSeparator);
                path.append(*inherited);
            }
            env.emplace_back("PATH", std::move(path));
        }
        return env;
    }

    std::string GitFilterRepoAdapter::sanitizeProgressLine(const std::string_view rawLine)
    {
        std::string_view line = rawLine;
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);
        if (const auto cr = line.rfind('\r'); cr != std::string_view::npos) line = line.substr(cr + 1);

        std::string out;
        out.reserve(line.size());
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            const auto ch = static_cast<unsigned char>(line[i]);
            if (ch == 0x1B && i + 1 < line.size() && line[i + 1] == '[')
            {
                i += 2;
                while (i < line.size() && !(line[i] >= '@' && line[i] <= '~')) ++i;
                continue;
            }
            if (ch < 0x20 || ch == 0x7F)
            {
                if (ch == '\t') out.push_back(' ');
                continue;
            }
            out.push_back(static_cast<char>(ch));
        }
        return std::string(core::trim(out));
    }

    std::vector<std::string> GitFilterRepoAdapter::buildAnalyzeArguments(const std::filesystem::path& reportDir)
    {
        return {"--analyze", "--report-dir", core::pathToUtf8(reportDir)};
    }

    ports::ExternalProcessRequest
    GitFilterRepoAdapter::makeRequest(const bo::PluginLaunchSpec& launch,
                                      std::vector<std::string> arguments,
                                      const std::filesystem::path& workingDirectory,
                                      const bo::FilterRepoEnvironment& environment,
                                      const bo::HistoryRewriteProgressCallback& onProgress) const
    {
        ports::ExternalProcessRequest request;
        request.executable = launch.executable;
        request.arguments = launch.prefixArguments;
        request.arguments.insert(request.arguments.end(), std::make_move_iterator(arguments.begin()),
                                 std::make_move_iterator(arguments.end()));
        request.workingDirectory = workingDirectory;
        request.timeout = std::chrono::duration_cast<std::chrono::milliseconds>(environment.timeout);
        request.extraEnvironment = buildEnvironment(environment);
        if (onProgress)
        {
            request.onOutputLine = [onProgress](bool, const std::string_view line)
            {
                std::string message = sanitizeProgressLine(line);
                if (!message.empty()) onProgress(bo::HistoryRewriteProgress{std::move(message)});
            };
        }
        return request;
    }

    std::expected<std::string, bo::PluginError>
    GitFilterRepoAdapter::detectVersion(const bo::PluginLaunchSpec& launch,
                                        const bo::FilterRepoEnvironment& environment,
                                        const std::stop_token stopToken) const
    {
        bo::FilterRepoEnvironment quick = environment;
        quick.timeout = std::chrono::seconds(15);
        auto result = processRunner_.run(makeRequest(launch, {"--version"}, {}, quick, {}), stopToken);
        if (!result) return std::unexpected(mapProcessError(result.error()));
        if (result->exitCode != 0)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = "git-filter-repo --version exited with code " + std::to_string(result->exitCode)
            });
        }
        // Prints the abbreviated commit of the release (e.g. "a40bce548d2c").
        return std::string(core::trim(result->stdOut));
    }

    std::expected<bo::RepoAnalysisReport, bo::PluginError>
    GitFilterRepoAdapter::analyze(const bo::PluginLaunchSpec& launch,
                                  const std::filesystem::path& repositoryPath,
                                  const bo::FilterRepoEnvironment& environment,
                                  const std::stop_token stopToken,
                                  bo::HistoryRewriteProgressCallback onProgress) const
    {
        // filter-repo refuses an existing report directory: give it a fresh one outside the repository.
        TempDirGuard reportGuard{std::filesystem::temp_directory_path()
                                 / core::utf8ToPath(core::generateUniqueId("gf-filter-repo-analysis"))};
        const auto started = std::chrono::steady_clock::now();

        if (onProgress) onProgress(bo::HistoryRewriteProgress{"Analyzing repository history..."});
        auto result = processRunner_.run(
            makeRequest(launch, buildAnalyzeArguments(reportGuard.path), repositoryPath, environment, onProgress),
            stopToken);
        if (!result) return std::unexpected(mapProcessError(result.error()));
        if (result->exitCode != 0)
        {
            const std::string details = tail(result->stdErr.empty() ? result->stdOut : result->stdErr);
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = "git-filter-repo analysis failed: " + details
            });
        }

        auto report = FilterRepoAnalysisParser::parseReportDirectory(reportGuard.path);
        if (!report) return report;
        report->repositoryPath = core::pathToUtf8(repositoryPath);
        report->providerPluginId = std::string(bo::kGitFilterRepoPluginId);
        report->elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - started)
                                .count();
        return report;
    }
} // namespace gf::plugins::bl
