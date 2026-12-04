#pragma once

#include "core/shared/utf8_path.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace gf::core
{
    enum class RepoSymlinkPolicy
    {
        /// Reject any symlink component (intermediate or final), even if it is dangling or points inside
        /// the repository. Required before writing/creating files so std::ofstream never follows a symlink.
        RejectAll,

        /// Reject any symlinked parent/intermediate directory, but allow the final component itself to be
        /// a symlink WITHOUT following it (returns the lexical path under the canonical repository root).
        /// Required before deleting/discarding untracked paths so an untracked symlink pointing to a
        /// tracked directory/file inside the repo removes only the link, never its target.
        AllowFinalLexical,

        /// Allow symlinks only when every symlink along the path (including dangling targets) resolves
        /// strictly inside the canonical repository root. Returns the resolved path inside the repo.
        MustResolveInside
    };

    /// Returns true for symbolic links and, on Windows, NTFS directory junctions (mklink /J),
    /// which MSVC STL reports as file_type::junction rather than file_type::symlink.
    [[nodiscard]] inline bool isSymlinkOrJunction(const std::filesystem::file_status st) noexcept
    {
        if (std::filesystem::is_symlink(st)) return true;
#if defined(_MSC_VER)
        if (st.type() == std::filesystem::file_type::junction) return true;
#endif
        return false;
    }

    namespace detail
    {
        [[nodiscard]] inline bool isPathWithinRoot(const std::filesystem::path& root,
                                                   const std::filesystem::path& candidate,
                                                   const bool allowEqualToRoot)
        {
            auto candIt = candidate.begin();
            for (auto rootIt = root.begin(); rootIt != root.end(); ++rootIt, ++candIt)
            {
                if (rootIt->empty() && std::next(rootIt) == root.end()) break; // trailing separator
                if (candIt == candidate.end() || *candIt != *rootIt) return false;
            }
            if (candIt == candidate.end()) return allowEqualToRoot;
            if (candIt->empty() && std::next(candIt) == candidate.end()) return allowEqualToRoot;
            return true;
        }
    } // namespace detail

    /// Resolves `relativePath` (UTF-8, '/' or '\') under `repoPath`, rejecting absolute or rooted paths,
    /// embedded NUL bytes, ".." traversal components, and symlinks according to `policy`.
    /// Unlike a bare `weakly_canonical(root / rel)`, this inspects each path component with `symlink_status`
    /// so dangling symlinks pointing outside the repository are detected and untracked final symlinks are
    /// not silently dereferenced into tracked targets.
    [[nodiscard]] inline std::expected<std::filesystem::path, std::string>
    resolvePathInsideRepo(const std::filesystem::path& repoPath,
                          const std::string_view relativePath,
                          const RepoSymlinkPolicy policy = RepoSymlinkPolicy::MustResolveInside)
    {
        namespace fs = std::filesystem;

        if (relativePath.empty() || relativePath.find('\0') != std::string_view::npos)
        {
            return std::unexpected("The file path must be relative to the repository: " + std::string(relativePath));
        }

        const fs::path rel = utf8ToPath(relativePath);
        if (rel.has_root_name() || rel.has_root_directory())
        {
            return std::unexpected("The file path must be relative to the repository: " + std::string(relativePath));
        }

        std::vector<fs::path> parts;
        for (const auto& part : rel)
        {
            if (part == "..")
            {
                return std::unexpected("Illegal path traversal attempt detected: " + std::string(relativePath));
            }
            if (part.empty() || part == ".") continue;
            parts.push_back(part);
        }
        if (parts.empty())
        {
            return std::unexpected("The path is the repository itself: " + std::string(relativePath));
        }

        std::error_code ec;
        const fs::path root = fs::weakly_canonical(repoPath, ec);
        if (ec || root.empty())
        {
            return std::unexpected("Unable to resolve the repository path: " + std::string(relativePath));
        }

        fs::path cur = root;
        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            const bool isFinal = (i + 1 == parts.size());
            cur /= parts[i];

            std::error_code stEc;
            const fs::file_status st = fs::symlink_status(cur, stEc);
            if (st.type() == fs::file_type::not_found)
            {
                // Non-existent suffix: append remaining already-validated (no "..") components lexically.
                for (std::size_t j = i + 1; j < parts.size(); ++j)
                {
                    cur /= parts[j];
                }
                break;
            }
            if (stEc)
            {
                return std::unexpected("Unable to inspect the file path: " + std::string(relativePath));
            }

            if (isSymlinkOrJunction(st))
            {
                if (policy == RepoSymlinkPolicy::RejectAll)
                {
                    return std::unexpected("Symbolic links are not allowed for this operation: " +
                                           std::string(relativePath));
                }
                if (policy == RepoSymlinkPolicy::AllowFinalLexical)
                {
                    if (!isFinal)
                    {
                        return std::unexpected("Symbolic link directory components are not allowed: " +
                                               std::string(relativePath));
                    }
                    // Verify parent directory stays within root AND was not redirected via a junction/reparse point.
                    const fs::path canonParent = fs::weakly_canonical(cur.parent_path(), ec);
                    if (ec || canonParent != cur.parent_path() ||
                        !detail::isPathWithinRoot(root, canonParent, /*allowEqualToRoot=*/true))
                    {
                        return std::unexpected("The file is outside the repository: " + std::string(relativePath));
                    }
                    return cur;
                }

                // RepoSymlinkPolicy::MustResolveInside: follow symlink/junction chain explicitly so dangling
                // links pointing outside the repository are rejected (weakly_canonical ignores dangling targets).
                fs::path resolved = cur;
                constexpr int kMaxSymlinkHops = 32;
                int hops = 0;
                while (hops < kMaxSymlinkHops)
                {
                    std::error_code hopEc;
                    const fs::file_status hopSt = fs::symlink_status(resolved, hopEc);
                    if (hopSt.type() == fs::file_type::none)
                    {
                        return std::unexpected("Unable to inspect symbolic link target: " + std::string(relativePath));
                    }
                    if (hopSt.type() == fs::file_type::not_found || !isSymlinkOrJunction(hopSt))
                    {
                        break;
                    }
                    const fs::path target = fs::read_symlink(resolved, hopEc);
                    if (hopEc)
                    {
                        return std::unexpected("Unable to resolve symbolic link: " + std::string(relativePath));
                    }
                    const fs::path combined = target.is_absolute()
                        ? target
                        : (resolved.parent_path() / target);
                    resolved = fs::weakly_canonical(combined.lexically_normal(), hopEc);
                    if (hopEc || !detail::isPathWithinRoot(root, resolved, /*allowEqualToRoot=*/!isFinal))
                    {
                        return std::unexpected("The file is outside the repository: " + std::string(relativePath));
                    }
                    ++hops;
                }
                if (hops >= kMaxSymlinkHops)
                {
                    return std::unexpected("Too many levels of symbolic links: " + std::string(relativePath));
                }
                cur = std::move(resolved);
            }
        }

        // Final containment check (also catches any reparse point redirecting a parent directory).
        if (policy == RepoSymlinkPolicy::AllowFinalLexical)
        {
            const fs::path canonParent = fs::weakly_canonical(cur.parent_path(), ec);
            if (ec || canonParent != cur.parent_path() ||
                !detail::isPathWithinRoot(root, canonParent / cur.filename(), /*allowEqualToRoot=*/false))
            {
                return std::unexpected("The file is outside the repository: " + std::string(relativePath));
            }
            return cur;
        }
        const fs::path checkPath = fs::weakly_canonical(cur, ec);
        if (ec || !detail::isPathWithinRoot(root, checkPath, /*allowEqualToRoot=*/false))
        {
            return std::unexpected("The file is outside the repository: " + std::string(relativePath));
        }
        return checkPath;
    }
} // namespace gf::core
