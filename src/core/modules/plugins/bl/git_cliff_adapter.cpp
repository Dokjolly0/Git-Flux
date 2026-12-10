#include "core/modules/plugins/bl/git_cliff_adapter.hpp"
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

        [[nodiscard]] bool isSafeTagName(const std::string_view tag) noexcept
        {
            if (tag.empty() || tag.front() == '-') return false;
            return std::ranges::none_of(tag, [](const unsigned char ch) noexcept
            {
                return ch < 0x20u || ch == ' ' || ch == '\t';
            });
        }
    } // namespace

    GitCliffAdapter::GitCliffAdapter(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    std::expected<std::vector<std::string>, bo::PluginError>
    GitCliffAdapter::buildArguments(const std::filesystem::path& repositoryPath, const bo::ChangelogOptions& options)
    {
        if (repositoryPath.empty())
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Repository path cannot be empty."
            });
        }

        std::vector<std::string> args;
        args.emplace_back("--repository");
        args.push_back(core::pathToUtf8(repositoryPath));

        switch (options.scope)
        {
        case bo::ChangelogScope::Unreleased:
            args.emplace_back("--unreleased");
            break;
        case bo::ChangelogScope::LatestTag:
            args.emplace_back("--latest");
            break;
        case bo::ChangelogScope::AllHistory:
            break;
        }

        const std::string_view tagTrimmed = core::trim(options.tagName);
        if (!tagTrimmed.empty())
        {
            if (!isSafeTagName(tagTrimmed))
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::InvalidArgument,
                    .message = "Release tag cannot start with '-' or contain whitespace/control characters."
                });
            }
            args.emplace_back("--tag");
            args.emplace_back(tagTrimmed);
        }

        if (options.stripHeader)
        {
            args.emplace_back("--strip");
            args.emplace_back("header");
        }

        return args;
    }

    std::string GitCliffAdapter::parseVersionOutput(const std::string_view stdOut)
    {
        const std::string_view trimmed = core::trim(stdOut);
        if (trimmed.empty()) return {};
        // Typical output: "git-cliff 2.14.2"
        std::size_t pos = 0;
        while (pos < trimmed.size())
        {
            while (pos < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[pos])) != 0) ++pos;
            const std::size_t start = pos;
            while (pos < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[pos])) == 0) ++pos;
            const std::string_view tok(trimmed.data() + start, pos - start);
            if (!tok.empty() && std::isdigit(static_cast<unsigned char>(tok.front())) != 0)
            {
                return std::string(tok);
            }
        }
        return std::string(trimmed);
    }

    std::expected<std::string, bo::PluginError>
    GitCliffAdapter::detectVersion(const std::filesystem::path& binaryPath, const std::stop_token stopToken) const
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
                               ? ("git-cliff --version exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }
        return parseVersionOutput(res->stdOut);
    }

    std::expected<bo::ChangelogReport, bo::PluginError>
    GitCliffAdapter::generateChangelog(const std::filesystem::path& binaryPath,
                                       const std::filesystem::path& repositoryPath,
                                       const bo::ChangelogOptions& options,
                                       const std::stop_token stopToken) const
    {
        auto args = buildArguments(repositoryPath, options);
        if (!args) return std::unexpected(args.error());

        ports::ExternalProcessRequest req;
        req.executable = binaryPath;
        req.arguments = std::move(*args);
        req.workingDirectory = repositoryPath;
        req.timeout = std::chrono::seconds(90);
        req.maxOutputBytes = 16U * 1024U * 1024U;

        auto res = processRunner_.run(req, stopToken);
        if (!res) return std::unexpected(mapProcessError(res.error()));

        if (res->exitCode != 0)
        {
            const std::string errText(core::trim(res->stdErr));
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::ExecutionFailed,
                .message = errText.empty()
                               ? ("git-cliff exited with code " + std::to_string(res->exitCode))
                               : errText
            });
        }

        bo::ChangelogReport report;
        report.repositoryPath = core::pathToUtf8(repositoryPath);
        report.providerPluginId = std::string(bo::kGitCliffPluginId);
        report.scope = options.scope;
        report.elapsedMs = res->elapsedMs;
        report.markdown = std::move(res->stdOut);
        return report;
    }
} // namespace gf::plugins::bl
