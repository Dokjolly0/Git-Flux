#include <catch2/catch_test_macros.hpp>

#include "core/modules/ai/bl/evidence_diff_parser.hpp"
#include "core/modules/ai/bl/evidence_path_policy.hpp"
#include "core/modules/ai/bl/evidence_selector.hpp"
#include "core/modules/ai/bl/staged_evidence_service.hpp"
#include "core/modules/ai/bl/token_estimator.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <vector>

using namespace gf::ai::bl;
using namespace gf::ai::bo;
using namespace std::string_literals;

namespace
{
    ChangedFile changed(std::string path, const std::uint64_t added, const std::uint64_t removed,
                        const EvidencePathKind kind = EvidencePathKind::Evidence)
    {
        ChangedFile file;
        file.path = path;
        file.displayPath = std::move(path);
        file.added = added;
        file.removed = removed;
        file.kind = kind;
        return file;
    }

    EvidenceExcerpt excerpt(const std::size_t fileIndex, const std::uint32_t id, std::string text)
    {
        EvidenceExcerpt e;
        e.fileIndex = fileIndex;
        e.id = id;
        e.text = std::move(text);
        return e;
    }

    /// Scripted git: answers by the kind of command, counts the calls.
    class ScriptedGit final : public gf::git::ports::IGitCommandExecutor
    {
    public:
        std::vector<std::string> rawOutputs; // successive `--raw` answers (the last one repeats)
        std::string numstat;
        std::string patch;
        std::string head = "0123456789abcdef0123456789abcdef01234567\n";
        int rawCalls = 0;
        int patchCalls = 0;

        using IGitCommandExecutor::execute;

        std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
        execute(const gf::git::bo::GitCommand& command, std::stop_token) override
        {
            const auto has = [&command](const std::string& arg) { return std::ranges::find(command.args, arg) != command.args.end(); };
            gf::git::bo::GitProcessResult result;
            result.exitCode = 0;
            std::string out;
            if (has("rev-parse")) out = head;
            else if (has("--raw")) out = rawOutputs[std::min<std::size_t>(rawCalls++, rawOutputs.size() - 1)];
            else if (has("--numstat")) out = numstat;
            else if (has("-p"))
            {
                ++patchCalls;
                out = patch;
            }
            if (command.onStdoutChunk)
            {
                command.onStdoutChunk(out);
            }
            if (command.captureStdout) result.stdoutBytes = out;
            return result;
        }
    };

    const std::string kPatch =
        "diff --git a/src/a.cpp b/src/a.cpp\n"
        "index 1111111..2222222 100644\n"
        "--- a/src/a.cpp\n"
        "+++ b/src/a.cpp\n"
        "@@ -1,2 +1,2 @@\n"
        " int a = 0;\n"
        "-int b = 1;\n"
        "+int b = 2;\n";
} // namespace

TEST_CASE("TokenEstimator charges words, digits, symbols and spaces like the Qwen3 pieces", "[unit][ai][evidence]")
{
    CHECK(TokenEstimator::estimate("") == 0);
    CHECK(TokenEstimator::estimate("hello") == 1);
    CHECK(TokenEstimator::estimate(" hello") == 1);                 // one leading space joins the word
    CHECK(TokenEstimator::estimate("quietElapsed") == 2);           // 12 letters
    CHECK(TokenEstimator::estimate("2024") == 4);                   // one token per digit
    CHECK(TokenEstimator::estimate("||") == 1);
    CHECK(TokenEstimator::estimate("::") == 1);
    CHECK(TokenEstimator::estimate("--------") == 3);               // 1 + 8 / 4
    CHECK(TokenEstimator::estimate("    x") == 2);                  // "   " then " x"
    CHECK(TokenEstimator::estimate("a\n\nb") == 3);
    CHECK(TokenEstimator::estimate("don't") == 2);                  // "don" + "'t"
    CHECK(TokenEstimator::estimate("perché") == 1);                 // characters, not bytes
    CHECK(TokenEstimator::estimate("+    if (quietElapsed || maxWindowElapsed)") == 11);

    // Never less than the pieces it is made of, and growing with the text
    const std::string line = "+        m_pendingByRepo.find(key);";
    CHECK(TokenEstimator::estimate(line + "\n" + line) >= 2 * TokenEstimator::estimate(line));
}

TEST_CASE("EvidenceDiffParser reads numstat records, renames and binaries", "[unit][ai][evidence]")
{
    const std::string raw = "3\t1\tsrc/a.cpp\0"s "-\t-\tassets/logo.png\0"s "0\t0\t\0old/name.hpp\0new/name.hpp\0"s;
    const auto files = EvidenceDiffParser::parseNumstat(raw);
    REQUIRE(files.has_value());
    REQUIRE(files->size() == 3);
    CHECK((*files)[0].displayPath == "src/a.cpp");
    CHECK((*files)[0].changedLines() == 4);
    CHECK((*files)[1].isBinary());
    CHECK((*files)[1].changedLines() == 0);
    CHECK((*files)[2].path == "new/name.hpp");
    CHECK((*files)[2].oldPath == "old/name.hpp");
    CHECK((*files)[2].displayPath == "old/name.hpp -> new/name.hpp");

    CHECK_FALSE(EvidenceDiffParser::parseNumstat("3\t1\tsrc/a.cpp").has_value()); // unterminated
    CHECK_FALSE(EvidenceDiffParser::parseNumstat("x\t1\ta\0"s).has_value());
    CHECK(EvidenceDiffParser::parseNumstat("")->empty());
}

TEST_CASE("EvidenceDiffParser reads raw records with their status", "[unit][ai][evidence]")
{
    const std::string raw = ":100644 100644 aaa bbb M\0src/a.cpp\0"s ":100644 100644 aaa bbb R087\0old.cpp\0new.cpp\0"s
                            ":100644 100644 aaa bbb U\0conflict.txt\0"s;
    const auto entries = EvidenceDiffParser::parseRaw(raw);
    REQUIRE(entries.has_value());
    REQUIRE(entries->size() == 3);
    CHECK((*entries)[0].status == 'M');
    CHECK((*entries)[1].status == 'R');
    CHECK((*entries)[1].path == "new.cpp");
    CHECK((*entries)[2].status == 'U');
    CHECK_FALSE(EvidenceDiffParser::parseRaw("garbage\0"s).has_value());
}

TEST_CASE("EvidenceDiffParser cuts changed lines into excerpts with their line numbers", "[unit][ai][evidence]")
{
    const std::string longLine(330, 'x');
    const std::string section =
        "diff --git a/f.cpp b/f.cpp\n"
        "--- a/f.cpp\n"
        "+++ b/f.cpp\n"
        "@@ -10,4 +10,5 @@ void f()\n"
        " context\n"
        "-old one\n"
        "+new one\n"
        "+new two\n"
        " context\n"
        "+\n"                     // an empty added line ends the run and is not evidence
        "+" + longLine + "\n"     // too long to be evidence
        "@@ -40,2 +41,2 @@\n"
        "-gone\n"
        "\\ No newline at end of file\n"
        "+here\n";
    const auto list = EvidenceDiffParser::excerpts(section, 7);
    REQUIRE(list.size() == 3);

    CHECK(list[0].text == "-old one\n+new one\n+new two");
    CHECK(list[0].fileIndex == 7);
    CHECK(list[0].id == 0);
    CHECK(list[0].oldLine == 11);
    CHECK(list[0].newLine == 11);
    CHECK(list[0].removedLines == 1);
    CHECK(list[0].addedLines == 2);

    CHECK(list[1].text == "-gone"); // the "\ No newline" marker ends the run
    CHECK(list[1].oldLine == 40);
    CHECK(list[1].newLine == 0);
    CHECK(list[2].text == "+here");
    CHECK(list[2].newLine == 41);
    CHECK(list[2].id == 2);

    // A run never passes 320 characters: the next line starts a new excerpt
    std::string many = "diff --git a/g b/g\n@@ -1,0 +1,10 @@\n";
    for (int i = 0; i < 10; ++i) many += "+" + std::string(49, static_cast<char>('a' + i)) + "\n";
    const auto cut = EvidenceDiffParser::excerpts(many, 0);
    REQUIRE(cut.size() == 2);
    CHECK(std::ranges::count(cut[0].text, '\n') == 5); // 6 lines of 50 characters
    CHECK(cut[1].newLine == 7);

    CHECK(EvidenceDiffParser::excerpts("diff --git a/b b/b\nBinary files differ\n", 0).empty());
    CHECK(EvidenceDiffParser::splitSections(kPatch + kPatch).size() == 2);
    CHECK(EvidenceDiffParser::splitSections("").empty());
}

TEST_CASE("EvidencePathPolicy excludes secrets and keeps generated files as metadata", "[unit][ai][evidence]")
{
    CHECK(EvidencePathPolicy::classify("src/main.cpp") == EvidencePathKind::Evidence);
    CHECK(EvidencePathPolicy::classify("docs/environment.md") == EvidencePathKind::Evidence);
    CHECK(EvidencePathPolicy::classify(".env") == EvidencePathKind::Excluded);
    CHECK(EvidencePathPolicy::classify("config/.env.production") == EvidencePathKind::Excluded);
    CHECK(EvidencePathPolicy::classify("home/.ssh/id_rsa") == EvidencePathKind::Excluded);
    CHECK(EvidencePathPolicy::classify("certs/Server.PEM") == EvidencePathKind::Excluded);
    CHECK(EvidencePathPolicy::classify("keys/signing.key") == EvidencePathKind::Excluded);
    CHECK(EvidencePathPolicy::classify("third_party/vendor/lib.c") == EvidencePathKind::MetadataOnly);
    CHECK(EvidencePathPolicy::classify("web/node_modules/x/index.js") == EvidencePathKind::MetadataOnly);
    CHECK(EvidencePathPolicy::classify("Cargo.lock") == EvidencePathKind::MetadataOnly);
    CHECK(EvidencePathPolicy::classify("web/package-lock.json") == EvidencePathKind::MetadataOnly);
    CHECK(EvidencePathPolicy::classify("web/yarn.lock") == EvidencePathKind::MetadataOnly);
    CHECK(EvidencePathPolicy::classify("dist/app.min.js") == EvidencePathKind::MetadataOnly);
    CHECK(EvidencePathPolicy::classify("api/service.pb.go") == EvidencePathKind::MetadataOnly);

    ChangedFile renamed = changed("docs/notes.txt", 0, 0);
    renamed.oldPath = "secrets/.env";
    CHECK(EvidencePathPolicy::classify(renamed) == EvidencePathKind::Excluded);
}

TEST_CASE("EvidenceSelector shows prose after code, and only then", "[unit][ai][evidence]")
{
    // Task 7.9: a document added first ("the 8B enters the catalog") was credited to a commit that only pinned URLs
    std::vector<ChangedFile> files{changed("docs/plan.md", 2, 0), changed("NOTES.TXT", 1, 0), changed("src/catalog.cpp", 1, 1)};
    const std::vector<std::vector<EvidenceExcerpt>> candidates{
        {excerpt(0, 0, "+The 8B enters the catalog."), excerpt(0, 1, "+Release v3.")},
        {excerpt(1, 0, "+note")},
        {excerpt(2, 0, "-.version = \"2\",\n+.version = \"3\",")},
    };
    const auto pack = EvidenceSelector::select(files, candidates, 3072);
    REQUIRE(pack.excerpts.size() == 4);
    CHECK(pack.files[pack.excerpts[0].fileIndex].path == "src/catalog.cpp");
    CHECK(pack.files[pack.excerpts[1].fileIndex].path == "docs/plan.md"); // prose keeps its own order
    CHECK(pack.files[pack.excerpts[3].fileIndex].path == "NOTES.TXT");
    CHECK(pack.header.starts_with("2\t0\tdocs/plan.md\n")); // the inventory is unchanged

    // Only documentation: nothing moves
    files.pop_back();
    const auto docs = EvidenceSelector::select(files, {candidates[0], candidates[1]}, 3072);
    REQUIRE(docs.excerpts.size() == 3);
    CHECK(docs.files[docs.excerpts[0].fileIndex].path == "docs/plan.md");

    // A tight budget trims prose before code
    const std::size_t tight = TokenEstimator::estimate(pack.render()) - 2;
    const auto trimmed = EvidenceSelector::select({changed("docs/plan.md", 2, 0), changed("NOTES.TXT", 1, 0),
                                                   changed("src/catalog.cpp", 1, 1)}, candidates, tight);
    REQUIRE_FALSE(trimmed.excerpts.empty());
    CHECK(trimmed.files[trimmed.excerpts[0].fileIndex].path == "src/catalog.cpp");
}

TEST_CASE("EvidenceSelector rotates across files and writes each path once", "[unit][ai][evidence]")
{
    std::vector<ChangedFile> files{changed("a.cpp", 3, 0), changed("b.cpp", 2, 0)};
    const std::string words = " alpha beta gamma delta epsilon zeta eta theta iota kappa";
    const std::vector<std::vector<EvidenceExcerpt>> candidates{
        {excerpt(0, 0, "+a one" + words), excerpt(0, 1, "+a two" + words), excerpt(0, 2, "+a three" + words)},
        {excerpt(1, 0, "+b one" + words), excerpt(1, 1, "+b two" + words)},
    };
    const auto pack = EvidenceSelector::select(files, candidates, 3072);
    CHECK(pack.header == "3\t0\ta.cpp\n2\t0\tb.cpp\n");
    CHECK(pack.render() == pack.header + "a.cpp\n+a one" + words + "\n--\n+a two" + words + "\n--\n+a three" + words
                               + "\nb.cpp\n+b one" + words + "\n--\n+b two" + words + "\n");
    CHECK(pack.coverage.changedFiles == 2);
    CHECK(pack.coverage.filesWithExcerpts == 2);
    CHECK(pack.coverage.candidateExcerpts == 5);
    CHECK(pack.coverage.selectedExcerpts == 5);
    CHECK(pack.estimatedTokens == TokenEstimator::estimate(pack.render()));

    // A tight budget keeps the first round of every file before any second excerpt
    const std::size_t tight = TokenEstimator::estimate(pack.header) + TokenEstimator::estimate("a.cpp\n+a one" + words + "\n")
        + TokenEstimator::estimate("b.cpp\n+b one" + words + "\n") + 3;
    REQUIRE(TokenEstimator::estimate(pack.header) <= tight / 3); // the listing still fits
    const auto small = EvidenceSelector::select(files, candidates, tight);
    REQUIRE(small.excerpts.size() == 2);
    CHECK(small.excerpts[0].text == "+a one" + words);
    CHECK(small.excerpts[1].text == "+b one" + words);
    CHECK(small.estimatedTokens <= tight);
}

TEST_CASE("EvidenceSelector hides excluded files and summarizes a large inventory", "[unit][ai][evidence]")
{
    std::vector<ChangedFile> files{changed("src/a.cpp", 1, 0), changed(".env", 2, 0, EvidencePathKind::Excluded),
                                   changed("yarn.lock", 40, 2, EvidencePathKind::MetadataOnly)};
    const std::vector<std::vector<EvidenceExcerpt>> candidates{
        {excerpt(0, 0, "+int a;")}, {excerpt(1, 0, "+TOKEN=abc")}, {excerpt(2, 0, "+lock")}};
    const auto pack = EvidenceSelector::select(files, candidates, 3072);
    const std::string text = pack.render();
    CHECK(text.find(".env") == std::string::npos);
    CHECK(text.find("TOKEN") == std::string::npos);
    CHECK(text.find("+lock") == std::string::npos);
    CHECK(text.find("40\t2\tyarn.lock") != std::string::npos);
    CHECK(text.find("1 file excluded") != std::string::npos);
    CHECK(pack.coverage.excludedFiles == 1);
    CHECK(pack.coverage.metadataOnlyFiles == 1);
    CHECK(pack.coverage.filesWithExcerpts == 1);

    std::vector<ChangedFile> many;
    for (int i = 0; i < 400; ++i) many.push_back(changed(std::format("module{}/file_{}.cpp", i % 12, i), 10 + i, 1));
    bool summarized = false;
    const std::string header = EvidenceSelector::header(many, 3072, summarized);
    CHECK(summarized);
    CHECK(header.starts_with("400 files, "));
    CHECK(header.find("\nmodule3 34 files") != std::string::npos); // the busiest folder comes first
    CHECK(TokenEstimator::estimate(header) <= 3072 / 12);
}

TEST_CASE("StagedEvidenceService refuses an empty or conflicted staging and a staging that moved", "[unit][ai][evidence]")
{
    EvidenceRequest request;
    request.repository = "/repo";
    {
        ScriptedGit git;
        git.rawOutputs = {""};
        const auto result = StagedEvidenceService(git).build(request);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().kind == EvidenceError::Kind::NothingStaged);
    }
    {
        ScriptedGit git;
        git.rawOutputs = {":100644 100644 a b U\0f.txt\0"s};
        const auto result = StagedEvidenceService(git).build(request);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().kind == EvidenceError::Kind::UnresolvedConflicts);
        CHECK(git.patchCalls == 0);
    }
    {
        ScriptedGit git;
        git.rawOutputs = {":100644 100644 a b M\0src/a.cpp\0"s, ":100644 100644 a c M\0src/a.cpp\0"s};
        git.numstat = "1\t1\tsrc/a.cpp\0"s;
        git.patch = kPatch;
        const auto result = StagedEvidenceService(git).build(request);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().kind == EvidenceError::Kind::StagingChanged);
    }
    {
        ScriptedGit git;
        git.rawOutputs = {":100644 100644 a b M\0src/a.cpp\0"s};
        git.numstat = "1\t1\tsrc/a.cpp\0"s;
        git.patch = kPatch;
        const auto result = StagedEvidenceService(git).build(request);
        REQUIRE(result.has_value());
        CHECK(result->fingerprint.size() == 16);
        REQUIRE(result->excerpts.size() == 1);
        CHECK(result->excerpts[0].text == "-int b = 1;\n+int b = 2;");
    }
}

TEST_CASE("StagedEvidenceService keeps only the inventory past the ceilings", "[unit][ai][evidence]")
{
    ScriptedGit git;
    git.rawOutputs = {":100644 100644 a b M\0src/a.cpp\0"s};
    git.numstat = "1\t1\tsrc/a.cpp\0"s;
    git.patch = kPatch;

    EvidenceRequest request;
    request.repository = "/repo";
    request.limits.maxPatchBytes = 20; // the patch is longer
    auto result = StagedEvidenceService(git).build(request);
    REQUIRE(result.has_value());
    CHECK(result->coverage.massChange);
    CHECK(result->excerpts.empty());
    CHECK(result->header == "1\t1\tsrc/a.cpp\n");

    request.limits = EvidenceLimits{};
    request.limits.maxChangedLines = 1; // 2 changed lines: the patch is never read
    git.patchCalls = 0;
    result = StagedEvidenceService(git).build(request);
    REQUIRE(result.has_value());
    CHECK(result->coverage.massChange);
    CHECK(git.patchCalls == 0);
}

TEST_CASE("EvidenceSelector takes pinned excerpts first and lists what it left out", "[unit][ai][evidence]")
{
    std::vector<ChangedFile> files{changed("a.cpp", 3, 0), changed("b.cpp", 2, 0)};
    const std::string words = " alpha beta gamma delta epsilon zeta eta theta iota kappa";
    const std::vector<std::vector<EvidenceExcerpt>> candidates{
        {excerpt(0, 0, "+a one" + words), excerpt(0, 1, "+a two" + words), excerpt(0, 2, "+a three" + words)},
        {excerpt(1, 0, "+b one" + words), excerpt(1, 1, "+b two" + words)},
    };
    const auto all = EvidenceSelector::select(files, candidates, 3072);
    const std::size_t tight = TokenEstimator::estimate(all.header) + TokenEstimator::estimate("a.cpp\n+a one" + words + "\n")
        + TokenEstimator::estimate("b.cpp\n+b one" + words + "\n") + 3;

    const auto plain = EvidenceSelector::select(files, candidates, tight);
    CHECK(plain.pinned.empty());
    REQUIRE(plain.omittedExcerpts.size() == 3);
    CHECK(plain.omittedExcerpts[0].text == "+a two" + words);
    CHECK(plain.omittedExcerpts[2].text == "+b two" + words);

    // Pinning b's second excerpt keeps it and gives up the last of the rotation
    const auto pinned = EvidenceSelector::select(files, candidates, tight, {ExcerptRef{.path = "b.cpp", .id = 1},
                                                                            ExcerptRef{.path = "b.cpp", .id = 9}});
    REQUIRE(pinned.pinned.size() == 1);
    CHECK(pinned.pinned[0] == ExcerptRef{.path = "b.cpp", .id = 1});
    REQUIRE(pinned.excerpts.size() == 2);
    CHECK(pinned.excerpts[0].text == "+b two" + words);
    CHECK(pinned.excerpts[1].text == "+a one" + words);
    CHECK(std::ranges::none_of(pinned.omittedExcerpts, [](const auto& e) { return e.fileIndex == 1 && e.id == 1; }));
    CHECK(pinned.estimatedTokens <= tight);

    // Two excerpts of one file stay in diff order whatever the selection order
    const auto ordered = EvidenceSelector::select(files, candidates, 3072, {ExcerptRef{.path = "a.cpp", .id = 2}});
    CHECK(ordered.render().find("+a one") < ordered.render().find("+a three"));
}
