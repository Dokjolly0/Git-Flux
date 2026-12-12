#pragma once

#include "core/modules/terminal/bo/terminal_history_models.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::terminal::ports
{
    struct TerminalHistoryStoreError
    {
        enum class Kind
        {
            StorageError
        };

        Kind kind = Kind::StorageError;
        std::string message;
    };

    /// Persistent, per-repository terminal command history. Each command is stored once per repository:
    /// running it again moves it to the most recent position.
    class ITerminalHistoryStore
    {
    public:
        virtual ~ITerminalHistoryStore() = default;

        /// The `limit` most recently used commands, ordered from oldest to most recent.
        [[nodiscard]] virtual std::expected<std::vector<bo::TerminalHistoryEntry>, TerminalHistoryStoreError>
        loadRecent(std::string_view repoId, std::size_t limit) = 0;

        [[nodiscard]] virtual std::expected<void, TerminalHistoryStoreError>
        record(std::string_view repoId, std::string_view command, std::string_view workingDir, std::int64_t atMs) = 0;

        /// Keeps only the `maxEntries` most recently used commands of the repository. 0 means unlimited.
        [[nodiscard]] virtual std::expected<void, TerminalHistoryStoreError>
        trim(std::string_view repoId, std::size_t maxEntries) = 0;

        /// Applies `trim` to every repository. 0 means unlimited.
        [[nodiscard]] virtual std::expected<void, TerminalHistoryStoreError>
        trimAll(std::size_t maxEntries) = 0;

        /// Commands containing `query` (case-insensitive, literal), most recent first. An empty query matches all.
        [[nodiscard]] virtual std::expected<std::vector<bo::TerminalHistoryEntry>, TerminalHistoryStoreError>
        search(std::string_view repoId, std::string_view query, std::size_t limit) = 0;

        [[nodiscard]] virtual std::expected<void, TerminalHistoryStoreError> clear(std::string_view repoId) = 0;

        [[nodiscard]] virtual std::expected<void, TerminalHistoryStoreError> clearAll() = 0;
    };
} // namespace gf::terminal::ports
