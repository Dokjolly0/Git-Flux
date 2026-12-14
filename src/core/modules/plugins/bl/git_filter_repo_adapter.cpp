#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/filter_repo_analysis_parser.hpp"
#include "core/modules/plugins/bl/history_rewrite_plan.hpp"
#include "core/shared/env_var.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <chrono>
#include <fstream>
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
            /// Files overwritten with zeros before removal (they hold secrets).
            std::vector<std::filesystem::path> sensitiveFiles;
            ~TempDirGuard()
            {
                std::error_code ec;
                for (const auto& file : sensitiveFiles)
                {
                    const auto size = std::filesystem::file_size(file, ec);
                    if (ec) continue;
                    std::ofstream wipe(file, std::ios::binary | std::ios::in | std::ios::out);
                    const std::string zeros(static_cast<std::size_t>(size), '\0');
                    wipe.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
                }
                if (!path.empty()) std::filesystem::remove_all(path, ec);
            }
        };

        [[nodiscard]] std::string readSmallFile(const std::filesystem::path& file)
        {
            std::ifstream in(file, std::ios::binary);
            if (!in) return {};
            std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            return content;
        }

        [[nodiscard]] bool isNullObjectId(const std::string_view id) noexcept
        {
            return !id.empty() && id.find_first_not_of('0') == std::string_view::npos;
        }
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

    bo::RewriteRunResult GitFilterRepoAdapter::parseRunMetadata(const std::string_view commitMap,
                                                               const std::string_view refMap)
    {
        bo::RewriteRunResult result;
        const auto forEachDataLine = [](const std::string_view text, const auto& fn)
        {
            bool header = true;
            std::size_t pos = 0;
            while (pos < text.size())
            {
                const auto nl = text.find('\n', pos);
                const auto line = text.substr(pos, nl == std::string_view::npos ? text.size() - pos : nl - pos);
                pos = nl == std::string_view::npos ? text.size() : nl + 1;
                if (header)
                {
                    header = false;
                    continue;
                }
                if (!line.empty()) fn(line);
            }
        };

        forEachDataLine(commitMap, [&result](const std::string_view line)
        {
            const auto space = line.find(' ');
            if (space == std::string_view::npos) return;
            const auto oldId = line.substr(0, space);
            const auto newId = core::trim(line.substr(space + 1));
            ++result.commitsSeen;
            if (isNullObjectId(newId)) ++result.commitsRemoved;
            else if (oldId != newId) ++result.commitsRewritten;
        });
        forEachDataLine(refMap, [&result](const std::string_view line)
        {
            const auto first = line.find(' ');
            const auto second = first == std::string_view::npos ? first : line.find(' ', first + 1);
            if (second == std::string_view::npos) return;
            if (line.substr(0, first) != line.substr(first + 1, second - first - 1))
            {
                result.changedRefs.emplace_back(line.substr(second + 1));
            }
        });
        return result;
    }

    std::expected<bo::RewriteRunResult, bo::PluginError>
    GitFilterRepoAdapter::rewrite(const bo::PluginLaunchSpec& launch,
                                  const std::filesystem::path& repositoryPath,
                                  const bo::RewritePlan& plan,
                                  const bo::FilterRepoEnvironment& environment,
                                  const std::stop_token stopToken,
                                  bo::HistoryRewriteProgressCallback onProgress) const
    {
        // Argument files live outside the repository in an owner-only folder removed after the run.
        TempDirGuard argGuard{std::filesystem::temp_directory_path()
                              / core::utf8ToPath(core::generateUniqueId("gf-filter-repo-args")), {}};
        auto invocation = HistoryRewritePlanBuilder::build(plan, argGuard.path);
        if (!invocation) return std::unexpected(invocation.error());

        std::error_code ec;
        std::filesystem::create_directories(argGuard.path, ec);
        if (ec)
        {
            return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed,
                                                   "Unable to prepare the rewrite: " + ec.message()});
        }
        std::filesystem::permissions(argGuard.path, std::filesystem::perms::owner_all,
                                     std::filesystem::perm_options::replace, ec);
        for (const auto& file : invocation->files)
        {
            const auto filePath = argGuard.path / core::utf8ToPath(file.fileName);
            if (file.sensitive) argGuard.sensitiveFiles.push_back(filePath);
            {
                std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
                out.write(file.content.data(), static_cast<std::streamsize>(file.content.size()));
                if (!out)
                {
                    return std::unexpected(bo::PluginError{bo::PluginErrorCode::ExecutionFailed,
                                                           "Unable to prepare the rewrite."});
                }
            }
            std::filesystem::permissions(filePath,
                                         std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                         std::filesystem::perm_options::replace, ec);
        }

        // A stale marker older than a day makes filter-repo ask a question on stdin (which is closed).
        const auto gitDirMetadata =
            (environment.gitDirectory.empty() ? repositoryPath / ".git" : environment.gitDirectory) / "filter-repo";
        std::filesystem::remove(gitDirMetadata / "already_ran", ec);

        const auto started = std::chrono::steady_clock::now();
        if (onProgress) onProgress(bo::HistoryRewriteProgress{"Rewriting history..."});
        auto result = processRunner_.run(
            makeRequest(launch, std::move(invocation->arguments), repositoryPath, environment, onProgress), stopToken);
        if (!result) return std::unexpected(mapProcessError(result.error()));
        if (result->exitCode != 0)
        {
            const std::string details = tail(result->stdErr.empty() ? result->stdOut : result->stdErr);
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = "git-filter-repo failed: " + details
            });
        }

        auto run = parseRunMetadata(readSmallFile(gitDirMetadata / "commit-map"),
                                    readSmallFile(gitDirMetadata / "ref-map"));
        run.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - started)
                            .count();
        return run;
    }
} // namespace gf::plugins::bl
