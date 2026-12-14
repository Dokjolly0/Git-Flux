#pragma once

#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// A file filter-repo reads (`--paths-from-file`, `--replace-text`, ...), written next to the run.
    struct FilterRepoArgumentFile
    {
        std::string fileName;
        std::string content;
        /// Holds secrets (replacement literals): written owner-only and never logged.
        bool sensitive = false;

        [[nodiscard]] bool operator==(const FilterRepoArgumentFile&) const = default;
    };

    /// The arguments of one filter-repo run; file arguments point into `argumentDirectory`.
    struct FilterRepoInvocation
    {
        std::vector<std::string> arguments;
        std::vector<FilterRepoArgumentFile> files;
    };

    /// Validates typed rewrite plans and turns them into git-filter-repo arguments.
    /// Every path and text goes through a file or a fixed option: nothing a user types can become an option.
    class HistoryRewritePlanBuilder
    {
    public:
        static constexpr std::size_t kMaxOperations = 64;
        static constexpr std::size_t kMaxEntriesPerOperation = 10'000;
        static constexpr std::size_t kMaxTextBytes = 4096;

        [[nodiscard]] static std::expected<void, bo::PluginError> validate(const bo::RewritePlan& plan);

        /// Validates, then builds `--force` (the caller made a verified backup) followed by one option
        /// group per operation, path filters before renames.
        [[nodiscard]] static std::expected<FilterRepoInvocation, bo::PluginError>
        build(const bo::RewritePlan& plan, const std::filesystem::path& argumentDirectory);

        [[nodiscard]] static std::expected<void, bo::PluginError> validatePath(std::string_view path,
                                                                              bool allowEmpty = false);

        /// One-line English description, for backup manifests and Markdown summaries.
        [[nodiscard]] static std::string describe(const bo::RewriteOperation& operation);
    };
} // namespace gf::plugins::bl
