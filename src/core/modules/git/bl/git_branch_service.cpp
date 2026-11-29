#include "core/modules/git/bl/git_branch_service.hpp"
#include "core/modules/git/bl/git_validation.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"

namespace gf::git::bl
{
    GitBranchService::GitBranchService(ports::IRepositoryGitOps& gitOps) noexcept
        : m_gitOps(gitOps)
    {
    }

    bool GitBranchService::isValidBranchName(const std::string_view name) noexcept
    {
        return isValidRefName(name);
    }

    std::expected<std::vector<bo::GitBranch>, ports::GitOpsError>
    GitBranchService::listBranches(const std::filesystem::path& repoPath) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return std::unexpected(valid.error());
        }

        return m_gitOps.listBranches(repoPath);
    }

    std::expected<std::optional<bo::GitBranch>, ports::GitOpsError>
    GitBranchService::getCurrentBranch(const std::filesystem::path& repoPath) const
    {
        auto all = listBranches(repoPath);
        if (!all)
        {
            return std::unexpected(all.error());
        }

        for (const auto& b : *all)
        {
            if (b.isCurrent)
            {
                return b;
            }
        }
        return std::nullopt;
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::createBranch(const std::filesystem::path& repoPath,
                                   const bo::CreateBranchOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }

        if (!isValidBranchName(options.name))
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "Invalid branch name: " + options.name,
                .command = "branch"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.createBranch(repoPath, options);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::checkoutBranch(const std::filesystem::path& repoPath,
                                     const bo::CheckoutOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }

        if (options.branchOrCommit.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "Checkout specifier cannot be empty",
                .command = "checkout"
            });
        }

        if (options.createNewBranch && !isValidBranchName(options.branchOrCommit))
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "Invalid new branch name: " + options.branchOrCommit,
                .command = "checkout"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.checkoutBranch(repoPath, options);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::deleteBranch(const std::filesystem::path& repoPath,
                                   const std::string& branchName,
                                   const bool force) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }

        if (branchName.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "The name of the branch to delete cannot be empty",
                .command = "branch -d"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.deleteBranch(repoPath, branchName, force);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::renameBranch(const std::filesystem::path& repoPath,
                                   const std::string& oldName,
                                   const std::string& newName) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }

        if (oldName.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "The original branch name cannot be empty",
                .command = "branch -m"
            });
        }

        if (!isValidBranchName(newName))
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "Invalid new branch name: " + newName,
                .command = "branch -m"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.renameBranch(repoPath, oldName, newName);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::resetCommit(const std::filesystem::path& repoPath,
                                  const std::string& commitSha,
                                  const std::string& mode) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }
        if (commitSha.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The commit SHA cannot be empty",
                .command = "reset"
            });
        }
        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.resetCommit(repoPath, commitSha, mode);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::revertCommit(const std::filesystem::path& repoPath,
                                   const std::string& commitSha) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }
        if (commitSha.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The commit SHA cannot be empty",
                .command = "revert"
            });
        }
        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.revertCommit(repoPath, commitSha);
    }

    std::expected<std::string, ports::GitOpsError>
    GitBranchService::rewordCommit(const std::filesystem::path& repoPath,
                                   const std::string& commitSha,
                                   const std::string& newMessage) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return std::unexpected(valid.error());
        }
        if (commitSha.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The commit SHA cannot be empty",
                .command = "reword"
            });
        }
        if (newMessage.find_first_not_of(" \t\r\n") == std::string::npos)
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::EmptyCommitMessage,
                .exitCode = -1,
                .message = "The commit message cannot be empty",
                .command = "reword"
            });
        }
        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.rewordCommit(repoPath, commitSha, newMessage);
    }

    std::expected<bool, ports::GitOpsError>
    GitBranchService::canFastForwardBranch(const std::filesystem::path& repoPath,
                                           const std::string& targetBranch,
                                           const std::string& sourceRef) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return std::unexpected(valid.error());
        }
        if (targetBranch.empty() || sourceRef.empty())
        {
            return false;
        }
        return m_gitOps.canFastForwardBranch(repoPath, targetBranch, sourceRef);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::fastForwardBranch(const std::filesystem::path& repoPath,
                                        const std::string& targetBranch,
                                        const std::string& sourceRef) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }
        if (targetBranch.empty() || sourceRef.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidBranchName,
                .exitCode = -1,
                .message = "Source or destination branch not specified",
                .command = "fast-forward"
            });
        }
        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.fastForwardBranch(repoPath, targetBranch, sourceRef);
    }

    std::expected<void, ports::GitOpsError>
    GitBranchService::createWorktree(const std::filesystem::path& repoPath,
                                     const std::filesystem::path& worktreePath,
                                     const std::string& commitOrBranch) const
    {
        if (auto valid = validateRepoPath(repoPath, "branch"); !valid)
        {
            return valid;
        }
        if (worktreePath.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "Worktree directory path not specified",
                .command = "worktree"
            });
        }
        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.createWorktree(repoPath, worktreePath, commitOrBranch);
    }
} // namespace gf::git::bl
