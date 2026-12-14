#pragma once

#include "core/modules/git/ports/git_command_executor.hpp"
#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <stop_token>
#include <string_view>

namespace gf::plugins::bl
{
    /// Reads what the whole history contains with plain git (no plugin, no Python), so the rewrite plan
    /// can be built by picking instead of typing:
    ///  - every path of every commit of every ref (`git rev-list --objects --all`), with the size of its
    ///    versions (`git cat-file --batch-all-objects --batch-check`) and whether HEAD still has it;
    ///  - author and committer identities (`git log --all`);
    ///  - tags.
    /// Outputs are parsed while git writes them, so even large repositories are never held in memory twice.
    class HistoryInventoryReader
    {
    public:
        static constexpr std::size_t kMaxPaths = 500'000;
        static constexpr std::size_t kMaxIdentities = 5'000;

        explicit HistoryInventoryReader(git::ports::IGitCommandExecutor& git) noexcept;

        [[nodiscard]] std::expected<bo::HistoryInventory, bo::PluginError>
        read(const std::filesystem::path& repositoryPath, std::stop_token stopToken = {}) const;

        /// Path order where a directory comes right before its content: '/' sorts before any character.
        [[nodiscard]] static bool pathLess(std::string_view a, std::string_view b) noexcept;

    private:
        git::ports::IGitCommandExecutor& git_;
    };
} // namespace gf::plugins::bl
