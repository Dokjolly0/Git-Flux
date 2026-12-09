#include "core/modules/plugins/bl/ripgrep_code_search_adapter.hpp"
#include "core/modules/plugins/bl/ripgrep_json_parser.hpp"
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
            default:
                return bo::PluginError{bo::PluginErrorCode::ExecutionFailed, err.message};
            }
        }

        [[nodiscard]] bool isSafeGlobPattern(const std::string_view glob) noexcept
        {
            if (glob.empty()) return false;
            return std::ranges::none_of(glob, [](const unsigned char ch) noexcept
            {
                return ch < 0x20u;
            });
        }
    } // namespace

    RipgrepCodeSearchAdapter::RipgrepCodeSearchAdapter(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    std::expected<std::vector<std::string>, bo::PluginError>
    RipgrepCodeSearchAdapter::buildArguments(const std::filesystem::path& repositoryPath,
                                             const bo::CodeSearchOptions& options)
    {
        if (repositoryPath.empty())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Repository path cannot be empty."
            });
        }
        if (options.query.empty() || options.query.find('\0') != std::string::npos)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Search query cannot be empty."
            });
        }

        std::vector<std::string> args;
        args.emplace_back("--json");
        args.emplace_back(options.caseSensitive ? "--case-sensitive" : "--ignore-case");
        if (!options.regex)
        {
            args.emplace_back("--fixed-strings");
        }
        if (options.wholeWord)
        {
            args.emplace_back("--word-regexp");
        }
        if (options.includeHidden)
        {
            args.emplace_back("--hidden");
        }
        // Avoid scanning internal .git metadata even when --hidden is enabled
        args.emplace_back("--glob");
        args.emplace_back("!.git/**");

        for (const auto& rawGlob : options.globFilters)
        {
            const std::string_view glob = core::trim(rawGlob);
            if (glob.empty()) continue;
            if (!isSafeGlobPattern(glob))
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::InvalidArgument,
                    .message = "Invalid glob filter for ripgrep."
                });
            }
            args.emplace_back("--glob");
            args.emplace_back(glob);
        }

        // End of options so queries or paths starting with '-' are never parsed as flags.
        args.emplace_back("--");
        args.push_back(options.query);
        args.push_back(core::pathToUtf8(repositoryPath));
        return args;
    }

    std::string RipgrepCodeSearchAdapter::parseVersionOutput(const std::string_view stdOut)
    {
        // Typical first line: "ripgrep 16.0.0"
        const std::size_t nl = stdOut.find_first_of("\r\n");
        const std::string_view firstLine = core::trim(nl == std::string_view::npos ? stdOut : stdOut.substr(0, nl));
        if (firstLine.empty()) return {};

        std::size_t pos = 0;
        while (pos < firstLine.size())
        {
            while (pos < firstLine.size() && std::isspace(static_cast<unsigned char>(firstLine[pos])) != 0) ++pos;
            const std::size_t start = pos;
            while (pos < firstLine.size() && std::isspace(static_cast<unsigned char>(firstLine[pos])) == 0) ++pos;
            const std::string_view tok(firstLine.data() + start, pos - start);
            if (!tok.empty() && std::isdigit(static_cast<unsigned char>(tok.front())) != 0)
            {
                return std::string(tok);
            }
        }
        return std::string(firstLine);
    }

    std::expected<std::string, bo::PluginError>
    RipgrepCodeSearchAdapter::detectVersion(const std::filesystem::path& binaryPath,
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
                               ? ("rg --version exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }
        return parseVersionOutput(res->stdOut);
    }

    std::expected<bo::CodeSearchReport, bo::PluginError>
    RipgrepCodeSearchAdapter::searchRepository(const std::filesystem::path& binaryPath,
                                               const bo::CodeSearchTarget& target,
                                               const bo::CodeSearchOptions& options,
                                               const std::stop_token stopToken) const
    {
        auto args = buildArguments(target.repositoryPath, options);
        if (!args) return std::unexpected(args.error());

        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = std::move(*args);
        req.workingDirectory = target.repositoryPath;
        req.timeout = std::chrono::seconds(60);
        req.maxOutputBytes = 32U * 1024U * 1024U;

        auto res = processRunner_.run(req, stopToken);
        if (!res) return std::unexpected(mapProcessError(res.error()));

        // Ripgrep exit codes: 0 = matches found, 1 = no matches, >=2 = error (e.g. invalid regex)
        if (res->exitCode == 1)
        {
            bo::CodeSearchReport empty;
            empty.query = options.query;
            empty.providerPluginId = std::string(bo::kRipgrepPluginId);
            empty.elapsedMs = res->elapsedMs;
            empty.searchedRepositories = 1;
            return empty;
        }
        if (res->exitCode != 0)
        {
            const std::string errText(core::trim(res->stdErr));
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = errText.empty()
                               ? ("ripgrep exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }

        auto parsed = RipgrepJsonParser::parse(res->stdOut, target.repositoryPath, target.repositoryName,
                                               options.maxResults);
        if (!parsed) return std::unexpected(parsed.error());
        parsed->query = options.query;
        parsed->providerPluginId = std::string(bo::kRipgrepPluginId);
        parsed->elapsedMs = res->elapsedMs;
        return parsed;
    }
} // namespace gf::plugins::bl
