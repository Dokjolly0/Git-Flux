#pragma once

#include "core/modules/terminal/bo/script_completion_models.hpp"
#include "core/modules/terminal/bo/terminal_models.hpp"

#include <atomic>
#include <string>
#include <string_view>
#include <vector>
#include <mutex>

namespace gf::terminal::bl
{
    struct ShellCommandSpec
    {
        std::string_view name;
        std::string_view detail;
        std::string_view badge; // "git", "builtin", "shell", "ps", "cmd"
        bool appendSpace = true;
        int score = 550;
    };

    /// Pure Zero-Qt catalog of shell-specific commands (Bash/Zsh, PowerShell, CMD) and
    /// asynchronously discovered executables from absolute directories in PATH.
    class ShellCommandCatalog
    {
    public:
        static ShellCommandCatalog& instance();

        /// Resolves TerminalShellKind::Auto using targetOs.
        [[nodiscard]] static bo::TerminalShellKind resolveShellKind(
            bo::TerminalShellKind requested,
            bo::TargetOs targetOs = bo::currentTargetOs()) noexcept;

        /// Returns curated built-in and common commands for the given shell.
        [[nodiscard]] static std::vector<ShellCommandSpec> curatedCommandsFor(
            bo::TerminalShellKind shellKind,
            bo::TargetOs targetOs = bo::currentTargetOs());

        /// Scans absolute directories from the system PATH (skipping empty and relative
        /// entries per docs/security.md) and caches discovered executable names.
        /// Thread-safe and idempotent.
        void discoverPathExecutables(bo::TargetOs targetOs = bo::currentTargetOs());

        /// Pure/testable PATH scanner operating on an explicit PATH string (and optional PATHEXT on Windows).
        [[nodiscard]] static std::vector<std::string> scanPathString(
            std::string_view pathEnv,
            bo::TargetOs targetOs = bo::currentTargetOs(),
            std::string_view pathExtEnv = {});

        /// Returns a snapshot of cached executable names discovered in PATH (sorted, deduplicated).
        [[nodiscard]] std::vector<std::string> pathExecutables() const;

        [[nodiscard]] bool isPathDiscovered() const noexcept
        {
            return m_discovered.load(std::memory_order_acquire);
        }

        /// Test helper: injects a deterministic list of PATH executables into this catalog instance.
        void setPathExecutables(std::vector<std::string> executables);

    private:
        std::atomic<bool> m_discovered{false};
        mutable std::mutex m_mutex;
        std::vector<std::string> m_pathExecutables;
    };
} // namespace gf::terminal::bl
