#include "support/terminal_test_prelude.hpp"

#include "core/modules/terminal/ports/terminal_history_store.hpp"

#include <algorithm>
#include <map>
#include <string>

namespace
{
    using gf::terminal::bo::TerminalHistoryEntry;
    using gf::terminal::ports::TerminalHistoryStoreError;

    /// In-memory history store with the same semantics as the SQLite one (one row per command, moved on reuse).
    class FakeHistoryStore final : public gf::terminal::ports::ITerminalHistoryStore
    {
    public:
        std::map<std::string, std::vector<TerminalHistoryEntry>> rows; // repo -> oldest first
        int recordCalls = 0;
        std::size_t lastTrimAllMax = 0;
        std::int64_t clock = 0;

        std::expected<std::vector<TerminalHistoryEntry>, TerminalHistoryStoreError>
        loadRecent(const std::string_view repoId, const std::size_t limit) override
        {
            const auto& list = rows[std::string(repoId)];
            const std::size_t skip = list.size() > limit ? list.size() - limit : 0;
            return std::vector<TerminalHistoryEntry>(list.begin() + static_cast<std::ptrdiff_t>(skip), list.end());
        }

        std::expected<void, TerminalHistoryStoreError>
        record(const std::string_view repoId, const std::string_view command, const std::string_view workingDir,
               std::int64_t) override
        {
            ++recordCalls;
            auto& list = rows[std::string(repoId)];
            int useCount = 1;
            const auto it = std::find_if(list.begin(), list.end(),
                                         [&](const TerminalHistoryEntry& e) { return e.command == command; });
            if (it != list.end())
            {
                useCount = it->useCount + 1;
                list.erase(it);
            }
            list.push_back({std::string(command), std::string(workingDir), ++clock, useCount});
            return {};
        }

        std::expected<void, TerminalHistoryStoreError> trim(const std::string_view repoId,
                                                            const std::size_t maxEntries) override
        {
            auto& list = rows[std::string(repoId)];
            if (maxEntries > 0 && list.size() > maxEntries)
            {
                list.erase(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(list.size() - maxEntries));
            }
            return {};
        }

        std::expected<void, TerminalHistoryStoreError> trimAll(const std::size_t maxEntries) override
        {
            lastTrimAllMax = maxEntries;
            for (auto& [repo, list] : rows)
            {
                (void)trim(repo, maxEntries);
            }
            return {};
        }

        std::expected<std::vector<TerminalHistoryEntry>, TerminalHistoryStoreError>
        search(const std::string_view repoId, const std::string_view query, const std::size_t limit) override
        {
            std::vector<TerminalHistoryEntry> found;
            const auto& list = rows[std::string(repoId)];
            for (auto it = list.rbegin(); it != list.rend() && found.size() < limit; ++it)
            {
                if (query.empty() || it->command.find(query) != std::string::npos) found.push_back(*it);
            }
            return found;
        }

        std::expected<void, TerminalHistoryStoreError> clear(const std::string_view repoId) override
        {
            rows.erase(std::string(repoId));
            return {};
        }

        std::expected<void, TerminalHistoryStoreError> clearAll() override
        {
            rows.clear();
            return {};
        }

        [[nodiscard]] std::vector<std::string> commands(const std::string& repoId) const
        {
            std::vector<std::string> out;
            if (const auto it = rows.find(repoId); it != rows.end())
            {
                for (const auto& e : it->second) out.push_back(e.command);
            }
            return out;
        }
    };

    /// Starts nothing: commands fail at once, which is enough to exercise how they are recorded.
    class NoProcessRunner final : public gf::terminal::ports::ITerminalProcessRunner
    {
    public:
        std::vector<gf::terminal::bo::TerminalShellInfo> availableShells() const override
        {
            return {{gf::terminal::bo::TerminalShellKind::Auto, "auto", "Auto", {}}};
        }
        std::expected<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>, std::string>
        start(const gf::terminal::bo::TerminalExecutionRequest&, gf::terminal::bo::TerminalExecutionCallbacks) override
        {
            return std::unexpected(std::string("no process in tests"));
        }
    };

    [[nodiscard]] QStringList commandsOf(const QVariantList& results)
    {
        QStringList out;
        for (const auto& r : results) out << r.toMap().value(QStringLiteral("command")).toString();
        return out;
    }
} // namespace

TEST_CASE("Terminal history is shared by a repository's tabs, kept apart per repository and saved",
          "[viewmodels][terminal][history]")
{
    ensureTerminalTestQtApp();
    QTemporaryDir tempRoot;
    REQUIRE(tempRoot.isValid());
    const QString repoA = tempRoot.filePath(QStringLiteral("repoA"));
    const QString repoB = tempRoot.filePath(QStringLiteral("repoB"));
    REQUIRE(QDir().mkpath(repoA));
    REQUIRE(QDir().mkpath(repoB));

    NoProcessRunner runner;
    FakeHistoryStore store;
    auto vm = std::make_unique<TerminalSessionViewModel>(&runner, nullptr, nullptr, &store);
    vm->setActiveRepository(QStringLiteral("id-a"), QStringLiteral("RepoA"), repoA, QStringLiteral("main"));
    vm->setIsVisible(true);

    SECTION("Tabs of the same repository share one history; another repository has its own")
    {
        vm->executeCommand(QStringLiteral("echo one"));
        vm->createTab();
        REQUIRE(vm->activeTabIndex() == 1);
        CHECK(vm->historyPrevious(QString()) == QStringLiteral("echo one"));

        vm->setActiveRepository(QStringLiteral("id-b"), QStringLiteral("RepoB"), repoB, QStringLiteral("main"));
        CHECK(vm->historyPrevious(QStringLiteral("typed")) == QStringLiteral("typed"));
        vm->executeCommand(QStringLiteral("echo b"));

        CHECK(store.commands("id-a") == std::vector<std::string>{"echo one"});
        CHECK(store.commands("id-b") == std::vector<std::string>{"echo b"});
    }

    SECTION("A command run again moves to the newest position instead of repeating")
    {
        vm->executeCommand(QStringLiteral("git status"));
        vm->executeCommand(QStringLiteral("git log"));
        vm->executeCommand(QStringLiteral("git status"));

        CHECK(vm->historyPrevious(QString()) == QStringLiteral("git status"));
        CHECK(vm->historyPrevious(QString()) == QStringLiteral("git log"));
        CHECK(vm->historyPrevious(QString()) == QStringLiteral("git log")); // oldest: stays
        CHECK(store.commands("id-a") == std::vector<std::string>{"git log", "git status"});
        CHECK(store.rows["id-a"].back().useCount == 2);
    }

    SECTION("Saved history comes back when the repository is opened again")
    {
        vm->executeCommand(QStringLiteral("make build"));
        vm->closeRepositoryTerminals(QStringLiteral("id-a"), repoA);

        auto restarted = std::make_unique<TerminalSessionViewModel>(&runner, nullptr, nullptr, &store);
        restarted->setActiveRepository(QStringLiteral("id-a"), QStringLiteral("RepoA"), repoA, QStringLiteral("main"));
        restarted->setIsVisible(true);
        CHECK(restarted->historyPrevious(QString()) == QStringLiteral("make build"));
    }

    SECTION("A leading space skips the history entirely; a likely secret stays in memory only")
    {
        vm->executeCommand(QStringLiteral(" export TOKEN=abc"));
        CHECK(vm->historyPrevious(QStringLiteral("x")) == QStringLiteral("x"));

        const QString secret = QStringLiteral("git clone https://me:ghp_abcdefghijklmnopqrstuvwxyz0123@github.com/o/r.git");
        vm->executeCommand(secret);
        CHECK(vm->historyPrevious(QString()) == secret);
        CHECK(store.recordCalls == 0);
    }

    SECTION("Nothing is saved while saving is off, but the session still remembers")
    {
        vm->setHistoryPersistence(false, 10'000);
        vm->executeCommand(QStringLiteral("ls"));
        CHECK(store.recordCalls == 0);
        CHECK(vm->historyPrevious(QString()) == QStringLiteral("ls"));
        CHECK(commandsOf(vm->searchHistory(QStringLiteral("L"))) == QStringList{QStringLiteral("ls")});
    }

    SECTION("Turning saving back on adds the saved commands to repositories already open")
    {
        store.rows["id-b"].push_back({"saved-b", "", 1, 1});
        vm->setHistoryPersistence(false, 10'000);
        vm->setActiveRepository(QStringLiteral("id-b"), QStringLiteral("RepoB"), repoB, QStringLiteral("main"));
        vm->executeCommand(QStringLiteral("session-b"));
        vm->setHistoryPersistence(true, 10'000);

        CHECK(vm->historyPrevious(QString()) == QStringLiteral("session-b"));
        CHECK(vm->historyPrevious(QString()) == QStringLiteral("saved-b"));
    }

    SECTION("Lowering the limit trims the saved history; raising it does not")
    {
        vm->setHistoryPersistence(true, 500);
        CHECK(store.lastTrimAllMax == 500);
        store.lastTrimAllMax = 0;
        vm->setHistoryPersistence(true, 0);
        CHECK(store.lastTrimAllMax == 0);
    }

    SECTION("Search returns the newest matches first")
    {
        vm->executeCommand(QStringLiteral("git fetch"));
        vm->executeCommand(QStringLiteral("npm test"));
        vm->executeCommand(QStringLiteral("git pull"));

        CHECK(commandsOf(vm->searchHistory(QStringLiteral("git")))
              == QStringList{QStringLiteral("git pull"), QStringLiteral("git fetch")});
        CHECK(vm->searchHistory(QString(), 2).size() == 2);
    }

    SECTION("Clearing forgets the repository's commands in memory and on disk")
    {
        vm->executeCommand(QStringLiteral("echo a"));
        vm->setActiveRepository(QStringLiteral("id-b"), QStringLiteral("RepoB"), repoB, QStringLiteral("main"));
        vm->executeCommand(QStringLiteral("echo b"));

        vm->clearActiveRepoHistory();
        CHECK(vm->historyPrevious(QStringLiteral("x")) == QStringLiteral("x"));
        CHECK(store.commands("id-b").empty());
        CHECK(store.commands("id-a") == std::vector<std::string>{"echo a"});

        vm->clearAllHistory();
        CHECK(store.rows.empty());
        vm->setActiveRepository(QStringLiteral("id-a"), QStringLiteral("RepoA"), repoA, QStringLiteral("main"));
        CHECK(vm->historyPrevious(QStringLiteral("x")) == QStringLiteral("x"));
    }

    REQUIRE(vm->waitForIdle(5000));
}
