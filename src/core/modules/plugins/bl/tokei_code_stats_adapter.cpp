#include "core/modules/plugins/bl/tokei_code_stats_adapter.hpp"
#include "core/modules/plugins/bl/tokei_json_parser.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>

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
            case ports::ExternalProcessErrorKind::TimedOut:
            case ports::ExternalProcessErrorKind::SpawnFailed:
            case ports::ExternalProcessErrorKind::OutputLimitExceeded:
            case ports::ExternalProcessErrorKind::InternalError:
                return bo::PluginError{bo::PluginErrorCode::ExecutionFailed, err.message};
            }
            return bo::PluginError{bo::PluginErrorCode::ExecutionFailed, err.message};
        }

        [[nodiscard]] bool isSafeExcludePattern(const std::string_view pattern) noexcept
        {
            if (pattern.empty()) return false;
            return std::ranges::none_of(pattern, [](const unsigned char ch) noexcept
            {
                return ch < 0x20u; // reject NUL and control characters
            });
        }
    } // namespace

    TokeiCodeStatsAdapter::TokeiCodeStatsAdapter(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    std::expected<std::vector<std::string>, bo::PluginError>
    TokeiCodeStatsAdapter::buildArguments(const std::filesystem::path& repositoryPath,
                                          const bo::CodeStatsOptions& options)
    {
        if (repositoryPath.empty())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Repository path cannot be empty."
            });
        }

        std::vector<std::string> args;
        args.reserve(6 + options.excludePatterns.size() * 2);
        args.emplace_back("--output");
        args.emplace_back("json");

        if (options.includeHidden)
        {
            args.emplace_back("--hidden");
        }

        for (const auto& rawPattern : options.excludePatterns)
        {
            const std::string_view pattern = core::trim(rawPattern);
            if (pattern.empty()) continue;
            if (!isSafeExcludePattern(pattern))
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::InvalidArgument,
                    .message = "Invalid exclude pattern for Tokei."
                });
            }
            args.emplace_back("--exclude");
            args.emplace_back(pattern);
        }

        // End of options so repository paths starting with '-' are never parsed as flags.
        args.emplace_back("--");
        args.push_back(core::pathToUtf8(repositoryPath));
        return args;
    }

    std::string TokeiCodeStatsAdapter::parseVersionOutput(const std::string_view stdOut)
    {
        const std::string_view trimmed = core::trim(stdOut);
        if (trimmed.empty()) return {};

        // Typical format: "tokei 12.1.2 compiled with serialization support: json"
        // or "tokei 13.0.0"
        std::size_t pos = 0;
        while (pos < trimmed.size())
        {
            while (pos < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[pos])) != 0) ++pos;
            const std::size_t start = pos;
            while (pos < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[pos])) == 0) ++pos;
            const std::string_view token(trimmed.data() + start, pos - start);
            if (!token.empty() && std::isdigit(static_cast<unsigned char>(token.front())) != 0)
            {
                return std::string(token);
            }
        }
        return std::string(trimmed);
    }

    std::expected<std::string, bo::PluginError>
    TokeiCodeStatsAdapter::detectVersion(const std::filesystem::path& binaryPath,
                                         const std::stop_token stopToken) const
    {
        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = {"--version"};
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
                               ? ("tokei --version exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }
        return parseVersionOutput(res->stdOut);
    }

    std::expected<bo::CodeStatsReport, bo::PluginError>
    TokeiCodeStatsAdapter::analyzeRepository(const std::filesystem::path& binaryPath,
                                             const std::filesystem::path& repositoryPath,
                                             const bo::CodeStatsOptions& options,
                                             const std::stop_token stopToken) const
    {
        auto args = buildArguments(repositoryPath, options);
        if (!args) return std::unexpected(args.error());

        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = std::move(*args);
        req.workingDirectory = repositoryPath;
        req.timeout = std::chrono::seconds(120);
        req.maxOutputBytes = 32U * 1024U * 1024U;

        auto res = processRunner_.run(req, stopToken);
        if (!res) return std::unexpected(mapProcessError(res.error()));

        if (res->exitCode != 0)
        {
            const std::string errText(core::trim(res->stdErr));
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = errText.empty()
                               ? ("Tokei exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }

        auto parsed = TokeiJsonParser::parse(res->stdOut);
        if (!parsed) return std::unexpected(parsed.error());

        parsed->repositoryPath = core::pathToUtf8(repositoryPath);
        parsed->providerPluginId = std::string(bo::kTokeiPluginId);
        parsed->elapsedMs = res->elapsedMs;
        TokeiJsonParser::sortLanguages(*parsed, options.sortBy);
        return parsed;
    }
} // namespace gf::plugins::bl
