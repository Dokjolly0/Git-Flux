#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/process/native_process_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace gf::infra::git
{
    namespace
    {
#ifdef _WIN32
        struct ScopedHandle
        {
            HANDLE h = nullptr;
            ScopedHandle() = default;

            explicit ScopedHandle(void* const handle) noexcept : h(handle)
            {
            }

            ~ScopedHandle() { reset(); }
            ScopedHandle(const ScopedHandle&) = delete;
            ScopedHandle& operator=(const ScopedHandle&) = delete;
            ScopedHandle(ScopedHandle&& other) noexcept : h(other.h) { other.h = nullptr; }

            ScopedHandle& operator=(ScopedHandle&& other) noexcept
            {
                if (this != &other)
                {
                    reset();
                    h = other.h;
                    other.h = nullptr;
                }
                return *this;
            }

            void reset(void* const newHandle = nullptr) noexcept
            {
                if (h && h != INVALID_HANDLE_VALUE)
                {
                    CloseHandle(h);
                }
                h = newHandle;
            }
        };

        struct OverlappedPipePair
        {
            ScopedHandle parentRead;
            ScopedHandle childWrite;
        };

        [[nodiscard]] bool createOverlappedChildOutputPipe(OverlappedPipePair& out)
        {
            static std::atomic<std::uint64_t> counter{0};
            const auto id = counter.fetch_add(1, std::memory_order_relaxed);
            const std::wstring pipeName = std::format(
                L"\\\\.\\pipe\\LOCAL\\gf_git_io_{}_{}", GetCurrentProcessId(), id);

            void* const readEnd = CreateNamedPipeW(
                pipeName.c_str(),
                PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                1,
                65536,
                65536,
                0,
                nullptr);
            if (readEnd == INVALID_HANDLE_VALUE)
            {
                return false;
            }

            SECURITY_ATTRIBUTES saInherit{};
            saInherit.nLength = sizeof(saInherit);
            saInherit.bInheritHandle = TRUE;

            void* const writeEnd = CreateFileW(
                pipeName.c_str(),
                GENERIC_WRITE,
                0,
                &saInherit,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr);
            if (writeEnd == INVALID_HANDLE_VALUE)
            {
                CloseHandle(readEnd);
                return false;
            }

            out.parentRead.reset(readEnd);
            out.childWrite.reset(writeEnd);
            return true;
        }

        struct OverlappedInputPipePair
        {
            ScopedHandle parentWrite;
            ScopedHandle childRead;
        };

        [[nodiscard]] bool createOverlappedChildInputPipe(OverlappedInputPipePair& out)
        {
            static std::atomic<std::uint64_t> counter{0};
            const auto id = counter.fetch_add(1, std::memory_order_relaxed);
            const std::wstring pipeName = std::format(
                L"\\\\.\\pipe\\LOCAL\\gf_git_in_{}_{}", GetCurrentProcessId(), id);

            void* const writeEnd = CreateNamedPipeW(
                pipeName.c_str(),
                PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                1,
                65536,
                65536,
                0,
                nullptr);
            if (writeEnd == INVALID_HANDLE_VALUE)
            {
                return false;
            }

            SECURITY_ATTRIBUTES saInherit{};
            saInherit.nLength = sizeof(saInherit);
            saInherit.bInheritHandle = TRUE;

            void* const readEnd = CreateFileW(
                pipeName.c_str(),
                GENERIC_READ,
                0,
                &saInherit,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr);
            if (readEnd == INVALID_HANDLE_VALUE)
            {
                CloseHandle(writeEnd);
                return false;
            }

            out.parentWrite.reset(writeEnd);
            out.childRead.reset(readEnd);
            return true;
        }

        struct AsyncPipeWriter
        {
            ScopedHandle* pipeOwner = nullptr;
            ScopedHandle event;
            OVERLAPPED ov{};
            const char* data = nullptr;
            std::size_t size = 0;
            std::size_t offset = 0;
            bool pending = false;
            bool done = true;

            bool init(ScopedHandle* owner, const std::string& bytes)
            {
                pipeOwner = owner;
                data = bytes.data();
                size = bytes.size();
                offset = 0;
                done = bytes.empty();
                if (done) return true;
                void* const ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                if (!ev) return false;
                event.reset(ev);
                ov = OVERLAPPED{};
                ov.hEvent = event.h;
                return true;
            }

            void closePipe() noexcept
            {
                done = true;
                pending = false;
                if (pipeOwner) pipeOwner->reset();
            }

            void pumpWrites(const std::chrono::steady_clock::time_point deadline,
                            const std::atomic<bool>& cancelled)
            {
                while (!done && !pending)
                {
                    if (cancelled.load(std::memory_order_acquire) ||
                        std::chrono::steady_clock::now() >= deadline)
                    {
                        closePipe();
                        return;
                    }
                    if (offset >= size)
                    {
                        closePipe();
                        return;
                    }
                    ResetEvent(event.h);
                    const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size - offset, 16384));
                    DWORD written = 0;
                    if (WriteFile(pipeOwner->h, data + offset, chunk, &written, &ov))
                    {
                        offset += written;
                        if (offset >= size) closePipe();
                    }
                    else if (GetLastError() == ERROR_IO_PENDING)
                    {
                        pending = true;
                    }
                    else
                    {
                        closePipe();
                    }
                }
            }

            void completePending(const std::chrono::steady_clock::time_point deadline,
                                 const std::atomic<bool>& cancelled)
            {
                if (!pending) return;
                DWORD written = 0;
                const BOOL ok = GetOverlappedResult(pipeOwner->h, &ov, &written, FALSE);
                pending = false;
                if (!ok)
                {
                    closePipe();
                    return;
                }
                offset += written;
                if (offset >= size)
                {
                    closePipe();
                    return;
                }
                pumpWrites(deadline, cancelled);
            }

            void cancelPendingWrite()
            {
                if (pending && pipeOwner && pipeOwner->h)
                {
                    CancelIoEx(pipeOwner->h, &ov);
                    DWORD written = 0;
                    (void)GetOverlappedResult(pipeOwner->h, &ov, &written, TRUE);
                }
                closePipe();
            }
        };

        struct AsyncPipeChannel
        {
            HANDLE pipe = nullptr;
            ScopedHandle event;
            OVERLAPPED ov{};
            char buffer[16384]{};
            std::string* destination = nullptr;
            std::function<void(std::string_view)> onChunk;
            bool pending = false;
            bool eof = false;

            bool init(void* const pipeHandle, std::string* dest, std::function<void(std::string_view)> chunkCb = {})
            {
                pipe = pipeHandle;
                destination = dest;
                onChunk = std::move(chunkCb);
                void* const ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                if (!ev)
                {
                    return false;
                }
                event.reset(ev);
                ov = OVERLAPPED{};
                ov.hEvent = event.h;
                return true;
            }

            void pumpReads(const std::chrono::steady_clock::time_point deadline,
                           const std::atomic<bool>& cancelled)
            {
                while (!eof && !pending)
                {
                    if (cancelled.load(std::memory_order_acquire) ||
                        std::chrono::steady_clock::now() >= deadline)
                    {
                        break;
                    }
                    ResetEvent(event.h);
                    DWORD bytesRead = 0;
                    if (const BOOL ok = ReadFile(pipe, buffer, sizeof(buffer), &bytesRead, &ov))
                    {
                        if (bytesRead == 0)
                        {
                            eof = true;
                        }
                        else
                        {
                            if (destination) destination->append(buffer, bytesRead);
                            if (onChunk)
                            {
                                onChunk(std::string_view(buffer, bytesRead));
                            }
                        }
                    }
                    else
                    {
                        if (const DWORD err = GetLastError(); err == ERROR_IO_PENDING)
                        {
                            pending = true;
                        }
                        else
                        {
                            eof = true;
                        }
                    }
                }
            }

            void completePending(const std::chrono::steady_clock::time_point deadline,
                                 const std::atomic<bool>& cancelled)
            {
                if (!pending)
                {
                    return;
                }
                DWORD bytesTransferred = 0;
                const BOOL ok = GetOverlappedResult(pipe, &ov, &bytesTransferred, FALSE);
                pending = false;
                if (!ok || bytesTransferred == 0)
                {
                    eof = true;
                    return;
                }
                if (destination) destination->append(buffer, bytesTransferred);
                if (onChunk)
                {
                    onChunk(std::string_view(buffer, bytesTransferred));
                }
                pumpReads(deadline, cancelled);
            }

            void cancelPendingRead()
            {
                if (!pending)
                {
                    return;
                }
                CancelIoEx(pipe, &ov);
                DWORD bytesTransferred = 0;
                if (GetOverlappedResult(pipe, &ov, &bytesTransferred, TRUE) && bytesTransferred > 0)
                {
                    if (destination) destination->append(buffer, bytesTransferred);
                    if (onChunk)
                    {
                        onChunk(std::string_view(buffer, bytesTransferred));
                    }
                }
                pending = false;
                eof = true;
            }
        };
#endif

        [[nodiscard]] std::vector<std::pair<std::string, std::string>> gitEnvOverrides(const bool noOptionalLocks)
        {
            std::vector<std::pair<std::string, std::string>> overrides = {
                {"GIT_TERMINAL_PROMPT", "0"},
                {"GCM_INTERACTIVE", "never"},
                {"LC_ALL", "C"},
                {"GIT_EDITOR", "true"}
            };
            if (noOptionalLocks)
            {
                overrides.emplace_back("GIT_OPTIONAL_LOCKS", "0");
            }
            return overrides;
        }

#ifdef _WIN32
        [[nodiscard]] std::wstring buildGitEnvironmentBlock(const bool noOptionalLocks)
        {
            return process::buildWindowsEnvironmentBlock(
                gitEnvOverrides(noOptionalLocks),
                {L"GIT_TERMINAL_PROMPT", L"GCM_INTERACTIVE", L"GIT_OPTIONAL_LOCKS", L"GIT_EDITOR", L"LC_ALL"});
        }


        /// Ends git and everything it started (git-remote-https, ssh, credential helpers): TerminateProcess
        /// alone left those running until their own timeout, holding the folder and the network.
        void terminateGitTree(const HANDLE jobHandle, const HANDLE procHandle, const UINT exitCode) noexcept
        {
            if (jobHandle == nullptr || !TerminateJobObject(jobHandle, exitCode))
            {
                TerminateProcess(procHandle, exitCode);
            }
        }

        void drainWin32AsyncPipes(const HANDLE jobHandle,
                                  const HANDLE procHandle,
                                  AsyncPipeWriter& inCh,
                                  AsyncPipeChannel& outCh,
                                  AsyncPipeChannel& errCh,
                                  const std::chrono::steady_clock::time_point deadline,
                                  const std::atomic<bool>& cancelled,
                                  gf::git::bo::GitProcessResult& result)
        {
            inCh.pumpWrites(deadline, cancelled);
            outCh.pumpReads(deadline, cancelled);
            errCh.pumpReads(deadline, cancelled);

            bool procExited = false;
            auto postExitDeadline = deadline;
            while (!outCh.eof || !errCh.eof || !inCh.done)
            {
                if (cancelled.load(std::memory_order_acquire))
                {
                    inCh.cancelPendingWrite();
                    outCh.cancelPendingRead();
                    errCh.cancelPendingRead();
                    break;
                }

                HANDLE waitHandles[4]{};
                AsyncPipeChannel* waitChannels[4]{};
                DWORD handleCount = 0;
                DWORD inHandleIndex = 0xFFFFFFFFu;

                if (inCh.pending)
                {
                    inHandleIndex = handleCount;
                    waitHandles[handleCount] = inCh.event.h;
                    waitChannels[handleCount++] = nullptr;
                }
                if (outCh.pending)
                {
                    waitHandles[handleCount] = outCh.event.h;
                    waitChannels[handleCount++] = &outCh;
                }
                if (errCh.pending)
                {
                    waitHandles[handleCount] = errCh.event.h;
                    waitChannels[handleCount++] = &errCh;
                }

                DWORD procHandleIndex = 0xFFFFFFFFu;
                if (!procExited)
                {
                    procHandleIndex = handleCount;
                    waitHandles[handleCount] = procHandle;
                    waitChannels[handleCount++] = nullptr;
                }

                const auto now = std::chrono::steady_clock::now();
                const auto effectiveDeadline = procExited ? postExitDeadline : deadline;
                if (now >= effectiveDeadline)
                {
                    if (!procExited)
                    {
                        result.timedOut = true;
                        terminateGitTree(jobHandle, procHandle, 124);
                    }
                    inCh.cancelPendingWrite();
                    outCh.cancelPendingRead();
                    errCh.cancelPendingRead();
                    break;
                }

                if (handleCount == 0)
                {
                    break;
                }

                const auto remainingMs =
                    std::chrono::duration_cast<std::chrono::milliseconds>(effectiveDeadline - now).count();
                const DWORD waitRc = WaitForMultipleObjects(
                    handleCount, waitHandles, FALSE, static_cast<DWORD>(std::max<long long>(1, remainingMs)));

                if (waitRc == WAIT_TIMEOUT)
                {
                    if (!procExited)
                    {
                        result.timedOut = true;
                        terminateGitTree(jobHandle, procHandle, 124);
                    }
                    inCh.cancelPendingWrite();
                    outCh.cancelPendingRead();
                    errCh.cancelPendingRead();
                    break;
                }
                if (waitRc < WAIT_OBJECT_0 || waitRc >= WAIT_OBJECT_0 + handleCount)
                {
                    inCh.cancelPendingWrite();
                    outCh.cancelPendingRead();
                    errCh.cancelPendingRead();
                    break;
                }

                const DWORD signaledIdx = waitRc - WAIT_OBJECT_0;
                if (signaledIdx == inHandleIndex)
                {
                    inCh.completePending(effectiveDeadline, cancelled);
                    continue;
                }
                if (signaledIdx == procHandleIndex)
                {
                    // Process exited: keep draining both pipes until ERROR_BROKEN_PIPE (eof) so
                    // buffered stdout/stderr is never truncated by a kernel completion race.
                    // Bound post-exit waiting only in case a grandchild unexpectedly held the pipe.
                    procExited = true;
                    inCh.cancelPendingWrite();
                    postExitDeadline = std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds{500});
                    continue;
                }
                if (waitChannels[signaledIdx])
                {
                    waitChannels[signaledIdx]->completePending(effectiveDeadline, cancelled);
                }
            }
            inCh.closePipe();
        }

        [[nodiscard]] std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
        executeWindows(const std::filesystem::path& gitExecutablePath,
                       const std::vector<std::string>& fullArgs,
                       const gf::git::bo::GitCommand& command,
                       const std::wstring& baseEnvBlock,
                       const std::stop_token stopToken,
                       const std::chrono::steady_clock::time_point startClock)
        {
            using gf::git::bo::GitErrorKind;
            using gf::git::bo::GitExecutionError;
            using gf::git::bo::GitProcessResult;

            if (stopToken.stop_requested())
            {
                GitProcessResult cancelledResult;
                cancelledResult.exitCode = 130;
                cancelledResult.cancelled = true;
                cancelledResult.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - startClock);
                return cancelledResult;
            }

            OverlappedPipePair stdoutPipe;
            OverlappedPipePair stderrPipe;
            if (!createOverlappedChildOutputPipe(stdoutPipe) ||
                !createOverlappedChildOutputPipe(stderrPipe))
            {
                return std::unexpected(GitExecutionError{
                    .kind = GitErrorKind::PipeIoError,
                    .message = "Overlapped pipe creation failed"
                });
            }

            const bool hasStdin = !command.stdinBytes.empty();
            OverlappedInputPipePair stdinPipe;
            ScopedHandle nulInput;
            HANDLE childStdinHandle = nullptr;
            if (hasStdin)
            {
                if (!createOverlappedChildInputPipe(stdinPipe))
                {
                    return std::unexpected(GitExecutionError{
                        .kind = GitErrorKind::PipeIoError,
                        .message = "Overlapped stdin pipe creation failed"
                    });
                }
                childStdinHandle = stdinPipe.childRead.h;
            }
            else
            {
                SECURITY_ATTRIBUTES saInherit{};
                saInherit.nLength = sizeof(saInherit);
                saInherit.bInheritHandle = TRUE;
                nulInput.reset(CreateFileW(L"NUL", GENERIC_READ,
                                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                                           &saInherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
                childStdinHandle = nulInput.h != INVALID_HANDLE_VALUE ? nulInput.h : nullptr;
            }

            STARTUPINFOEXW siEx{};
            siEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
            siEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            siEx.StartupInfo.hStdInput = childStdinHandle != nullptr
                                             ? childStdinHandle
                                             : GetStdHandle(STD_INPUT_HANDLE);
            siEx.StartupInfo.hStdOutput = stdoutPipe.childWrite.h;
            siEx.StartupInfo.hStdError = stderrPipe.childWrite.h;

            HANDLE inheritableHandles[3]{};
            DWORD inheritCount = 0;
            if (childStdinHandle != nullptr && childStdinHandle != INVALID_HANDLE_VALUE)
            {
                inheritableHandles[inheritCount++] = childStdinHandle;
            }
            inheritableHandles[inheritCount++] = stdoutPipe.childWrite.h;
            inheritableHandles[inheritCount++] = stderrPipe.childWrite.h;

            SIZE_T attrListSize = 0;
            InitializeProcThreadAttributeList(nullptr, 1, 0, &attrListSize);
            std::vector<std::byte> attrListStorage(attrListSize);
            auto* attrList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrListStorage.data());
            bool hasAttrList = false;
            if (attrListSize > 0 && InitializeProcThreadAttributeList(attrList, 1, 0, &attrListSize))
            {
                if (UpdateProcThreadAttribute(attrList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                              inheritableHandles, inheritCount * sizeof(HANDLE),
                                              nullptr, nullptr))
                {
                    siEx.lpAttributeList = attrList;
                    hasAttrList = true;
                }
                else
                {
                    DeleteProcThreadAttributeList(attrList);
                }
            }
            if (!hasAttrList) siEx.StartupInfo.cb = sizeof(STARTUPINFOW);

            std::wstring cmdLine = process::buildWindowsCommandLine(gitExecutablePath, fullArgs);
            const std::wstring exeWide = gitExecutablePath.wstring();
            const std::wstring workDirWide = command.workingDirectory.empty()
                                                 ? std::wstring{}
                                                 : command.workingDirectory.wstring();
            // Per-command variables (HTTPS credential helper) replace inherited ones and keep the block
            // sorted; the copy holding them is wiped once the child has its own environment.
            const bool hasExtraEnv = !command.extraEnvironment.empty();
            std::wstring envBlock = hasExtraEnv
                ? process::mergeWindowsEnvironmentBlock(baseEnvBlock, command.extraEnvironment)
                : baseEnvBlock;

            PROCESS_INFORMATION pi{};
            // Started suspended and put in its own job before it runs, so that a cancel or a timeout can end
            // the whole tree. No KILL_ON_JOB_CLOSE: daemons git starts on purpose (fsmonitor) survive a
            // normal exit.
            ScopedHandle job(CreateJobObjectW(nullptr, nullptr));
            const DWORD creationFlags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED |
                (hasAttrList ? EXTENDED_STARTUPINFO_PRESENT : 0);
            const BOOL spawned = CreateProcessW(
                exeWide.c_str(), cmdLine.data(), nullptr, nullptr, TRUE, creationFlags, envBlock.data(),
                workDirWide.empty() ? nullptr : workDirWide.c_str(), &siEx.StartupInfo, &pi);

            if (hasAttrList) DeleteProcThreadAttributeList(attrList);
            if (hasExtraEnv) process::secureWipe(envBlock);
            stdoutPipe.childWrite.reset();
            stderrPipe.childWrite.reset();
            stdinPipe.childRead.reset();
            nulInput.reset();

            if (!spawned)
            {
                stdinPipe.parentWrite.reset();
                return std::unexpected(GitExecutionError{
                    .kind = GitErrorKind::SpawnFailed,
                    .message = "CreateProcessW failed for git.exe"
                });
            }

            ScopedHandle procHandle(pi.hProcess);
            ScopedHandle threadHandle(pi.hThread);
            // Nested jobs may be refused (old Windows, a parent job without nesting): then only git is killed
            if (job.h != nullptr && !AssignProcessToJobObject(job.h, procHandle.h)) job.reset();
            ResumeThread(threadHandle.h);

            GitProcessResult result;
            std::atomic cancelledFlag{false};
            std::stop_callback stopCb(stopToken, [&]() noexcept
            {
                cancelledFlag.store(true, std::memory_order_release);
                terminateGitTree(job.h, procHandle.h, 130);
                if (stdinPipe.parentWrite.h) CancelIoEx(stdinPipe.parentWrite.h, nullptr);
                CancelIoEx(stdoutPipe.parentRead.h, nullptr);
                CancelIoEx(stderrPipe.parentRead.h, nullptr);
            });

            AsyncPipeWriter inCh;
            AsyncPipeChannel outCh;
            AsyncPipeChannel errCh;
            if (!inCh.init(&stdinPipe.parentWrite, command.stdinBytes) ||
                !outCh.init(stdoutPipe.parentRead.h, command.captureStdout ? &result.stdoutBytes : nullptr,
                            command.onStdoutChunk) ||
                !errCh.init(stderrPipe.parentRead.h, &result.stderrBytes, command.onStderrChunk))
            {
                inCh.closePipe();
                terminateGitTree(job.h, procHandle.h, 1);
                return std::unexpected(GitExecutionError{
                    .kind = GitErrorKind::PipeIoError,
                    .message = "Overlapped events initialization failed"
                });
            }

            drainWin32AsyncPipes(job.h, procHandle.h, inCh, outCh, errCh,
                                 startClock + command.timeout, cancelledFlag, result);

            WaitForSingleObject(procHandle.h, 5000);
            DWORD exitCode = 0;
            GetExitCodeProcess(procHandle.h, &exitCode);
            result.exitCode = static_cast<int>(exitCode);
            result.cancelled = cancelledFlag.load(std::memory_order_acquire);
            result.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - startClock);
            return result;
        }
#else
        /// Per-command variables go through the same map as the defaults: a duplicate replaces the inherited
        /// value (getenv reads the first occurrence, so an appended override would be ignored).
        [[nodiscard]] std::vector<std::string> buildLinuxEnvironment(
            const bool noOptionalLocks, const std::vector<std::pair<std::string, std::string>>& extra)
        {
            auto overrides = gitEnvOverrides(noOptionalLocks);
            overrides.insert(overrides.end(), extra.begin(), extra.end());
            return process::buildPosixEnvironment(
                overrides, {"GIT_TERMINAL_PROMPT", "GCM_INTERACTIVE", "GIT_OPTIONAL_LOCKS", "GIT_EDITOR", "LC_ALL"});
        }

        void setPosixCloExec(const int fd) noexcept
        {
            const int flags = ::fcntl(fd, F_GETFD);
            if (flags >= 0) ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
        }

        void setPosixNonBlock(const int fd) noexcept
        {
            const int flags = ::fcntl(fd, F_GETFL);
            if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        }

        void terminatePosixProcessGroup(const pid_t childPid, int& statusOut, bool& reapedOut) noexcept
        {
            ::kill(-childPid, SIGTERM);
            const auto graceDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{200};
            while (std::chrono::steady_clock::now() < graceDeadline)
            {
                if (!reapedOut && ::waitpid(childPid, &statusOut, WNOHANG) == childPid)
                {
                    reapedOut = true;
                }
                // Stop waiting early only once both git and any helper (e.g. git-remote-https) have exited.
                if (reapedOut && ::kill(-childPid, 0) != 0 && errno == ESRCH)
                {
                    return;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{15});
            }
            ::kill(-childPid, SIGKILL);
            if (!reapedOut)
            {
                while (::waitpid(childPid, &statusOut, 0) < 0 && errno == EINTR)
                {
                }
                reapedOut = true;
            }
            const auto killDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds{500};
            while (::kill(-childPid, 0) == 0 && std::chrono::steady_clock::now() < killDeadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{10});
            }
        }

        [[nodiscard]] std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
        executePosix(const std::filesystem::path& gitExecutablePath,
                     const std::vector<std::string>& fullArgs,
                     const gf::git::bo::GitCommand& command,
                     const bool noOptionalLocks,
                     const std::stop_token stopToken,
                     const std::chrono::steady_clock::time_point startClock)
        {
            using gf::git::bo::GitErrorKind;
            using gf::git::bo::GitExecutionError;
            using gf::git::bo::GitProcessResult;

            if (stopToken.stop_requested())
            {
                GitProcessResult cancelledResult;
                cancelledResult.exitCode = 130;
                cancelledResult.cancelled = true;
                cancelledResult.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - startClock);
                return cancelledResult;
            }

            const bool hasStdin = !command.stdinBytes.empty();
            if (hasStdin)
            {
                // Ignore SIGPIPE in the parent so writing to a child that exits early returns EPIPE
                // instead of terminating the process; child git processes reset SIGPIPE to SIG_DFL below.
                static std::once_flag sigpipeOnce;
                std::call_once(sigpipeOnce, []() noexcept { ::signal(SIGPIPE, SIG_IGN); });
            }

            int inPipe[2]{-1, -1};
            int outPipe[2]{-1, -1};
            int errPipe[2]{-1, -1};
            if ((hasStdin && ::pipe(inPipe) != 0) || ::pipe(outPipe) != 0 || ::pipe(errPipe) != 0)
            {
                if (inPipe[0] >= 0) ::close(inPipe[0]);
                if (inPipe[1] >= 0) ::close(inPipe[1]);
                if (outPipe[0] >= 0) ::close(outPipe[0]);
                if (outPipe[1] >= 0) ::close(outPipe[1]);
                if (errPipe[0] >= 0) ::close(errPipe[0]);
                if (errPipe[1] >= 0) ::close(errPipe[1]);
                return std::unexpected(GitExecutionError{
                    .kind = GitErrorKind::PipeIoError,
                    .message = "pipe() failed"
                });
            }

            if (hasStdin)
            {
                setPosixCloExec(inPipe[0]);
                setPosixCloExec(inPipe[1]);
                setPosixNonBlock(inPipe[1]);
            }
            setPosixCloExec(outPipe[0]);
            setPosixCloExec(outPipe[1]);
            setPosixCloExec(errPipe[0]);
            setPosixCloExec(errPipe[1]);
            setPosixNonBlock(outPipe[0]);
            setPosixNonBlock(errPipe[0]);

            posix_spawn_file_actions_t actions;
            ::posix_spawn_file_actions_init(&actions);
            if (hasStdin)
            {
                ::posix_spawn_file_actions_adddup2(&actions, inPipe[0], STDIN_FILENO);
                ::posix_spawn_file_actions_addclose(&actions, inPipe[0]);
                ::posix_spawn_file_actions_addclose(&actions, inPipe[1]);
            }
            else
            {
                ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
            }
            ::posix_spawn_file_actions_adddup2(&actions, outPipe[1], STDOUT_FILENO);
            ::posix_spawn_file_actions_adddup2(&actions, errPipe[1], STDERR_FILENO);
            ::posix_spawn_file_actions_addclose(&actions, outPipe[0]);
            ::posix_spawn_file_actions_addclose(&actions, outPipe[1]);
            ::posix_spawn_file_actions_addclose(&actions, errPipe[0]);
            ::posix_spawn_file_actions_addclose(&actions, errPipe[1]);

            // Place git in its own process group so cancel/timeout terminates git AND helpers (e.g. git-remote-https).
            posix_spawnattr_t attr;
            ::posix_spawnattr_init(&attr);
            sigset_t defaultSignals;
            // Macros on macOS: a leading "::" does not compile there
            sigemptyset(&defaultSignals);
            sigaddset(&defaultSignals, SIGPIPE);
            ::posix_spawnattr_setsigdefault(&attr, &defaultSignals);
            ::posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGDEF);
            ::posix_spawnattr_setpgroup(&attr, 0);

            std::vector<std::string> argvStorage;
            argvStorage.reserve(fullArgs.size() + 3);
            argvStorage.push_back(gitExecutablePath.string());
            if (!command.workingDirectory.empty())
            {
                argvStorage.emplace_back("-C");
                argvStorage.push_back(command.workingDirectory.string());
            }
            argvStorage.insert(argvStorage.end(), fullArgs.begin(), fullArgs.end());

            std::vector<char*> argvPtrs;
            argvPtrs.reserve(argvStorage.size() + 1);
            for (auto& s : argvStorage) argvPtrs.push_back(s.data());
            argvPtrs.push_back(nullptr);

            std::vector<std::string> envStorage = buildLinuxEnvironment(noOptionalLocks, command.extraEnvironment);
            std::vector<char*> envPtrs;
            envPtrs.reserve(envStorage.size() + 1);
            for (auto& s : envStorage) envPtrs.push_back(s.data());
            envPtrs.push_back(nullptr);

            pid_t pid = 0;
            const int spawnRc = ::posix_spawn(&pid, gitExecutablePath.c_str(), &actions, &attr,
                                              argvPtrs.data(), envPtrs.data());
            ::posix_spawn_file_actions_destroy(&actions);
            ::posix_spawnattr_destroy(&attr);
            if (!command.extraEnvironment.empty())
            {
                for (auto& entry : envStorage) process::secureWipe(entry);
            }
            if (inPipe[0] >= 0) ::close(inPipe[0]);
            ::close(outPipe[1]);
            ::close(errPipe[1]);

            if (spawnRc != 0)
            {
                if (inPipe[1] >= 0) ::close(inPipe[1]);
                ::close(outPipe[0]);
                ::close(errPipe[0]);
                return std::unexpected(GitExecutionError{
                    .kind = GitErrorKind::SpawnFailed,
                    .message = "posix_spawn failed"
                });
            }

            GitProcessResult result;
            std::atomic<bool> cancelledFlag{false};
            std::stop_callback stopCb(stopToken, [&]() noexcept
            {
                cancelledFlag.store(true, std::memory_order_release);
                ::kill(-pid, SIGTERM);
            });

            const auto deadline = startClock + command.timeout;
            auto postExitDeadline = deadline;
            bool procExited = false;
            bool timedOut = false;
            bool inOpen = hasStdin;
            std::size_t inOffset = 0;
            bool outOpen = true;
            bool errOpen = true;
            int status = 0;
            char buf[16384];

            auto closeStdin = [&]() noexcept
            {
                if (inPipe[1] >= 0)
                {
                    ::close(inPipe[1]);
                    inPipe[1] = -1;
                }
                inOpen = false;
            };

            auto feedStdin = [&]() noexcept
            {
                while (inOpen && inOffset < command.stdinBytes.size())
                {
                    const ssize_t n = ::write(inPipe[1], command.stdinBytes.data() + inOffset,
                                              command.stdinBytes.size() - inOffset);
                    if (n > 0)
                    {
                        inOffset += static_cast<std::size_t>(n);
                    }
                    else if (n < 0 && errno == EINTR)
                    {
                        continue;
                    }
                    else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                    {
                        return;
                    }
                    else
                    {
                        closeStdin();
                        return;
                    }
                }
                if (inOpen && inOffset >= command.stdinBytes.size())
                {
                    closeStdin();
                }
            };

            auto drainFd = [&](const int fd, std::string* target, const std::function<void(std::string_view)>& onChunk,
                               bool& openFlag)
            {
                while (openFlag)
                {
                    const ssize_t n = ::read(fd, buf, sizeof(buf));
                    if (n > 0)
                    {
                        if (target) target->append(buf, static_cast<std::size_t>(n));
                        if (onChunk) onChunk(std::string_view(buf, static_cast<std::size_t>(n)));
                    }
                    else if (n == 0)
                    {
                        openFlag = false;
                    }
                    else if (errno == EAGAIN || errno == EWOULDBLOCK)
                    {
                        break;
                    }
                    else if (errno == EINTR)
                    {
                        continue;
                    }
                    else
                    {
                        openFlag = false;
                    }
                }
            };

            if (inOpen) feedStdin();

            while (inOpen || outOpen || errOpen)
            {
                if (cancelledFlag.load(std::memory_order_acquire) || stopToken.stop_requested())
                {
                    cancelledFlag.store(true, std::memory_order_release);
                    break;
                }
                const auto now = std::chrono::steady_clock::now();
                const auto effectiveDeadline = procExited ? postExitDeadline : deadline;
                if (now >= effectiveDeadline)
                {
                    if (!procExited) timedOut = true;
                    break;
                }

                if (!procExited && ::waitpid(pid, &status, WNOHANG) == pid)
                {
                    procExited = true;
                    closeStdin();
                    postExitDeadline = std::min(deadline, now + std::chrono::milliseconds{500});
                }

                struct pollfd fds[3]{};
                nfds_t nfds = 0;
                int inIdx = -1;
                int outIdx = -1;
                int errIdx = -1;
                if (inOpen)
                {
                    inIdx = static_cast<int>(nfds);
                    fds[nfds++] = {inPipe[1], POLLOUT, 0};
                }
                if (outOpen)
                {
                    outIdx = static_cast<int>(nfds);
                    fds[nfds++] = {outPipe[0], POLLIN, 0};
                }
                if (errOpen)
                {
                    errIdx = static_cast<int>(nfds);
                    fds[nfds++] = {errPipe[0], POLLIN, 0};
                }

                const int waitMs = static_cast<int>(std::clamp<std::int64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(effectiveDeadline - now).count(), 1, 50));
                const int rc = ::poll(fds, nfds, waitMs);
                if (rc < 0)
                {
                    if (errno == EINTR) continue;
                    break;
                }
                if (rc == 0) continue;

                if (inIdx >= 0 && (fds[inIdx].revents & (POLLOUT | POLLHUP | POLLERR)))
                {
                    if (fds[inIdx].revents & (POLLHUP | POLLERR))
                    {
                        closeStdin();
                    }
                    else
                    {
                        feedStdin();
                    }
                }
                if (outIdx >= 0 && (fds[outIdx].revents & (POLLIN | POLLHUP | POLLERR)))
                {
                    drainFd(outPipe[0], command.captureStdout ? &result.stdoutBytes : nullptr, command.onStdoutChunk,
                            outOpen);
                }
                if (errIdx >= 0 && (fds[errIdx].revents & (POLLIN | POLLHUP | POLLERR)))
                {
                    drainFd(errPipe[0], &result.stderrBytes, command.onStderrChunk, errOpen);
                }
            }

            closeStdin();
            ::close(outPipe[0]);
            ::close(errPipe[0]);

            const bool cancelled = cancelledFlag.load(std::memory_order_acquire) || stopToken.stop_requested();
            if (cancelled || timedOut)
            {
                terminatePosixProcessGroup(pid, status, procExited);
                result.cancelled = cancelled;
                result.timedOut = timedOut && !cancelled;
                result.exitCode = cancelled ? 130 : -1;
                result.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - startClock);
                return result;
            }

            // Both pipes hit EOF, so git is normally already exiting: back off from 100 us instead of a fixed
            // 10 ms sleep, which would add up to 10 ms of latency to every git command.
            auto reapBackoff = std::chrono::microseconds{100};
            while (!procExited)
            {
                const pid_t w = ::waitpid(pid, &status, WNOHANG);
                if (w == pid)
                {
                    procExited = true;
                    break;
                }
                if (w < 0 && errno != EINTR) break;

                if (cancelledFlag.load(std::memory_order_acquire) || stopToken.stop_requested())
                {
                    terminatePosixProcessGroup(pid, status, procExited);
                    result.cancelled = true;
                    result.exitCode = 130;
                    result.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - startClock);
                    return result;
                }
                if (std::chrono::steady_clock::now() >= deadline)
                {
                    terminatePosixProcessGroup(pid, status, procExited);
                    result.timedOut = true;
                    result.exitCode = -1;
                    result.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - startClock);
                    return result;
                }
                std::this_thread::sleep_for(reapBackoff);
                reapBackoff = std::min(reapBackoff * 2, std::chrono::microseconds{10'000});
            }

            result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
            result.cancelled = false;
            result.elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - startClock);
            return result;
        }
#endif
    } // namespace

    NativeGitCommandExecutor::NativeGitCommandExecutor(std::filesystem::path gitExecutablePath)
        : gitExecutablePath_(std::move(gitExecutablePath))
#ifdef _WIN32
        , envBlockStandard_(buildGitEnvironmentBlock(false))
        , envBlockNoLocks_(buildGitEnvironmentBlock(true))
#endif
    {
    }

    std::wstring NativeGitCommandExecutor::buildWindowsCommandLine(
        const std::filesystem::path& executable,
        const std::vector<std::string>& utf8Args)
    {
#ifdef _WIN32
        return process::buildWindowsCommandLine(executable, utf8Args);
#else
        (void)executable;
        (void)utf8Args;
        return {};
#endif
    }

    std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
    NativeGitCommandExecutor::execute(const gf::git::bo::GitCommand& command,
                                      std::stop_token stopToken)
    {
        using gf::git::bo::GitErrorKind;
        using gf::git::bo::GitExecutionError;
        using gf::git::bo::GitLockPolicy;

        const auto startClock = std::chrono::steady_clock::now();

        std::error_code fsEc;
        if (gitExecutablePath_.empty() || !std::filesystem::exists(gitExecutablePath_, fsEc))
        {
            return std::unexpected(GitExecutionError{
                .kind = GitErrorKind::ExecutableNotFound,
                .message = "Git executable not found: " + core::pathToUtf8(gitExecutablePath_)
            });
        }
        if (!command.workingDirectory.empty() && !std::filesystem::exists(command.workingDirectory, fsEc))
        {
            return std::unexpected(GitExecutionError{
                .kind = GitErrorKind::WorkingDirectoryInvalid,
                .message = "Working directory inesistente: " + core::pathToUtf8(command.workingDirectory)
            });
        }

        std::vector<std::string> fullArgs;
        const bool noOptLocks = command.lockPolicy == GitLockPolicy::NoOptionalLocks;
        fullArgs.reserve(command.args.size() + 3);
        // Non-ASCII names printed as UTF-8, not as octal escapes ("caff\303\250.txt"); names with quotes,
        // backslashes or control characters are still quoted and decoded by unquoteGitPath
        fullArgs.emplace_back("-c");
        fullArgs.emplace_back("core.quotepath=false");
        if (noOptLocks) fullArgs.emplace_back("--no-optional-locks");
        fullArgs.insert(fullArgs.end(), command.args.begin(), command.args.end());

#ifdef _WIN32
        return executeWindows(gitExecutablePath_, fullArgs, command,
                              noOptLocks ? envBlockNoLocks_ : envBlockStandard_, stopToken, startClock);
#else
        return executePosix(gitExecutablePath_, fullArgs, command, noOptLocks, stopToken, startClock);
#endif
    }
} // namespace gf::infra::git
