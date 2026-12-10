#include "core/modules/git/bl/git_conflict_service.hpp"
#include "core/modules/git/bl/git_validation.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"

namespace gf::git::bl
{
    GitConflictService::GitConflictService(ports::IRepositoryGitOps& gitOps) noexcept
        : m_gitOps(gitOps)
    {
    }

    std::expected<bo::ConflictFile, ports::GitOpsError>
    GitConflictService::getConflictFile(const std::filesystem::path& repoPath,
                                        const std::string& filePath) const
    {
        if (auto valid = validateRepoPath(repoPath, "conflict"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (filePath.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The path of the conflicted file cannot be empty",
                .command = "conflict"
            });
        }

        if (auto validPath = validateRelativeFilePath(filePath, "conflict"); !validPath)
        {
            return std::unexpected(validPath.error());
        }

        return m_gitOps.getConflictFile(repoPath, filePath);
    }

    std::expected<std::string, ports::GitOpsError>
    GitConflictService::getFileStageContent(const std::filesystem::path& repoPath,
                                            const std::string& filePath,
                                            const int stage) const
    {
        if (auto valid = validateRepoPath(repoPath, "conflict"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (filePath.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The file path cannot be empty",
                .command = "show"
            });
        }

        if (stage < 1 || stage > 3)
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The stage must be 1 (base), 2 (ours) or 3 (theirs)",
                .command = "show"
            });
        }

        if (auto validPath = validateRelativeFilePath(filePath, "show"); !validPath)
        {
            return std::unexpected(validPath.error());
        }

        return m_gitOps.getFileStageContent(repoPath, filePath, stage);
    }

    std::expected<void, ports::GitOpsError>
    GitConflictService::applyConflictResolution(const std::filesystem::path& repoPath,
                                                const bo::ApplyConflictResolutionOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "conflict"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (options.filePath.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The path of the file to resolve cannot be empty",
                .command = "conflict-resolve"
            });
        }

        if (auto validPath = validateRelativeFilePath(options.filePath, "conflict-resolve"); !validPath)
        {
            return std::unexpected(validPath.error());
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.applyConflictResolution(repoPath, options);
    }
} // namespace gf::git::bl
