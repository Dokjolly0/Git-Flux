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
    CHECK(secondPack->fingerprint == second);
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
