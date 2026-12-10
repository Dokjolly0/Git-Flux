#include "core/modules/git/bl/fs_event_classifier.hpp"
#include "core/shared/utf8_path.hpp"

#include <string>
#include <string_view>

namespace gf::git::bl
{
    namespace
    {
        bool startsWith(const std::string_view str, const std::string_view prefix) noexcept
        {
            return str.size() >= prefix.size() && str.substr(0, prefix.size()) == prefix;
        }

        bool endsWith(const std::string_view str, const std::string_view suffix) noexcept
        {
            return str.size() >= suffix.size() && str.substr(str.size() - suffix.size()) == suffix;
        }

        std::string normalizePathString(const std::filesystem::path& path)
        {
            std::string s = core::genericPathToUtf8(path);
            while (s.size() > 1 && s.starts_with("./"))
            {
                s = s.substr(2);
            }
            return s;
        }
    } // namespace

    std::filesystem::path FsEventClassifier::toRelativePath(const std::filesystem::path& repoRoot,
                                                            const std::filesystem::path& targetPath) noexcept
    {
        try
        {
            if (!targetPath.has_root_path())
            {
                return targetPath.lexically_normal();
            }
            if (!repoRoot.empty())
            {
                // Outside the repository only when the first component is ".." ("..notes.md" is a file inside)
                if (const auto lexRel = targetPath.lexically_relative(repoRoot);
                    !lexRel.empty() && *lexRel.begin() != "..")
                {
                    return lexRel.lexically_normal();
                }
            }
            std::error_code ec;
            if (const auto rel = std::filesystem::relative(targetPath, repoRoot, ec); !ec && !rel.empty())
            {
                return rel.lexically_normal();
            }
            return targetPath.lexically_normal();
        }
        catch (...)
        {
            // noexcept: an unconvertible name must not terminate the app
            return {};
        }
    }

    bo::FsChangeClassification FsEventClassifier::classify(const std::filesystem::path& repoRoot,
                                                           const std::filesystem::path& changedPath) noexcept
    {
        try
        {
            const std::filesystem::path relPath = toRelativePath(repoRoot, changedPath);
            const std::string norm = normalizePathString(relPath);

            // Check if it is a common transient file to ignore everywhere
            const std::string filename = core::pathToUtf8(relPath.filename());
            if (endsWith(filename, ".swp") || endsWith(filename, ".swo") ||
                endsWith(filename, ".tmp") || endsWith(filename, "~") ||
                startsWith(filename, ".#") || filename == ".DS_Store" ||
                filename == "Thumbs.db" || filename == "4913")
            {
                return bo::FsChangeClassification::Ignored;
            }

            // Git's own lock files (index.lock, HEAD.lock, refs/heads/x.lock) are transient; a "*.lock" in the
            // working tree (Cargo.lock, yarn.lock, poetry.lock, Gemfile.lock...) is a real file the user changes
            if (endsWith(filename, ".lock") && (norm == ".git" || startsWith(norm, ".git/")))
            {
                return bo::FsChangeClassification::Ignored;
            }

            // If located inside .git
            if (norm == ".git" || startsWith(norm, ".git/"))
            {
                // Ignore cache, pack, logs, hooks, info and temporary commit messages
                if (norm == ".git/objects" || startsWith(norm, ".git/objects/"))
                {
                    return bo::FsChangeClassification::Ignored;
                }
                if (norm == ".git/logs" || startsWith(norm, ".git/logs/"))
                {
                    return bo::FsChangeClassification::Ignored;
                }
                if (norm == ".git/hooks" || startsWith(norm, ".git/hooks/"))
                {
                    return bo::FsChangeClassification::Ignored;
                }
                if (norm == ".git/info" || startsWith(norm, ".git/info/"))
                {
                    return bo::FsChangeClassification::Ignored;
                }
                if (norm == ".git/COMMIT_EDITMSG" || norm == ".git/TAG_EDITMSG")
                {
                    return bo::FsChangeClassification::Ignored;
                }

                // HEAD
                if (norm == ".git/HEAD")
                {
                    return bo::FsChangeClassification::GitHeadChanged;
                }

                // Refs (branches, tags, remotes) or packed-refs
                if (norm == ".git/refs" || startsWith(norm, ".git/refs/") ||
                    norm == ".git/packed-refs" || norm == ".git/FETCH_HEAD" || norm == ".git/ORIG_HEAD")
                {
                    return bo::FsChangeClassification::GitRefsChanged;
                }

                // Index / Staging
                if (norm == ".git/index")
                {
                    return bo::FsChangeClassification::GitIndexChanged;
                }

                // Rebase, Merge, Cherry-Pick, Revert or Bisect
                if (norm == ".git/MERGE_HEAD" || norm == ".git/CHERRY_PICK_HEAD" ||
                    norm == ".git/REVERT_HEAD" || norm == ".git/BISECT_LOG" ||
                    norm == ".git/rebase-merge" || startsWith(norm, ".git/rebase-merge/") ||
                    norm == ".git/rebase-apply" || startsWith(norm, ".git/rebase-apply/"))
                {
                    return bo::FsChangeClassification::GitOperationState;
                }

                // Any other internal file in .git not explicitly relevant
                return bo::FsChangeClassification::Ignored;
            }

            // Working tree file (source code, assets, etc.)
            return bo::FsChangeClassification::WorkingTreeModified;
        }
        catch (...)
        {
            // noexcept: when in doubt, refresh
            return bo::FsChangeClassification::WorkingTreeModified;
        }
    }
} // namespace gf::git::bl
