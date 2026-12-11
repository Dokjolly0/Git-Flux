#include "infrastructure/process/native_external_process_runner.hpp"
#include "infrastructure/process/native_process_utils.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <system_error>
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
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace gf::infra::process
{
    namespace
    {
        using gf::plugins::ports::ExternalProcessError;
        using gf::plugins::ports::ExternalProcessErrorKind;
        using gf::plugins::ports::ExternalProcessOutputCallback;
        using gf::plugins::ports::ExternalProcessRequest;
        using gf::plugins::ports::ExternalProcessResult;

        [[nodiscard]] bool isSafeExecutableBaseName(const std::string_view name) noexcept
        {
            if (name.empty() || name == "." || name == "..")
            {
                return false;
            }
            return name.find('/') == std::string_view::npos
                && name.find('\\') == std::string_view::npos
                && name.find('\0') == std::string_view::npos;
        }

        [[nodiscard]] bool isValidEnvKey(const std::string_view key) noexcept
        {
            return !key.empty()
                && key.find('=') == std::string_view::npos
                && key.find('\0') == std::string_view::npos;
        }

        struct LineStreamEmitter
        {
            bool isStdErr = false;
            const ExternalProcessOutputCallback* callback = nullptr;
            std::string pending;
            static constexpr std::size_t kMaxPendingLineBytes = 4096;

            void feed(const std::string_view chunk)
            {
                if (!callback || !(*callback) || chunk.empty()) return;
                std::size_t pos = 0;
                while (pos < chunk.size())
                {
                    const std::size_t nl = chunk.find('\n', pos);
                    if (nl == std::string_view::npos)
                    {
                        const std::size_t remaining = chunk.size() - pos;
                        if (pending.size() < kMaxPendingLineBytes)
                        {
                            const std::size_t take = std::min(remaining, kMaxPendingLineBytes - pending.size());
                            pending.append(chunk.data() + pos, take);
                        }
                        break;
                    }
                    const std::size_t segLen = nl - pos;
                    if (pending.empty())
                    {
                        std::string_view line(chunk.data() + pos, segLen);
                        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                        (*callback)(isStdErr, line);
                    }
                    else
                    {
                        if (pending.size() < kMaxPendingLineBytes)
                        {
                            const std::size_t take = std::min(segLen, kMaxPendingLineBytes - pending.size());
                            pending.append(chunk.data() + pos, take);
                        }
                        if (!pending.empty() && pending.back() == '\r') pending.pop_back();
                        (*callback)(isStdErr, pending);
                        pending.clear();
                    }
                    pos = nl + 1;
                }
            }

            void flush()
            {
                if (!callback || !(*callback) || pending.empty()) return;
                if (pending.back() == '\r') pending.pop_back();
                (*callback)(isStdErr, pending);
                pending.clear();
            }
        };

#ifdef _WIN32
        struct ScopedHandle
        {
            HANDLE h = nullptr;
            ScopedHandle() = default;
            explicit ScopedHandle(HANDLE handle) noexcept : h(handle) {}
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

            void reset(HANDLE newHandle = nullptr) noexcept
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
                L"\\\\.\\pipe\\LOCAL\\gf_plugin_io_{}_{}", GetCurrentProcessId(), id);

            HANDLE readEnd = CreateNamedPipeW(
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

            HANDLE writeEnd = CreateFileW(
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

        struct AsyncPipeChannel
        {
            HANDLE pipe = nullptr;
            ScopedHandle event;
            OVERLAPPED ov{};
            char buffer[16384]{};
            std::string* destination = nullptr;
            std::size_t* totalBytes = nullptr;
            std::size_t maxBytes = 0;
            bool* limitExceeded = nullptr;
            LineStreamEmitter emitter;
            bool pending = false;
            bool eof = false;

            bool init(HANDLE pipeHandle,
                      std::string* dest,
                      std::size_t* totalCounter,
                      const std::size_t cap,
                      bool* exceededFlag,
                      const bool isStdErr,
                      const ExternalProcessOutputCallback* callback)
            {
                pipe = pipeHandle;
                destination = dest;
                totalBytes = totalCounter;
                maxBytes = cap;
                limitExceeded = exceededFlag;
                emitter.isStdErr = isStdErr;
                emitter.callback = callback;
                HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                if (!ev) return false;
                event.reset(ev);
                ov = OVERLAPPED{};
                ov.hEvent = event.h;
                return true;
            }

            void appendChunk(const DWORD count)
            {
                if (count == 0) return;
                if (maxBytes > 0 && (*totalBytes + static_cast<std::size_t>(count)) > maxBytes)
                {
                    *limitExceeded = true;
                    eof = true;
                    return;
                }
                *totalBytes += static_cast<std::size_t>(count);
                if (destination) destination->append(buffer, count);
                emitter.feed(std::string_view(buffer, count));
            }

            void pumpReads(const std::chrono::steady_clock::time_point deadline,
                           const std::atomic<bool>& cancelled)
            {
                while (!eof && !pending)
                {
                    if (*limitExceeded || cancelled.load(std::memory_order_acquire)
                        || std::chrono::steady_clock::now() >= deadline)
                    {
                        break;
                    }
                    ResetEvent(event.h);
                    DWORD bytesRead = 0;
                    if (ReadFile(pipe, buffer, sizeof(buffer), &bytesRead, &ov))
                    {
                        if (bytesRead == 0)
                        {
                            eof = true;
                        }
                        else
                        {
                            appendChunk(bytesRead);
                        }
                    }
                    else
                    {
                        if (GetLastError() == ERROR_IO_PENDING)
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
                if (!pending) return;
                DWORD bytesTransferred = 0;
                const BOOL ok = GetOverlappedResult(pipe, &ov, &bytesTransferred, FALSE);
                pending = false;
                if (!ok || bytesTransferred == 0)
                {
                    eof = true;
                    return;
                }
                appendChunk(bytesTransferred);
                pumpReads(deadline, cancelled);
            }

            void cancelPendingRead()
            {
                if (!pending) return;
                CancelIoEx(pipe, &ov);
                DWORD bytesTransferred = 0;
                if (GetOverlappedResult(pipe, &ov, &bytesTransferred, TRUE) && bytesTransferred > 0)
                {
                    appendChunk(bytesTransferred);
                }
                pending = false;
                eof = true;
            }
        };

        void terminateTree(HANDLE jobHandle, HANDLE procHandle, const UINT exitCode) noexcept
        {
            if (jobHandle == nullptr || !TerminateJobObject(jobHandle, exitCode))
            {
                if (procHandle != nullptr)
                {
                    TerminateProcess(procHandle, exitCode);
                }
            }
        }

        [[nodiscard]] std::wstring utf8ToWide(const std::string_view text)
        {
            if (text.empty()) return {};
            const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
            if (needed <= 0) return {};
            std::wstring wide(static_cast<std::size_t>(needed), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), needed);
            return wide;
        }

        [[nodiscard]] std::vector<wchar_t>
        buildWindowsEnvironmentBlock(const std::vector<std::pair<std::string, std::string>>& extraEnv)
        {
            std::vector<std::pair<std::wstring, std::wstring>> entries;
            if (LPWCH raw = GetEnvironmentStringsW())
            {
                const wchar_t* cur = raw;
                while (*cur != L'\0')
                {
                    const std::wstring_view item(cur);
                    cur += item.size() + 1;
                    // Skip Windows per-drive hidden vars like "=C:=C:\..." when matching keys cleanly
                    const std::size_t eq = item.find(L'=', item.starts_with(L'=') ? 1 : 0);
                    if (eq != std::wstring_view::npos)
                    {
                        entries.emplace_back(std::wstring(item.substr(0, eq)), std::wstring(item.substr(eq + 1)));
                    }
                }
                FreeEnvironmentStringsW(raw);
            }

            for (const auto& [k, v] : extraEnv)
            {
                if (!isValidEnvKey(k) || v.find('\0') != std::string::npos) continue;
                std::wstring wk = utf8ToWide(k);
                std::wstring wv = utf8ToWide(v);
                bool replaced = false;
                for (auto& [ek, ev] : entries)
                {
                    if (_wcsicmp(ek.c_str(), wk.c_str()) == 0)
                    {
                        ev = wv;
                        replaced = true;
                        break;
                    }
                }
                if (!replaced)
                {
                    entries.emplace_back(std::move(wk), std::move(wv));
                }
            }

            std::vector<wchar_t> block;
            for (const auto& [ek, ev] : entries)
            {
                block.insert(block.end(), ek.begin(), ek.end());
                block.push_back(L'=');
                block.insert(block.end(), ev.begin(), ev.end());
                block.push_back(L'\0');
            }
            if (block.empty()) block.push_back(L'\0');
            block.push_back(L'\0');
            return block;
        }
#endif
    } // namespace

    std::optional<std::filesystem::path>
    NativeExternalProcessRunner::findExecutableInPath(const std::string_view executableBaseName) const
    {
        if (!isSafeExecutableBaseName(executableBaseName))
        {
            return std::nullopt;
        }

#ifdef _WIN32
        std::wstring pathValue;
        if (const DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0); needed > 0)
        {
            pathValue.resize(needed);
            const DWORD written = GetEnvironmentVariableW(L"PATH", pathValue.data(), needed);
            pathValue.resize(written < needed ? written : 0);
        }
        std::string fileNameUtf8(executableBaseName);
        if (!core::toLowerAscii(fileNameUtf8).ends_with(".exe"))
        {
            fileNameUtf8.append(".exe");
        }
        return findExecutableInPathValue(pathValue, core::utf8ToPath(fileNameUtf8));
#else
        const char* pathEnv = std::getenv("PATH");
        if (!pathEnv)
        {
            return std::nullopt;
        }
        return findExecutableInPathValue(pathEnv, std::filesystem::path(executableBaseName));
#endif
    }

    std::expected<ExternalProcessResult, ExternalProcessError>
    NativeExternalProcessRunner::run(const ExternalProcessRequest& request, const std::stop_token stopToken)
    {
        if (stopToken.stop_requested())
        {
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::Cancelled,
                .message = "Process execution cancelled before launch."
            });
        }

        std::error_code ec;
        if (request.executable.empty() || !std::filesystem::is_regular_file(request.executable, ec) || ec)
        {
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::NotFound,
                .message = "Executable not found: " + core::pathToUtf8(request.executable)
            });
        }

        const auto startTime = std::chrono::steady_clock::now();
        const auto timeout = request.timeout.count() > 0 ? request.timeout : std::chrono::milliseconds(60000);
        const auto deadline = startTime + timeout;

#ifdef _WIN32
        OverlappedPipePair stdoutPipe;
        OverlappedPipePair stderrPipe;
        if (!createOverlappedChildOutputPipe(stdoutPipe) || !createOverlappedChildOutputPipe(stderrPipe))
        {
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::SpawnFailed,
                .message = "Failed to create child output pipes."
            });
        }

        SECURITY_ATTRIBUTES saNull{};
        saNull.nLength = sizeof(saNull);
        saNull.bInheritHandle = TRUE;
        ScopedHandle nulIn(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       &saNull, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));

        ScopedHandle job(CreateJobObjectW(nullptr, nullptr));
        if (job.h)
        {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        }

        std::wstring cmdLine = buildWindowsCommandLine(request.executable, request.arguments);
        const std::wstring exeWide = request.executable.wstring();
        const std::wstring workDirWide = request.workingDirectory.empty() ? std::wstring{}
                                                                          : request.workingDirectory.wstring();

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = (nulIn.h && nulIn.h != INVALID_HANDLE_VALUE) ? nulIn.h : nullptr;
        si.hStdOutput = stdoutPipe.childWrite.h;
        si.hStdError = stderrPipe.childWrite.h;

        PROCESS_INFORMATION pi{};
        std::vector<wchar_t> envBlock;
        DWORD creationFlags = CREATE_NO_WINDOW | CREATE_SUSPENDED;
        LPVOID envPtr = nullptr;
        if (!request.extraEnvironment.empty())
        {
            envBlock = buildWindowsEnvironmentBlock(request.extraEnvironment);
            creationFlags |= CREATE_UNICODE_ENVIRONMENT;
            envPtr = envBlock.data();
        }
        const BOOL created = CreateProcessW(
            exeWide.c_str(),
            cmdLine.data(),
            nullptr,
            nullptr,
            TRUE,
            creationFlags,
            envPtr,
            workDirWide.empty() ? nullptr : workDirWide.c_str(),
            &si,
            &pi);

        // Close child-side pipe ends in parent immediately.
        stdoutPipe.childWrite.reset();
        stderrPipe.childWrite.reset();
        nulIn.reset();

        if (!created)
        {
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::SpawnFailed,
                .message = "CreateProcessW failed with error code " + std::to_string(GetLastError())
            });
        }

        ScopedHandle procHandle(pi.hProcess);
        ScopedHandle threadHandle(pi.hThread);

        if (job.h)
        {
            AssignProcessToJobObject(job.h, procHandle.h);
        }
        ResumeThread(threadHandle.h);
        threadHandle.reset();

        ExternalProcessResult result;
        std::size_t totalBytes = 0;
        bool limitExceeded = false;
        std::atomic<bool> cancelled{false};

        ScopedHandle cancelEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        std::stop_callback stopCb(stopToken, [&]() noexcept
        {
            cancelled.store(true, std::memory_order_release);
            if (cancelEvent.h) SetEvent(cancelEvent.h);
        });
        if (stopToken.stop_requested())
        {
            cancelled.store(true, std::memory_order_release);
            if (cancelEvent.h) SetEvent(cancelEvent.h);
        }

        AsyncPipeChannel outChan;
        AsyncPipeChannel errChan;
        const auto* outputCb = request.onOutputLine ? &request.onOutputLine : nullptr;
        if (!outChan.init(stdoutPipe.parentRead.h, &result.stdOut, &totalBytes, request.maxOutputBytes, &limitExceeded,
                          false, outputCb)
            || !errChan.init(stderrPipe.parentRead.h, &result.stdErr, &totalBytes, request.maxOutputBytes,
                             &limitExceeded, true, outputCb))
        {
            terminateTree(job.h, procHandle.h, 1);
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::InternalError,
                .message = "Failed to initialize async pipe readers."
            });
        }

        outChan.pumpReads(deadline, cancelled);
        errChan.pumpReads(deadline, cancelled);

        bool timedOut = false;
        while ((!outChan.eof || !errChan.eof) && !limitExceeded && !cancelled.load(std::memory_order_acquire))
        {
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline)
            {
                timedOut = true;
                break;
            }
            const auto remainMs = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            const DWORD waitMs = static_cast<DWORD>(std::clamp<std::int64_t>(remainMs, 1, 250));

            HANDLE handles[3]{};
            DWORD count = 0;
            const DWORD outIdx = outChan.pending ? count++ : static_cast<DWORD>(-1);
            if (outIdx != static_cast<DWORD>(-1)) handles[outIdx] = outChan.event.h;
            const DWORD errIdx = errChan.pending ? count++ : static_cast<DWORD>(-1);
            if (errIdx != static_cast<DWORD>(-1)) handles[errIdx] = errChan.event.h;
            const DWORD cancelIdx = cancelEvent.h ? count++ : static_cast<DWORD>(-1);
            if (cancelIdx != static_cast<DWORD>(-1)) handles[cancelIdx] = cancelEvent.h;

            if (count == 0) break;

            const DWORD waitRes = WaitForMultipleObjects(count, handles, FALSE, waitMs);
            if (waitRes == WAIT_OBJECT_0 + outIdx)
            {
                outChan.completePending(deadline, cancelled);
            }
            else if (waitRes == WAIT_OBJECT_0 + errIdx)
            {
                errChan.completePending(deadline, cancelled);
            }
            else if (waitRes == WAIT_OBJECT_0 + cancelIdx)
            {
                break;
            }
            else if (waitRes == WAIT_TIMEOUT)
            {
                continue;
            }
            else
            {
                break;
            }
        }

        outChan.emitter.flush();
        errChan.emitter.flush();

        if (cancelled.load(std::memory_order_acquire) || timedOut || limitExceeded)
        {
            terminateTree(job.h, procHandle.h, 1);
            outChan.cancelPendingRead();
            errChan.cancelPendingRead();
            WaitForSingleObject(procHandle.h, 2000);

            if (cancelled.load(std::memory_order_acquire))
            {
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::Cancelled,
                    .message = "External process was cancelled."
                });
            }
            if (limitExceeded)
            {
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::OutputLimitExceeded,
                    .message = "External process output exceeded safety limit."
                });
            }
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::TimedOut,
                .message = "External process timed out."
            });
        }

        // Wait for process exit cleanly (bounded by remaining deadline).
        while (true)
        {
            if (cancelled.load(std::memory_order_acquire))
            {
                terminateTree(job.h, procHandle.h, 1);
                WaitForSingleObject(procHandle.h, 2000);
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::Cancelled,
                    .message = "External process was cancelled."
                });
            }
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline)
            {
                terminateTree(job.h, procHandle.h, 1);
                WaitForSingleObject(procHandle.h, 2000);
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::TimedOut,
                    .message = "External process timed out waiting for exit."
                });
            }
            const DWORD waitMs = static_cast<DWORD>(std::clamp<std::int64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count(), 1, 100));
            if (WaitForSingleObject(procHandle.h, waitMs) == WAIT_OBJECT_0)
            {
                break;
            }
        }

        DWORD exitCode = 1;
        GetExitCodeProcess(procHandle.h, &exitCode);
        result.exitCode = static_cast<int>(exitCode);
        result.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - startTime)
                               .count();
        return result;
#else
        int stdoutPipe[2]{-1, -1};
        int stderrPipe[2]{-1, -1};
        if (::pipe(stdoutPipe) != 0 || ::pipe(stderrPipe) != 0)
        {
            if (stdoutPipe[0] >= 0) ::close(stdoutPipe[0]);
            if (stdoutPipe[1] >= 0) ::close(stdoutPipe[1]);
            if (stderrPipe[0] >= 0) ::close(stderrPipe[0]);
            if (stderrPipe[1] >= 0) ::close(stderrPipe[1]);
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::SpawnFailed,
                .message = "pipe() failed."
            });
        }

        auto setCloExec = [](const int fd) noexcept
        {
            const int flags = ::fcntl(fd, F_GETFD);
            if (flags >= 0) ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
        };
        auto setNonBlock = [](const int fd) noexcept
        {
            const int flags = ::fcntl(fd, F_GETFL);
            if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        };
        setCloExec(stdoutPipe[0]);
        setCloExec(stderrPipe[0]);
        setNonBlock(stdoutPipe[0]);
        setNonBlock(stderrPipe[0]);

        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
#if defined(__APPLE__) || (defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 29)))
        if (!request.workingDirectory.empty())
        {
            posix_spawn_file_actions_addchdir_np(&actions, request.workingDirectory.c_str());
        }
#endif
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_adddup2(&actions, stdoutPipe[1], STDOUT_FILENO);
        posix_spawn_file_actions_adddup2(&actions, stderrPipe[1], STDERR_FILENO);
        posix_spawn_file_actions_addclose(&actions, stdoutPipe[0]);
        posix_spawn_file_actions_addclose(&actions, stdoutPipe[1]);
        posix_spawn_file_actions_addclose(&actions, stderrPipe[0]);
        posix_spawn_file_actions_addclose(&actions, stderrPipe[1]);

        posix_spawnattr_t attr;
        posix_spawnattr_init(&attr);
        posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&attr, 0);

        std::vector<std::string> argvStorage;
        argvStorage.reserve(request.arguments.size() + 1);
        argvStorage.push_back(request.executable.string());
        for (const auto& a : request.arguments) argvStorage.push_back(a);

        std::vector<char*> argvPtrs;
        argvPtrs.reserve(argvStorage.size() + 1);
        for (auto& s : argvStorage) argvPtrs.push_back(s.data());
        argvPtrs.push_back(nullptr);

        std::vector<std::string> envStorage;
        std::vector<char*> envPtrs;
        char** spawnEnv = environ;
        if (!request.extraEnvironment.empty())
        {
            if (environ != nullptr)
            {
                for (char** p = environ; *p != nullptr; ++p)
                {
                    envStorage.emplace_back(*p);
                }
            }
            for (const auto& [k, v] : request.extraEnvironment)
            {
                if (!isValidEnvKey(k) || v.find('\0') != std::string::npos) continue;
                const std::string prefix = k + "=";
                std::string entry = prefix + v;
                bool replaced = false;
                for (auto& existing : envStorage)
                {
                    if (existing.starts_with(prefix))
                    {
                        existing = std::move(entry);
                        replaced = true;
                        break;
                    }
                }
                if (!replaced)
                {
                    envStorage.push_back(std::move(entry));
                }
            }
            envPtrs.reserve(envStorage.size() + 1);
            for (auto& s : envStorage) envPtrs.push_back(s.data());
            envPtrs.push_back(nullptr);
            spawnEnv = envPtrs.data();
        }

        pid_t pid = -1;
        const int spawnRc = ::posix_spawn(&pid, request.executable.c_str(), &actions, &attr, argvPtrs.data(), spawnEnv);
        posix_spawn_file_actions_destroy(&actions);
        posix_spawnattr_destroy(&attr);
        ::close(stdoutPipe[1]);
        ::close(stderrPipe[1]);

        if (spawnRc != 0)
        {
            ::close(stdoutPipe[0]);
            ::close(stderrPipe[0]);
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::SpawnFailed,
                .message = std::string("posix_spawn failed: ") + std::strerror(spawnRc)
            });
        }

        auto killTreeAndReap = [&](const pid_t childPid) noexcept
        {
            ::kill(-childPid, SIGTERM);
            const auto graceDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
            int status = 0;
            while (std::chrono::steady_clock::now() < graceDeadline)
            {
                if (::waitpid(childPid, &status, WNOHANG) == childPid) return;
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            ::kill(-childPid, SIGKILL);
            ::waitpid(childPid, &status, 0);
        };

        ExternalProcessResult result;
        std::size_t totalBytes = 0;
        bool outOpen = true;
        bool errOpen = true;
        bool limitExceeded = false;
        bool timedOut = false;
        bool cancelled = false;
        char buf[16384];
        const auto* outputCb = request.onOutputLine ? &request.onOutputLine : nullptr;
        LineStreamEmitter outEmitter{false, outputCb, {}};
        LineStreamEmitter errEmitter{true, outputCb, {}};

        while (outOpen || errOpen)
        {
            if (stopToken.stop_requested())
            {
                cancelled = true;
                break;
            }
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline)
            {
                timedOut = true;
                break;
            }
            struct pollfd fds[2]{};
            nfds_t nfds = 0;
            int outIdx = -1;
            int errIdx = -1;
            if (outOpen)
            {
                outIdx = static_cast<int>(nfds);
                fds[nfds++] = {stdoutPipe[0], POLLIN, 0};
            }
            if (errOpen)
            {
                errIdx = static_cast<int>(nfds);
                fds[nfds++] = {stderrPipe[0], POLLIN, 0};
            }

            const int waitMs = static_cast<int>(std::clamp<std::int64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count(), 1, 50));
            const int rc = ::poll(fds, nfds, waitMs);
            if (rc < 0)
            {
                if (errno == EINTR) continue;
                break;
            }
            if (rc == 0) continue;

            auto drainFd = [&](const int fd, std::string& dst, LineStreamEmitter& emitter, bool& openFlag)
            {
                while (openFlag)
                {
                    const ssize_t n = ::read(fd, buf, sizeof(buf));
                    if (n > 0)
                    {
                        if (request.maxOutputBytes > 0
                            && (totalBytes + static_cast<std::size_t>(n)) > request.maxOutputBytes)
                        {
                            limitExceeded = true;
                            openFlag = false;
                            return;
                        }
                        totalBytes += static_cast<std::size_t>(n);
                        dst.append(buf, static_cast<std::size_t>(n));
                        emitter.feed(std::string_view(buf, static_cast<std::size_t>(n)));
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

            if (outIdx >= 0 && (fds[outIdx].revents & (POLLIN | POLLHUP | POLLERR)))
            {
                drainFd(stdoutPipe[0], result.stdOut, outEmitter, outOpen);
            }
            if (errIdx >= 0 && (fds[errIdx].revents & (POLLIN | POLLHUP | POLLERR)))
            {
                drainFd(stderrPipe[0], result.stdErr, errEmitter, errOpen);
            }
            if (limitExceeded) break;
        }

        outEmitter.flush();
        errEmitter.flush();

        ::close(stdoutPipe[0]);
        ::close(stderrPipe[0]);

        if (cancelled || timedOut || limitExceeded)
        {
            killTreeAndReap(pid);
            if (cancelled)
            {
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::Cancelled,
                    .message = "External process was cancelled."
                });
            }
            if (limitExceeded)
            {
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::OutputLimitExceeded,
                    .message = "External process output exceeded safety limit."
                });
            }
            return std::unexpected(ExternalProcessError{
                .kind = ExternalProcessErrorKind::TimedOut,
                .message = "External process timed out."
            });
        }

        int status = 0;
        while (true)
        {
            const pid_t w = ::waitpid(pid, &status, WNOHANG);
            if (w == pid) break;
            if (w < 0 && errno != EINTR) break;
            if (stopToken.stop_requested())
            {
                killTreeAndReap(pid);
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::Cancelled,
                    .message = "External process was cancelled."
                });
            }
            if (std::chrono::steady_clock::now() >= deadline)
            {
                killTreeAndReap(pid);
                return std::unexpected(ExternalProcessError{
                    .kind = ExternalProcessErrorKind::TimedOut,
                    .message = "External process timed out waiting for exit."
                });
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        result.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - startTime)
                               .count();
        return result;
#endif
    }
} // namespace gf::infra::process
