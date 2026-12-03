#pragma once

#include "core/shared/utf8_path.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

namespace gf::git::bl
{
    /// Where git keeps the data of a working tree.
    struct GitDirs
    {
        /// Per-worktree data: HEAD, index, rebase-merge/, rebase-apply/, MERGE_HEAD...
        std::filesystem::path gitDir;
        /// Shared data: refs/, packed-refs, objects/, config (same as gitDir for a plain clone)
        std::filesystem::path commonDir;
    };

    namespace detail
    {
        /// First line of a small text file without the line break, or nullopt.
        [[nodiscard]] inline std::optional<std::string> readFirstLine(const std::filesystem::path& file)
        {
            std::ifstream in(file, std::ios::binary);
            if (!in) return std::nullopt;
            std::string line;
            std::getline(in, line);
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
            {
                line.pop_back();
            }
            return line;
        }
    } // namespace detail

    /// Resolves the git directories of `worktree` without running git (cheap enough for polling).
    /// `.git` is a directory for a plain clone, but a file "gitdir: <path>" for a linked worktree
    /// (`git worktree add`) or a submodule; a linked worktree's gitdir also has a "commondir" file
    /// pointing at the shared repository. Relative paths in both files are resolved like git does.
    /// Returns nullopt when `worktree` has no usable `.git`.
    [[nodiscard]] inline std::optional<GitDirs> resolveGitDirs(const std::filesystem::path& worktree)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dotGit = worktree / ".git";
        GitDirs dirs;
        if (fs::is_directory(dotGit, ec))
        {
            dirs.gitDir = dotGit;
        }
        else if (fs::is_regular_file(dotGit, ec))
        {
            const auto line = detail::readFirstLine(dotGit);
            constexpr std::string_view kPrefix = "gitdir: ";
            if (!line || !line->starts_with(kPrefix)) return std::nullopt;
            fs::path target = core::utf8ToPath(std::string_view(*line).substr(kPrefix.size()));
            if (target.is_relative()) target = worktree / target;
            dirs.gitDir = target.lexically_normal();
            if (!fs::is_directory(dirs.gitDir, ec)) return std::nullopt;
        }
        else
        {
            return std::nullopt;
        }

        dirs.commonDir = dirs.gitDir;
        if (const auto common = detail::readFirstLine(dirs.gitDir / "commondir"); common && !common->empty())
        {
            fs::path target = core::utf8ToPath(*common);
            if (target.is_relative()) target = dirs.gitDir / target;
            if (fs::is_directory(target, ec)) dirs.commonDir = target.lexically_normal();
        }
        return dirs;
    }
} // namespace gf::git::bl
