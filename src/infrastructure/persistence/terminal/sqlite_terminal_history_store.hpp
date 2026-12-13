#pragma once

#include "core/modules/terminal/ports/terminal_history_store.hpp"
#include "infrastructure/persistence/sqlite/connection/sqlite_connection.hpp"

namespace gf::infra::persistence::terminal
{
    /// SQLite-backed terminal history. Like the other stores it shares the app's single connection,
    /// so it must be used from the thread that owns that connection (the GUI thread).
    class SqliteTerminalHistoryStore final : public gf::terminal::ports::ITerminalHistoryStore
    {
    public:
        explicit SqliteTerminalHistoryStore(sqlite::SqliteConnection& conn) noexcept;
        ~SqliteTerminalHistoryStore() override = default;

        [[nodiscard]] std::expected<std::vector<gf::terminal::bo::TerminalHistoryEntry>,
                                    gf::terminal::ports::TerminalHistoryStoreError>
        loadRecent(std::string_view repoId, std::size_t limit) override;

        [[nodiscard]] std::expected<void, gf::terminal::ports::TerminalHistoryStoreError>
        record(std::string_view repoId, std::string_view command, std::string_view workingDir,
               std::int64_t atMs) override;

        [[nodiscard]] std::expected<void, gf::terminal::ports::TerminalHistoryStoreError>
        trim(std::string_view repoId, std::size_t maxEntries) override;

        [[nodiscard]] std::expected<void, gf::terminal::ports::TerminalHistoryStoreError>
        trimAll(std::size_t maxEntries) override;

        [[nodiscard]] std::expected<std::vector<gf::terminal::bo::TerminalHistoryEntry>,
                                    gf::terminal::ports::TerminalHistoryStoreError>
        search(std::string_view repoId, std::string_view query, std::size_t limit) override;

        [[nodiscard]] std::expected<void, gf::terminal::ports::TerminalHistoryStoreError>
        clear(std::string_view repoId) override;

        [[nodiscard]] std::expected<void, gf::terminal::ports::TerminalHistoryStoreError> clearAll() override;

    private:
        sqlite::SqliteConnection& conn_;
    };
} // namespace gf::infra::persistence::terminal
