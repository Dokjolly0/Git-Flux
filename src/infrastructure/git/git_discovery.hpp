#pragma once

#include "core/modules/git/bo/git_command.hpp"

#include <expected>
#include <filesystem>
#include <optional>

namespace gf::infra::git
{
    class GitDiscovery
    {
    public:
        /// Discovers the Git binary on the system and detects (on Windows) whether the path in PATH
        /// points to the `cmd\git.exe` shim, resolving the direct native binary
        /// (`mingw64\bin\git.exe` or equivalent) to eliminate double process spawning overhead.
        [[nodiscard]] static std::expected<gf::git::bo::GitExecutableInfo, gf::git::bo::GitExecutionError>
        discover();

        /// First `fileName` that is a regular file in an absolute directory of `pathValue` (a PATH value,
        /// entries separated by ';' on Windows and ':' elsewhere). Empty and relative entries are skipped:
        /// they resolve against the current directory, where a repository could plant its own "git"
        /// (CWE-427). Unlike SearchPathW, the current directory itself is never searched.
        [[nodiscard]] static std::optional<std::filesystem::path>
        findInPath(const std::filesystem::path::string_type& pathValue,
                   const std::filesystem::path& fileName);
    };
} // namespace gf::infra::git
