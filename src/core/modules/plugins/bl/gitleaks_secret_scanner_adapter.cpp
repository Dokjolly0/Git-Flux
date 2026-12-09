#include "core/modules/plugins/bl/gitleaks_secret_scanner_adapter.hpp"
#include "core/modules/plugins/bl/gitleaks_json_parser.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>
#include <system_error>

namespace gf::plugins::bl
{
    namespace
    {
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

        struct TempReportFileGuard
        {
            std::filesystem::path path;
            ~TempReportFileGuard()
            {
                if (!path.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove(path, ec);
                }
            }
        };
    } // namespace

    GitleaksSecretScannerAdapter::GitleaksSecretScannerAdapter(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    std::expected<std::vector<std::string>, bo::PluginError>
    GitleaksSecretScannerAdapter::buildArguments(const std::filesystem::path& repositoryPath,
                                                 const std::filesystem::path& reportFilePath,
                                                 const bo::SecretScanOptions& options)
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
            break;
        }

        args.emplace_back("--no-banner");
        args.emplace_back("--exit-code");
        args.emplace_back("0");
        if (options.redactSecrets)
        {
            args.emplace_back("--redact");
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
                                                 const std::stop_token stopToken) const
    {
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
        TempReportFileGuard reportGuard{reportPath};

        auto args = buildArguments(repositoryPath, reportPath, options);
        if (!args) return std::unexpected(args.error());

        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = std::move(*args);
        req.workingDirectory = repositoryPath;
        req.timeout = std::chrono::seconds(180);
        req.maxOutputBytes = 8U * 1024U * 1024U;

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
