#pragma once

#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/git/ports/git_command_executor.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::ai::bl
{
    /// One commit of the window, as the profile reads it.
    struct StyleSample
    {
        std::string subject;
        bool hasBody = false;
        std::vector<std::string> paths;
    };

    /// Recent commit conventions, computed locally from `git log` (one process, read-only).
    ///
    /// The window is the 50 most recent non-merge commits reachable from the revision, without fixup! and
    /// squash! commits. Each weighs 50 for the newest down to 1. Body and scope are expected when their weight
    /// passes half of the total. The scope value is voted with weight times 8 when the commit shares a file
    /// with the change, 4 when it shares a folder, 2 when it shares a top-level folder, 1 otherwise; on a tie
    /// the most recent wins. Benchmark (docs/performance/phase7-evidence.md): on the last 100 GitFlux commits
    /// this predicts the body 97 times and the scope presence 95 times, and the exact scope in 22 of 95.
    class CommitStyleService
    {
    public:
        static constexpr std::size_t kWindow = 50;

        explicit CommitStyleService(git::ports::IGitCommandExecutor& git) noexcept;

        /// `revision` is the commit the window starts from (HEAD for the staged changes); `changedPaths` the
        /// paths of the change. A repository without commits gives an empty profile.
        [[nodiscard]] std::expected<bo::CommitStyleProfile, bo::EvidenceError>
        profile(const std::filesystem::path& repository, std::string_view revision,
                const std::vector<std::string>& changedPaths, std::stop_token stopToken = {}) const;

        /// The computation on already read samples (newest first), exposed for tests.
        [[nodiscard]] static bo::CommitStyleProfile compute(const std::vector<StyleSample>& window,
                                                            const std::vector<std::string>& changedPaths);

        /// `git log --no-merges -z --name-only --format=%x1e%H%x1f%s%x1f%b%x1f` output, newest first.
        [[nodiscard]] static std::vector<StyleSample> parseLog(std::string_view output);

    private:
        git::ports::IGitCommandExecutor& git_;
    };
} // namespace gf::ai::bl
