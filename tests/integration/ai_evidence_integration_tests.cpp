#include "core/modules/ai/bl/commit_style_service.hpp"
#include "core/modules/ai/bl/staged_evidence_service.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace gf::ai::bo;
using gf::ai::bl::StagedEvidenceService;

namespace
{
    std::filesystem::path gitPath()
    {
        const auto discovered = gf::infra::git::GitDiscovery::discover();
        REQUIRE(discovered.has_value());
        return discovered->directBinaryPath.empty() ? discovered->discoveredInPath : discovered->directBinaryPath;
    }

    struct EvidenceRepo
    {
        std::filesystem::path root;
        gf::infra::git::NativeGitCommandExecutor executor{gitPath()};

        EvidenceRepo()
        {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            root = std::filesystem::temp_directory_path() / ("gf_ai_evidence_" + std::to_string(nonce));
            std::filesystem::create_directories(root);
            git({"init", "-b", "main"});
            git({"config", "user.name", "Evidence Test"});
            git({"config", "user.email", "evidence@example.invalid"});
            git({"config", "commit.gpgsign", "false"});
        }

        ~EvidenceRepo()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        std::string git(std::vector<std::string> args, const bool mustSucceed = true)
        {
            const gf::git::bo::GitCommand command{.args = std::move(args), .workingDirectory = root,
                                                  .lockPolicy = gf::git::bo::GitLockPolicy::Standard};
            const auto result = executor.execute(command);
            REQUIRE(result.has_value());
            if (mustSucceed)
            {
                INFO(result->stderrBytes);
                REQUIRE(result->exitCode == 0);
            }
            return result->stdoutBytes;
        }

        void write(const std::string& path, const std::string& content) const
        {
            const auto file = root / path;
            std::filesystem::create_directories(file.parent_path());
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << content;
        }

        std::expected<EvidencePack, EvidenceError> evidence(EvidenceRequest request = {})
        {
            request.repository = root;
            return StagedEvidenceService(executor).build(request);
        }

        static bool mentions(const EvidencePack& pack, const std::string& text)
        {
            return pack.render().find(text) != std::string::npos;
        }
    };
} // namespace

TEST_CASE("Evidence reads the staged changes of a repository without commits", "[integration][ai][evidence]")
{
    EvidenceRepo repo;
    const auto empty = repo.evidence();
    REQUIRE_FALSE(empty.has_value());
    CHECK(empty.error().kind == EvidenceError::Kind::NothingStaged);

    repo.write("src/main.cpp", "int main()\n{\n    return 42;\n}\n");
    repo.git({"add", "src/main.cpp"});
    const auto pack = repo.evidence();
    REQUIRE(pack.has_value());
    CHECK(pack->header == "4\t0\tsrc/main.cpp\n");
    REQUIRE(pack->excerpts.size() == 1);
    CHECK(pack->excerpts[0].text == "+int main()\n+{\n+    return 42;\n+}");
    CHECK(pack->excerpts[0].newLine == 1);
    CHECK(pack->coverage.filesWithExcerpts == 1);
}

TEST_CASE("Evidence contains only staged lines and leaves index and worktree untouched", "[integration][ai][evidence]")
{
    EvidenceRepo repo;
    repo.write("notes.txt", "one\ntwo\nthree\n");
    repo.git({"add", "."});
    repo.git({"commit", "-m", "init"});

    repo.write("notes.txt", "one\nSTAGED\nthree\n");
    repo.git({"add", "notes.txt"});
    repo.write("notes.txt", "one\nSTAGED\nthree\nWORKTREE ONLY\n");
    repo.write("untracked.txt", "UNTRACKED\n");

    const std::string statusBefore = repo.git({"status", "--porcelain=v2"});
    const std::string indexBefore = repo.git({"ls-files", "--stage", "--debug"});
    const auto pack = repo.evidence();
    REQUIRE(pack.has_value());
    CHECK(EvidenceRepo::mentions(*pack, "+STAGED"));
    CHECK(EvidenceRepo::mentions(*pack, "-two"));
    CHECK_FALSE(EvidenceRepo::mentions(*pack, "WORKTREE ONLY"));
    CHECK_FALSE(EvidenceRepo::mentions(*pack, "UNTRACKED"));
    CHECK(repo.git({"status", "--porcelain=v2"}) == statusBefore);
    CHECK(repo.git({"ls-files", "--stage", "--debug"}) == indexBefore);

    // Same staging, same fingerprint; another staging, another one
    const auto again = repo.evidence();
    REQUIRE(again.has_value());
    CHECK(again->fingerprint == pack->fingerprint);
    repo.git({"add", "notes.txt"});
    const auto moved = repo.evidence();
    REQUIRE(moved.has_value());
    CHECK(moved->fingerprint != pack->fingerprint);
}

TEST_CASE("Evidence follows renames, keeps binaries as metadata and hides secrets", "[integration][ai][evidence]")
{
    EvidenceRepo repo;
    std::string body;
    for (int i = 0; i < 20; ++i) body += "line " + std::to_string(i) + "\n";
    repo.write("old/name.txt", body);
    repo.git({"add", "."});
    repo.git({"commit", "-m", "init"});

    std::filesystem::remove(repo.root / "old/name.txt");
    repo.write("new/name.txt", body + "appended\n");
    repo.write("assets/image.bin", std::string("\x00\x01\x02\xff", 4));
    repo.write("config/.env", "API_TOKEN=very-secret\n");
    repo.git({"add", "-A"});

    const auto pack = repo.evidence();
    REQUIRE(pack.has_value());
    CHECK(EvidenceRepo::mentions(*pack, "old/name.txt -> new/name.txt"));
    CHECK(EvidenceRepo::mentions(*pack, "+appended"));
    CHECK(EvidenceRepo::mentions(*pack, "-\t-\tassets/image.bin"));
    CHECK_FALSE(EvidenceRepo::mentions(*pack, ".env"));
    CHECK_FALSE(EvidenceRepo::mentions(*pack, "very-secret"));
    CHECK(EvidenceRepo::mentions(*pack, "1 file excluded"));
    CHECK(pack->coverage.changedFiles == 3);
    CHECK(pack->coverage.excludedFiles == 1);
    CHECK(pack->coverage.metadataOnlyFiles == 1);
    CHECK(pack->coverage.filesWithExcerpts == 1);
}

TEST_CASE("Evidence stops on unresolved conflicts", "[integration][ai][evidence]")
{
    EvidenceRepo repo;
    repo.write("f.txt", "base\n");
    repo.git({"add", "."});
    repo.git({"commit", "-m", "base"});
    repo.git({"checkout", "-b", "other"});
    repo.write("f.txt", "other\n");
    repo.git({"commit", "-am", "other"});
    repo.git({"checkout", "main"});
    repo.write("f.txt", "main\n");
    repo.git({"commit", "-am", "main"});
    repo.git({"merge", "other"}, false);

    const auto pack = repo.evidence();
    REQUIRE_FALSE(pack.has_value());
    CHECK(pack.error().kind == EvidenceError::Kind::UnresolvedConflicts);
}

TEST_CASE("Evidence of a mass change keeps a component summary and no excerpt", "[integration][ai][evidence]")
{
    EvidenceRepo repo;
    for (int i = 0; i < 30; ++i)
    {
        repo.write("module" + std::to_string(i % 3) + "/file" + std::to_string(i) + ".txt", "content " + std::to_string(i) + "\n");
    }
    repo.git({"add", "."});

    EvidenceRequest request;
    request.limits.maxFiles = 10;
    request.budgetTokens = 120; // the listing does not fit in a third of it
    const auto pack = repo.evidence(request);
    REQUIRE(pack.has_value());
    CHECK(pack->coverage.massChange);
    CHECK(pack->coverage.inventorySummarized);
    CHECK(pack->excerpts.empty());
    CHECK(pack->header.starts_with("30 files, 30 lines\n"));
    CHECK(pack->estimatedTokens <= 120);
}

TEST_CASE("Evidence of a commit matches the benchmark's view of it", "[integration][ai][evidence]")
{
    EvidenceRepo repo;
    repo.write("a.txt", "alpha\n");
    repo.git({"add", "."});
    repo.git({"commit", "-m", "root"});
    const std::string root = repo.git({"rev-parse", "HEAD"}).substr(0, 40);
    repo.write("a.txt", "alpha\nbeta\n");
    repo.git({"commit", "-am", "second"});
    const std::string second = repo.git({"rev-parse", "HEAD"}).substr(0, 40);

    const auto rootPack = repo.evidence(EvidenceRequest{.repository = {}, .commit = root});
    REQUIRE(rootPack.has_value());
    CHECK(rootPack->render() == "1\t0\ta.txt\na.txt\n+alpha\n");
    const auto secondPack = repo.evidence(EvidenceRequest{.repository = {}, .commit = second});
    REQUIRE(secondPack.has_value());
    CHECK(secondPack->render() == "1\t0\ta.txt\na.txt\n+beta\n");
    CHECK(secondPack->fingerprint == second + ".." + root); // the commit and the parent it is compared with
    CHECK(rootPack->fingerprint == root + "..");
}

TEST_CASE("Explain selection: a merge is compared with the parent the user chooses", "[integration][ai][explain]")
{
    EvidenceRepo repo;
    repo.write("a.txt", "one\ntwo\nthree\n");
    repo.git({"add", "."});
    repo.git({"commit", "-m", "root"});
    repo.git({"checkout", "-b", "side"});
    repo.write("side.txt", "from side\n");
    repo.git({"add", "."});
    repo.git({"commit", "-m", "side"});
    const std::string side = repo.git({"rev-parse", "HEAD"}).substr(0, 40);
    repo.git({"checkout", "main"});
    repo.write("a.txt", "one\nTWO\nthree\n");
    repo.git({"commit", "-am", "main"});
    const std::string mainTip = repo.git({"rev-parse", "HEAD"}).substr(0, 40);
    repo.git({"merge", "--no-ff", "-m", "merge side", "side"});
    const std::string merge = repo.git({"rev-parse", "HEAD"}).substr(0, 40);

    const StagedEvidenceService service(repo.executor);
    const auto parents = service.parents(repo.root, merge);
    REQUIRE(parents.has_value());
    REQUIRE(parents->size() == 2);
    CHECK((*parents)[0] == mainTip);
    CHECK((*parents)[1] == side);
    CHECK(service.parents(repo.root, mainTip).value().size() == 1);

    // First parent by default: what the merge brought in from the side branch
    const auto first = repo.evidence(EvidenceRequest{.repository = {}, .commit = merge});
    REQUIRE(first.has_value());
    CHECK(first->header == "1\t0\tside.txt\n");
    CHECK(first->fingerprint == merge + ".." + mainTip);
    // Against the second parent (a short id is enough): what main had that side did not
    const auto second = repo.evidence(EvidenceRequest{.repository = {}, .commit = merge, .parent = side.substr(0, 8)});
    REQUIRE(second.has_value());
    CHECK(EvidenceRepo::mentions(*second, "+TWO"));
    CHECK_FALSE(EvidenceRepo::mentions(*second, "side.txt"));
    CHECK(second->fingerprint == merge + ".." + side);

    // Not a parent of the commit, not an id, not a commit of the repository
    CHECK(repo.evidence(EvidenceRequest{.repository = {}, .commit = merge, .parent = merge}).error().kind
          == EvidenceError::Kind::SelectionNotFound);
    CHECK(repo.evidence(EvidenceRequest{.repository = {}, .commit = "--output=/tmp/x"}).error().kind
          == EvidenceError::Kind::SelectionNotFound);
    CHECK(repo.evidence(EvidenceRequest{.repository = {}, .commit = "HEAD"}).error().kind == EvidenceError::Kind::SelectionNotFound);
    CHECK(repo.evidence(EvidenceRequest{.repository = {}, .commit = std::string(40, 'a')}).error().kind
          == EvidenceError::Kind::SelectionNotFound);
}

TEST_CASE("Explain selection: one block of the staging, of the changes not staged or of a commit", "[integration][ai][explain]")
{
    EvidenceRepo repo;
    std::string lines;
    for (int i = 1; i <= 30; ++i) lines += "line " + std::to_string(i) + "\n";
    repo.write("f.txt", lines);
    repo.write("other.txt", "other\n");
    repo.git({"add", "."});
    repo.git({"commit", "-m", "root"});

    // Two far apart staged changes, another staged file, and a change not staged
    std::string staged = lines;
    staged.replace(staged.find("line 3\n"), 7, "LINE 3\n");
    staged.replace(staged.find("line 25\n"), 8, "LINE 25\n");
    repo.write("f.txt", staged);
    repo.write("other.txt", "OTHER\n");
    repo.git({"add", "."});
    std::string worktree = staged;
    worktree.replace(worktree.find("line 12\n"), 8, "WORKTREE 12\n");
    repo.write("f.txt", worktree);
    const std::string indexBefore = repo.git({"ls-files", "--stage", "--debug"});

    // The viewer showed the first staged block with 5 lines of context: only its changed line is read
    EvidenceRequest first{.repository = {}, .commit = {}};
    first.paths = {"f.txt"};
    first.hunk = HunkSelector{.oldStart = 1, .oldCount = 8, .newStart = 1, .newCount = 8};
    const auto pack = repo.evidence(first);
    REQUIRE(pack.has_value());
    CHECK(pack->header == "1\t1\tf.txt\n");
    REQUIRE(pack->excerpts.size() == 1);
    CHECK(pack->excerpts[0].text == "-line 3\n+LINE 3");
    CHECK(pack->excerpts[0].newLine == 3);
    CHECK_FALSE(EvidenceRepo::mentions(*pack, "LINE 25"));
    CHECK_FALSE(EvidenceRepo::mentions(*pack, "OTHER"));
    CHECK_FALSE(EvidenceRepo::mentions(*pack, "WORKTREE"));

    // The same block, not staged: the change of the working tree only
    EvidenceRequest unstaged = first;
    unstaged.unstaged = true;
    unstaged.hunk = HunkSelector{.oldStart = 9, .oldCount = 7, .newStart = 9, .newCount = 7};
    const auto worktreePack = repo.evidence(unstaged);
    REQUIRE(worktreePack.has_value());
    REQUIRE(worktreePack->excerpts.size() == 1);
    CHECK(worktreePack->excerpts[0].text == "-line 12\n+WORKTREE 12");
    CHECK_FALSE(EvidenceRepo::mentions(*worktreePack, "LINE 3"));
    CHECK(worktreePack->fingerprint != pack->fingerprint);

    // The working tree is never read whole, and a block that is gone is reported as such
    EvidenceRequest whole{.repository = {}, .commit = {}};
    whole.unstaged = true;
    CHECK(repo.evidence(whole).error().kind == EvidenceError::Kind::GitFailed);
    EvidenceRequest gone = first;
    gone.hunk = HunkSelector{.oldStart = 14, .oldCount = 3, .newStart = 14, .newCount = 3};
    CHECK(repo.evidence(gone).error().kind == EvidenceError::Kind::SelectionNotFound);

    // Nothing was written by the reads: index and working tree as before
    CHECK(repo.git({"ls-files", "--stage", "--debug"}) == indexBefore);
    CHECK(repo.git({"diff", "--name-only"}) == "f.txt\n");

    // A block of a commit
    repo.git({"commit", "-m", "staged"});
    const std::string commit = repo.git({"rev-parse", "HEAD"}).substr(0, 40);
    EvidenceRequest ofCommit{.repository = {}, .commit = commit};
    ofCommit.paths = {"f.txt"};
    ofCommit.hunk = HunkSelector{.oldStart = 22, .oldCount = 7, .newStart = 22, .newCount = 7};
    const auto commitPack = repo.evidence(ofCommit);
    REQUIRE(commitPack.has_value());
    REQUIRE(commitPack->excerpts.size() == 1);
    CHECK(commitPack->excerpts[0].text == "-line 25\n+LINE 25");
    CHECK(commitPack->coverage.changedFiles == 1);

}

TEST_CASE("Commit style reads the recent history and skips merges and fixups", "[integration][ai][style]")
{
    EvidenceRepo repo;
    gf::ai::bl::CommitStyleService style(repo.executor);
    const auto empty = style.profile(repo.root, "HEAD", {});
    REQUIRE(empty.has_value());
    CHECK(empty->sampledCommits == 0);

    for (int i = 0; i < 4; ++i)
    {
        repo.write("src/git/file" + std::to_string(i) + ".cpp", "int v = " + std::to_string(i) + ";\n");
        repo.git({"add", "."});
        repo.git({"commit", "-m", "feat(git): add file " + std::to_string(i), "-m", "Body."});
    }
    repo.write("src/git/file0.cpp", "int v = 10;\n");
    repo.git({"commit", "-am", "fixup! feat(git): add file 0"});

    const auto profile = style.profile(repo.root, "HEAD", {"src/git/file9.cpp"});
    REQUIRE(profile.has_value());
    CHECK(profile->sampledCommits == 4);
    CHECK(profile->conventionalCommits == 4);
    CHECK(profile->expectBody);
    CHECK(profile->expectScope);
    CHECK(profile->suggestedScope == "git");
    CHECK(profile->language == "");
}
