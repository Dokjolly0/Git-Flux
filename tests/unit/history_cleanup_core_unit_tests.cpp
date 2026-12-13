#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/gitignore_matcher.hpp"
#include "core/modules/plugins/bl/history_cleanup_presets.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace gf::plugins::bo;
using namespace gf::plugins::bl;

TEST_CASE("GitignoreMatcher::wildmatch follows git's pathname rules", "[unit][plugins][history][gitignore]")
{
    CHECK(GitignoreMatcher::wildmatch("*.pyc", "a.pyc"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("*.pyc", "dir/a.pyc")); // '*' stops at '/'
    CHECK(GitignoreMatcher::wildmatch("a?c", "abc"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("a?c", "a/c"));
    CHECK(GitignoreMatcher::wildmatch("*.py[cod]", "x.pyo"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("*.py[cod]", "x.pyx"));
    CHECK(GitignoreMatcher::wildmatch("[!a]b", "cb"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("[!a]b", "ab"));
    CHECK(GitignoreMatcher::wildmatch("[a-c]", "b"));
    CHECK(GitignoreMatcher::wildmatch("\\*", "*"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("\\*", "x"));
    CHECK(GitignoreMatcher::wildmatch("**/foo", "foo"));
    CHECK(GitignoreMatcher::wildmatch("**/foo", "a/b/foo"));
    CHECK(GitignoreMatcher::wildmatch("a/**/b", "a/b"));
    CHECK(GitignoreMatcher::wildmatch("a/**/b", "a/x/y/b"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("a/**/b", "ab"));
    CHECK(GitignoreMatcher::wildmatch("a/**", "a/x/y"));
    CHECK_FALSE(GitignoreMatcher::wildmatch("a/**", "a"));
    CHECK(GitignoreMatcher::wildmatch("cmake-build-*", "cmake-build-debug"));
    CHECK(GitignoreMatcher::wildmatch("[", "[")); // malformed class: literal
}

TEST_CASE("GitignoreMatcher reads .gitignore lines and lets the last rule decide", "[unit][plugins][history][gitignore]")
{
    GitignoreMatcher m;
    CHECK(m.addLines("# comment\n\n*.log\n!keep.log\nbuild/\n/root.txt\ndocs/*.tmp\n\\#hash\n\\!bang\ntrailing   \r\n") == 8);
    CHECK(m.isIgnored("a.log", false));
    CHECK(m.isIgnored("deep/dir/a.log", false));
    CHECK_FALSE(m.isIgnored("keep.log", false));
    CHECK_FALSE(m.isIgnored("x/keep.log", false));
    CHECK(m.isIgnored("build", true));
    CHECK(m.isIgnored("src/build", true));
    CHECK_FALSE(m.isIgnored("build", false)); // folders only
    CHECK(m.isIgnored("root.txt", false));
    CHECK_FALSE(m.isIgnored("sub/root.txt", false)); // anchored
    CHECK(m.isIgnored("docs/a.tmp", false));
    CHECK_FALSE(m.isIgnored("x/docs/a.tmp", false));
    CHECK(m.isIgnored("#hash", false));
    CHECK(m.isIgnored("!bang", false));
    CHECK(m.isIgnored("trailing", false));
    CHECK(m.lastMatch("keep.log", false) == 1);
    CHECK(m.lastMatch("nothing.txt", false) == -1);

    // A nested .gitignore applies below its folder only.
    GitignoreMatcher nested;
    nested.addLines("/local/\n*.bak\n", "pkg");
    CHECK(nested.isIgnored("pkg/local", true));
    CHECK_FALSE(nested.isIgnored("local", true));
    CHECK_FALSE(nested.isIgnored("pkg/sub/local", true));
    CHECK(nested.isIgnored("pkg/sub/x.bak", false));
    CHECK_FALSE(nested.isIgnored("x.bak", false));
    CHECK_FALSE(nested.isIgnored("pkgx/a.bak", false));
}

TEST_CASE("fileTypeOf sorts files into the filter categories", "[unit][plugins][history][filetypes]")
{
    CHECK(fileTypeOf("src/main.py") == "python");
    CHECK(fileTypeOf("A/B.CS") == "dotnet");
    CHECK(fileTypeOf("x/__pycache__/m.cpython-311.pyc") == "compiled");
    CHECK(fileTypeOf("CMakeLists.txt") == "cpp");
    CHECK(fileTypeOf("notes.txt") == "docs");
    CHECK(fileTypeOf("Dockerfile") == "config");
    CHECK(fileTypeOf("LICENSE") == "other");
    CHECK(fileTypeOf("archive.tar.gz") == "archives");
    CHECK(fileTypeOf("weird.") == "other");
    CHECK(fileTypeOf(".gitignore") == "other");
    const auto keys = fileTypeKeys();
    CHECK(keys.back() == "other");
    CHECK(std::ranges::find(keys, std::string_view("python")) != keys.end());
}

TEST_CASE("Built-in cleanup presets match what they promise", "[unit][plugins][history][presets]")
{
    const auto& presets = builtInCleanupPresets();
    const auto byId = [&presets](const std::string& id) -> const CleanupPreset&
    {
        const auto it = std::ranges::find(presets, id, &CleanupPreset::id);
        REQUIRE(it != presets.end());
        return *it;
    };
    for (const auto& p : presets)
    {
        CHECK(p.builtIn);
        CHECK_FALSE(p.rules.empty());
    }

    const auto python = cleanupPresetMatcher(byId("python"));
    CHECK(python.isIgnored("pkg/__pycache__", true));
    CHECK(python.isIgnored("a/b.pyc", false));
    const int venv = python.lastMatch("venv", true);
    REQUIRE(venv >= 0);
    CHECK(python.rules()[static_cast<std::size_t>(venv)].tag == 1); // to review

    const auto dotnet = cleanupPresetMatcher(byId("dotnet"));
    CHECK(dotnet.isIgnored("App/bin", true));
    CHECK(dotnet.isIgnored("App/Obj", true));
    CHECK_FALSE(dotnet.isIgnored("App/bin", false));

    const auto secrets = cleanupPresetMatcher(byId("secrets"));
    CHECK(secrets.isIgnored(".env", false));
    CHECK(secrets.isIgnored("api/.env.local", false));
    CHECK_FALSE(secrets.isIgnored(".env.example", false));
}

TEST_CASE("User cleanup presets survive a round trip through the plugin option", "[unit][plugins][history][presets]")
{
    const std::vector<CleanupPreset> presets{
        {.id = "user-1", .name = "Mine \"quoted\"\n", .fileTypes = {"python"},
         .rules = {{"*.dat", false}, {"data/", true}, {"!data/keep.dat", false}}, .builtIn = true},
        {.id = "user-2", .name = "Empty", .fileTypes = {}, .rules = {}, .builtIn = false},
    };
    const auto json = encodeCleanupPresets(presets);
    const auto decoded = decodeCleanupPresets(json);
    REQUIRE(decoded.has_value());
    REQUIRE(decoded->size() == 2);
    auto expected = presets;
    expected[0].builtIn = false; // never read back as built-in
    CHECK(*decoded == expected);

    CHECK(decodeCleanupPresets("").value().empty());
    CHECK(decodeCleanupPresets("[]").value().empty());
    CHECK_FALSE(decodeCleanupPresets("{").has_value());
    // Unknown keys are skipped.
    const auto extra = decodeCleanupPresets(R"([{"id":"a","future":{"x":[1,2]},"rules":[{"pattern":"x","more":null}]}])");
    REQUIRE(extra.has_value());
    REQUIRE(extra->front().rules.size() == 1);
    CHECK(extra->front().rules.front().pattern == "x");
}
