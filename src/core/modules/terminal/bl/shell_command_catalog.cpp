#include "core/modules/terminal/bl/shell_command_catalog.hpp"

#include "core/shared/env_var.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_set>

namespace gf::terminal::bl
{
    namespace
    {
        constexpr std::size_t kMaxPathExecutables = 4096;

        // Always available across every shell inside GitFlux's integrated terminal.
        constexpr ShellCommandSpec kCommonBuiltins[] = {
            {"git", "Git distributed version control system", "git", true, 1000},
            {"cd", "Change the terminal's current directory", "builtin", true, 700},
            {"clear", "Clear the terminal output", "builtin", false, 650},
            {"pwd", "Show the current directory", "builtin", false, 630},
            {"exit", "Close the current terminal tab", "builtin", false, 600},
        };

        // Curated high-frequency POSIX shell commands (Bash, Zsh, sh, Git Bash).
        constexpr ShellCommandSpec kPosixCommands[] = {
            {"ls", "List directory contents", "shell", false, 580},
            {"ll", "List directory contents in long format", "shell", false, 560},
            {"cat", "Print file contents", "shell", true, 575},
            {"grep", "Search text patterns in files", "shell", true, 575},
            {"find", "Search for files in a directory hierarchy", "shell", true, 570},
            {"mkdir", "Create directories", "shell", true, 570},
            {"rm", "Remove files or directories", "shell", true, 570},
            {"cp", "Copy files and directories", "shell", true, 570},
            {"mv", "Move or rename files and directories", "shell", true, 570},
            {"touch", "Create an empty file or update timestamps", "shell", true, 560},
            {"chmod", "Change file permissions", "shell", true, 565},
            {"chown", "Change file owner and group", "shell", true, 555},
            {"ln", "Create links between files", "shell", true, 550},
            {"echo", "Display a line of text", "shell", true, 570},
            {"printf", "Format and print data", "shell", true, 550},
            {"head", "Output the first lines of files", "shell", true, 560},
            {"tail", "Output the last lines of files", "shell", true, 560},
            {"less", "View file contents interactively", "shell", true, 555},
            {"which", "Locate a command in PATH", "shell", true, 560},
            {"env", "Display or modify environment variables", "shell", false, 555},
            {"export", "Set an environment variable", "shell", true, 560},
            {"unset", "Unset a shell variable", "shell", true, 545},
            {"source", "Execute commands from a file in the current shell", "shell", true, 555},
            {"sudo", "Execute a command as superuser", "shell", true, 580},
            {"su", "Switch user identity", "shell", true, 545},
            {"pkexec", "Execute a command as another user (graphical prompt)", "shell", true, 545},
            {"tar", "Archive or extract files", "shell", true, 560},
            {"gzip", "Compress or decompress files", "shell", true, 545},
            {"unzip", "Extract ZIP archives", "shell", true, 550},
            {"curl", "Transfer data from or to a server", "shell", true, 570},
            {"wget", "Download files from the web", "shell", true, 555},
            {"ssh", "Connect to a remote host via SSH", "shell", true, 570},
            {"scp", "Copy files over SSH", "shell", true, 555},
            {"rsync", "Synchronize files and directories", "shell", true, 555},
            {"ps", "Report running processes", "shell", false, 555},
            {"top", "Display running processes", "shell", false, 545},
            {"kill", "Send a signal to a process", "shell", true, 560},
            {"pkill", "Signal processes by name", "shell", true, 550},
            {"df", "Report filesystem disk space usage", "shell", false, 550},
            {"du", "Estimate file and directory disk usage", "shell", false, 550},
            {"free", "Display amount of free and used memory", "shell", false, 545},
            {"uname", "Print system information", "shell", false, 545},
            {"wc", "Count lines, words, and bytes", "shell", true, 550},
            {"sort", "Sort lines of text files", "shell", true, 550},
            {"uniq", "Filter adjacent duplicate lines", "shell", true, 545},
            {"cut", "Extract sections from each line", "shell", true, 545},
            {"tr", "Translate or delete characters", "shell", true, 545},
            {"sed", "Stream editor for filtering and transforming text", "shell", true, 555},
            {"awk", "Pattern scanning and text processing", "shell", true, 555},
            {"xargs", "Build and execute command lines from stdin", "shell", true, 550},
            {"tee", "Read stdin and write to stdout and files", "shell", true, 545},
            {"diff", "Compare files line by line", "shell", true, 555},
            {"tree", "List directory contents as a tree", "shell", false, 550},
            {"man", "Display manual pages", "shell", true, 555},
            {"bash", "GNU Bourne-Again SHell", "shell", true, 555},
            {"sh", "POSIX command interpreter", "shell", true, 550},
            {"zsh", "Z shell", "shell", true, 550},
        };

        // Curated PowerShell cmdlets and standard aliases.
        constexpr ShellCommandSpec kPowerShellCommands[] = {
            {"cls", "Clear the terminal output", "builtin", false, 640},
            {"Get-ChildItem", "List files and directories", "ps", false, 580},
            {"Set-Location", "Change the current working directory", "ps", true, 575},
            {"Get-Location", "Display the current working directory", "ps", false, 565},
            {"Get-Content", "Read the contents of a file", "ps", true, 575},
            {"Set-Content", "Write or replace file contents", "ps", true, 560},
            {"Select-String", "Search text patterns in files and input", "ps", true, 570},
            {"New-Item", "Create a new file or directory", "ps", true, 570},
            {"Remove-Item", "Delete files or directories", "ps", true, 570},
            {"Copy-Item", "Copy files or directories", "ps", true, 565},
            {"Move-Item", "Move or rename files or directories", "ps", true, 565},
            {"Test-Path", "Check whether a path exists", "ps", true, 565},
            {"Get-Process", "List running processes", "ps", false, 565},
            {"Stop-Process", "Stop a running process", "ps", true, 560},
            {"Get-Service", "List Windows services", "ps", false, 550},
            {"Get-Command", "Find cmdlets, functions, and executables", "ps", true, 565},
            {"Get-Help", "Show documentation for a cmdlet", "ps", true, 565},
            {"Invoke-WebRequest", "Send an HTTP/HTTPS web request", "ps", true, 560},
            {"Invoke-RestMethod", "Call a REST endpoint and parse the response", "ps", true, 560},
            {"Where-Object", "Filter objects from the pipeline", "ps", true, 555},
            {"ForEach-Object", "Run a script block for each pipeline object", "ps", true, 555},
            {"Select-Object", "Select object properties", "ps", true, 555},
            {"Sort-Object", "Sort objects by property values", "ps", true, 555},
            {"Format-Table", "Format output as a table", "ps", false, 550},
            {"Write-Output", "Write objects to the output stream", "ps", true, 555},
            {"Measure-Object", "Count lines, words, or numeric statistics", "ps", false, 550},
            {"Expand-Archive", "Extract a ZIP archive", "ps", true, 555},
            {"Compress-Archive", "Create a ZIP archive", "ps", true, 555},
            {"ls", "Alias for Get-ChildItem", "shell", false, 575},
            {"dir", "Alias for Get-ChildItem", "shell", false, 570},
            {"cat", "Alias for Get-Content", "shell", true, 570},
            {"rm", "Alias for Remove-Item", "shell", true, 565},
            {"cp", "Alias for Copy-Item", "shell", true, 565},
            {"mv", "Alias for Move-Item", "shell", true, 565},
            {"mkdir", "Create a directory", "shell", true, 570},
            {"echo", "Alias for Write-Output", "shell", true, 565},
            {"ps", "Alias for Get-Process", "shell", false, 555},
            {"kill", "Alias for Stop-Process", "shell", true, 555},
            {"curl", "Invoke HTTP requests", "shell", true, 560},
            {"where.exe", "Locate an executable in PATH", "shell", true, 555},
            {"pwsh", "PowerShell 7 shell", "shell", true, 555},
            {"powershell", "Windows PowerShell", "shell", true, 550},
        };

        // Curated Windows Command Prompt (cmd.exe) commands.
        constexpr ShellCommandSpec kCmdCommands[] = {
            {"cls", "Clear the terminal output", "builtin", false, 640},
            {"dir", "List files and subdirectories", "cmd", false, 580},
            {"type", "Display the contents of a text file", "cmd", true, 575},
            {"copy", "Copy files to another location", "cmd", true, 570},
            {"xcopy", "Copy files and directory trees", "cmd", true, 555},
            {"robocopy", "Robust file and directory copy", "cmd", true, 560},
            {"move", "Move or rename files and directories", "cmd", true, 570},
            {"del", "Delete one or more files", "cmd", true, 570},
            {"erase", "Delete one or more files", "cmd", true, 545},
            {"mkdir", "Create a directory", "cmd", true, 570},
            {"md", "Create a directory", "cmd", true, 555},
            {"rmdir", "Remove a directory", "cmd", true, 565},
            {"rd", "Remove a directory", "cmd", true, 550},
            {"ren", "Rename a file or directory", "cmd", true, 560},
            {"rename", "Rename a file or directory", "cmd", true, 555},
            {"echo", "Display messages", "cmd", true, 570},
            {"set", "Display or set environment variables", "cmd", false, 565},
            {"setx", "Set persistent environment variables", "cmd", true, 550},
            {"where", "Locate files matching a search pattern in PATH", "cmd", true, 570},
            {"find", "Search for a text string in files", "cmd", true, 560},
            {"findstr", "Search for patterns in files", "cmd", true, 565},
            {"more", "Display output one screen at a time", "cmd", true, 550},
            {"tree", "Graphically display the folder structure", "cmd", false, 555},
            {"attrib", "Display or change file attributes", "cmd", true, 545},
            {"tasklist", "Display running processes", "cmd", false, 560},
            {"taskkill", "Terminate tasks by process id or image name", "cmd", true, 560},
            {"start", "Start a separate window to run a command", "cmd", true, 555},
            {"call", "Call one batch program from another", "cmd", true, 550},
            {"ver", "Display Windows version", "cmd", false, 545},
            {"whoami", "Display current user and group information", "cmd", false, 555},
            {"ipconfig", "Display network configuration", "cmd", false, 555},
            {"ping", "Test network reachability", "cmd", true, 555},
            {"netstat", "Display active network connections", "cmd", false, 550},
            {"systeminfo", "Display OS configuration information", "cmd", false, 545},
            {"cmd", "Start a new Command Prompt instance", "cmd", true, 550},
        };

        [[nodiscard]] std::string_view trimEntry(std::string_view sv) noexcept
        {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
            if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"')
            {
                sv.remove_prefix(1);
                sv.remove_suffix(1);
            }
            return sv;
        }

        [[nodiscard]] std::vector<std::string> parseWindowsPathExt(const std::string_view pathExtEnv)
        {
            std::vector<std::string> exts;
            const std::string_view source = pathExtEnv.empty() ? std::string_view(".COM;.EXE;.BAT;.CMD;.PS1") : pathExtEnv;
            std::size_t pos = 0;
            while (pos <= source.size())
            {
                std::size_t sep = source.find(';', pos);
                if (sep == std::string_view::npos) sep = source.size();
                const std::string_view raw = trimEntry(source.substr(pos, sep - pos));
                if (!raw.empty())
                {
                    std::string lower = gf::core::toLowerAscii(raw);
                    if (lower.front() != '.') lower.insert(lower.begin(), '.');
                    if (std::ranges::find(exts, lower) == exts.end())
                    {
                        exts.push_back(std::move(lower));
                    }
                }
                if (sep == source.size()) break;
                pos = sep + 1;
            }
            return exts;
        }

        [[nodiscard]] bool isAbsoluteDirForTarget(const std::string_view entry,
                                                  const std::filesystem::path& path,
                                                  const bo::TargetOs targetOs) noexcept
        {
            if (entry.empty()) return false;
            if (targetOs == bo::TargetOs::Windows)
            {
                const bool hasDrive = entry.size() >= 3 &&
                    std::isalpha(static_cast<unsigned char>(entry[0])) != 0 &&
                    entry[1] == ':' && (entry[2] == '\\' || entry[2] == '/');
                const bool hasUnc = entry.size() >= 2 &&
                    ((entry[0] == '\\' && entry[1] == '\\') || (entry[0] == '/' && entry[1] == '/'));
                return hasDrive || hasUnc || path.is_absolute();
            }
            return entry.front() == '/' && path.is_absolute();
        }
    } // namespace

    ShellCommandCatalog& ShellCommandCatalog::instance()
    {
        static ShellCommandCatalog s_instance;
        return s_instance;
    }

    bo::TerminalShellKind ShellCommandCatalog::resolveShellKind(const bo::TerminalShellKind requested,
                                                                const bo::TargetOs targetOs) noexcept
    {
        if (requested != bo::TerminalShellKind::Auto)
        {
            return requested;
        }
        return (targetOs == bo::TargetOs::Windows)
            ? bo::TerminalShellKind::PowerShell
            : bo::TerminalShellKind::PosixShell;
    }

    std::vector<ShellCommandSpec> ShellCommandCatalog::curatedCommandsFor(const bo::TerminalShellKind shellKind,
                                                                          const bo::TargetOs targetOs)
    {
        const bo::TerminalShellKind resolved = resolveShellKind(shellKind, targetOs);
        std::vector<ShellCommandSpec> out;
        out.reserve(64);

        for (const auto& b : kCommonBuiltins)
        {
            out.push_back(b);
        }

        switch (resolved)
        {
        case bo::TerminalShellKind::PowerShell:
            for (const auto& c : kPowerShellCommands) out.push_back(c);
            break;
        case bo::TerminalShellKind::Cmd:
            for (const auto& c : kCmdCommands) out.push_back(c);
            break;
        case bo::TerminalShellKind::GitBash:
            out.push_back({"cls", "Clear the terminal output", "builtin", false, 640});
            for (const auto& c : kPosixCommands) out.push_back(c);
            break;
        case bo::TerminalShellKind::PosixShell:
        case bo::TerminalShellKind::Auto:
            for (const auto& c : kPosixCommands) out.push_back(c);
            break;
        }
        return out;
    }

    std::vector<std::string> ShellCommandCatalog::scanPathString(const std::string_view pathEnv,
                                                                 const bo::TargetOs targetOs,
                                                                 const std::string_view pathExtEnv)
    {
        std::vector<std::string> results;
        if (pathEnv.empty())
        {
            return results;
        }

        const char separator = (targetOs == bo::TargetOs::Windows) ? ';' : ':';
        const std::vector<std::string> winExts = (targetOs == bo::TargetOs::Windows)
            ? parseWindowsPathExt(pathExtEnv)
            : std::vector<std::string>{};

        std::unordered_set<std::string> seenDirs;
        std::unordered_set<std::string> seenNames;

        std::size_t pos = 0;
        while (pos <= pathEnv.size() && results.size() < kMaxPathExecutables)
        {
            std::size_t sep = pathEnv.find(separator, pos);
            if (sep == std::string_view::npos) sep = pathEnv.size();
            const std::string_view rawDir = trimEntry(pathEnv.substr(pos, sep - pos));
            pos = (sep < pathEnv.size()) ? sep + 1 : pathEnv.size() + 1;

            if (rawDir.empty()) continue;

            const std::filesystem::path dirPath = gf::core::utf8ToPath(rawDir);
            // Security rule (docs/security.md): never scan relative PATH entries (e.g. ".", "./bin")
            if (!isAbsoluteDirForTarget(rawDir, dirPath, targetOs)) continue;

            const std::string dirKey = (targetOs == bo::TargetOs::Windows)
                ? gf::core::toLowerAscii(gf::core::pathToUtf8(dirPath.lexically_normal()))
                : gf::core::pathToUtf8(dirPath.lexically_normal());
            if (!seenDirs.insert(dirKey).second) continue;

            std::error_code ec;
            if (!std::filesystem::exists(dirPath, ec) || ec || !std::filesystem::is_directory(dirPath, ec) || ec)
            {
                continue;
            }

            std::filesystem::directory_iterator it(
                dirPath, std::filesystem::directory_options::skip_permission_denied, ec);
            if (ec) continue;

            for (; it != std::filesystem::directory_iterator() && results.size() < kMaxPathExecutables;
                 it.increment(ec))
            {
                if (ec)
                {
                    ec.clear();
                    continue;
                }

                const std::filesystem::path entryPath = it->path();
                const std::string fileName = gf::core::pathToUtf8(entryPath.filename());
                if (fileName.empty() || fileName.front() == '.') continue;

                std::error_code stEc;
                const auto st = std::filesystem::status(entryPath, stEc);
                if (stEc || !std::filesystem::is_regular_file(st)) continue;

                std::string cmdName;
                if (targetOs == bo::TargetOs::Windows)
                {
                    const std::string extLower = gf::core::toLowerAscii(gf::core::pathToUtf8(entryPath.extension()));
                    if (extLower.empty() || std::ranges::find(winExts, extLower) == winExts.end())
                    {
                        continue;
                    }
                    cmdName = gf::core::pathToUtf8(entryPath.stem());
                }
                else
                {
                    constexpr auto kAnyExec = std::filesystem::perms::owner_exec |
                                              std::filesystem::perms::group_exec |
                                              std::filesystem::perms::others_exec;
                    if ((st.permissions() & kAnyExec) == std::filesystem::perms::none)
                    {
                        continue;
                    }
                    cmdName = fileName;
                }

                if (cmdName.empty()) continue;
                const std::string dedupeKey = (targetOs == bo::TargetOs::Windows)
                    ? gf::core::toLowerAscii(cmdName)
                    : cmdName;
                if (seenNames.insert(dedupeKey).second)
                {
                    results.push_back(std::move(cmdName));
                }
            }
        }

        std::ranges::sort(results, [](const std::string& a, const std::string& b)
        {
            const std::string la = gf::core::toLowerAscii(a);
            const std::string lb = gf::core::toLowerAscii(b);
            if (la != lb) return la < lb;
            return a < b;
        });
        return results;
    }

    void ShellCommandCatalog::discoverPathExecutables(const bo::TargetOs targetOs)
    {
        if (m_discovered.load(std::memory_order_acquire))
        {
            return;
        }
        const auto pathEnv = gf::core::getEnvVar("PATH");
        const auto pathExtEnv = (targetOs == bo::TargetOs::Windows)
            ? gf::core::getEnvVar("PATHEXT")
            : std::nullopt;
        auto found = scanPathString(pathEnv.value_or(std::string{}),
                                    targetOs,
                                    pathExtEnv.value_or(std::string{}));
        {
            std::scoped_lock lock(m_mutex);
            if (!m_discovered.load(std::memory_order_acquire))
            {
                m_pathExecutables = std::move(found);
                m_discovered.store(true, std::memory_order_release);
            }
        }
    }

    std::vector<std::string> ShellCommandCatalog::pathExecutables() const
    {
        std::scoped_lock lock(m_mutex);
        return m_pathExecutables;
    }

    void ShellCommandCatalog::setPathExecutables(std::vector<std::string> executables)
    {
        std::ranges::sort(executables, [](const std::string& a, const std::string& b)
        {
            const std::string la = gf::core::toLowerAscii(a);
            const std::string lb = gf::core::toLowerAscii(b);
            if (la != lb) return la < lb;
            return a < b;
        });
        executables.erase(std::unique(executables.begin(), executables.end()), executables.end());
        std::scoped_lock lock(m_mutex);
        m_pathExecutables = std::move(executables);
        m_discovered.store(true, std::memory_order_release);
    }
} // namespace gf::terminal::bl
