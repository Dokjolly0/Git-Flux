#include "infrastructure/git/native/native_git_ops_internal.hpp"
#include "core/modules/git/bl/patch_builder.hpp"
#include "core/modules/git/bl/porcelain_status_parser.hpp"
#include "core/shared/utf8_path.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace gf::infra::git
{
    namespace
    {
        [[nodiscard]] gf::git::bo::FileChangeKind mapStatusCharToKind(const char code) noexcept
        {
            switch (code)
            {
            case 'M': return gf::git::bo::FileChangeKind::Modified;
            case 'A': return gf::git::bo::FileChangeKind::Added;
            case 'D': return gf::git::bo::FileChangeKind::Deleted;
            case 'R': return gf::git::bo::FileChangeKind::Renamed;
            case 'C': return gf::git::bo::FileChangeKind::Copied;
            case '?': return gf::git::bo::FileChangeKind::Untracked;
            case 'U': return gf::git::bo::FileChangeKind::Conflicted;
            default: return gf::git::bo::FileChangeKind::Modified;
            }
        }

        [[nodiscard]] std::string extractSummaryLine(const std::string_view message)
        {
            const auto newlinePos = message.find_first_of("\r\n");
            if (newlinePos == std::string_view::npos)
            {
                return std::string(message);
            }
            return std::string(message.substr(0, newlinePos));
        }

        [[nodiscard]] gf::git::ports::GitOpsError
        classifyIndexLockedOrPath(const gf::git::bo::GitProcessResult& exec, const std::string& commandLabel)
        {
            auto kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed;
            if (exec.stderrBytes.find("index.lock") != std::string::npos)
            {
                kind = gf::git::ports::GitOpsError::Kind::IndexLocked;
            }
            else if (exec.stderrBytes.find("did not match any files") != std::string::npos ||
                     exec.stderrBytes.find("non corrisponde ad alcun file") != std::string::npos)
            {
                kind = gf::git::ports::GitOpsError::Kind::PathNotFound;
            }
            return {kind, exec.exitCode, exec.stderrBytes, commandLabel};
        }

        [[nodiscard]] std::expected<void, gf::git::ports::GitOpsError>
        unstageWithFallback(gf::git::ports::IGitCommandExecutor& executor,
                            const std::filesystem::path& repoPath,
                            std::vector<std::string> restoreArgs,
                            std::vector<std::string> fallbackRmArgs,
                            const std::string_view errorVerb)
        {
            auto exec = detail::runGitRaw(executor, repoPath, std::move(restoreArgs),
                                          errorVerb, "git restore --staged");
            if (!exec) return std::unexpected(exec.error());
            if (exec->exitCode == 0) return {};

            if (exec->stderrBytes.find("HEAD") != std::string::npos)
            {
                if (const auto rmResult = executor.execute(gf::git::bo::GitCommand{
                    .args = std::move(fallbackRmArgs),
                    .workingDirectory = repoPath,
                    .lockPolicy = gf::git::bo::GitLockPolicy::Standard,
                    .timeout = std::chrono::milliseconds{30'000}
                }); rmResult && rmResult->exitCode == 0)
                {
                    return {};
                }
            }

            const auto kind = exec->stderrBytes.find("index.lock") != std::string::npos
                ? gf::git::ports::GitOpsError::Kind::IndexLocked
                : gf::git::ports::GitOpsError::Kind::ExecutionFailed;
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = kind,
                .exitCode = exec->exitCode,
                .message = exec->stderrBytes,
                .command = "git restore --staged"
            });
        }
    } // namespace

    NativeRepositoryGitOps::NativeRepositoryGitOps(gf::git::ports::IGitCommandExecutor& executor) noexcept
        : m_executor(executor)
    {
    }

    std::expected<gf::git::bo::RepoWorkingTreeStatus, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::getWorkingTreeStatus(const std::filesystem::path& repoPath)
    {
        const gf::git::bo::GitCommand cmd{
            .args = {"status", "--porcelain=v2", "-z", "--branch", "--ahead-behind", "--untracked-files=all"},
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks,
            .timeout = std::chrono::milliseconds{30'000}
        };

        auto execResult = m_executor.execute(cmd);
        if (!execResult)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = -1,
                .message = "Unable to run git status: " + execResult.error().message,
                .command = "git status"
            });
        }

        if (execResult->exitCode != 0)
        {
            auto kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed;
            if (execResult->stderrBytes.find("index.lock") != std::string::npos)
            {
                kind = gf::git::ports::GitOpsError::Kind::IndexLocked;
            }
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = kind,
                .exitCode = execResult->exitCode,
                .message = execResult->stderrBytes.empty() ? "Generic error in git status" : execResult->stderrBytes,
                .command = "git status"
            });
        }

        auto parseResult = gf::git::bl::PorcelainStatusParser::parse(execResult->stdoutBytes);
        if (!parseResult)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = 0,
                .message = "Porcelain parsing failed: " + parseResult.error(),
                .command = "git status"
            });
        }

        gf::git::bo::RepoWorkingTreeStatus workingTree;
        workingTree.branch = std::move(parseResult->branch);

        for (const auto& entry : parseResult->entries)
        {
            if (entry.isConflict)
            {
                workingTree.conflictedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
                    .path = entry.path,
                    .originalPath = entry.originalPath,
                    .kind = gf::git::bo::FileChangeKind::Conflicted,
                    .statusCode = entry.unstagedStatus != '.' ? entry.unstagedStatus : entry.stagedStatus
                });
                continue;
            }

            if (entry.isUntracked)
            {
                workingTree.untrackedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
                    .path = entry.path,
                    .originalPath = {},
                    .kind = gf::git::bo::FileChangeKind::Untracked,
                    .statusCode = '?'
                });
                continue;
            }

            if (entry.hasStagedChanges())
            {
                workingTree.stagedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
                    .path = entry.path,
                    .originalPath = entry.originalPath,
                    .kind = mapStatusCharToKind(entry.stagedStatus),
                    .statusCode = entry.stagedStatus
                });
            }

            if (entry.hasUnstagedChanges())
            {
                workingTree.unstagedFiles.push_back(gf::git::bo::WorkingTreeFileItem{
                    .path = entry.path,
                    .originalPath = entry.originalPath,
                    .kind = mapStatusCharToKind(entry.unstagedStatus),
                    .statusCode = entry.unstagedStatus
                });
            }
        }

        return workingTree;
    }

    std::expected<void, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::stageFiles(const std::filesystem::path& repoPath,
                                       const std::vector<std::string>& filePaths)
    {
        if (filePaths.empty())
        {
            return {};
        }

        std::vector<std::string> args{"add", "--"};
        args.insert(args.end(), filePaths.begin(), filePaths.end());

        auto res = detail::runGitChecked(m_executor, repoPath, std::move(args), "git add", "git add",
                                         classifyIndexLockedOrPath);
        if (!res) return std::unexpected(res.error());
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::stageAll(const std::filesystem::path& repoPath)
    {
        auto res = detail::runGitChecked(m_executor, repoPath, {"add", "-A"}, "git add -A", "git add -A",
                                         classifyIndexLockedOrPath);
        if (!res) return std::unexpected(res.error());
        return {};
    }

    std::expected<void, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::unstageFiles(const std::filesystem::path& repoPath,
                                         const std::vector<std::string>& filePaths)
    {
        if (filePaths.empty())
        {
            return {};
        }

        std::vector<std::string> restoreArgs{"restore", "--staged", "--"};
        restoreArgs.insert(restoreArgs.end(), filePaths.begin(), filePaths.end());

        std::vector<std::string> rmArgs{"rm", "--cached", "--"};
        rmArgs.insert(rmArgs.end(), filePaths.begin(), filePaths.end());

        return unstageWithFallback(m_executor, repoPath, std::move(restoreArgs),
                                   std::move(rmArgs), "git restore --staged");
    }

    std::expected<void, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::unstageAll(const std::filesystem::path& repoPath)
    {
        return unstageWithFallback(m_executor, repoPath,
                                   {"restore", "--staged", "."},
                                   {"rm", "--cached", "-r", "--", "."},
                                   "git restore --staged .");
    }

    std::expected<void, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::discardFiles(const std::filesystem::path& repoPath,
                                         const std::vector<std::string>& filePaths)
    {
        if (filePaths.empty())
        {
            return {};
        }

        const auto failure = [](const std::string& path, const int exitCode, const std::string& details)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = exitCode,
                .message = "Unable to discard the changes for: " + path + (details.empty() ? std::string{} : "\n" + details),
                .command = "discard"
            });
        };
        const auto run = [this, &repoPath](std::vector<std::string> args)
        {
            // Literal pathspecs: a file named "*.txt" or "[a].c" is that file, not a pattern
            args.insert(args.begin(), "--literal-pathspecs");
            return m_executor.execute(gf::git::bo::GitCommand{
                .args = std::move(args),
                .workingDirectory = repoPath,
                .lockPolicy = gf::git::bo::GitLockPolicy::Standard,
                .timeout = std::chrono::milliseconds{30'000}
            });
        };

        for (const auto& path : filePaths)
        {
            // Keep the final component lexical (AllowFinalLexical) so an untracked symlink pointing to a
            // tracked directory/file inside the repo never resolves into the tracked target during fallback cleanup.
            const auto fullPath = detail::resolveInsideRepo(
                repoPath, path, "discard", core::RepoSymlinkPolicy::AllowFinalLexical);
            if (!fullPath) return std::unexpected(fullPath.error());

            // 1. Tracked file (modified or deleted in the working tree): restore it from the index
            const auto restoreRes = run({"restore", "--", path});
            if (restoreRes && !restoreRes->timedOut && !restoreRes->cancelled && restoreRes->exitCode == 0) continue;

            // A tracked file that restore could not handle (index.lock, permissions...) or any fatal
            // ls-files error (exitCode != 1, e.g. 128 on index.lock/corrupt repo, timeout, cancellation)
            // must fail immediately: `git clean` ignores tracked files and deleting it would lose committed data.
            const auto lsRes = run({"ls-files", "--error-unmatch", "--", path});
            if (!lsRes) return failure(path, -1, lsRes.error().message);
            if (lsRes->timedOut || lsRes->cancelled)
            {
                return failure(path, lsRes->exitCode,
                               lsRes->timedOut ? "git ls-files did not answer in time" : "cancelled");
            }
            if (lsRes->exitCode == 0)
            {
                return failure(path, restoreRes ? restoreRes->exitCode : -1,
                               restoreRes ? detail::pickErrorMessage(*restoreRes) : restoreRes.error().message);
            }
            if (lsRes->exitCode != 1)
            {
                return failure(path, lsRes->exitCode, detail::pickErrorMessage(*lsRes));
            }

            // 2. Untracked file or folder: git clean, then inspect via symlink_status (never following links!)
            (void)run({"clean", "-f", "-d", "-q", "--", path});
            std::error_code fsEc;
            const auto afterClean = std::filesystem::symlink_status(*fullPath, fsEc);
            if (afterClean.type() == std::filesystem::file_type::not_found) continue;
            if (fsEc) return failure(path, -1, fsEc.message());

            // 3. Last resort for untracked content: remove only the symlink/junction entry itself when it is
            //    a symlink or Windows NTFS junction, or remove_all for a real untracked file/directory.
            if (core::isSymlinkOrJunction(afterClean))
            {
                std::filesystem::remove(*fullPath, fsEc);
            }
            else
            {
                std::filesystem::remove_all(*fullPath, fsEc);
            }
            if (fsEc) return failure(path, -1, fsEc.message());

            std::error_code checkEc;
            const auto afterRemove = std::filesystem::symlink_status(*fullPath, checkEc);
            if (afterRemove.type() == std::filesystem::file_type::not_found) continue;
            return failure(path, -1, checkEc ? checkEc.message() : std::string{});
        }

        return {};
    }

    std::expected<gf::git::bo::CommitResult, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::createCommit(const std::filesystem::path& repoPath,
                                         const gf::git::bo::CommitOptions& options)
    {
        // Fast check for empty staging area if neither amend nor allowEmpty is specified
        if (!options.amend && !options.allowEmpty)
        {
            const gf::git::bo::GitCommand diffCheck{
                .args = {"diff", "--cached", "--quiet"},
                .workingDirectory = repoPath,
                .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks,
                .timeout = std::chrono::milliseconds{10'000}
            };
            if (const auto diffRes = m_executor.execute(diffCheck); diffRes && diffRes->exitCode == 0)
            {
                return std::unexpected(gf::git::ports::GitOpsError{
                    .kind = gf::git::ports::GitOpsError::Kind::NothingToCommit,
                    .exitCode = 1,
                    .message = "No changes in the staging area to include in the commit",
                    .command = "git commit"
                });
            }
        }

        std::vector<std::string> args{"commit", "-m", options.message};
        if (options.author.has_value() && options.author->isValid())
        {
            args.push_back("--author=" + options.author->name + " <" + options.author->email + ">");
        }
        if (options.amend)
        {
            args.emplace_back("--amend");
        }
        if (options.allowEmpty)
        {
            args.emplace_back("--allow-empty");
        }

        const gf::git::bo::GitCommand commitCmd{
            .args = std::move(args),
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::Standard,
            .timeout = std::chrono::milliseconds{30'000}
        };

        auto execResult = m_executor.execute(commitCmd);
        if (!execResult)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = -1,
                .message = "Unable to run git commit: " + execResult.error().message,
                .command = "git commit"
            });
        }

        if (execResult->exitCode != 0)
        {
            auto kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed;
            if (execResult->stderrBytes.find("index.lock") != std::string::npos)
            {
                kind = gf::git::ports::GitOpsError::Kind::IndexLocked;
            }
            else if (execResult->stdoutBytes.find("nothing to commit") != std::string::npos ||
                     execResult->stdoutBytes.find("non c'è nulla") != std::string::npos ||
                     execResult->stdoutBytes.find("no changes added") != std::string::npos)
            {
                kind = gf::git::ports::GitOpsError::Kind::NothingToCommit;
            }

            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = kind,
                .exitCode = execResult->exitCode,
                .message = execResult->stderrBytes.empty() ? execResult->stdoutBytes : execResult->stderrBytes,
                .command = "git commit"
            });
        }

        // Commit SHA resolution
        const gf::git::bo::GitCommand revParseCmd{
            .args = {"rev-parse", "HEAD"},
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks,
            .timeout = std::chrono::milliseconds{10'000}
        };
        auto revParseRes = m_executor.execute(revParseCmd);
        std::string commitSha = revParseRes ? detail::trimString(revParseRes->stdoutBytes) : "";
        std::string shortSha = commitSha.size() >= 8 ? commitSha.substr(0, 8) : commitSha;

        // Branch resolution
        const gf::git::bo::GitCommand branchCmd{
            .args = {"rev-parse", "--abbrev-ref", "HEAD"},
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks,
            .timeout = std::chrono::milliseconds{10'000}
        };
        auto branchRes = m_executor.execute(branchCmd);
        std::string branch = branchRes ? detail::trimString(branchRes->stdoutBytes) : "";

        return gf::git::bo::CommitResult{
            .commitSha = std::move(commitSha),
            .shortSha = std::move(shortSha),
            .summary = extractSummaryLine(options.message),
            .branch = std::move(branch)
        };
    }

    std::expected<void, gf::git::ports::GitOpsError>
    NativeRepositoryGitOps::applyPartialStaging(const std::filesystem::path& repoPath,
                                                const gf::git::bo::PartialPatchSelection& selection)
    {
        using gf::git::bo::DiffScope;
        using gf::git::bo::PartialStagingAction;
        using gf::git::ports::GitOpsError;

        std::vector<std::string> diffArgs;
        bool acceptExitOne = false;
        if (selection.scope == DiffScope::Staged)
        {
            diffArgs = {
                "--literal-pathspecs", "diff", "--cached", "--no-ext-diff", "--no-textconv", "--no-color",
                "-U3", "-p", "--", selection.filePath
            };
        }
        else if (selection.scope == DiffScope::Unstaged)
        {
            diffArgs = {
                "--literal-pathspecs", "diff", "--no-ext-diff", "--no-textconv", "--no-color",
                "-U3", "-p", "--", selection.filePath
            };
        }
        else
        {
            // --no-index reads arbitrary paths: enforce inside-repo check first.
            const auto inside = detail::resolveInsideRepo(
                repoPath, selection.filePath, "git diff --no-index", core::RepoSymlinkPolicy::MustResolveInside);
            if (!inside) return std::unexpected(inside.error());
            diffArgs = {
                "diff", "--no-index", "--no-ext-diff", "--no-textconv", "--no-color",
                "-U3", "-p", "--", "/dev/null", selection.filePath
            };
            acceptExitOne = true;
        }

        const auto diffExec = m_executor.execute(gf::git::bo::GitCommand{
            .args = std::move(diffArgs),
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks,
            .timeout = std::chrono::milliseconds{30'000}
        });
        if (!diffExec)
        {
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::ExecutionFailed,
                .exitCode = -1,
                .message = "Unable to run git diff: " + diffExec.error().message,
                .command = "git diff"
            });
        }
        if (diffExec->timedOut || diffExec->cancelled)
        {
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::ExecutionFailed,
                .exitCode = diffExec->exitCode,
                .message = diffExec->timedOut ? "git diff timed out" : "git diff cancelled",
                .command = "git diff"
            });
        }
        const bool diffOk = diffExec->exitCode == 0 || (acceptExitOne && diffExec->exitCode == 1);
        if (!diffOk)
        {
            return std::unexpected(classifyIndexLockedOrPath(*diffExec, "git diff"));
        }

        auto patchRes = gf::git::bl::buildPartialPatch(diffExec->stdoutBytes, selection);
        if (!patchRes)
        {
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::InvalidOperation,
                .exitCode = -1,
                .message = patchRes.error(),
                .command = "git apply"
            });
        }

        // Discarding every line of an untracked file deletes the file safely via discardFiles.
        if (selection.action == PartialStagingAction::Discard &&
            selection.scope == DiffScope::Untracked &&
            patchRes->appliesToWholeFile)
        {
            return discardFiles(repoPath, {selection.filePath});
        }

        std::vector<std::string> applyArgs{"apply"};
        if (selection.action == PartialStagingAction::Stage)
        {
            applyArgs.emplace_back("--cached");
        }
        else if (selection.action == PartialStagingAction::Unstage)
        {
            applyArgs.emplace_back("--cached");
            applyArgs.emplace_back("--reverse");
        }
        else
        {
            // Discard writes to the working tree: reject any symlink along the path.
            const auto inside = detail::resolveInsideRepo(
                repoPath, selection.filePath, "git apply", core::RepoSymlinkPolicy::RejectAll);
            if (!inside) return std::unexpected(inside.error());
            applyArgs.emplace_back("--reverse");
        }
        applyArgs.emplace_back("--unidiff-zero");
        applyArgs.emplace_back("--whitespace=nowarn");
        applyArgs.emplace_back("-");

        const auto applyExec = m_executor.execute(gf::git::bo::GitCommand{
            .args = std::move(applyArgs),
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::Standard,
            .timeout = std::chrono::milliseconds{30'000},
            .stdinBytes = std::move(patchRes->patch)
        });
        if (!applyExec)
        {
            return std::unexpected(GitOpsError{
                .kind = GitOpsError::Kind::ExecutionFailed,
                .exitCode = -1,
                .message = "Unable to run git apply: " + applyExec.error().message,
                .command = "git apply"
            });
        }
        if (applyExec->timedOut || applyExec->cancelled || applyExec->exitCode != 0)
        {
            auto err = classifyIndexLockedOrPath(*applyExec, "git apply");
            if (err.message.empty())
            {
                err.message = applyExec->timedOut ? "git apply timed out"
                    : (applyExec->cancelled ? "git apply cancelled" : "Failed to apply partial patch");
            }
            return std::unexpected(std::move(err));
        }

        return {};
    }
} // namespace gf::infra::git
