#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace gf::git::bo
{
    /// Git optional locks policy.
/// NoOptionalLocks passes `--no-optional-locks` (and GIT_OPTIONAL_LOCKS=0),
/// preventing passive commands like `git status` from acquiring `.git/index.lock`.
    enum class GitLockPolicy
    {
        Standard,
        NoOptionalLocks
    };

    struct GitCommand
    {
        std::vector<std::string> args{};
        std::filesystem::path workingDirectory{};
        GitLockPolicy lockPolicy = GitLockPolicy::NoOptionalLocks;
        std::chrono::milliseconds timeout{30'000};
        std::function<void(std::string_view)> onStderrChunk{};
        std::function<void(std::string_view)> onStdoutChunk{};
        /// Extra environment variables for this process only (e.g. one-shot credentials read by
        /// a credential helper, so secrets never appear on the command line).
        std::vector<std::pair<std::string, std::string>> extraEnvironment{};
        /// False: stdout goes only to `onStdoutChunk` and GitProcessResult::stdoutBytes stays empty, so a
        /// large output parsed on the fly (e.g. `git log -L` patches) is never held in memory as a whole.
        bool captureStdout = true;
        /// Optional bytes written to the child process's stdin (closed on EOF once sent).
        /// Empty means stdin is attached to `/dev/null` / `NUL`.
        std::string stdinBytes{};
    };

    struct GitProcessResult
    {
        int exitCode = -1;
        std::string stdoutBytes;
        std::string stderrBytes;
        std::chrono::microseconds elapsed{0};
        bool cancelled = false;
        bool timedOut = false;

        [[nodiscard]] bool succeeded() const noexcept
        {
            return exitCode == 0 && !cancelled && !timedOut;
        }
    };

    enum class GitErrorKind
    {
        ExecutableNotFound,
        WorkingDirectoryInvalid,
        SpawnFailed,
        PipeIoError,
        Cancelled
    };

    struct GitExecutionError
    {
        GitErrorKind kind = GitErrorKind::SpawnFailed;
        std::string message;
    };

    struct GitExecutableInfo
    {
        std::filesystem::path discoveredInPath;
        std::filesystem::path directBinaryPath;
        bool isWindowsCmdShim = false;
    };
} // namespace gf::git::bo
