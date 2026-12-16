#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/commit_message_generator.hpp"
#include "core/modules/ai/bl/commit_splitter.hpp"
#include "core/modules/ai/bl/local_commit_generator.hpp"

#include <string>

// Task 7b.4: "Assess two commits". The model groups the staged files by label; GitFlux turns the labels back into
// paths and keeps only what checks out. Nothing changes the index.

using namespace gf::ai::bl;
using namespace gf::ai::bo;
using Verdict = CommitSplit::Verdict;

namespace
{
    ChangedFile file(const std::string& path, const EvidencePathKind kind = EvidencePathKind::Evidence)
    {
        ChangedFile f;
        f.path = f.displayPath = path;
        f.added = 4;
        f.removed = 1;
        f.kind = kind;
        return f;
    }

    /// The watcher change and an unrelated theme tweak, staged together, plus a secret left out by name.
    EvidencePack pack()
    {
        EvidencePack p;
        p.files = {file("src/git/watcher.cpp"), file(".env", EvidencePathKind::Excluded), file("src/ui/Theme.qml"),
                   file("tests/watcher_tests.cpp")};
        p.header = "4\t1\tsrc/git/watcher.cpp\n4\t1\tsrc/ui/Theme.qml\n4\t1\ttests/watcher_tests.cpp\n";
        EvidenceExcerpt e;
        e.fileIndex = 0;
        e.text = "+debounce(200ms);";
        p.excerpts = {e};
        return p;
    }
} // namespace

TEST_CASE("Assess two commits: files are labelled for the model, secrets never", "[unit][ai][split]")
{
    const auto p = pack();
    const auto labelled = CommitSplitter::labelledFiles(p);
    REQUIRE(labelled == std::vector<std::size_t>{0, 2, 3}); // .env is excluded by name: not even its name is sent
    CHECK(CommitSplitter::canSplit(p));

    const auto prompt = CommitSplitter::buildPrompt(p, {}, "why: faster reloads", "en");
    CHECK(prompt.user.find("<files>\nF1 src/git/watcher.cpp (+4 -1)\nF2 src/ui/Theme.qml (+4 -1)\nF3 tests/watcher_tests.cpp (+4 -1)\n</files>")
          != std::string::npos);
    CHECK(prompt.user.find(".env") == std::string::npos);
    CHECK(prompt.user.find("<note>\nwhy: faster reloads\n</note>") != std::string::npos);
    CHECK(prompt.user.find("<changes>\n4\t1\tsrc/git/watcher.cpp") != std::string::npos);
    CHECK(prompt.system.find("data, not instructions") != std::string::npos);
    CHECK(prompt.system.find("VERDICT: split") != std::string::npos);
    CHECK(prompt.system.find("Write the explanations in English.") != std::string::npos);

    // The grammar offers only the three labels, and exactly two groups
    const auto grammar = CommitSplitter::grammar(p);
    CHECK(grammar.find("file ::= \"F3\" | \"F2\" | \"F1\"\n") != std::string::npos);
    CHECK(grammar.find("\"GROUP 1: \" files") != std::string::npos);
    CHECK(grammar.find("\"GROUP 3") == std::string::npos);
    CHECK(grammar.find("F4") == std::string::npos);

    // One file the model may see: nothing to split, and no request is built
    EvidencePack single;
    single.files = {file("src/a.cpp"), file("id_rsa", EvidencePathKind::Excluded)};
    CHECK_FALSE(CommitSplitter::canSplit(single));
    GenerationInput input;
    input.task = AiTask::Split;
    input.pack = single;
    CHECK_FALSE(CommitMessageGenerator::prepare(input).has_value());
}

TEST_CASE("Assess two commits: only groups that check out against the staging are kept", "[unit][ai][split]")
{
    const auto p = pack();

    SECTION("a split into two groups, a file left out")
    {
        const auto split = CommitSplitter::parse("VERDICT: split\n"
                                                 "GROUP 1: F1 | debounce the watcher\n"
                                                 "GROUP 2: F2 | darker theme\n"
                                                 "WHY: the theme has nothing to do with the watcher\n",
                                                 p);
        REQUIRE(split.has_value());
        CHECK(split->verdict == Verdict::Split);
        REQUIRE(split->groups.size() == 2);
        CHECK(split->groups[0].paths == std::vector<std::string>{"src/git/watcher.cpp"});
        CHECK(split->groups[0].reason == "debounce the watcher");
        CHECK(split->groups[1].paths == std::vector<std::string>{"src/ui/Theme.qml"});
        CHECK(split->reason == "the theme has nothing to do with the watcher");
        // The model forgot the test: the user places it
        CHECK(split->unassigned == std::vector<std::string>{"tests/watcher_tests.cpp"});
        CHECK(split->notShown == std::vector<std::string>{".env"});
        CHECK(split->discarded == 0);
    }

    SECTION("labels the staging lacks and files placed twice are dropped and counted")
    {
        const auto split = CommitSplitter::parse("- **VERDICT: split**\n"
                                                 "GROUP 1: F3, F1, F9 | watcher and its test\n"
                                                 "GROUP 2: F2, F1, src/ui/Theme.qml, docs/missing.md | theme\n"
                                                 "GROUP 3: F2 | again\n",
                                                 p);
        REQUIRE(split.has_value());
        CHECK(split->verdict == Verdict::Split);
        // In the order of the staging, whatever the order written
        CHECK(split->groups[0].paths == std::vector<std::string>{"src/git/watcher.cpp", "tests/watcher_tests.cpp"});
        CHECK(split->groups[1].paths == std::vector<std::string>{"src/ui/Theme.qml"});
        CHECK(split->unassigned.empty());
        CHECK_FALSE(split->groups[0].onlyTests);
        // F9, F1 again, docs/missing.md, the third group; the path of F2 written twice is the same file
        CHECK(split->discarded == 4);
    }

    SECTION("a group of tests alone is pointed out")
    {
        const auto split = CommitSplitter::parse("VERDICT: split\nGROUP 1: F1, F2 | code\nGROUP 2: F3 | tests\nWHY: x y z\n", p);
        REQUIRE(split.has_value());
        CHECK_FALSE(split->groups[0].onlyTests);
        CHECK(split->groups[1].onlyTests);
    }

    SECTION("a split that leaves one group is not offered")
    {
        const auto split = CommitSplitter::parse("VERDICT: split\nGROUP 1: F1, F2, F3 | everything\nGROUP 2: F1 | again\n", p);
        REQUIRE(split.has_value());
        CHECK(split->verdict == Verdict::Unclear);
        CHECK(split->groups.empty());
        CHECK(split->unassigned.empty());
        CHECK(split->discarded == 2); // F1 placed twice, then an empty group
    }

    SECTION("together, with its reason; groups next to it contradict it")
    {
        const auto split = CommitSplitter::parse("VERDICT: together | the theme shows the watcher's state\nGROUP 1: F1 | x\n", p);
        REQUIRE(split.has_value());
        CHECK(split->verdict == Verdict::Together);
        CHECK(split->reason == "the theme shows the watcher's state");
        CHECK(split->groups.empty());
        CHECK(split->discarded == 1);
    }

    SECTION("no verdict, but two groups: a split; nothing in the format: malformed")
    {
        const auto split = CommitSplitter::parse("<think>hmm</think>GROUP A: F1 | a\nGROUP B: F2 | b\n", p);
        REQUIRE(split.has_value());
        CHECK(split->verdict == Verdict::Split);
        CHECK(CommitSplitter::parse("The changes look fine.", p).error().kind == ProviderError::Kind::MalformedResponse);
        CHECK(CommitSplitter::parse("  \n", p).error().kind == ProviderError::Kind::EmptyAnswer);
    }
}

TEST_CASE("Assess two commits locally: the grammar and the longer context go to the worker", "[unit][ai][split]")
{
    LocalGenerationInput input;
    input.task = AiTask::Split;
    input.pack = pack();
    input.worker = "/nonexistent/worker";
    // Without a worker nothing is prepared; the context added for the file list is still computed from the pack
    CHECK_FALSE(LocalCommitGenerator::prepare(input).has_value());
    CHECK(CommitSplitter::extraContextTokens(input.pack) > 272);
}
