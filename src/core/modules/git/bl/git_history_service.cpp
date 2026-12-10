#include "core/modules/git/bl/git_history_service.hpp"
#include "core/modules/git/bl/git_validation.hpp"
#include "core/modules/git/bl/line_log_parser.hpp"
#include "core/modules/git/bl/repository_lock_coordinator.hpp"

namespace gf::git::bl
{
    GitHistoryService::GitHistoryService(ports::IRepositoryGitOps& gitOps) noexcept
        : m_gitOps(gitOps)
    {
    }

    bool GitHistoryService::isValidTagName(const std::string_view name) noexcept
    {
        return isValidRefName(name);
    }

    std::expected<void, ports::GitOpsError>
    GitHistoryService::getLineHistory(const std::filesystem::path& repoPath,
                                      const bo::LineHistoryOptions& options,
                                      const std::function<void(bo::LineHistoryCommit&&)>& onCommit,
                                      const std::stop_token stopToken) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }
        if (auto validPath = validateRelativeFilePath(options.path, "history"); !validPath)
        {
            return std::unexpected(validPath.error());
        }
        return m_gitOps.getLineHistory(repoPath, options, onCommit, stopToken);
    }

    std::expected<std::optional<std::pair<int, int>>, ports::GitOpsError>
    GitHistoryService::mapIndexRangeToHead(const std::filesystem::path& repoPath,
                                           const std::string& filePath,
                                           const int startLine,
                                           const int endLine) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }
        if (auto validPath = validateRelativeFilePath(filePath, "history"); !validPath)
        {
            return std::unexpected(validPath.error());
        }
        auto staged = m_gitOps.getFileDiff(repoPath, filePath, bo::DiffScope::Staged);
        if (!staged)
        {
            return std::unexpected(staged.error());
        }
        if (staged->isNewFile)
        {
            return std::optional<std::pair<int, int>>{}; // the whole file is new in the index
        }
        return bl::mapIndexRangeToHead(*staged, startLine, endLine);
    }

    std::expected<std::vector<bo::FileHistoryCommit>, ports::GitOpsError>
    GitHistoryService::getFileHistoryWithPaths(const std::filesystem::path& repoPath,
                                               const std::string& startRevision,
                                               const std::string& filePath,
                                               const std::stop_token stopToken) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }
        if (auto validPath = validateRelativeFilePath(filePath, "history"); !validPath)
        {
            return std::unexpected(validPath.error());
        }
        return m_gitOps.getFileHistoryWithPaths(repoPath, startRevision, filePath, stopToken);
    }

    std::expected<std::vector<bo::GitCommitLogItem>, ports::GitOpsError>
    GitHistoryService::getCommitHistory(const std::filesystem::path& repoPath,
                                        const bo::CommitLogOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        return m_gitOps.getCommitLog(repoPath, options);
    }

    std::expected<std::vector<bo::CommitFileChange>, ports::GitOpsError>
    GitHistoryService::getCommitFiles(const std::filesystem::path& repoPath,
                                      const std::string& commitSha) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (commitSha.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = "The commit hash cannot be empty",
                .command = "diff-tree"
            });
        }

        return m_gitOps.getCommitFiles(repoPath, commitSha);
    }

    std::expected<bo::MultiCommitChangesSummary, ports::GitOpsError>
    GitHistoryService::getMultiCommitChanges(const std::filesystem::path& repoPath,
                                             const std::vector<std::string>& commitShas,
                                             const bool isContiguousRange,
                                             const std::string& baseRevision,
                                             const std::string& headSha) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        std::vector<std::string> cleanShas;
        cleanShas.reserve(commitShas.size());
        for (const auto& sha : commitShas)
        {
            if (!sha.empty() && sha != "WIP")
            {
                cleanShas.push_back(sha);
            }
        }
        if (cleanShas.empty())
        {
            return bo::MultiCommitChangesSummary{};
        }

        return m_gitOps.getMultiCommitChanges(repoPath, cleanShas, isContiguousRange, baseRevision, headSha);
    }

    std::expected<std::vector<std::string>, ports::GitOpsError>
    GitHistoryService::listTrackedFiles(const std::filesystem::path& repoPath) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        return m_gitOps.listTrackedFiles(repoPath);
    }

    std::expected<std::vector<bo::GitTag>, ports::GitOpsError>
    GitHistoryService::listTags(const std::filesystem::path& repoPath) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        return m_gitOps.listTags(repoPath);
    }

    std::expected<void, ports::GitOpsError>
    GitHistoryService::createTag(const std::filesystem::path& repoPath,
                                 const bo::CreateTagOptions& options) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (!isValidTagName(options.name))
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidTagName,
                .exitCode = -1,
                .message = "Invalid tag name according to the git specification: '" + options.name + "'",
                .command = "tag"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.createTag(repoPath, options);
    }

    std::expected<void, ports::GitOpsError>
    GitHistoryService::deleteTag(const std::filesystem::path& repoPath,
                                 const std::string& tagName) const
    {
        if (auto valid = validateRepoPath(repoPath, "history"); !valid)
        {
            return std::unexpected(valid.error());
        }

        if (tagName.empty())
        {
            return std::unexpected(ports::GitOpsError{
                .kind = ports::GitOpsError::Kind::InvalidTagName,
                .exitCode = -1,
                .message = "The name of the tag to delete cannot be empty",
                .command = "tag -d"
            });
        }

        auto lock = RepositoryLockCoordinator::instance().acquire(repoPath);
        return m_gitOps.deleteTag(repoPath, tagName);
    }
} // namespace gf::git::bl
