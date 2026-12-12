#include "infrastructure/persistence/terminal/sqlite_terminal_history_store.hpp"

#include "infrastructure/persistence/sqlite/connection/sqlite_statement.hpp"
#include "infrastructure/persistence/sqlite/sqlite_store_helpers.hpp"

#include <algorithm>
#include <limits>

namespace gf::infra::persistence::terminal
{
    using gf::terminal::bo::TerminalHistoryEntry;
    using gf::terminal::ports::TerminalHistoryStoreError;

    namespace
    {
        using Statement = sqlite::SqliteStatement;

        [[nodiscard]] TerminalHistoryStoreError toError(const sqlite::SqliteError& err)
        {
            return sqlite::makeStorageError<TerminalHistoryStoreError>(err);
        }

        [[nodiscard]] std::int64_t toSqlLimit(const std::size_t value) noexcept
        {
            constexpr auto kMax = static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max());
            return static_cast<std::int64_t>(std::min(value, kMax));
        }

        /// Runs a statement that returns no rows.
        [[nodiscard]] std::expected<void, TerminalHistoryStoreError> runToCompletion(const Statement& stmt)
        {
            while (true)
            {
                const auto stepRes = stmt.step();
                if (!stepRes) return std::unexpected(toError(stepRes.error()));
                if (!*stepRes) return {};
            }
        }

        /// Reads rows of (command, working_dir, last_used_at_ms, use_count).
        [[nodiscard]] std::expected<std::vector<TerminalHistoryEntry>, TerminalHistoryStoreError>
        readEntries(const Statement& stmt)
        {
            std::vector<TerminalHistoryEntry> entries;
            while (true)
            {
                const auto stepRes = stmt.step();
                if (!stepRes) return std::unexpected(toError(stepRes.error()));
                if (!*stepRes) break;
                entries.push_back(TerminalHistoryEntry{
                    .command = stmt.getText(0),
                    .workingDir = stmt.getText(1),
                    .lastUsedAtMs = stmt.getInt64(2),
                    .useCount = stmt.getInt(3),
                });
            }
            return entries;
        }
    } // namespace

    SqliteTerminalHistoryStore::SqliteTerminalHistoryStore(sqlite::SqliteConnection& conn) noexcept
        : conn_(conn)
    {
    }

    std::expected<std::vector<TerminalHistoryEntry>, TerminalHistoryStoreError>
    SqliteTerminalHistoryStore::loadRecent(const std::string_view repoId, const std::size_t limit)
    {
        constexpr std::string_view kSql = R"(
SELECT command, working_dir, last_used_at_ms, use_count FROM terminal_history
WHERE repository_id = ?
ORDER BY last_used_at_ms DESC
LIMIT ?;
)";
        auto stmt = Statement::prepare(conn_, kSql);
        if (!stmt) return std::unexpected(toError(stmt.error()));
        if (const auto r = stmt->bindText(1, repoId); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindInt64(2, toSqlLimit(limit)); !r) return std::unexpected(toError(r.error()));

        auto entries = readEntries(*stmt);
        if (entries) std::reverse(entries->begin(), entries->end());
        return entries;
    }

    std::expected<void, TerminalHistoryStoreError>
    SqliteTerminalHistoryStore::record(const std::string_view repoId,
                                       const std::string_view command,
                                       const std::string_view workingDir,
                                       const std::int64_t atMs)
    {
        // The timestamp is kept strictly increasing within a repository so that commands run in the same
        // millisecond (or after a clock change) still come back in the order they were run.
        constexpr std::string_view kSql = R"(
INSERT INTO terminal_history (repository_id, command, working_dir, last_used_at_ms, use_count)
VALUES (?1, ?2, ?3,
        MAX(?4, (SELECT COALESCE(MAX(last_used_at_ms), 0) + 1 FROM terminal_history WHERE repository_id = ?1)),
        1)
ON CONFLICT(repository_id, command) DO UPDATE SET
    working_dir = excluded.working_dir,
    last_used_at_ms = excluded.last_used_at_ms,
    use_count = use_count + 1;
)";
        auto stmt = Statement::prepare(conn_, kSql);
        if (!stmt) return std::unexpected(toError(stmt.error()));
        if (const auto r = stmt->bindText(1, repoId); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindText(2, command); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindText(3, workingDir); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindInt64(4, atMs); !r) return std::unexpected(toError(r.error()));
        return runToCompletion(*stmt);
    }

    std::expected<void, TerminalHistoryStoreError>
    SqliteTerminalHistoryStore::trim(const std::string_view repoId, const std::size_t maxEntries)
    {
        if (maxEntries == 0) return {};

        constexpr std::string_view kSql = R"(
DELETE FROM terminal_history
WHERE repository_id = ?1
  AND rowid NOT IN (
      SELECT rowid FROM terminal_history
      WHERE repository_id = ?1
      ORDER BY last_used_at_ms DESC
      LIMIT ?2);
)";
        auto stmt = Statement::prepare(conn_, kSql);
        if (!stmt) return std::unexpected(toError(stmt.error()));
        if (const auto r = stmt->bindText(1, repoId); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindInt64(2, toSqlLimit(maxEntries)); !r) return std::unexpected(toError(r.error()));
        return runToCompletion(*stmt);
    }

    std::expected<void, TerminalHistoryStoreError>
    SqliteTerminalHistoryStore::trimAll(const std::size_t maxEntries)
    {
        if (maxEntries == 0) return {};

        constexpr std::string_view kSql = R"(
DELETE FROM terminal_history
WHERE rowid IN (
    SELECT rowid FROM (
        SELECT rowid,
               ROW_NUMBER() OVER (PARTITION BY repository_id ORDER BY last_used_at_ms DESC) AS rn
        FROM terminal_history)
    WHERE rn > ?1);
)";
        auto stmt = Statement::prepare(conn_, kSql);
        if (!stmt) return std::unexpected(toError(stmt.error()));
        if (const auto r = stmt->bindInt64(1, toSqlLimit(maxEntries)); !r) return std::unexpected(toError(r.error()));
        return runToCompletion(*stmt);
    }

    std::expected<std::vector<TerminalHistoryEntry>, TerminalHistoryStoreError>
    SqliteTerminalHistoryStore::search(const std::string_view repoId,
                                       const std::string_view query,
                                       const std::size_t limit)
    {
        // instr() matches literally, so '%' and '_' in the query need no escaping. lower() folds ASCII only,
        // which covers command names, flags and paths typed in a terminal.
        constexpr std::string_view kSql = R"(
SELECT command, working_dir, last_used_at_ms, use_count FROM terminal_history
WHERE repository_id = ?1
  AND (?2 = '' OR instr(lower(command), lower(?2)) > 0)
ORDER BY last_used_at_ms DESC
LIMIT ?3;
)";
        auto stmt = Statement::prepare(conn_, kSql);
        if (!stmt) return std::unexpected(toError(stmt.error()));
        if (const auto r = stmt->bindText(1, repoId); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindText(2, query); !r) return std::unexpected(toError(r.error()));
        if (const auto r = stmt->bindInt64(3, toSqlLimit(limit)); !r) return std::unexpected(toError(r.error()));
        return readEntries(*stmt);
    }

    std::expected<void, TerminalHistoryStoreError>
    SqliteTerminalHistoryStore::clear(const std::string_view repoId)
    {
        auto stmt = Statement::prepare(conn_, "DELETE FROM terminal_history WHERE repository_id = ?;");
        if (!stmt) return std::unexpected(toError(stmt.error()));
        if (const auto r = stmt->bindText(1, repoId); !r) return std::unexpected(toError(r.error()));
        return runToCompletion(*stmt);
    }

    std::expected<void, TerminalHistoryStoreError> SqliteTerminalHistoryStore::clearAll()
    {
        if (const auto r = conn_.execute("DELETE FROM terminal_history;"); !r)
        {
            return std::unexpected(toError(r.error()));
        }
        return {};
    }
} // namespace gf::infra::persistence::terminal
