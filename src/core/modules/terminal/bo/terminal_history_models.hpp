#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace gf::terminal::bo
{
    /// One distinct command of a repository's terminal history.
    struct TerminalHistoryEntry
    {
        std::string command;
        std::string workingDir;
        std::int64_t lastUsedAtMs = 0;
        int useCount = 1;
    };

    /// Commands kept in memory per repository (Up/Down navigation and ghost text). The persisted history may be larger.
    inline constexpr std::size_t kInMemoryHistoryLimit = 1000;

    /// Longer command lines (usually pasted scripts) stay in memory for the session but are never written to disk.
    inline constexpr std::size_t kMaxPersistedCommandBytes = 4096;
} // namespace gf::terminal::bo
