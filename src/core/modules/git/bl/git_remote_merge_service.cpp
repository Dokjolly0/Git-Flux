#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/git/bl/git_validation.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"

#include <algorithm>

namespace gf::git::bl
{
    GitRemoteMergeService::GitRemoteMergeService(ports::IRepositoryGitOps& gitOps) noexcept
        : m_gitOps(gitOps)
    {
    }

    bool GitRemoteMergeService::isValidRemoteName(const std::string_view name) noexcept
    {
        // A leading '-' would be read by git as an option
        if (name.empty() || name.front() == '-')
        {
            return false;
        }
        return std::ranges::all_of(name, [](const char ch)
        {
            const auto c = static_cast<unsigned char>(ch);
            if (c <= 0x20 || c == 0x7f)
            {
                return false;
            }
            return c != '/' && c != '\\' && c != ':' && c != '~' && c != '^' && c != '?' && c != '*' && c != '[';
        });
    }

    std::expected<std::vector<bo::GitRemote>, ports::GitOpsError>
    GitRemoteMergeService::listRemotes(const std::filesystem::path& repoPath) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        return m_gitOps.listRemotes(repoPath);
    }

    std::expected<void, ports::GitOpsError>
    GitRemoteMergeService::addRemote(const std::filesystem::path& repoPath,
                                     const std::string& name,
                                     const std::string& url) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (!isValidRemoteName(name))
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "Invalid remote name: '" + name + "'",
                .command = "remote add"
            });
        }

        if (url.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The remote URL cannot be empty",
                .command = "remote add"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.addRemote(repoPath, name, url);
    }

    std::expected<void, ports::GitOpsError>
    GitRemoteMergeService::removeRemote(const std::filesystem::path& repoPath,
                                        const std::string& name) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (name.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The name of the remote to remove cannot be empty",
                .command = "remote remove"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.removeRemote(repoPath, name);
    }

    std::expected<void, ports::GitOpsError>
    GitRemoteMergeService::setRemoteUrl(const std::filesystem::path& repoPath,
                                        const std::string& name,
                                        const std::string& url) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (name.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The remote name cannot be empty",
                .command = "remote set-url"
            });
        }

        if (url.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The remote URL cannot be empty",
                .command = "remote set-url"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.setRemoteUrl(repoPath, name, url);
    }

    std::expected<bo::RemoteOperationResult, ports::GitOpsError>
    GitRemoteMergeService::fetchRemote(const std::filesystem::path& repoPath,
                                       const bo::RemoteOperationOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.fetchRemote(repoPath, options);
    }

    std::expected<std::optional<bo::RemoteOperationResult>, ports::GitOpsError>
    GitRemoteMergeService::tryFetchRemote(const std::filesystem::path& repoPath,
                                          const bo::RemoteOperationOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        auto lock = RepositoryLockCoordinator::instance().tryAcquire(repoPath);
        if (!lock.owns_lock())
        {
            return std::optional<bo::RemoteOperationResult>{std::nullopt};
        }

        auto res = m_gitOps.fetchRemote(repoPath, options);
        if (!res)
        {
            return std::unexpected(std::move(res.error()));
        }
        return std::optional<bo::RemoteOperationResult>{std::move(*res)};
    }

    std::expected<bo::RemoteOperationResult, ports::GitOpsError>
    GitRemoteMergeService::pullRemote(const std::filesystem::path& repoPath,
                                      const bo::RemoteOperationOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.pullRemote(repoPath, options);
    }

    std::expected<bo::RemoteOperationResult, ports::GitOpsError>
    GitRemoteMergeService::pushRemote(const std::filesystem::path& repoPath,
                                      const bo::RemoteOperationOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.pushRemote(repoPath, options);
    }

    std::expected<bo::MergeResult, ports::GitOpsError>
    GitRemoteMergeService::mergeBranch(const std::filesystem::path& repoPath,
                                       const bo::MergeOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (options.sourceBranchOrCommit.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The source branch or commit for the merge cannot be empty",
                .command = "merge"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.mergeBranch(repoPath, options);
    }

    std::expected<void, ports::GitOpsError>
    GitRemoteMergeService::abortMerge(const std::filesystem::path& repoPath) const
    {
        if (auto valid = validateRepoPath(repoPath, "remote"); !valid)
        {
            return std::unexpected(valid.error());
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.abortMerge(repoPath);
    }
} // namespace gf::git::bl
