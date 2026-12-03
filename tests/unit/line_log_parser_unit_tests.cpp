#include "core/modules/git/bl/line_log_parser.hpp"
#include "core/modules/git/bl/unified_diff_parser.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using gf::git::bl::LineLogParser;
using gf::git::bl::MarkedLogStream;

namespace
{
    // Same framing as MarkedLogStream::kFormat once git has expanded it
    std::string header(const std::string& sha, const std::string& parents, const std::string& subject)
    {
        std::string h = "\x1f\x1fGFC";
        const std::vector<std::string> fields{sha, sha.substr(0, 7), parents, "Ann", "ann@example.com",
                                              "2026-01-02T03:04:05+01:00", "Ann", "ann@example.com",
                                              "2026-01-02T03:04:05+01:00", "", subject, "body"};
        for (std::size_t i = 0; i < fields.size(); ++i)
        {
            if (i > 0) h.push_back('\0');
            h += fields[i];
        }
        h += "\x1f\x1fGFE";
        return h;
    }

    const std::string kPatchA =
        "\n\ndiff --git a/src/a.cpp b/src/a.cpp\n"
        "--- a/src/a.cpp\n"
        "+++ b/src/a.cpp\n"
        "@@ -10,3 +12,4 @@\n"
        " keep\n"
        "-old\n"
        "+new1\n"
        "+new2\n"
        " keep\n";

    const std::string kPatchRename =
        "\n\ndiff --git a/old/a.cpp b/src/a.cpp\n"
        "--- a/old/a.cpp\n"
        "+++ b/src/a.cpp\n"
        "@@ -5,2 +5,2 @@\n"
        "-x\n"
        "+y\n"
        " z\n";

    const std::string kPatchCreated =
        "\n\ndiff --git a/src/a.cpp b/src/a.cpp\n"
        "new file mode 100644\n"
        "--- /dev/null\n"
        "+++ b/src/a.cpp\n"
        "@@ -0,0 +1,3 @@\n"
        "+a\n"
        "+b\n"
        "+c\n";

    std::vector<gf::git::bo::LineHistoryCommit> parseAll(const std::string& output, const std::size_t chunk)
    {
        std::vector<gf::git::bo::LineHistoryCommit> out;
        LineLogParser parser("src/a.cpp", [&out](gf::git::bo::LineHistoryCommit&& c) { out.push_back(std::move(c)); });
        for (std::size_t i = 0; i < output.size(); i += chunk)
        {
            parser.feed(std::string_view(output).substr(i, chunk));
        }
        parser.finish();
        return out;
    }
} // namespace

TEST_CASE("LineLogParser: one record per commit with the block's lines and counts", "[unit][git][linehistory]")
{
    const std::string output = header("1111111aaaa", "2222222bbbb", "Change block") + kPatchA
        + header("2222222bbbb", "3333333cccc", "Rename") + kPatchRename
        + header("3333333cccc", "", "Create") + kPatchCreated;

    // Any chunking (one byte splits every marker) gives the same records
    for (const std::size_t chunk : {std::size_t{1}, std::size_t{3}, std::size_t{17}, output.size()})
    {
        const auto commits = parseAll(output, chunk);
        REQUIRE(commits.size() == 3);

        CHECK(commits[0].commit.sha == "1111111aaaa");
        CHECK(commits[0].commit.subject == "Change block");
        CHECK(commits[0].commit.body == "body");
        CHECK(commits[0].path == "src/a.cpp");
        CHECK(commits[0].startLine == 12);
        CHECK(commits[0].endLine == 15);
        CHECK(commits[0].additions == 2);
        CHECK(commits[0].deletions == 1);
        CHECK_FALSE(commits[0].blockDeleted);
        CHECK_FALSE(commits[0].isMerge());

        CHECK(commits[1].path == "src/a.cpp");
        CHECK(commits[1].startLine == 5);
        CHECK(commits[1].endLine == 6);

        CHECK(commits[2].commit.parents.empty());
        CHECK(commits[2].startLine == 1);
        CHECK(commits[2].endLine == 3);
        CHECK(commits[2].additions == 3);
    }
}

TEST_CASE("LineLogParser: combined diff of a merge", "[unit][git][linehistory]")
{
    const std::string patch =
        "\n\ndiff --cc src/a.cpp\n"
        "index 1,2..3\n"
        "--- a/src/a.cpp\n"
        "+++ b/src/a.cpp\n"
        "@@@ -20,3 -20,3 +20,4 @@@ void f()\n"
        "  same\n"
        "- left\n"
        " -right\n"
        "++both\n"
        "+ fromLeft\n"
        "  same\n";
    const auto commits = parseAll(header("aaaaaaa1111", "bbbbbbb2222 ccccccc3333", "Merge") + patch, 5);
    REQUIRE(commits.size() == 1);
    CHECK(commits[0].isMerge());
    CHECK(commits[0].path == "src/a.cpp");
    CHECK(commits[0].startLine == 20);
    CHECK(commits[0].endLine == 23);
    CHECK(commits[0].additions == 2);
    CHECK(commits[0].deletions == 2);
    CHECK_FALSE(commits[0].blockDeleted);
}

TEST_CASE("LineLogParser: a commit that removes the whole block", "[unit][git][linehistory]")
{
    const std::string patch =
        "\n\ndiff --git a/src/a.cpp b/src/a.cpp\n"
        "--- a/src/a.cpp\n"
        "+++ b/src/a.cpp\n"
        "@@ -8,2 +7,0 @@\n"
        "-gone1\n"
        "-gone2\n";
    const auto stats = LineLogParser::parsePatch(patch);
    CHECK(stats.found);
    CHECK(stats.blockDeleted);
    CHECK(stats.startLine == 7);
    CHECK(stats.deletions == 2);
}

TEST_CASE("LineLogParser: commits without a patch and noise before the first header", "[unit][git][linehistory]")
{
    const std::string output = "warning: something\n" + header("1111111aaaa", "", "No patch")
        + header("2222222bbbb", "", "Patched") + kPatchA;
    const auto commits = parseAll(output, 4);
    REQUIRE(commits.size() == 2);
    CHECK(commits[0].commit.subject == "No patch");
    CHECK(commits[0].path == "src/a.cpp"); // requested path when the patch names none
    CHECK(commits[0].startLine == 0);
    CHECK(commits[1].startLine == 12);
}

TEST_CASE("MarkedLogStream: empty and truncated output", "[unit][git][linehistory]")
{
    int records = 0;
    MarkedLogStream stream([&records](gf::git::bo::GitCommitLogItem&&, std::string_view) { ++records; });
    stream.feed("");
    stream.feed("\x1f\x1fGFCabc\0def"); // header never closed
    stream.finish();
    CHECK(records == 0);
}

TEST_CASE("parseFileHistoryWithPaths: carries the path forward when a commit names none", "[unit][git][linehistory]")
{
    const std::string output = header("1111111aaaa", "", "Newest") + "\n\nsrc/new.cpp\n"
        + header("2222222bbbb", "3333333cccc 4444444dddd", "Merge") + "\n"
        + header("3333333cccc", "", "Before rename") + "\n\nsrc/old.cpp\n";
    const auto commits = gf::git::bl::parseFileHistoryWithPaths(output, "src/new.cpp");
    REQUIRE(commits.size() == 3);
    CHECK(commits[0].path == "src/new.cpp");
    CHECK(commits[1].path == "src/new.cpp");
    CHECK(commits[2].path == "src/old.cpp");
    CHECK(commits[2].commit.subject == "Before rename");
}

TEST_CASE("mapIndexLineToHead: index line numbers back to HEAD", "[unit][git][linehistory]")
{
    // HEAD → index: line 3 replaced by two lines, one line added after line 10
    const auto staged = gf::git::bl::UnifiedDiffParser::parseSingle(
        "diff --git a/f.txt b/f.txt\n"
        "--- a/f.txt\n"
        "+++ b/f.txt\n"
        "@@ -2,3 +2,4 @@\n"
        " two\n"
        "-three\n"
        "+three-a\n"
        "+three-b\n"
        " four\n"
        "@@ -10,0 +12,1 @@\n"
        "+added\n");
    REQUIRE(staged.has_value());

    using gf::git::bl::mapIndexLineToHead;
    CHECK(mapIndexLineToHead(*staged, 1) == 1);   // above every hunk
    CHECK(mapIndexLineToHead(*staged, 2) == 2);   // context line
    CHECK_FALSE(mapIndexLineToHead(*staged, 3));  // added in the index
    CHECK(mapIndexLineToHead(*staged, 5) == 4);   // context after the replacement
    CHECK(mapIndexLineToHead(*staged, 8) == 7);   // between the hunks: shifted by one
    CHECK_FALSE(mapIndexLineToHead(*staged, 12)); // added line
    CHECK(mapIndexLineToHead(*staged, 13) == 11); // after both hunks

    const auto range = gf::git::bl::mapIndexRangeToHead(*staged, 3, 5);
    REQUIRE(range.has_value());
    CHECK(range->first == 4);
    CHECK(range->second == 4);
    CHECK_FALSE(gf::git::bl::mapIndexRangeToHead(*staged, 3, 4));
}

TEST_CASE("LineLogParser: '+++' and '---' content lines inside a hunk are not headers", "[unit][git][linehistory]")
{
    const std::string patch =
        "\n\ndiff --cc docs/a.md\n"
        "index 1,2..3\n"
        "--- a/docs/a.md\n"
        "+++ b/docs/a.md\n"
        "@@@ -1,2 -1,2 +1,3 @@@\n"
        "  same\n"
        "+++ plus heading\n"
        "  same\n";
    const auto commits = parseAll(header("aaaaaaa1111", "bbbbbbb2222 ccccccc3333", "Merge") + patch, 5);
    REQUIRE(commits.size() == 1);
    CHECK(commits[0].path == "docs/a.md");
    CHECK(commits[0].additions == 1);
}
