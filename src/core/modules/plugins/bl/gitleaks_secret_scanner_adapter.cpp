#include "core/modules/plugins/bl/gitleaks_secret_scanner_adapter.hpp"
#include "core/modules/plugins/bl/gitleaks_json_parser.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr std::size_t kMaxIgnoredAllowlistEntries = 2000;
        constexpr int kMinTimeoutSeconds = 30;
        constexpr int kMaxTimeoutSeconds = 1800;

        [[nodiscard]] bool isHexId(const std::string_view id) noexcept
        {
            return id.size() >= 4 && id.size() <= 64
                && std::ranges::all_of(id, [](const char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
        }

        /// "<base>..<head>" or "-1 <commit>", ids only: gitleaks hands the text to `git log`, split at spaces.
        [[nodiscard]] bool isRevisionSpan(const std::string_view text) noexcept
        {
            if (text.starts_with("-1 ")) return isHexId(text.substr(3));
            const auto dots = text.find("..");
            return dots != std::string_view::npos && isHexId(text.substr(0, dots)) && isHexId(text.substr(dots + 2));
        }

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

        struct TempFileGuard
        {
            std::filesystem::path path;
            ~TempFileGuard()
            {
                if (!path.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove(path, ec);
                }
            }
        };

        [[nodiscard]] std::string escapeTomlBasicString(const std::string_view input)
        {
            std::string out;
            out.reserve(input.size() + 8);
            for (const unsigned char ch : input)
            {
                switch (ch)
                {
                case '\\': out.append("\\\\"); break;
                case '"': out.append("\\\""); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (ch >= 0x20) out.push_back(static_cast<char>(ch));
                    break;
                }
            }
            return out;
        }

        [[nodiscard]] std::string escapeRe2Path(const std::string_view pathUtf8)
        {
            std::string out;
            out.reserve(pathUtf8.size() * 2);
            for (const char ch : pathUtf8)
            {
                if (ch == '/' || ch == '\\')
                {
                    out.append("[/\\\\]");
                    continue;
                }
                switch (ch)
                {
                case '.':
                case '+':
                case '*':
                case '?':
                case '(':
                case ')':
                case '|':
                case '[':
                case ']':
                case '{':
                case '}':
                case '^':
                case '$':
                    out.push_back('\\');
                    out.push_back(ch);
                    break;
                default:
                    out.push_back(ch);
                    break;
                }
            }
            return out;
        }

        [[nodiscard]] std::string stripAnsiSequences(const std::string_view text)
        {
            std::string out;
            out.reserve(text.size());
            std::size_t i = 0;
            while (i < text.size())
            {
                if (text[i] == '\x1b' && (i + 1) < text.size() && text[i + 1] == '[')
                {
                    i += 2;
                    while (i < text.size())
                    {
                        const unsigned char c = static_cast<unsigned char>(text[i++]);
                        if (c >= 0x40 && c <= 0x7E) break;
                    }
                    continue;
                }
                out.push_back(text[i++]);
            }
            return out;
        }
    } // namespace

    GitleaksSecretScannerAdapter::GitleaksSecretScannerAdapter(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    int GitleaksSecretScannerAdapter::computeGoMaxProcs(const int requestedThreads) noexcept
    {
        if (requestedThreads > 0)
        {
            return std::clamp(requestedThreads, 1, 64);
        }
        const unsigned int hw = std::thread::hardware_concurrency();
        if (hw >= 2)
        {
            return static_cast<int>(hw / 2);
        }
        return 1;
    }

    std::string GitleaksSecretScannerAdapter::sanitizeProgressLine(const std::string_view rawLine)
    {
        const std::string noAnsi = stripAnsiSequences(rawLine);
        std::string_view line = core::trim(noAnsi);
        if (line.empty()) return {};

        // Strip zerolog timestamp + level prefix (e.g. "3:29PM INF ", "3:29PM WRN ", "2026-12-11T15:29:00Z INF ").
        constexpr std::string_view kLevels[] = {" INF ", " WRN ", " ERR ", " DBG ", " TRC "};
        for (const std::string_view lvl : kLevels)
        {
            const std::size_t idx = line.find(lvl);
            if (idx != std::string_view::npos && idx <= 32)
            {
                line = core::trim(line.substr(idx + lvl.size()));
                break;
            }
        }
        if (line.empty()) return {};

        // Never echo verbose secret lines if a custom config/flag emitted them.
        const std::string lower = core::toLowerAscii(line);
        if (lower.starts_with("secret:") || lower.starts_with("finding:"))
        {
            return {};
        }

        constexpr std::size_t kMaxLen = 160;
        if (line.size() > kMaxLen)
        {
            std::string truncated(line.substr(0, kMaxLen - 3));
            truncated.append("...");
            return truncated;
        }
        return std::string(line);
    }

    std::string GitleaksSecretScannerAdapter::buildGitIgnoreConfigToml(
        const std::filesystem::path& repositoryPath,
        const std::vector<std::string>& ignoredRelativePaths)
    {
        std::ostringstream toml;
        toml << "[extend]\n";

        std::error_code ec;
        const auto repoGitleaksToml = repositoryPath / ".gitleaks.toml";
        if (!repositoryPath.empty() && std::filesystem::is_regular_file(repoGitleaksToml, ec) && !ec)
        {
            toml << "path = \"" << escapeTomlBasicString(core::pathToUtf8(repoGitleaksToml)) << "\"\n";
        }
        else
        {
            toml << "useDefault = true\n";
        }

        std::string repoUtf8 = core::pathToUtf8(repositoryPath.lexically_normal());
        while (!repoUtf8.empty() && (repoUtf8.back() == '/' || repoUtf8.back() == '\\'))
        {
            repoUtf8.pop_back();
        }
        const std::string anchorPrefix =
            repoUtf8.empty() ? std::string("(^|[/\\\\])")
                             : ("(^|" + escapeRe2Path(repoUtf8) + "[/\\\\])");

        toml << "\n[[allowlists]]\n";
        toml << "description = \"GitFlux .gitignore exclusions\"\n";
        toml << "paths = [\n";
        toml << "    \"" << escapeTomlBasicString(anchorPrefix + "\\.git([/\\\\]|$)") << "\",\n";

        std::size_t emitted = 0;
        for (const std::string& rawEntry : ignoredRelativePaths)
        {
            if (emitted >= kMaxIgnoredAllowlistEntries) break;
            std::string_view entry = core::trim(rawEntry);
            while (entry.starts_with("./") || entry.starts_with(".\\")) entry.remove_prefix(2);
            if (entry.empty()) continue;

            const bool isDir = entry.ends_with('/') || entry.ends_with('\\');
            while (!entry.empty() && (entry.ends_with('/') || entry.ends_with('\\')))
            {
                entry.remove_suffix(1);
            }
            if (entry.empty()) continue;

            std::string regex = anchorPrefix + escapeRe2Path(entry) + (isDir ? "([/\\\\]|$)" : "$");
            toml << "    \"" << escapeTomlBasicString(regex) << "\",\n";
            ++emitted;
        }

        toml << "]\n";
        return toml.str();
    }

    std::vector<std::string>
    GitleaksSecretScannerAdapter::resolveIgnoredPaths(const std::filesystem::path& repositoryPath,
                                                      const std::stop_token stopToken) const
    {
        const auto gitExe = processRunner_.findExecutableInPath("git");
        if (!gitExe) return {};

        ports::ExternalProcessRequest req;
        req.executable = *gitExe;
        req.arguments = {"ls-files", "--others", "--ignored", "--exclude-standard", "--directory", "-z"};
        req.workingDirectory = repositoryPath;
        req.timeout = std::chrono::seconds(5);
        req.maxOutputBytes = 4U * 1024U * 1024U;

        const auto res = processRunner_.run(req, stopToken);
        if (!res || res->exitCode != 0 || res->stdOut.empty())
        {
            return {};
        }

        std::vector<std::string> dirs;
        std::vector<std::string> files;
        std::size_t start = 0;
        const std::string_view out = res->stdOut;
        while (start < out.size())
        {
            const std::size_t nul = out.find('\0', start);
            const std::size_t end = (nul == std::string_view::npos) ? out.size() : nul;
            if (end > start)
            {
                std::string_view item(out.data() + start, end - start);
                if (item.ends_with('/') || item.ends_with('\\'))
                {
                    dirs.emplace_back(item);
                }
                else
                {
                    files.emplace_back(item);
                }
            }
            if (nul == std::string_view::npos) break;
            start = nul + 1;
        }

        // Prioritize whole ignored directories (like build/, node_modules/) before individual files.
        std::vector<std::string> combined;
        combined.reserve(std::min(kMaxIgnoredAllowlistEntries, dirs.size() + files.size()));
        for (auto& d : dirs)
        {
            if (combined.size() >= kMaxIgnoredAllowlistEntries) break;
            combined.push_back(std::move(d));
        }
        for (auto& f : files)
        {
            if (combined.size() >= kMaxIgnoredAllowlistEntries) break;
            combined.push_back(std::move(f));
        }
        return combined;
    }

    std::expected<std::vector<std::string>, bo::PluginError>
    GitleaksSecretScannerAdapter::buildArguments(const std::filesystem::path& repositoryPath,
                                                 const std::filesystem::path& reportFilePath,
                                                 const bo::SecretScanOptions& options,
                                                 const std::filesystem::path& configFilePath)
    {
        if (repositoryPath.empty() || reportFilePath.empty())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Repository path and report path cannot be empty."
            });
        }

        std::vector<std::string> args;
        switch (options.scope)
        {
        case bo::SecretScanScope::WorkingTree:
            args.emplace_back("dir");
            break;
        case bo::SecretScanScope::Staged:
            args.emplace_back("git");
            args.emplace_back("--staged");
            break;
        case bo::SecretScanScope::GitHistory:
            args.emplace_back("git");
            if (!options.revisions.empty())
            {
                if (!isRevisionSpan(options.revisions))
                {
                    return std::unexpected(bo::PluginError{.code = bo::PluginErrorCode::InvalidArgument,
                                                           .message = "Invalid revisions to scan."});
                }
                args.emplace_back("--log-opts");
                args.push_back(options.revisions);
            }
            else if (options.historyCommitLimit > 0)
            {
                args.emplace_back("--log-opts");
                args.push_back("-n " + std::to_string(options.historyCommitLimit));
            }
            break;
        }

        args.emplace_back("--no-banner");
        args.emplace_back("--no-color");
        args.emplace_back("--log-level");
        args.emplace_back("info");
        args.emplace_back("--exit-code");
        args.emplace_back("0");
        if (options.redactSecrets)
        {
            args.emplace_back("--redact");
        }
        if (options.maxTargetMegabytes > 0)
        {
            args.emplace_back("--max-target-megabytes");
            args.push_back(std::to_string(options.maxTargetMegabytes));
        }
        if (!configFilePath.empty())
        {
            args.emplace_back("--config");
            args.push_back(core::pathToUtf8(configFilePath));
        }
        args.emplace_back("--report-format");
        args.emplace_back("json");
        args.emplace_back("--report-path");
        args.push_back(core::pathToUtf8(reportFilePath));
        args.emplace_back("--");
        args.push_back(core::pathToUtf8(repositoryPath));
        return args;
    }

    std::string GitleaksSecretScannerAdapter::parseVersionOutput(const std::string_view stdOut)
    {
        const std::string_view trimmed = core::trim(stdOut);
        if (trimmed.empty()) return {};
        // Typical outputs: "8.30.1" or "v8.30.1" or "gitleaks version 8.30.1"
        std::size_t pos = 0;
        while (pos < trimmed.size())
        {
            while (pos < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[pos])) != 0) ++pos;
            const std::size_t start = pos;
            while (pos < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[pos])) == 0) ++pos;
            std::string_view tok(trimmed.data() + start, pos - start);
            if (!tok.empty() && (tok.front() == 'v' || tok.front() == 'V') && tok.size() > 1)
            {
                tok.remove_prefix(1);
            }
            if (!tok.empty() && std::isdigit(static_cast<unsigned char>(tok.front())) != 0)
            {
                return std::string(tok);
            }
        }
        return std::string(trimmed);
    }

    std::expected<std::string, bo::PluginError>
    GitleaksSecretScannerAdapter::detectVersion(const std::filesystem::path& binaryPath,
                                                const std::stop_token stopToken) const
    {
        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = {"version"};
        req.timeout = std::chrono::seconds(10);
        req.maxOutputBytes = 64U * 1024U;

        auto res = processRunner_.run(req, stopToken);
        if (!res) return std::unexpected(mapProcessError(res.error()));
        if (res->exitCode != 0)
        {
            const std::string errText(core::trim(res->stdErr));
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = errText.empty()
                               ? ("gitleaks version exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }
        return parseVersionOutput(res->stdOut);
    }

    std::expected<bo::SecretScanReport, bo::PluginError>
    GitleaksSecretScannerAdapter::scanRepository(const std::filesystem::path& binaryPath,
                                                 const std::filesystem::path& repositoryPath,
                                                 const bo::SecretScanOptions& options,
                                                 const std::stop_token stopToken,
                                                 bo::SecretScanProgressCallback onProgress) const
    {
        auto emitProgress = [&](std::string msg)
        {
            if (onProgress && !msg.empty())
            {
                onProgress(bo::SecretScanProgress{std::move(msg)});
            }
        };

        std::error_code ec;
        const auto tmpDir = std::filesystem::temp_directory_path(ec);
        if (ec)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = "Unable to resolve temporary directory for Gitleaks report."
            });
        }

        const auto reportPath = tmpDir / core::utf8ToPath(core::generateUniqueId("gf_gitleaks") + ".json");
        TempFileGuard reportGuard{reportPath};
        TempFileGuard configGuard;

        if (options.scope == bo::SecretScanScope::WorkingTree && options.respectGitIgnore)
        {
            const bool repoExists = std::filesystem::is_directory(repositoryPath, ec) && !ec;
            if (repoExists)
            {
                emitProgress("Resolving .gitignore exclusions...");
                const auto ignoredPaths = resolveIgnoredPaths(repositoryPath, stopToken);
                if (stopToken.stop_requested())
                {
                    return std::unexpected(bo::PluginError{
                        .code = bo::PluginErrorCode::Cancelled,
                        .message = "External process was cancelled."
                    });
                }
                const bool hasGitDir = std::filesystem::exists(repositoryPath / ".git", ec) && !ec;
                if (!ignoredPaths.empty() || hasGitDir)
                {
                    const auto cfgPath =
                        tmpDir / core::utf8ToPath(core::generateUniqueId("gf_gitleaks_cfg") + ".toml");
                    std::ofstream cfgOut(cfgPath, std::ios::binary | std::ios::trunc);
                    if (cfgOut)
                    {
                        cfgOut << buildGitIgnoreConfigToml(repositoryPath, ignoredPaths);
                        cfgOut.flush();
                        if (cfgOut)
                        {
                            configGuard.path = cfgPath;
                        }
                    }
                }
            }
        }

        auto args = buildArguments(repositoryPath, reportPath, options, configGuard.path);
        if (!args) return std::unexpected(args.error());

        const int timeoutSecs = std::clamp(options.timeoutSeconds, kMinTimeoutSeconds, kMaxTimeoutSeconds);

        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = std::move(*args);
        req.workingDirectory = repositoryPath;
        req.timeout = std::chrono::seconds(timeoutSecs);
        req.maxOutputBytes = 8U * 1024U * 1024U;
        req.extraEnvironment.emplace_back("GOMAXPROCS", std::to_string(computeGoMaxProcs(options.maxCpuThreads)));

        auto lastProgressTime = std::chrono::steady_clock::time_point{};
        if (onProgress)
        {
            req.onOutputLine = [&](const bool /*isStdErr*/, const std::string_view rawLine)
            {
                std::string sanitized = sanitizeProgressLine(rawLine);
                if (sanitized.empty()) return;
                const auto now = std::chrono::steady_clock::now();
                const bool isSummary = sanitized.find("scanned") != std::string::npos
                    || sanitized.find("commits") != std::string::npos
                    || sanitized.find("leaks") != std::string::npos;
                if (isSummary || lastProgressTime == std::chrono::steady_clock::time_point{}
                    || (now - lastProgressTime) >= std::chrono::milliseconds(100))
                {
                    lastProgressTime = now;
                    onProgress(bo::SecretScanProgress{std::move(sanitized)});
                }
            };
        }

        emitProgress("Running Gitleaks scan...");
        auto res = processRunner_.run(req, stopToken);
        if (!res) return std::unexpected(mapProcessError(res.error()));

        if (res->exitCode != 0)
        {
            const std::string errText(core::trim(res->stdErr));
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = errText.empty()
                               ? ("Gitleaks exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }

        emitProgress("Parsing Gitleaks report...");
        std::string reportJson;
        if (std::filesystem::is_regular_file(reportPath, ec) && !ec)
        {
            std::ifstream ifs(reportPath, std::ios::binary);
            if (!ifs)
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::ParseError,
                    .message = "Unable to read Gitleaks JSON report."
                });
            }
            std::ostringstream ss;
            ss << ifs.rdbuf();
            reportJson = ss.str();
        }
        else
        {
            // Fallback when a unit-test mock process returns JSON directly in stdout without writing the temp file.
            reportJson = res->stdOut;
        }

        auto findings = GitleaksJsonParser::parse(reportJson, options.redactSecrets);
        if (!findings) return std::unexpected(findings.error());

        bo::SecretScanReport report;
        report.repositoryPath = core::pathToUtf8(repositoryPath);
        report.providerPluginId = std::string(bo::kGitleaksPluginId);
        report.scope = options.scope;
        report.elapsedMs = res->elapsedMs;
        report.findings = std::move(*findings);
        return report;
    }
} // namespace gf::plugins::bl
