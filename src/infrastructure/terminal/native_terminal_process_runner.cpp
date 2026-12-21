#include "infrastructure/terminal/native_terminal_process_runner.hpp"
#include "infrastructure/process/native_process_utils.hpp"

#include "core/modules/terminal/bl/command_line_tokenizer.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#include <cstddef>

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
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace gf::infra::terminal
{
    namespace
    {
        namespace tbo = gf::terminal::bo;

        [[nodiscard]] bool hasExplicitColorFlag(const std::vector<std::string>& args)
        {
            for (std::size_t i = 1; i < args.size(); ++i)
            {
                const std::string_view a = args[i];
                if (a == "--no-color" || a.starts_with("--color") || a == "color.ui=never" || a == "color.ui=false")
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool isDirectGitInvocation(const std::string_view commandLine,
                                                 std::vector<std::string>& outGitArgs)
        {
            std::vector<std::string> rawArgs;
            if (!gf::terminal::bl::CommandLineTokenizer::trySplitSimpleArgs(commandLine, rawArgs))
            {
                return false;
            }
            if (rawArgs.empty()) return false;
            const std::string cmd0 = gf::core::toLowerAscii(rawArgs[0]);
            if (cmd0 != "git" && cmd0 != "git.exe")
            {
                return false;
            }
            outGitArgs.assign(rawArgs.begin() + 1, rawArgs.end());
            return true;
        }

        [[nodiscard]] const tbo::TerminalShellInfo* pickShell(
            const std::vector<tbo::TerminalShellInfo>& shells,
            const tbo::TerminalShellKind requested)
        {
            if (shells.empty()) return nullptr;
            if (requested != tbo::TerminalShellKind::Auto)
            {
                for (const auto& s : shells)
                {
                    if (s.kind == requested) return &s;
                }
            }
            return &shells.front();
        }

        [[nodiscard]] std::filesystem::path makeCwdTempFilePath()
        {
            static std::atomic<std::uint64_t> s_counter{0};
            std::error_code ec;
            auto dir = std::filesystem::temp_directory_path(ec);
            if (ec || dir.empty())
            {
                return {};
            }
#ifdef _WIN32
            const auto pid = static_cast<std::uint64_t>(GetCurrentProcessId());
#else
            const auto pid = static_cast<std::uint64_t>(::getpid());
#endif
            const auto seq = s_counter.fetch_add(1, std::memory_order_relaxed);
            return dir / ("gitflux_cwd_" + std::to_string(pid) + "_" + std::to_string(seq) + ".tmp");
        }

        [[nodiscard]] std::optional<std::filesystem::path> readAndCleanupCwdFile(
            const std::filesystem::path& cwdFile,
            const bool readValue)
        {
            if (cwdFile.empty()) return std::nullopt;

            std::optional<std::filesystem::path> result;
            if (readValue)
            {
                std::ifstream in(cwdFile, std::ios::binary);
                if (in)
                {
                    std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    // Strip optional UTF-8 BOM
                    if (raw.size() >= 3 &&
                        static_cast<unsigned char>(raw[0]) == 0xEF &&
                        static_cast<unsigned char>(raw[1]) == 0xBB &&
                        static_cast<unsigned char>(raw[2]) == 0xBF)
                    {
                        raw.erase(0, 3);
                    }
                    while (!raw.empty() && (raw.back() == '\r' || raw.back() == '\n' || raw.back() == ' ' || raw.back() == '\t'))
                    {
                        raw.pop_back();
                    }
                    std::size_t start = 0;
                    while (start < raw.size() && (raw[start] == ' ' || raw[start] == '\t' || raw[start] == '\r' || raw[start] == '\n'))
                    {
                        ++start;
                    }
                    if (start > 0)
                    {
                        raw.erase(0, start);
                    }
                    if (!raw.empty())
                    {
                        const std::filesystem::path candidate = gf::core::utf8ToPath(raw);
                        std::error_code ec;
                        if (std::filesystem::exists(candidate, ec) && std::filesystem::is_directory(candidate, ec))
                        {
                            result = candidate;
                        }
                    }
                }
            }

            std::error_code ec;
            std::filesystem::remove(cwdFile, ec);
            return result;
        }

        void appendDirectGitArgs(std::vector<std::string>& outArgs,
                                 const std::vector<std::string>& directGitArgs,
                                 const bool forceGitColor)
        {
            outArgs.emplace_back("-c");
            outArgs.emplace_back("core.quotepath=false");
            if (forceGitColor && !hasExplicitColorFlag(directGitArgs))
            {
                outArgs.emplace_back("-c");
                outArgs.emplace_back("color.ui=always");
            }
            for (const auto& a : directGitArgs)
            {
                outArgs.push_back(a);
            }
        }

        [[nodiscard]] std::vector<std::pair<std::string, std::string>>
        withTerminalEnvDefaults(const std::vector<std::pair<std::string, std::string>>& overrides)
        {
            std::vector<std::pair<std::string, std::string>> env = {
                {"GIT_PAGER", "cat"},
                {"PAGER", "cat"},
                // The log view interprets SGR colors but has no addressable screen for cursor redraws.
                {"TERM", "dumb"},
                {"CLICOLOR_FORCE", "1"},
                {"FORCE_COLOR", "1"}
            };
            env.insert(env.end(), overrides.begin(), overrides.end());
            return env;
        }

        template <typename Derived>
        class TerminalProcessHandleBase : public gf::terminal::ports::ITerminalProcessHandle
        {
        public:
            TerminalProcessHandleBase(tbo::TerminalExecutionCallbacks callbacks,
                                      std::filesystem::path cwdFilePath)
                : m_callbacks(std::move(callbacks))
                , m_cwdFilePath(std::move(cwdFilePath))
                , m_startTime(std::chrono::steady_clock::now())
            {
            }

            [[nodiscard]] bool isRunning() const noexcept override
            {
                return m_running.load(std::memory_order_acquire);
            }

            void wait() override
            {
                if (m_waiterThread.joinable() && std::this_thread::get_id() != m_waiterThread.get_id())
                {
                    m_waiterThread.join();
                }
            }

        protected:
            void startWaiter()
            {
                m_waiterThread = std::thread([this]() { runIoAndWait(); });
            }

            void shutdownWaiterAndCleanup()
            {
                auto* self = static_cast<Derived*>(this);
                if (m_running.load(std::memory_order_acquire))
                {
                    self->terminate();
                }
                if (m_waiterThread.joinable())
                {
                    if (std::this_thread::get_id() == m_waiterThread.get_id())
                    {
                        m_waiterThread.detach();
                    }
                    else
                    {
                        m_waiterThread.join();
                    }
                }
                self->closeOsHandles();
                if (!m_cwdFilePath.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove(m_cwdFilePath, ec);
                }
            }

            void emitOutput(const tbo::TerminalOutputStream stream, const std::string_view data)
            {
                if (m_callbacks.onOutput)
                {
                    std::scoped_lock cbLock(m_callbackMutex);
                    m_callbacks.onOutput(stream, data);
                }
            }

            void emitPasswordPromptChanged(const bool awaitingPassword)
            {
                if (m_callbacks.onPasswordPromptChanged)
                {
                    std::scoped_lock cbLock(m_callbackMutex);
                    m_callbacks.onPasswordPromptChanged(awaitingPassword);
                }
            }

            void runIoAndWait()
            {
                auto* self = static_cast<Derived*>(this);
                std::thread outThread([self]() { self->readStreamLoop(true); });
                std::thread errThread([self]() { self->readStreamLoop(false); });

                if (outThread.joinable()) outThread.join();
                if (errThread.joinable()) errThread.join();

                const int exitCode = self->waitForExitCode();
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - m_startTime);

                m_running.store(false, std::memory_order_release);

                tbo::TerminalCommandResult res;
                res.exitCode = exitCode;
                res.duration = elapsed;
                res.wasCancelled = m_cancelled.load(std::memory_order_acquire);
                res.finalWorkingDirectory = readAndCleanupCwdFile(m_cwdFilePath, !res.wasCancelled);
                m_cwdFilePath.clear();

                // Called through a copy: the callback may drop the last reference to this handle, which
                // destroys m_callbacks while the function would still be running
                if (const auto onFinished = m_callbacks.onFinished)
                {
                    onFinished(res);
                }
            }

            tbo::TerminalExecutionCallbacks m_callbacks;
            std::filesystem::path m_cwdFilePath;
            std::chrono::steady_clock::time_point m_startTime;
            std::atomic<bool> m_running{true};
            std::atomic<bool> m_cancelled{false};
            mutable std::mutex m_stdinMutex;
            std::mutex m_callbackMutex;
            std::thread m_waiterThread;
        };

#ifdef _WIN32
        [[nodiscard]] std::filesystem::path findInPathWin(const wchar_t* fileName)
        {
            wchar_t buffer[MAX_PATH * 4];
            const DWORD len = SearchPathW(nullptr, fileName, nullptr,
                                          static_cast<DWORD>(std::size(buffer)), buffer, nullptr);
            if (len > 0 && len < std::size(buffer))
            {
                return std::filesystem::path(std::wstring(buffer, len));
            }
            return {};
        }

        struct PseudoConsoleCloser
        {
            using Function = void (WINAPI*)(HPCON);
            Function close = nullptr;

            void operator()(HPCON console) const noexcept { close(console); }
        };

        using PseudoConsole = std::unique_ptr<void, PseudoConsoleCloser>;

        [[nodiscard]] PseudoConsole openInputConsole(HANDLE input)
        {
            // ConPTY was introduced in Windows 10 1809. Keep pipe input where the API is unavailable.
            using CreateConsole = HRESULT (WINAPI*)(COORD, HANDLE, HANDLE, DWORD, HPCON*);
            static const auto kernel32 = GetModuleHandleW(L"kernel32.dll");
            static const auto create = std::bit_cast<CreateConsole>(GetProcAddress(kernel32, "CreatePseudoConsole"));
            static const auto close = std::bit_cast<PseudoConsoleCloser::Function>(
                GetProcAddress(kernel32, "ClosePseudoConsole"));
            if (!create || !close) return {};

            // Stdout and stderr are captured separately. Sink screen rendering and input echo so
            // console output cannot block teardown or duplicate the prompt's own echo.
            const HANDLE screen = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (screen == INVALID_HANDLE_VALUE) return {};
            HPCON console = nullptr;
            const HRESULT result = create(COORD{120, 24}, input, screen, 0, &console);
            CloseHandle(screen);
            if (FAILED(result)) return {};
            return PseudoConsole(console, PseudoConsoleCloser{close});
        }

        class Win32TerminalProcessHandle final : public TerminalProcessHandleBase<Win32TerminalProcessHandle>
        {
            friend class TerminalProcessHandleBase<Win32TerminalProcessHandle>;
        public:
            Win32TerminalProcessHandle(HANDLE processHandle,
                                       HANDLE jobHandle,
                                       HANDLE stdinWrite,
                                       HANDLE stdoutRead,
                                       HANDLE stderrRead,
                                       PseudoConsole console,
                                       tbo::TerminalExecutionCallbacks callbacks,
                                       std::filesystem::path cwdFilePath = {})
                : TerminalProcessHandleBase(std::move(callbacks), std::move(cwdFilePath))
                , m_process(processHandle)
                , m_job(jobHandle)
                , m_stdinWrite(stdinWrite)
                , m_stdoutRead(stdoutRead)
                , m_stderrRead(stderrRead)
                , m_usesConsoleInput(static_cast<bool>(console))
                , m_console(std::move(console))
            {
                startWaiter();
            }

            ~Win32TerminalProcessHandle() override { shutdownWaiterAndCleanup(); }

            bool writeStdin(std::string_view utf8Data) override
            {
                std::scoped_lock lock(m_stdinMutex);
                if (!m_stdinWrite || m_stdinWrite == INVALID_HANDLE_VALUE || !m_running.load(std::memory_order_acquire))
                {
                    return false;
                }
                std::string consoleInput;
                if (m_usesConsoleInput)
                {
                    // Enter is CR in the terminal input protocol. A CRLF must also produce one keypress.
                    consoleInput.reserve(utf8Data.size());
                    for (std::size_t i = 0; i < utf8Data.size(); ++i)
                    {
                        const char ch = utf8Data[i];
                        if (ch == '\r' && i + 1 < utf8Data.size() && utf8Data[i + 1] == '\n') continue;
                        consoleInput.push_back(ch == '\n' ? '\r' : ch);
                    }
                    utf8Data = consoleInput;
                }

                const char* ptr = utf8Data.data();
                std::size_t remaining = utf8Data.size();
                while (remaining > 0)
                {
                    const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(remaining, 32768));
                    DWORD written = 0;
                    if (!WriteFile(m_stdinWrite, ptr, chunk, &written, nullptr) || written == 0)
                    {
                        break;
                    }
                    ptr += written;
                    remaining -= written;
                }
                process::secureWipe(consoleInput);
                return remaining == 0;
            }

            void terminate() override
            {
                m_cancelled.store(true, std::memory_order_release);
                {
                    std::scoped_lock lock(m_stdinMutex);
                    if (m_stdinWrite && m_stdinWrite != INVALID_HANDLE_VALUE)
                    {
                        CloseHandle(m_stdinWrite);
                        m_stdinWrite = nullptr;
                    }
                }
                std::scoped_lock procLock(m_procMutex);
                if (m_job && m_job != INVALID_HANDLE_VALUE)
                {
                    TerminateJobObject(m_job, 130);
                }
                else if (m_process && m_process != INVALID_HANDLE_VALUE)
                {
                    TerminateProcess(m_process, 130);
                }
            }

        private:
            void readStreamLoop(const bool isStdout)
            {
                HANDLE pipe = isStdout ? m_stdoutRead : m_stderrRead;
                const auto stream = isStdout ? tbo::TerminalOutputStream::Stdout : tbo::TerminalOutputStream::Stderr;
                char buffer[4096];
                while (true)
                {
                    DWORD bytesRead = 0;
                    const BOOL ok = ReadFile(pipe, buffer, sizeof(buffer), &bytesRead, nullptr);
                    if (!ok || bytesRead == 0) break;
                    emitOutput(stream, std::string_view(buffer, bytesRead));
                }
            }

            [[nodiscard]] int waitForExitCode()
            {
                // Read under the lock like terminate() and closeOsHandles(), wait without holding it
                HANDLE process = nullptr;
                {
                    std::scoped_lock procLock(m_procMutex);
                    process = m_process;
                }
                DWORD exitCode = 1;
                if (process && process != INVALID_HANDLE_VALUE)
                {
                    WaitForSingleObject(process, INFINITE);
                    GetExitCodeProcess(process, &exitCode);
                }
                // Close on the waiter thread. On older Windows versions this can block until
                // all attached console clients exit, even once the original shell has exited.
                m_console.reset();
                return static_cast<int>(exitCode);
            }

            void closeOsHandles()
            {
                {
                    std::scoped_lock lock(m_stdinMutex);
                    if (m_stdinWrite && m_stdinWrite != INVALID_HANDLE_VALUE) { CloseHandle(m_stdinWrite); m_stdinWrite = nullptr; }
                }
                if (m_stdoutRead && m_stdoutRead != INVALID_HANDLE_VALUE) { CloseHandle(m_stdoutRead); m_stdoutRead = nullptr; }
                if (m_stderrRead && m_stderrRead != INVALID_HANDLE_VALUE) { CloseHandle(m_stderrRead); m_stderrRead = nullptr; }
                std::scoped_lock procLock(m_procMutex);
                if (m_process && m_process != INVALID_HANDLE_VALUE) { CloseHandle(m_process); m_process = nullptr; }
                if (m_job && m_job != INVALID_HANDLE_VALUE) { CloseHandle(m_job); m_job = nullptr; }
            }

            HANDLE m_process{nullptr};
            HANDLE m_job{nullptr};
            HANDLE m_stdinWrite{nullptr};
            HANDLE m_stdoutRead{nullptr};
            HANDLE m_stderrRead{nullptr};
            const bool m_usesConsoleInput;
            PseudoConsole m_console;
            mutable std::mutex m_procMutex;
        };
#else
        [[nodiscard]] bool openPosixPty(int& outMasterFd, int& outSlaveFd)
        {
            const int master = ::posix_openpt(O_RDWR | O_NOCTTY);
            if (master < 0)
            {
                return false;
            }
            ::fcntl(master, F_SETFD, FD_CLOEXEC);
            if (::grantpt(master) != 0 || ::unlockpt(master) != 0)
            {
                ::close(master);
                return false;
            }

            std::string slavePath;
#ifdef __linux__
            char slaveBuf[256];
            if (::ptsname_r(master, slaveBuf, sizeof(slaveBuf)) != 0)
            {
                ::close(master);
                return false;
            }
            slavePath.assign(slaveBuf);
#else
            {
                static std::mutex s_ptsnameMutex;
                std::scoped_lock lock(s_ptsnameMutex);
                const char* name = ::ptsname(master);
                if (!name || !*name)
                {
                    ::close(master);
                    return false;
                }
                slavePath.assign(name);
            }
#endif

            const int slave = ::open(slavePath.c_str(), O_RDWR | O_NOCTTY);
            if (slave < 0)
            {
                ::close(master);
                return false;
            }

            struct termios tio{};
            if (::tcgetattr(slave, &tio) == 0)
            {
                tio.c_oflag &= ~static_cast<tcflag_t>(ONLCR);
                ::tcsetattr(slave, TCSANOW, &tio);
            }
            struct winsize ws{};
            ws.ws_row = 24;
            ws.ws_col = 120;
            ::ioctl(slave, TIOCSWINSZ, &ws);

            outMasterFd = master;
            outSlaveFd = slave;
            return true;
        }

        class PosixTerminalProcessHandle final : public TerminalProcessHandleBase<PosixTerminalProcessHandle>
        {
            friend class TerminalProcessHandleBase<PosixTerminalProcessHandle>;
        public:
            PosixTerminalProcessHandle(const pid_t pid,
                                       const int stdinFd,
                                       const int stdoutFd,
                                       const int stderrFd,
                                       const int ptyMasterFd,
                                       tbo::TerminalExecutionCallbacks callbacks,
                                       std::filesystem::path cwdFilePath = {})
                : TerminalProcessHandleBase(std::move(callbacks), std::move(cwdFilePath))
                , m_pid(pid)
                , m_stdinFd(stdinFd)
                , m_stdoutFd(stdoutFd)
                , m_stderrFd(stderrFd)
                , m_ptyMasterFd(ptyMasterFd)
            {
                startWaiter();
            }

            ~PosixTerminalProcessHandle() override
            {
                if (m_running.load(std::memory_order_acquire))
                {
                    // Send initial SIGTERM/Ctrl+C if terminate() was not already called, then allow a short
                    // grace period before escalating to SIGKILL (even when m_cancelled was already set).
                    if (!m_cancelled.load(std::memory_order_acquire))
                    {
                        terminate();
                    }
                    for (int i = 0; i < 20 && m_running.load(std::memory_order_acquire); ++i)
                    {
                        std::this_thread::sleep_for(std::chrono::milliseconds(15));
                    }
                    forceKillIfStillRunning();
                }
                shutdownWaiterAndCleanup();
            }

            [[nodiscard]] bool isPasswordPrompt() const override
            {
                std::scoped_lock lock(m_stdinMutex);
                if (m_ptyMasterFd < 0 || !m_running.load(std::memory_order_acquire))
                {
                    return false;
                }
                struct termios tio{};
                if (::tcgetattr(m_ptyMasterFd, &tio) != 0)
                {
                    return false;
                }
                return (tio.c_lflag & ECHO) == 0;
            }

            [[nodiscard]] bool echoesStdin() const override
            {
                std::scoped_lock lock(m_stdinMutex);
                if (m_ptyMasterFd < 0 || !m_running.load(std::memory_order_acquire))
                {
                    return false;
                }
                struct termios tio{};
                if (::tcgetattr(m_ptyMasterFd, &tio) != 0)
                {
                    return false;
                }
                return (tio.c_lflag & ECHO) != 0;
            }

            bool writeStdin(const std::string_view utf8Data) override
            {
                std::scoped_lock lock(m_stdinMutex);
                const int fd = (m_ptyMasterFd >= 0) ? m_ptyMasterFd : m_stdinFd;
                if (fd < 0 || !m_running.load(std::memory_order_acquire))
                {
                    return false;
                }
                const char* ptr = utf8Data.data();
                std::size_t remaining = utf8Data.size();
                while (remaining > 0)
                {
                    const ssize_t written = ::write(fd, ptr, remaining);
                    if (written <= 0)
                    {
                        if (written < 0 && errno == EINTR) continue;
                        return false;
                    }
                    ptr += written;
                    remaining -= static_cast<std::size_t>(written);
                }
                return true;
            }

            void terminate() override
            {
                const bool alreadyCancelled = m_cancelled.exchange(true, std::memory_order_acq_rel);
                {
                    std::scoped_lock lock(m_stdinMutex);
                    if (m_ptyMasterFd >= 0)
                    {
                        // Deliver Ctrl+C (VINTR) through the PTY so the kernel sends SIGINT to the
                        // foreground process group — including setuid processes such as sudo.
                        const char ctrlC = '\x03';
                        const ssize_t ignored = ::write(m_ptyMasterFd, &ctrlC, 1);
                        (void)ignored;
                    }
                    else if (m_stdinFd >= 0)
                    {
                        ::close(m_stdinFd);
                        m_stdinFd = -1;
                    }
                }
                if (m_pid > 0 && m_running.load(std::memory_order_acquire))
                {
                    ::kill(-m_pid, alreadyCancelled ? SIGKILL : SIGTERM);
                }
            }

            void forceKillIfStillRunning()
            {
                if (m_pid > 0 && m_running.load(std::memory_order_acquire))
                {
                    ::kill(-m_pid, SIGKILL);
                }
            }

        private:
            void readStreamLoop(const bool isStdout)
            {
                if (isStdout && m_ptyMasterFd >= 0)
                {
                    const int fd = m_ptyMasterFd;
                    char buffer[4096];
                    bool lastPasswordPrompt = false;
                    auto syncPasswordPrompt = [&]()
                    {
                        const bool nowPassword = isPasswordPrompt();
                        if (nowPassword != lastPasswordPrompt)
                        {
                            lastPasswordPrompt = nowPassword;
                            emitPasswordPromptChanged(nowPassword);
                        }
                    };

                    while (true)
                    {
                        struct pollfd pfd{};
                        pfd.fd = fd;
                        pfd.events = POLLIN;
                        const int ready = ::poll(&pfd, 1, 40);
                        if (ready < 0)
                        {
                            if (errno == EINTR) continue;
                            break;
                        }
                        if (ready == 0)
                        {
                            syncPasswordPrompt();
                            continue;
                        }
                        if ((pfd.revents & (POLLIN | POLLHUP)) != 0)
                        {
                            const ssize_t n = ::read(fd, buffer, sizeof(buffer));
                            if (n > 0)
                            {
                                emitOutput(tbo::TerminalOutputStream::Stdout,
                                           std::string_view(buffer, static_cast<std::size_t>(n)));
                                syncPasswordPrompt();
                                continue;
                            }
                            if (n == 0 || errno != EINTR)
                            {
                                break;
                            }
                        }
                        else if ((pfd.revents & (POLLERR | POLLNVAL)) != 0)
                        {
                            break;
                        }
                    }

                    if (lastPasswordPrompt)
                    {
                        emitPasswordPromptChanged(false);
                    }
                    return;
                }

                const int fd = isStdout ? m_stdoutFd : m_stderrFd;
                const auto stream = isStdout ? tbo::TerminalOutputStream::Stdout : tbo::TerminalOutputStream::Stderr;
                char buffer[4096];
                while (true)
                {
                    const ssize_t n = ::read(fd, buffer, sizeof(buffer));
                    if (n > 0)
                    {
                        emitOutput(stream, std::string_view(buffer, static_cast<std::size_t>(n)));
                    }
                    else if (n == 0 || errno != EINTR)
                    {
                        break;
                    }
                }
            }

            [[nodiscard]] int waitForExitCode() const
            {
                int status = 0;
                int exitCode = 1;
                if (m_pid > 0)
                {
                    while (::waitpid(m_pid, &status, 0) < 0 && errno == EINTR)
                    {
                    }
                    if (WIFEXITED(status)) exitCode = WEXITSTATUS(status);
                    else if (WIFSIGNALED(status)) exitCode = 128 + WTERMSIG(status);
                }
                return exitCode;
            }

            void closeOsHandles()
            {
                std::scoped_lock lock(m_stdinMutex);
                if (m_ptyMasterFd >= 0) { ::close(m_ptyMasterFd); m_ptyMasterFd = -1; }
                if (m_stdinFd >= 0) { ::close(m_stdinFd); m_stdinFd = -1; }
                if (m_stdoutFd >= 0) { ::close(m_stdoutFd); m_stdoutFd = -1; }
                if (m_stderrFd >= 0) { ::close(m_stderrFd); m_stderrFd = -1; }
            }

            pid_t m_pid{-1};
            int m_stdinFd{-1};
            int m_stdoutFd{-1};
            int m_stderrFd{-1};
            int m_ptyMasterFd{-1};
        };
#endif

        [[nodiscard]] std::vector<tbo::TerminalShellInfo> detectShells(const std::filesystem::path& gitExe)
        {
            std::vector<tbo::TerminalShellInfo> shells;
#ifdef _WIN32
            if (const auto pwsh = findInPathWin(L"pwsh.exe"); !pwsh.empty())
            {
                shells.push_back({tbo::TerminalShellKind::PowerShell, "powershell", "PowerShell 7", pwsh});
            }
            else if (const auto winPs = findInPathWin(L"powershell.exe"); !winPs.empty())
            {
                shells.push_back({tbo::TerminalShellKind::PowerShell, "powershell", "PowerShell", winPs});
            }

            // Detect Git Bash near discovered git.exe or standard install locations
            std::vector<std::filesystem::path> bashCandidates;
            if (!gitExe.empty())
            {
                auto p = gitExe.parent_path();
                for (int i = 0; i < 4 && !p.empty(); ++i)
                {
                    bashCandidates.push_back(p / "bin" / "bash.exe");
                    bashCandidates.push_back(p / "usr" / "bin" / "bash.exe");
                    p = p.parent_path();
                }
            }
            bashCandidates.emplace_back("C:/Program Files/Git/bin/bash.exe");
            bashCandidates.emplace_back("C:/Program Files (x86)/Git/bin/bash.exe");
            for (const auto& candidate : bashCandidates)
            {
                std::error_code ec;
                if (std::filesystem::exists(candidate, ec))
                {
                    shells.push_back({tbo::TerminalShellKind::GitBash, "git-bash", "Git Bash", candidate});
                    break;
                }
            }

            if (const auto cmd = findInPathWin(L"cmd.exe"); !cmd.empty())
            {
                shells.push_back({tbo::TerminalShellKind::Cmd, "cmd", "Command Prompt", cmd});
            }
#else
            (void)gitExe;
            auto addIfExists = [&](const std::filesystem::path& p, const std::string& label)
            {
                std::error_code ec;
                if (!p.empty() && std::filesystem::exists(p, ec))
                {
                    // Ids name the shell for tabs and settings: one per name, the first path found wins
                    // (/bin/zsh and /usr/bin/zsh are the same shell, often the same file)
                    const std::string id = core::pathToUtf8(p.filename());
                    for (const auto& existing : shells)
                    {
                        if (existing.executablePath == p || existing.id == id) return;
                    }
                    shells.push_back({tbo::TerminalShellKind::PosixShell, id, label, p});
                }
            };
            if (const char* envShell = std::getenv("SHELL"); envShell && *envShell)
            {
                const std::filesystem::path sp(envShell);
                addIfExists(sp, core::pathToUtf8(sp.filename()));
            }
            addIfExists("/bin/bash", "bash");
            addIfExists("/usr/bin/zsh", "zsh");
            addIfExists("/bin/zsh", "zsh");
            addIfExists("/bin/sh", "sh");
#endif
            return shells;
        }
#ifdef _WIN32
        void buildWindowsCommandLine(const tbo::TerminalExecutionRequest& request,
                                     const std::vector<tbo::TerminalShellInfo>& availableShells,
                                     const std::filesystem::path& gitExecutablePath,
                                     const bool useDirectGit,
                                     const std::vector<std::string>& directGitArgs,
                                     const std::filesystem::path& cwdFilePath,
                                     std::wstring& applicationPath,
                                     std::wstring& cmdLine,
                                     std::string& errorMessage)
        {
            if (useDirectGit)
            {
                std::vector<std::string> finalArgs;
                finalArgs.reserve(directGitArgs.size() + 4);
                appendDirectGitArgs(finalArgs, directGitArgs, request.forceGitColor);
                applicationPath = gitExecutablePath.wstring();
                cmdLine = process::buildWindowsCommandLine(gitExecutablePath, finalArgs);
                return;
            }

            const auto* shell = pickShell(availableShells, request.shellKind);
            if (!shell)
            {
                errorMessage = "No shell available on the system.";
                return;
            }
            applicationPath = shell->executablePath.wstring();
            process::appendQuotedWindowsArg(cmdLine, applicationPath);

            if (shell->kind == tbo::TerminalShellKind::PowerShell)
            {
                std::string psScript;
                if (!cwdFilePath.empty())
                {
                    psScript =
                        "[Console]::OutputEncoding=[System.Text.Encoding]::UTF8\n"
                        "$OutputEncoding=[System.Text.Encoding]::UTF8\n"
                        "if ($PSStyle) { $PSStyle.FileInfo.Directory = $PSStyle.Foreground.FromRgb(56,189,248) + $PSStyle.Bold }\n"
                        "$global:LASTEXITCODE = 0\n"
                        "try {\n" +
                        request.commandLine +
                        "\n$__gf_ok = $?\n"
                        "$__gf_ec = $LASTEXITCODE\n"
                        "} finally {\n"
                        "try { [System.IO.File]::WriteAllText($env:GF_CWD_FILE, (Get-Location).ProviderPath, [System.Text.UTF8Encoding]::new($false)) } catch {}\n"
                        "}\n"
                        "if (-not $__gf_ok) { if ($null -ne $__gf_ec -and $__gf_ec -ne 0) { exit $__gf_ec } else { exit 1 } }";
                }
                else
                {
                    psScript =
                        "[Console]::OutputEncoding=[System.Text.Encoding]::UTF8; "
                        "$OutputEncoding=[System.Text.Encoding]::UTF8; "
                        "if ($PSStyle) { $PSStyle.FileInfo.Directory = $PSStyle.Foreground.FromRgb(56,189,248) + $PSStyle.Bold }; " +
                        request.commandLine;
                }
                cmdLine.append(L" -NoLogo -NoProfile -NonInteractive -Command ");
                process::appendQuotedWindowsArg(cmdLine, process::utf8ToWide(psScript));
            }
            else if (shell->kind == tbo::TerminalShellKind::GitBash)
            {
                std::string bashScript = request.commandLine;
                if (!cwdFilePath.empty())
                {
                    bashScript =
                        "__gf_save_cwd() { pwd -W > \"$GF_CWD_FILE\" 2>/dev/null || pwd -P > \"$GF_CWD_FILE\" 2>/dev/null; }; "
                        "trap __gf_save_cwd EXIT\n" +
                        request.commandLine;
                }
                cmdLine.append(L" -c ");
                process::appendQuotedWindowsArg(cmdLine, process::utf8ToWide(bashScript));
            }
            else
            {
                cmdLine.append(L" /d /s /c \"chcp 65001>nul & ");
                cmdLine.append(process::utf8ToWide(request.commandLine));
                if (!cwdFilePath.empty())
                {
                    cmdLine.append(L" & if errorlevel 1 (cd>\"%GF_CWD_FILE%\" & cmd /c exit 1) else (cd>\"%GF_CWD_FILE%\")");
                }
                cmdLine.push_back(L'"');
            }
        }

        [[nodiscard]] std::expected<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>, std::string>
        startWindowsProcess(const tbo::TerminalExecutionRequest& request,
                            const std::vector<tbo::TerminalShellInfo>& availableShells,
                            const std::filesystem::path& gitExecutablePath,
                            const bool useDirectGit,
                            const std::vector<std::string>& directGitArgs,
                            const std::vector<std::pair<std::string, std::string>>& extraEnv,
                            std::filesystem::path cwdFilePath,
                            tbo::TerminalExecutionCallbacks callbacks)
        {
            std::wstring applicationPath;
            std::wstring cmdLine;
            std::string cmdErr;
            buildWindowsCommandLine(request, availableShells, gitExecutablePath,
                                    useDirectGit, directGitArgs, cwdFilePath,
                                    applicationPath, cmdLine, cmdErr);
            if (!cmdErr.empty()) return std::unexpected(std::move(cmdErr));

            std::wstring envBlock = process::buildWindowsEnvironmentBlock(withTerminalEnvDefaults(extraEnv));
            const std::wstring workDirW = request.workingDirectory.wstring();

            HANDLE stdinRead = nullptr, stdinWrite = nullptr;
            HANDLE stdoutRead = nullptr, stdoutWrite = nullptr;
            HANDLE stderrRead = nullptr, stderrWrite = nullptr;
            auto cleanupPipes = [&]()
            {
                for (HANDLE h : {stdinRead, stdinWrite, stdoutRead, stdoutWrite, stderrRead, stderrWrite})
                {
                    if (h) CloseHandle(h);
                }
            };

            if (!CreatePipe(&stdinRead, &stdinWrite, nullptr, 0) ||
                !CreatePipe(&stdoutRead, &stdoutWrite, nullptr, 0) ||
                !CreatePipe(&stderrRead, &stderrWrite, nullptr, 0))
            {
                cleanupPipes();
                return std::unexpected(std::string("Unable to create the terminal I/O pipes."));
            }

            auto console = useDirectGit ? PseudoConsole{} : openInputConsole(stdinRead);
            if (!SetHandleInformation(stdoutWrite, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ||
                !SetHandleInformation(stderrWrite, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ||
                (!console && !SetHandleInformation(stdinRead, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)))
            {
                cleanupPipes();
                return std::unexpected(std::string("Unable to configure the terminal I/O pipes."));
            }

            STARTUPINFOEXW siEx{};
            siEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
            siEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            // A null stdin handle lets the new console fill in its input buffer. Commands such as
            // timeout.exe need that console handle even when stdout and stderr are pipes.
            siEx.StartupInfo.hStdInput = console ? nullptr : stdinRead;
            siEx.StartupInfo.hStdOutput = stdoutWrite;
            siEx.StartupInfo.hStdError = stderrWrite;

            // Inherit only the child's pipe ends. Inheriting another process's pipe would prevent
            // its reader from seeing EOF while this shell lives.
            HANDLE inheritList[] = {stdoutWrite, stderrWrite, stdinRead};
            const SIZE_T inheritSize = console ? 2 * sizeof(HANDLE) : sizeof(inheritList);
            const DWORD attrCount = console ? 2 : 1;
            SIZE_T attrListSize = 0;
            InitializeProcThreadAttributeList(nullptr, attrCount, 0, &attrListSize);
            std::vector<std::byte> attrListStorage(attrListSize);
            auto* attrList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrListStorage.data());
            if (attrListSize == 0 || !InitializeProcThreadAttributeList(attrList, attrCount, 0, &attrListSize))
            {
                cleanupPipes();
                return std::unexpected(std::string("Unable to initialize the Windows terminal process attributes."));
            }
            if (!UpdateProcThreadAttribute(attrList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inheritList,
                                           inheritSize, nullptr, nullptr) ||
                (console && !UpdateProcThreadAttribute(attrList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                                       console.get(), sizeof(HPCON), nullptr, nullptr)))
            {
                DeleteProcThreadAttributeList(attrList);
                cleanupPipes();
                return std::unexpected(std::string("Unable to configure the Windows terminal process attributes."));
            }
            siEx.lpAttributeList = attrList;

            HANDLE job = CreateJobObjectW(nullptr, nullptr);
            if (job)
            {
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
                info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
            }

            PROCESS_INFORMATION pi{};
            const BOOL created = CreateProcessW(
                applicationPath.empty() ? nullptr : applicationPath.c_str(), cmdLine.data(),
                nullptr, nullptr, TRUE,
                CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT |
                    (console ? 0 : CREATE_NO_WINDOW),
                envBlock.data(), workDirW.c_str(), &siEx.StartupInfo, &pi);
            const DWORD createError = created ? ERROR_SUCCESS : GetLastError();
            DeleteProcThreadAttributeList(attrList);
            if (!created)
            {
                cleanupPipes();
                if (job) CloseHandle(job);
                std::error_code ec;
                if (!cwdFilePath.empty()) std::filesystem::remove(cwdFilePath, ec);
                return std::unexpected(std::string("Unable to start the process (Win32 error ") +
                                       std::to_string(createError) + ").");
            }

            CloseHandle(stdinRead);
            CloseHandle(stdoutWrite);
            CloseHandle(stderrWrite);

            if (job && !AssignProcessToJobObject(job, pi.hProcess))
            {
                CloseHandle(job);
                job = nullptr; // terminate() falls back to TerminateProcess
            }
            ResumeThread(pi.hThread);
            CloseHandle(pi.hThread);

            return std::make_shared<Win32TerminalProcessHandle>(
                pi.hProcess, job, stdinWrite, stdoutRead, stderrRead, std::move(console),
                std::move(callbacks), std::move(cwdFilePath));
        }
#else
        [[nodiscard]] std::expected<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>, std::string>
        startPosixProcess(const tbo::TerminalExecutionRequest& request,
                          const std::vector<tbo::TerminalShellInfo>& availableShells,
                          const std::filesystem::path& gitExecutablePath,
                          const bool useDirectGit,
                          const std::vector<std::string>& directGitArgs,
                          const std::vector<std::pair<std::string, std::string>>& extraEnv,
                          std::filesystem::path cwdFilePath,
                          tbo::TerminalExecutionCallbacks callbacks)
        {
            std::vector<std::string> argvStorage;
            std::string exePath;
            if (useDirectGit)
            {
                exePath = gf::core::pathToUtf8(gitExecutablePath);
                argvStorage.push_back(exePath);
                appendDirectGitArgs(argvStorage, directGitArgs, request.forceGitColor);
            }
            else
            {
                const auto* shell = pickShell(availableShells, request.shellKind);
                if (!shell)
                {
                    return std::unexpected(std::string("No POSIX shell available."));
                }
                exePath = gf::core::pathToUtf8(shell->executablePath);
                argvStorage.push_back(exePath);
                argvStorage.emplace_back("-c");
                argvStorage.push_back(cwdFilePath.empty()
                    ? request.commandLine
                    : "__gf_save_cwd() { pwd -P > \"$GF_CWD_FILE\" 2>/dev/null || pwd > \"$GF_CWD_FILE\" 2>/dev/null; }; "
                      "trap __gf_save_cwd EXIT\n" + request.commandLine);
            }

            int ptyMasterFd = -1;
            int ptySlaveFd = -1;
            int stdinPipe[2] = {-1, -1};
            int stdoutPipe[2] = {-1, -1};
            int stderrPipe[2] = {-1, -1};
            std::error_code ec;

            const bool usePty = openPosixPty(ptyMasterFd, ptySlaveFd);
            if (::pipe(stderrPipe) != 0 || (!usePty && (::pipe(stdinPipe) != 0 || ::pipe(stdoutPipe) != 0)))
            {
                for (const int fd : {ptyMasterFd, ptySlaveFd, stdinPipe[0], stdinPipe[1],
                                     stdoutPipe[0], stdoutPipe[1], stderrPipe[0], stderrPipe[1]})
                {
                    if (fd >= 0) ::close(fd);
                }
                if (!cwdFilePath.empty()) std::filesystem::remove(cwdFilePath, ec);
                return std::unexpected(std::string("Unable to create POSIX terminal I/O descriptors."));
            }

            const auto envStorage = process::buildPosixEnvironment(withTerminalEnvDefaults(extraEnv));
            std::vector<char*> argvPtrs;
            argvPtrs.reserve(argvStorage.size() + 1);
            for (auto& s : argvStorage) argvPtrs.push_back(s.data());
            argvPtrs.push_back(nullptr);

            std::vector<char*> envPtrs;
            envPtrs.reserve(envStorage.size() + 1);
            for (const auto& s : envStorage) envPtrs.push_back(const_cast<char*>(s.c_str()));
            envPtrs.push_back(nullptr);

            const std::string workDirUtf8 = gf::core::pathToUtf8(request.workingDirectory);
            const pid_t pid = ::fork();
            if (pid < 0)
            {
                for (const int fd : {ptyMasterFd, ptySlaveFd, stdinPipe[0], stdinPipe[1],
                                     stdoutPipe[0], stdoutPipe[1], stderrPipe[0], stderrPipe[1]})
                {
                    if (fd >= 0) ::close(fd);
                }
                if (!cwdFilePath.empty()) std::filesystem::remove(cwdFilePath, ec);
                return std::unexpected(std::string("fork() failed."));
            }

            if (pid == 0)
            {
                ::setsid();
                if (usePty)
                {
                    ::ioctl(ptySlaveFd, TIOCSCTTY, 0);
                    ::dup2(ptySlaveFd, STDIN_FILENO);
                    ::dup2(ptySlaveFd, STDOUT_FILENO);
                }
                else
                {
                    ::dup2(stdinPipe[0], STDIN_FILENO);
                    ::dup2(stdoutPipe[1], STDOUT_FILENO);
                }
                ::dup2(stderrPipe[1], STDERR_FILENO);

                for (const int fd : {ptyMasterFd, ptySlaveFd, stdinPipe[0], stdinPipe[1],
                                     stdoutPipe[0], stdoutPipe[1], stderrPipe[0], stderrPipe[1]})
                {
                    if (fd > STDERR_FILENO) ::close(fd);
                }

                if (::chdir(workDirUtf8.c_str()) != 0) _exit(126);
                ::execve(exePath.c_str(), argvPtrs.data(), envPtrs.data());
                _exit(127);
            }

            if (usePty)
            {
                ::close(ptySlaveFd);
            }
            else
            {
                ::close(stdinPipe[0]);
                ::close(stdoutPipe[1]);
            }
            ::close(stderrPipe[1]);

            return std::make_shared<PosixTerminalProcessHandle>(
                pid,
                usePty ? -1 : stdinPipe[1],
                usePty ? -1 : stdoutPipe[0],
                stderrPipe[0],
                usePty ? ptyMasterFd : -1,
                std::move(callbacks),
                std::move(cwdFilePath));
        }
#endif
    } // namespace

    NativeTerminalProcessRunner::NativeTerminalProcessRunner(std::filesystem::path gitExecutablePath)
        : m_gitExecutablePath(std::move(gitExecutablePath))
        , m_availableShells(detectShells(m_gitExecutablePath))
    {
    }

    std::vector<tbo::TerminalShellInfo> NativeTerminalProcessRunner::availableShells() const
    {
        return m_availableShells;
    }

    std::expected<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>, std::string>
    NativeTerminalProcessRunner::start(const tbo::TerminalExecutionRequest& request,
                                       tbo::TerminalExecutionCallbacks callbacks)
    {
        if (request.commandLine.empty())
        {
            return std::unexpected(std::string("Empty command."));
        }

        std::error_code ec;
        if (request.workingDirectory.empty() || !std::filesystem::exists(request.workingDirectory, ec))
        {
            return std::unexpected(std::string("Invalid working directory: ") +
                                   gf::core::pathToUtf8(request.workingDirectory));
        }

        std::vector<std::string> directGitArgs;
        const bool useDirectGit = isDirectGitInvocation(request.commandLine, directGitArgs) &&
                                  !m_gitExecutablePath.empty();

        std::filesystem::path cwdFilePath;
        std::vector<std::pair<std::string, std::string>> extraEnv = request.extraEnvironment;
        if (!useDirectGit)
        {
            cwdFilePath = makeCwdTempFilePath();
            if (!cwdFilePath.empty())
            {
                extraEnv.emplace_back("GF_CWD_FILE", gf::core::pathToUtf8(cwdFilePath));
            }
        }

#ifdef _WIN32
        return startWindowsProcess(request, m_availableShells, m_gitExecutablePath, useDirectGit, directGitArgs,
                                   extraEnv, std::move(cwdFilePath), std::move(callbacks));
#else
        return startPosixProcess(request, m_availableShells, m_gitExecutablePath, useDirectGit, directGitArgs,
                                 extraEnv, std::move(cwdFilePath), std::move(callbacks));
#endif
    }
} // namespace gf::infra::terminal
