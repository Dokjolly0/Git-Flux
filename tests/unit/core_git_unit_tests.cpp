#include <catch2/catch_test_macros.hpp>

#include "core/modules/git/bl/porcelain_status_parser.hpp"
#include "core/modules/repositories/bo/repository_id.hpp"
#include "core/shared/strong_id.hpp"
#include "core/shared/utf8_path.hpp"
#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/git/bl/git_validation.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/process/native_process_utils.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/git/native/native_repository_git_ops.hpp"

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <string>
#include <vector>
#include <unordered_set>

TEST_CASE (
"StrongId garantisce type-safety, confronto e hashing"
,
"[unit][core]"
)
 {
    using gf::repositories::bo::RepositoryId;
    RepositoryId a("repo-alpha");
    RepositoryId b("repo-alpha");
    RepositoryId c("repo-beta");

    REQUIRE(a == b);
    REQUIRE(a != c);
    REQUIRE_FALSE(a.empty());

    std::unordered_set<RepositoryId> set;
    set.insert(a);
    set.insert(b);
    set.insert(c);
    REQUIRE(set.size() == 2);
}

TEST_CASE (
"Conversione UTF-8 <-> std::filesystem::path preserva caratteri Unicode"
,
"[unit][core]"
)
 {
    const std::string original = "progetti/città/specifica_🚀_test.md";
    const auto path = gf::core::utf8ToPath(original);
    const std::string roundtrip = gf::core::pathToUtf8(path);
    // Normalize separators before comparison if needed
    REQUIRE(roundtrip == original);
}

TEST_CASE (
"PorcelainStatusParser interpreta header branch e tutti i tipi di record NUL-terminati"
,
"[unit][git]"
)
 {
    std::string payload;
    auto addRec = [&](const std::string_view s) {
        payload.append(s);
        payload.push_back('\0');
    };

    addRec("# branch.oid 0123456789abcdef0123456789abcdef01234567");
    addRec("# branch.head main");
    addRec("# branch.upstream origin/main");
    addRec("# branch.ab +4 -2");
    addRec("1 M. N... 100644 100644 100644 aaaaaaa bbbbbbb src/main.cpp");
    addRec("1 .M N... 100644 100644 100644 ccccccc ddddddd docs/città con spazi.md");
    addRec("2 R. N... 100644 100644 100644 eeeeeee fffffff R100 src/new_name.cpp");
    addRec("src/old_name.cpp");
    addRec("u UU N... 100644 100644 100644 100644 111 222 333 src/conflict.cpp");
    addRec("? scratch_note.txt");

    const auto parsed = gf::git::bl::PorcelainStatusParser::parse(payload);
    REQUIRE(parsed.has_value());

    REQUIRE(parsed->branch.headName == "main");
    REQUIRE(parsed->branch.upstream == "origin/main");
    REQUIRE(parsed->branch.ahead == 4);
    REQUIRE(parsed->branch.behind == 2);
    REQUIRE_FALSE(parsed->branch.detached);
    REQUIRE(parsed->entries.size() == 5);

    REQUIRE(parsed->entries[0].hasStagedChanges());
    REQUIRE_FALSE(parsed->entries[0].hasUnstagedChanges());
    REQUIRE(parsed->entries[0].path == "src/main.cpp");

    REQUIRE(parsed->entries[1].hasUnstagedChanges());
    REQUIRE(parsed->entries[1].path == "docs/città con spazi.md");

    REQUIRE(parsed->entries[2].stagedStatus == 'R');
    REQUIRE(parsed->entries[2].path == "src/new_name.cpp");
    REQUIRE(parsed->entries[2].originalPath == "src/old_name.cpp");

    REQUIRE(parsed->entries[3].isConflict);
    REQUIRE(parsed->entries[3].path == "src/conflict.cpp");

    REQUIRE(parsed->entries[4].isUntracked);
    REQUIRE(parsed->entries[4].path == "scratch_note.txt");
}

#ifdef _WIN32
TEST_CASE ("Quoting command-line Windows gestisce spazi, virgolette e backslash finali", "[unit][win32]") {
    const auto cmd = gf::infra::git::NativeGitCommandExecutor::buildWindowsCommandLine(
        R"(C:\Program Files\Git\mingw64\bin\git.exe)",
        {"commit", "-m", R"(Fix "quoted" path C:\dir with space\)"});

    const std::wstring expected =
        LR"("C:\Program Files\Git\mingw64\bin\git.exe" commit -m "Fix \"quoted\" path C:\dir with space\\")";
    REQUIRE(cmd == expected);
}
#endif

TEST_CASE("GitDiscovery searches only absolute PATH entries, never the current directory", "[unit][git][security]")
{
    namespace fs = std::filesystem;
    using gf::infra::git::GitDiscovery;
#ifdef _WIN32
    const fs::path exe = L"git.exe";
    const auto sep = fs::path::string_type(L";");
#else
    const fs::path exe = "git";
    const auto sep = fs::path::string_type(":");
#endif
    const fs::path root = fs::temp_directory_path() / "gf_discovery_test";
    fs::remove_all(root);
    const fs::path trusted = root / "trusted";
    const fs::path planted = root / "repo";
    fs::create_directories(trusted);
    fs::create_directories(planted / "sub");
    for (const auto& dir : {trusted, planted, planted / "sub"})
    {
        std::ofstream(dir / exe) << "x";
#ifndef _WIN32
        fs::permissions(dir / exe, fs::perms::owner_exec, fs::perm_options::add);
#endif
    }

    // A repository opened as the current directory plants its own git
    const fs::path previous = fs::current_path();
    fs::current_path(planted);
    const fs::path::string_type value = fs::path::string_type() + sep + fs::path(".").native() + sep
        + fs::path("sub").native() + sep + trusted.native();
    const auto found = GitDiscovery::findInPath(value, exe);
    const auto none = GitDiscovery::findInPath(fs::path(".").native() + sep + fs::path("sub").native(), exe);
    fs::current_path(previous);

    REQUIRE(found.has_value());
    CHECK(*found == (trusted / exe).lexically_normal());
    CHECK_FALSE(none.has_value());

    // A directory named like the executable is not the executable
    fs::create_directories(root / "dironly" / exe);
    CHECK_FALSE(GitDiscovery::findInPath((root / "dironly").native(), exe).has_value());
#ifdef _WIN32
    // Quoted entries are accepted
    CHECK(GitDiscovery::findInPath(L"\"" + trusted.native() + L"\"", exe).has_value());
#endif
    fs::remove_all(root);
}

TEST_CASE("Ref and remote names follow git check-ref-format", "[unit][git][security]")
{
    using gf::git::bl::isValidRefName;
    for (const char* ok : {"main", "feature/login", "release-1.2", "a/b/c", "fix_x", "v1.0"})
    {
        INFO(ok);
        CHECK(isValidRefName(ok));
    }
    for (const char* bad : {"-x", "--exec=sh", "a/.hidden", ".hidden", "a.lock/b", "a.lock", "a//b", "a/", "/a",
                            "a..b", "a b", "a:b", "a@{1}", "@", ""})
    {
        INFO(bad);
        CHECK_FALSE(isValidRefName(bad));
    }
    CHECK(gf::git::bl::GitRemoteMergeService::isValidRemoteName("origin"));
    CHECK_FALSE(gf::git::bl::GitRemoteMergeService::isValidRemoteName("--upload-pack=x"));
    CHECK_FALSE(gf::git::bl::GitRemoteMergeService::isValidRemoteName("-x"));
}

TEST_CASE("Per-command environment variables replace inherited ones and stay well formed", "[unit][process][security]")
{
    using gf::infra::process::isValidEnvironmentEntry;
    CHECK(isValidEnvironmentEntry("GF_GIT_PASSWORD", "tok=en with spaces"));
    CHECK_FALSE(isValidEnvironmentEntry("", "x"));
    CHECK_FALSE(isValidEnvironmentEntry("A=B", "x"));
    CHECK_FALSE(isValidEnvironmentEntry(std::string_view("A\0B", 3), "x"));
    CHECK_FALSE(isValidEnvironmentEntry("A", std::string_view("x\0PATH=evil", 11)));

#ifdef _WIN32
    // Cached base block (sorted) with an inherited GF_GIT_PASSWORD and a drive-cwd entry
    std::wstring base;
    for (const wchar_t* e : {L"=C:=C:\\x", L"GF_GIT_PASSWORD=old", L"Path=C:\\bin", L"ZED=1"})
    {
        base.append(e);
        base.push_back(L'\0');
    }
    base.push_back(L'\0');

    const auto merged = gf::infra::process::mergeWindowsEnvironmentBlock(
        base, {{"gf_git_password", "new"}, {"AAA", "first"}, {"BAD=NAME", "x"}});
    std::vector<std::wstring> entries;
    for (std::size_t pos = 0; pos < merged.size() && merged[pos] != L'\0';)
    {
        const auto end = merged.find(L'\0', pos);
        entries.emplace_back(merged.substr(pos, end - pos));
        pos = end + 1;
    }
    CHECK(merged.size() >= 2);
    CHECK(merged.back() == L'\0');
    CHECK(merged[merged.size() - 2] == L'\0');
    // One password entry (replaced, case-insensitive), the invalid name dropped, sorted by name
    CHECK(entries == std::vector<std::wstring>{L"=C:=C:\\x", L"AAA=first", L"gf_git_password=new", L"Path=C:\\bin",
                                               L"ZED=1"});
#else
    const auto env = gf::infra::process::buildPosixEnvironment({{"GF_X", "1"}, {"GF_X", "2"}, {"BAD=NAME", "x"}});
    CHECK(std::ranges::count_if(env, [](const std::string& e) { return e.starts_with("GF_X="); }) == 1);
    CHECK(std::ranges::find(env, std::string("GF_X=2")) != env.end());
    CHECK(std::ranges::none_of(env, [](const std::string& e) { return e.starts_with("BAD"); }));
#endif

    std::string secret = "password";
    gf::infra::process::secureWipe(secret);
    CHECK(secret == std::string(8, '\0'));
}

namespace
{
    /// Executor answering every command with one canned result.
    class CannedExecutor final : public gf::git::ports::IGitCommandExecutor
    {
    public:
        gf::git::bo::GitProcessResult result;
        std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
        execute(const gf::git::bo::GitCommand&, std::stop_token) override
        {
            return result;
        }
    };
} // namespace

TEST_CASE("Killed or timed-out git output is never parsed as a result", "[unit][git][executor]")
{
    CannedExecutor executor;
    gf::infra::git::NativeRepositoryGitOps ops(executor);
    const auto repo = std::filesystem::temp_directory_path();
    // Partial diff text, as a killed git leaves it
    executor.result.stdoutBytes = "diff --git a/x.txt b/x.txt\n--- a/x.txt\n+++ b/x.txt\n@@ -1 +1 @@\n-a\n";

    executor.result.exitCode = 0;
    executor.result.timedOut = true;
    CHECK_FALSE(ops.getFileDiff(repo, "x.txt", gf::git::bo::DiffScope::Unstaged).has_value());

    executor.result.timedOut = false;
    executor.result.cancelled = true;
    CHECK_FALSE(ops.getFileDiff(repo, "x.txt", gf::git::bo::DiffScope::Unstaged).has_value());

    executor.result.cancelled = false;
    executor.result.exitCode = -1; // signal / crash
    CHECK_FALSE(ops.getFileDiff(repo, "x.txt", gf::git::bo::DiffScope::Unstaged).has_value());
    CHECK_FALSE(ops.getAllDiffs(repo, gf::git::bo::DiffScope::Unstaged).has_value());

    executor.result.exitCode = 0;
    CHECK(ops.getFileDiff(repo, "x.txt", gf::git::bo::DiffScope::Unstaged).has_value());
}
