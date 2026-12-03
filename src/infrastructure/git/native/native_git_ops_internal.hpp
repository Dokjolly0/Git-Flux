#pragma once

#include "infrastructure/git/native/native_repository_git_ops.hpp"
#include "core/modules/git/bl/https_credential.hpp"
#include "core/modules/git/bl/git_path_quoting.hpp"
#include "core/modules/git/bl/unified_diff_parser.hpp"
#include "core/modules/git/bo/git_command.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <expected>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace gf::infra::git::detail
{
    /// Random 64-bit hex token for unique scratch names (not a secret).
    [[nodiscard]] inline std::string randomHexToken()
    {
        static thread_local std::mt19937_64 engine{std::random_device{}()};
        constexpr char kDigits[] = "0123456789abcdef";
        auto value = engine();
        std::string token(16, '0');
        for (auto& c : token)
        {
            c = kDigits[value & 0xF];
            value >>= 4;
        }
        return token;
    }

    /// Argument-injection guard. Refs, remote names, URLs, revisions and other values that end up where
    /// git parses options must not start with '-': "--upload-pack=<cmd>" as a URL or "--exec=<cmd>" as a
    /// branch would be read as an option and could run a command. Git itself never produces such names
    /// (check-ref-format refuses them), so a value like that is hostile or a bug.
    [[nodiscard]] inline std::optional<gf::git::ports::GitOpsError>
    rejectOptionLike(const std::initializer_list<std::string_view> values, const std::string_view command)
    {
        for (const auto value : values)
        {
            if (!value.empty() && value.front() == '-')
            {
                return gf::git::ports::GitOpsError{
                    .kind = gf::git::ports::GitOpsError::Kind::InvalidOperation,
                    .exitCode = -1,
                    .message = "Refusing an argument that looks like an option: " + std::string(value),
                    .command = std::string(command)
                };
            }
        }
        return std::nullopt;
    }

    /// `relativePath` (UTF-8, '/' or '\') resolved under `repoPath`, or an error when it would leave the
    /// repository: absolute or rooted paths, ".." components, or a symlinked directory pointing elsewhere
    /// (existing parts of the path are resolved with weakly_canonical). Used before any direct file access
    /// (read, write, delete) with a path that came from the UI or from git output.
    [[nodiscard]] inline std::expected<std::filesystem::path, gf::git::ports::GitOpsError>
    resolveInsideRepo(const std::filesystem::path& repoPath, const std::string_view relativePath,
                      const std::string_view command)
    {
        namespace fs = std::filesystem;
        const auto fail = [&](const std::string& why)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::InvalidRepositoryPath,
                .exitCode = -1,
                .message = why + ": " + std::string(relativePath),
                .command = std::string(command)
            });
        };
        const fs::path rel = core::utf8ToPath(relativePath);
        if (relativePath.empty() || rel.has_root_name() || rel.has_root_directory())
        {
            return fail("The file path must be relative to the repository");
        }
        for (const auto& part : rel)
        {
            if (part == "..") return fail("Illegal path traversal attempt detected");
        }

        std::error_code ec;
        const fs::path root = fs::weakly_canonical(repoPath, ec);
        if (ec) return fail("Unable to resolve the repository path");
        const fs::path full = fs::weakly_canonical(root / rel, ec);
        if (ec) return fail("Unable to resolve the file path");

        // Component-wise prefix check (a plain string prefix would accept "repo2" for "repo")
        auto fullIt = full.begin();
        for (auto rootIt = root.begin(); rootIt != root.end(); ++rootIt, ++fullIt)
        {
            if (rootIt->empty() && std::next(rootIt) == root.end()) break; // trailing separator
            if (fullIt == full.end() || *fullIt != *rootIt) return fail("The file is outside the repository");
        }
        if (fullIt == full.end()) return fail("The path is the repository itself");
        return full;
    }

    [[nodiscard]] inline std::string trimString(const std::string_view str)
    {
        return std::string(core::trim(str));
    }

    [[nodiscard]] inline std::string pickErrorMessage(const gf::git::bo::GitProcessResult& res)
    {
        return res.stderrBytes.empty() ? res.stdoutBytes : res.stderrBytes;
    }

    [[nodiscard]] inline std::expected<gf::git::bo::GitProcessResult, gf::git::ports::GitOpsError>
    runGitRaw(gf::git::ports::IGitCommandExecutor& executor,
              const std::filesystem::path& repoPath,
              std::vector<std::string> args,
              const std::string_view errorVerb,
              const std::string_view commandLabel,
              const gf::git::bo::GitLockPolicy lockPolicy = gf::git::bo::GitLockPolicy::Standard,
              const int timeoutMs = 30'000,
              const gf::git::bo::HttpsCredentialLoader& httpsCredential = {})
    {
        gf::git::bo::GitCommand cmd{
            .args = std::move(args),
            .workingDirectory = repoPath,
            .lockPolicy = lockPolicy,
            .timeout = std::chrono::milliseconds{timeoutMs}
        };
        if (httpsCredential)
        {
            gf::git::bl::applyHttpsCredential(cmd, httpsCredential);
        }
        auto exec = executor.execute(cmd);
        if (!exec)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = -1,
                .message = "Unable to " + std::string(errorVerb) + ": " + exec.error().message,
                .command = std::string(commandLabel)
            });
        }
        // A killed or timed-out git produced partial output: never parse it as a result
        if (exec->timedOut || exec->cancelled)
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = exec->exitCode,
                .message = "Unable to " + std::string(errorVerb) + ": " +
                           (exec->timedOut ? std::string("git did not answer in time") : std::string("cancelled")),
                .command = std::string(commandLabel)
            });
        }
        return std::move(*exec);
    }

    template <typename ErrorClassifier>
    [[nodiscard]] inline std::expected<gf::git::bo::GitProcessResult, gf::git::ports::GitOpsError>
    runGitChecked(gf::git::ports::IGitCommandExecutor& executor,
                  const std::filesystem::path& repoPath,
                  std::vector<std::string> args,
                  const std::string_view errorVerb,
                  const std::string_view commandLabel,
                  ErrorClassifier&& classifyError,
                  const gf::git::bo::GitLockPolicy lockPolicy = gf::git::bo::GitLockPolicy::Standard,
                  const int timeoutMs = 30'000,
                  const gf::git::bo::HttpsCredentialLoader& httpsCredential = {})
    {
        auto exec = runGitRaw(executor, repoPath, std::move(args), errorVerb, commandLabel,
                              lockPolicy, timeoutMs, httpsCredential);
        if (!exec) return exec;
        if (exec->exitCode != 0)
        {
            return std::unexpected(classifyError(*exec, std::string(commandLabel)));
        }
        return exec;
    }

    [[nodiscard]] inline gf::git::ports::GitOpsError
    defaultGitFailure(const gf::git::bo::GitProcessResult& exec, const std::string& commandLabel)
    {
        return gf::git::ports::GitOpsError{
            .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
            .exitCode = exec.exitCode,
            .message = pickErrorMessage(exec),
            .command = commandLabel
        };
    }

    [[nodiscard]] inline gf::git::ports::GitOpsError
    classifyRemoteFailure(const gf::git::bo::GitProcessResult& ex, const std::string& label)
    {
        auto kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed;
        const auto& err = ex.stderrBytes;
        if (err.find("already exists and is not an empty directory") != std::string::npos)
        {
            kind = gf::git::ports::GitOpsError::Kind::DestinationAlreadyExists;
        }
        else if (err.find("rejected") != std::string::npos ||
                 err.find("non-fast-forward") != std::string::npos ||
                 err.find("fetch first") != std::string::npos ||
                 err.find("stale info") != std::string::npos ||
                 (label == "git push" && err.find("already exists") != std::string::npos))
        {
            kind = gf::git::ports::GitOpsError::Kind::RemoteRejected;
        }
        else if (err.find("Could not resolve host") != std::string::npos ||
                 err.find("Authentication failed") != std::string::npos ||
                 err.find("Permission denied") != std::string::npos)
        {
            kind = gf::git::ports::GitOpsError::Kind::NetworkAuthenticationFailed;
        }
        else if (err.find("does not appear to be a git repository") != std::string::npos ||
                 err.find("not found") != std::string::npos ||
                 err.find("fatal: repository") != std::string::npos)
        {
            kind = gf::git::ports::GitOpsError::Kind::RemoteNotFound;
        }
        return gf::git::ports::GitOpsError{
            .kind = kind,
            .exitCode = ex.exitCode,
            .message = pickErrorMessage(ex),
            .command = label
        };
    }

    [[nodiscard]] inline std::expected<void, gf::git::ports::GitOpsError>
    runGitVoid(gf::git::ports::IGitCommandExecutor& executor,
               const std::filesystem::path& repoPath,
               std::vector<std::string> args,
               const std::string_view errorVerb,
               const std::string_view commandLabel,
               const gf::git::bo::GitLockPolicy lockPolicy = gf::git::bo::GitLockPolicy::Standard,
               const int timeoutMs = 30'000)
    {
        auto res = runGitChecked(executor, repoPath, std::move(args), errorVerb, commandLabel,
                                 defaultGitFailure, lockPolicy, timeoutMs);
        if (!res) return std::unexpected(res.error());
        return {};
    }

    /// Runs a git command in `repoPath`; returns trimmed stdout on exit code 0, an error otherwise.
    [[nodiscard]] inline std::expected<std::string, gf::git::ports::GitOpsError>
    runGitCapture(gf::git::ports::IGitCommandExecutor& executor,
                  const std::filesystem::path& repoPath,
                  std::vector<std::string> args)
    {
        const std::string label = "git " + (args.empty() ? std::string{} : args.front());
        auto exec = runGitChecked(executor, repoPath, std::move(args), label, label, defaultGitFailure);
        if (!exec) return std::unexpected(exec.error());
        return trimString(exec->stdoutBytes);
    }

    [[nodiscard]] inline std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>
    parseSingleFileDiff(gf::git::ports::IGitCommandExecutor& executor,
                        const std::filesystem::path& repoPath,
                        std::vector<std::string> args,
                        const std::string& filePath,
                        const std::string_view commandLabel,
                        const std::string_view errorVerb,
                        const bool allowExitCode1 = false,
                        const bool fillEmptyOldPath = true)
    {
        auto exec = runGitRaw(executor, repoPath, std::move(args), errorVerb, commandLabel,
                              gf::git::bo::GitLockPolicy::NoOptionalLocks);
        if (!exec) return std::unexpected(exec.error());
        // Negative exit codes (signal, crash) are failures too: "-1 > 1" is false
        if (exec->exitCode < 0 || (allowExitCode1 && exec->exitCode > 1) || (!allowExitCode1 && exec->exitCode != 0))
        {
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::ExecutionFailed,
                .exitCode = exec->exitCode,
                .message = exec->stderrBytes,
                .command = std::string(commandLabel)
            });
        }
        if (exec->stdoutBytes.empty())
        {
            return gf::git::bo::FileDiff{.oldPath = filePath, .newPath = filePath};
        }
        if (auto diffOpt = gf::git::bl::UnifiedDiffParser::parseSingle(exec->stdoutBytes);
            diffOpt.has_value())
        {
            if (diffOpt->newPath.empty()) diffOpt->newPath = filePath;
            if (fillEmptyOldPath && diffOpt->oldPath.empty()) diffOpt->oldPath = filePath;
            return std::move(*diffOpt);
        }
        return gf::git::bo::FileDiff{.oldPath = filePath, .newPath = filePath};
    }

    struct NumStatEntry
    {
        int additions = 0;
        int deletions = 0;
        bool isBinary = false;
    };

    [[nodiscard]] inline gf::git::bo::FileChangeStatus parseFileChangeStatusChar(const std::string_view statusStr) noexcept
    {
        switch (statusStr.empty() ? 'M' : statusStr.front())
        {
        case 'A': return gf::git::bo::FileChangeStatus::Added;
        case 'D': return gf::git::bo::FileChangeStatus::Deleted;
        case 'R': return gf::git::bo::FileChangeStatus::Renamed;
        case 'C': return gf::git::bo::FileChangeStatus::Copied;
        default: return gf::git::bo::FileChangeStatus::Modified;
        }
    }

    [[nodiscard]] inline std::string normalizeNumstatPath(const std::string& raw)
    {
        const auto arrow = raw.find(" => ");
        if (arrow == std::string::npos) return raw;
        const auto lbrace = raw.rfind('{', arrow);
        const auto rbrace = raw.find('}', arrow + 4);
        if (lbrace != std::string::npos && rbrace != std::string::npos)
        {
            std::string out;
            out.append(raw, 0, lbrace);
            out.append(raw, arrow + 4, rbrace - (arrow + 4));
            out.append(raw, rbrace + 1, std::string::npos);
            std::size_t pos = 0;
            while ((pos = out.find("//", pos)) != std::string::npos)
            {
                out.erase(pos, 1);
            }
            if (!out.empty() && out.front() == '/') out.erase(0, 1);
            return out;
        }
        return raw.substr(arrow + 4);
    }

    [[nodiscard]] inline bool parseNumstatLine(const std::string_view nline,
                                               std::string& outPath,
                                               NumStatEntry& outEntry)
    {
        const auto tab1 = nline.find('\t');
        if (tab1 == std::string_view::npos) return false;
        const auto tab2 = nline.find('\t', tab1 + 1);
        if (tab2 == std::string_view::npos) return false;
        const std::string_view addStr = nline.substr(0, tab1);
        const std::string_view delStr = nline.substr(tab1 + 1, tab2 - tab1 - 1);
        outPath = gf::git::bl::unquoteGitPath(nline.substr(tab2 + 1));
        outEntry = {};
        if (addStr == "-" || delStr == "-")
        {
            outEntry.isBinary = true;
        }
        else
        {
            try
            {
                outEntry.additions = std::stoi(std::string(addStr));
                outEntry.deletions = std::stoi(std::string(delStr));
            }
            catch (...)
            {
                outEntry.additions = 0;
                outEntry.deletions = 0;
            }
        }
        return true;
    }

    [[nodiscard]] inline bool parseNameStatusLine(const std::string_view dline,
                                                  gf::git::bo::CommitFileChange& outChange)
    {
        const auto tab1 = dline.find('\t');
        if (tab1 == std::string_view::npos) return false;
        const std::string_view statusStr = dline.substr(0, tab1);
        const std::string_view rest = dline.substr(tab1 + 1);
        outChange = {};
        outChange.status = parseFileChangeStatusChar(statusStr);
        if (outChange.status == gf::git::bo::FileChangeStatus::Renamed ||
            outChange.status == gf::git::bo::FileChangeStatus::Copied)
        {
            if (const auto tab2 = rest.find('\t'); tab2 != std::string_view::npos)
            {
                outChange.oldPath = gf::git::bl::unquoteGitPath(rest.substr(0, tab2));
                outChange.path = gf::git::bl::unquoteGitPath(rest.substr(tab2 + 1));
            }
            else
            {
                outChange.path = gf::git::bl::unquoteGitPath(rest);
            }
        }
        else
        {
            outChange.path = gf::git::bl::unquoteGitPath(rest);
        }
        return !outChange.path.empty();
    }

    [[nodiscard]] inline std::vector<std::string>
    readConflictedFiles(gf::git::ports::IGitCommandExecutor& executor,
                        const std::filesystem::path& repoPath)
    {
        std::vector<std::string> files;
        const auto diffUCmd = executor.execute(gf::git::bo::GitCommand{
            .args = {"diff", "--name-only", "--diff-filter=U"},
            .workingDirectory = repoPath,
            .lockPolicy = gf::git::bo::GitLockPolicy::NoOptionalLocks,
            .timeout = std::chrono::milliseconds{10'000}
        });
        if (!diffUCmd || diffUCmd->exitCode != 0)
        {
            return files;
        }
        std::string_view out(diffUCmd->stdoutBytes);
        while (!out.empty())
        {
            const auto nl = out.find('\n');
            std::string_view line = nl == std::string_view::npos ? out : out.substr(0, nl);
            out = nl == std::string_view::npos ? std::string_view{} : out.substr(nl + 1);
            line = core::trimTrailingNewlines(line);
            if (!line.empty())
            {
                files.push_back(gf::git::bl::unquoteGitPath(line));
            }
        }
        return files;
    }
} // namespace gf::infra::git::detail
