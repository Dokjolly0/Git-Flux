#include "core/modules/git/bl/git_validation.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>

namespace gf::git::bl
{
    std::expected<void, ports::GitOpsError>
    validateRepoPath(const std::filesystem::path& repoPath,
                     const std::string_view commandContext)
    {
        if (repoPath.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidRepositoryPath,
                .exitCode = -1,
                .message = "The repository path cannot be empty",
                .command = std::string(commandContext)
            });
        }

        if (std::error_code ec; !std::filesystem::exists(repoPath, ec) || !std::filesystem::is_directory(repoPath, ec))
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::PathNotFound,
                .exitCode = -1,
                .message = "The repository directory does not exist: " + core::pathToUtf8(repoPath),
                .command = std::string(commandContext)
            });
        }

        return {};
    }

    std::expected<void, ports::GitOpsError>
    validateRelativeFilePath(const std::string_view filePath,
                             const std::string_view commandContext)
    {
        if (filePath.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidRepositoryPath,
                .exitCode = -1,
                .message = "The file path cannot be empty",
                .command = std::string(commandContext)
            });
        }

        const std::filesystem::path p = gf::core::utf8ToPath(filePath);
        if (p.is_absolute() || p.has_root_path())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidRepositoryPath,
                .exitCode = -1,
                .message = "The file path must be relative to the repository: " + std::string(filePath),
                .command = std::string(commandContext)
            });
        }

        for (const auto& part : p)
        {
            if (part == "..")
            {
                return std::unexpected(ports::GitOpsError{
                    .kind = ports::GitOpsError::Kind::InvalidRepositoryPath,
                    .exitCode = -1,
                    .message = "Illegal path traversal attempt detected: " + std::string(filePath),
                    .command = std::string(commandContext)
                });
            }
        }

        return {};
    }

    std::expected<void, ports::GitOpsError>
    validateRelativeFilePaths(const std::vector<std::string>& filePaths,
                              const std::string_view commandContext)
    {
        for (const auto& pathStr : filePaths)
        {
            if (auto res = validateRelativeFilePath(pathStr, commandContext); !res)
            {
                return res;
            }
        }
        return {};
    }

    bool isValidRefName(const std::string_view name) noexcept
    {
        if (name.empty() || name == "@")
        {
            return false;
        }
        if (name.front() == '.' || name.front() == '-' || name.front() == '/')
        {
            return false;
        }
        if (name.back() == '.' || name.back() == '/')
        {
            return false;
        }
        if (name.ends_with(".lock"))
        {
            return false;
        }

        for (const char ch : name)
        {
            const auto c = static_cast<unsigned char>(ch);
            if (c < 0x20 || c == 0x7f)
            {
                return false;
            }
            if (c == ' ' || c == '~' || c == '^' || c == ':' || c == '?' || c == '*' || c == '[' || c == '\\')
            {
                return false;
            }
        }

        if (name.find("..") != std::string_view::npos)
        {
            return false;
        }
        if (name.find("//") != std::string_view::npos)
        {
            return false;
        }
        if (name.find("@{") != std::string_view::npos)
        {
            return false;
        }

        // git check-ref-format: no path component may start with '.' or end with ".lock"
        std::size_t start = 0;
        while (start <= name.size())
        {
            const std::size_t end = std::min(name.find('/', start), name.size());
            const std::string_view component = name.substr(start, end - start);
            if (component.empty() || component.front() == '.' || component.ends_with(".lock"))
            {
                return false;
            }
            start = end + 1;
        }

        return true;
    }
} // namespace gf::git::bl
