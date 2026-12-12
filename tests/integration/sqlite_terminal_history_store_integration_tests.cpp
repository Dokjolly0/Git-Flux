#include <catch2/catch_test_macros.hpp>

#include "infrastructure/persistence/sqlite/connection/sqlite_statement.hpp"
#include "infrastructure/persistence/terminal/sqlite_terminal_history_store.hpp"
#include "support/migrated_in_memory_db.hpp"

#include <string>
#include <vector>

using namespace gf::infra::persistence::sqlite;
using gf::infra::persistence::terminal::SqliteTerminalHistoryStore;
using gf::tests::createMigratedInMemoryDb;

namespace
{
    void addRepository(SqliteConnection& conn, const std::string& id)
    {
        const std::string sql = "INSERT INTO repositories (id, display_name, local_path, registered_at_ms, "
                                "last_accessed_at_ms) VALUES ('" + id + "', '" + id + "', '/tmp/" + id + "', 1, 1);";
        REQUIRE(conn.execute(sql).has_value());
    }

    [[nodiscard]] std::vector<std::string> commandsOf(const std::vector<gf::terminal::bo::TerminalHistoryEntry>& entries)
    {
        std::vector<std::string> out;
        for (const auto& e : entries) out.push_back(e.command);
        return out;
    }

    [[nodiscard]] std::vector<std::string> loadAll(SqliteTerminalHistoryStore& store, const std::string& repoId)
    {
        const auto loaded = store.loadRecent(repoId, 1000);
        REQUIRE(loaded.has_value());
        return commandsOf(*loaded);
    }
} // namespace

TEST_CASE("SqliteTerminalHistoryStore keeps each command once and moves it on reuse",
          "[integration][sqlite][terminal-history]")
{
    auto conn = createMigratedInMemoryDb();
    addRepository(conn, "r1");
    SqliteTerminalHistoryStore store(conn);

    REQUIRE(store.record("r1", "git status", "/a", 100).has_value());
    REQUIRE(store.record("r1", "git log", "/a", 200).has_value());
    REQUIRE(store.record("r1", "git status", "/a/sub", 300).has_value());

    const auto loaded = store.loadRecent("r1", 10);
    REQUIRE(loaded.has_value());
    CHECK(commandsOf(*loaded) == std::vector<std::string>{"git log", "git status"});
    CHECK(loaded->back().useCount == 2);
    CHECK(loaded->back().workingDir == "/a/sub");

    // Commands recorded within the same millisecond keep the order they were run in
    REQUIRE(store.record("r1", "first", "", 300).has_value());
    REQUIRE(store.record("r1", "second", "", 300).has_value());
    CHECK(loadAll(store, "r1") == std::vector<std::string>{"git log", "git status", "first", "second"});

    // loadRecent returns only the newest entries, still oldest first
    const auto lastTwo = store.loadRecent("r1", 2);
    REQUIRE(lastTwo.has_value());
    CHECK(commandsOf(*lastTwo) == std::vector<std::string>{"first", "second"});
}

TEST_CASE("SqliteTerminalHistoryStore trims the least recently used commands",
          "[integration][sqlite][terminal-history]")
{
    auto conn = createMigratedInMemoryDb();
    addRepository(conn, "r1");
    addRepository(conn, "r2");
    SqliteTerminalHistoryStore store(conn);

    for (int i = 0; i < 5; ++i)
    {
        REQUIRE(store.record("r1", "cmd" + std::to_string(i), "", 10 + i).has_value());
        REQUIRE(store.record("r2", "other" + std::to_string(i), "", 10 + i).has_value());
    }

    REQUIRE(store.trim("r1", 0).has_value()); // 0 = unlimited
    CHECK(loadAll(store, "r1").size() == 5);

    REQUIRE(store.trim("r1", 3).has_value());
    CHECK(loadAll(store, "r1") == std::vector<std::string>{"cmd2", "cmd3", "cmd4"});
    CHECK(loadAll(store, "r2").size() == 5);

    REQUIRE(store.trimAll(2).has_value());
    CHECK(loadAll(store, "r1") == std::vector<std::string>{"cmd3", "cmd4"});
    CHECK(loadAll(store, "r2") == std::vector<std::string>{"other3", "other4"});
}

TEST_CASE("SqliteTerminalHistoryStore searches case-insensitively and literally",
          "[integration][sqlite][terminal-history]")
{
    auto conn = createMigratedInMemoryDb();
    addRepository(conn, "r1");
    addRepository(conn, "r2");
    SqliteTerminalHistoryStore store(conn);

    REQUIRE(store.record("r1", "git fetch --all", "", 1).has_value());
    REQUIRE(store.record("r1", "echo 100%_done", "", 2).has_value());
    REQUIRE(store.record("r1", "GIT pull", "", 3).has_value());
    REQUIRE(store.record("r2", "git push", "", 4).has_value());

    const auto git = store.search("r1", "git", 10);
    REQUIRE(git.has_value());
    CHECK(commandsOf(*git) == std::vector<std::string>{"GIT pull", "git fetch --all"});

    // '%' and '_' are not wildcards
    const auto percent = store.search("r1", "0%_d", 10);
    REQUIRE(percent.has_value());
    CHECK(commandsOf(*percent) == std::vector<std::string>{"echo 100%_done"});
    const auto wildcard = store.search("r1", "%", 10);
    REQUIRE(wildcard.has_value());
    CHECK(wildcard->size() == 1);

    const auto all = store.search("r1", "", 2);
    REQUIRE(all.has_value());
    CHECK(commandsOf(*all) == std::vector<std::string>{"GIT pull", "echo 100%_done"});
}

TEST_CASE("SqliteTerminalHistoryStore clears one repository, all of them, and follows repository removal",
          "[integration][sqlite][terminal-history]")
{
    auto conn = createMigratedInMemoryDb();
    addRepository(conn, "r1");
    addRepository(conn, "r2");
    addRepository(conn, "r3");
    SqliteTerminalHistoryStore store(conn);

    REQUIRE(store.record("r1", "a", "", 1).has_value());
    REQUIRE(store.record("r2", "b", "", 1).has_value());
    REQUIRE(store.record("r3", "c", "", 1).has_value());

    REQUIRE(store.clear("r1").has_value());
    CHECK(loadAll(store, "r1").empty());
    CHECK(loadAll(store, "r2").size() == 1);

    REQUIRE(conn.execute("DELETE FROM repositories WHERE id = 'r2';").has_value());
    CHECK(loadAll(store, "r2").empty());

    REQUIRE(store.clearAll().has_value());
    CHECK(loadAll(store, "r3").empty());
}
