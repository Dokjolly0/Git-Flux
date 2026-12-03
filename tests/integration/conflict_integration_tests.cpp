#include "core/modules/git/bl/conflict_marker_parser.hpp"
#include "core/modules/git/bl/git_conflict_service.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/git/native/native_repository_git_ops.hpp"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <vector>

namespace
{
    struct ConflictTestSandbox
    {
        std::filesystem::path root;

        ConflictTestSandbox()
        {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            root = std::filesystem::temp_directory_path() / ("gf_conflict_integ_" + std::to_string(nonce));
            std::filesystem::create_directories(root);
        }

        ~ConflictTestSandbox()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        void writeFile(const std::string& relativePath, const std::string& content) const
        {
            const auto filePath = root / relativePath;
            std::filesystem::create_directories(filePath.parent_path());
            // Binary mode: keep exact LF line endings on Windows too
            std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
            ofs << content;
        }

        [[nodiscard]] std::string readFile(const std::string& relativePath) const
        {
            const auto filePath = root / relativePath;
            std::ifstream ifs(filePath, std::ios::binary);
            return std::string(std::istreambuf_iterator(ifs), std::istreambuf_iterator<char>());
        }
    };
} // namespace

TEST_CASE (
"NativeRepositoryGitOps and GitConflictService 3-way conflict extraction and resolution"
,
"[git][conflict][integration]"
)
 {
    auto gitDiscovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(gitDiscovery.has_value());
    const auto gitExe = gitDiscovery->directBinaryPath.empty()
                            ? gitDiscovery->discoveredInPath
                            : gitDiscovery->directBinaryPath;

    gf::infra::git::NativeGitCommandExecutor executor(gitExe);
    gf::infra::git::NativeRepositoryGitOps gitOps(executor);
    gf::git::bl::GitConflictService conflictService(gitOps);

    ConflictTestSandbox sandbox;

    // 1. Initialize Git repo
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"init", "-b", "main"},
        .workingDirectory = sandbox.root,
        .lockPolicy = gf::git::bo::GitLockPolicy::Standard
    })->exitCode == 0);

    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"config", "user.name", "Conflict Tester"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"config", "user.email", "conflict@gitflux.local"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    // Make line endings independent of the machine's global config (e.g. core.autocrlf=true on Windows)
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"config", "core.autocrlf", "false"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    // Initial commit
    sandbox.writeFile("conflict.txt", "line header\ncommon base content\nline footer\n");
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"add", "conflict.txt"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"commit", "-m", "Initial commit"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    // 2. Branch 'feature_branch' with divergent change
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"checkout", "-b", "feature_branch"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    sandbox.writeFile("conflict.txt", "line header\ntheirs feature branch content\nline footer\n");
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"commit", "-am", "Feature branch commit"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    // 3. Switch back to main and make conflicting change
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"checkout", "main"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    sandbox.writeFile("conflict.txt", "line header\nours main branch content\nline footer\n");
    REQUIRE(executor.execute(gf::git::bo::GitCommand{
        .args = {"commit", "-am", "Main branch commit"},
        .workingDirectory = sandbox.root
    })->exitCode == 0);

    // 4. Execute merge that triggers a conflict
    auto mergeRes = gitOps.mergeBranch(sandbox.root, {.sourceBranchOrCommit = "feature_branch"});
    REQUIRE(mergeRes.has_value());
    CHECK(mergeRes->status == gf::git::bo::MergeStatus::Conflict);
    REQUIRE_FALSE(mergeRes->conflictedFiles.empty());
    CHECK(mergeRes->conflictedFiles[0] == "conflict.txt");

    // The unmerged path is reported once, as conflicted (the WIP list opens the resolver on it)
    auto statusRes = gitOps.getWorkingTreeStatus(sandbox.root);
    REQUIRE(statusRes.has_value());
    REQUIRE(statusRes->conflictedFiles.size() == 1);
    CHECK(statusRes->conflictedFiles[0].path == "conflict.txt");
    CHECK(statusRes->conflictedFiles[0].kind == gf::git::bo::FileChangeKind::Conflicted);
    for (const auto& item : statusRes->unstagedFiles)
    {
        CHECK(item.path != "conflict.txt");
    }
    for (const auto& item : statusRes->stagedFiles)
    {
        CHECK(item.path != "conflict.txt");
    }

    // 5. Inspect using GitConflictService
    auto cFileRes = conflictService.getConflictFile(sandbox.root, "conflict.txt");
    REQUIRE(cFileRes.has_value());
    const auto& cFile = *cFileRes;
    CHECK(cFile.filePath == "conflict.txt");
    CHECK_FALSE(cFile.isBinary);
    REQUIRE(cFile.totalHunks() == 1);
    CHECK(cFile.hunks[0].oursContent.find("ours main branch content") != std::string::npos);
    CHECK(cFile.hunks[0].theirsContent.find("theirs feature branch content") != std::string::npos);

    // 6. Retrieve individual stages (1=base, 2=ours, 3=theirs)
    auto stage1 = conflictService.getFileStageContent(sandbox.root, "conflict.txt", 1);
    REQUIRE(stage1.has_value());
    CHECK(stage1->find("common base content") != std::string::npos);

    auto stage2 = conflictService.getFileStageContent(sandbox.root, "conflict.txt", 2);
    REQUIRE(stage2.has_value());
    CHECK(stage2->find("ours main branch content") != std::string::npos);

    auto stage3 = conflictService.getFileStageContent(sandbox.root, "conflict.txt", 3);
    REQUIRE(stage3.has_value());
    CHECK(stage3->find("theirs feature branch content") != std::string::npos);

    // 7. Guided conflict resolution
    auto hunks = cFile.hunks;
    hunks[0].isResolved = true;
    hunks[0].chosenSide = gf::git::bo::ConflictSide::Custom;
    hunks[0].customContent = "resolved combined content line\n";

    auto recRes = gf::git::bl::ConflictMarkerParser::reconstruct(cFile.fullContentWithMarkers, hunks);
    REQUIRE(recRes.has_value());
    std::string resolvedFileText = *recRes;
    CHECK(resolvedFileText == "line header\nresolved combined content line\nline footer\n");

    // 8. Apply conflict resolution with auto-stage
    auto applyRes = conflictService.applyConflictResolution(sandbox.root, {
        .filePath = "conflict.txt",
        .resolvedContent = resolvedFileText,
        .autoStage = true
    });
    REQUIRE(applyRes.has_value());

    // Verify file on disk
    CHECK(sandbox.readFile("conflict.txt") == resolvedFileText);

    // Verify working tree status: no residual conflicts, file staged
    auto wtStatus = gitOps.getWorkingTreeStatus(sandbox.root);
    REQUIRE(wtStatus.has_value());
    CHECK(wtStatus->conflictedFiles.empty());
    CHECK(wtStatus->stagedFiles.size() == 1);
    CHECK(wtStatus->stagedFiles[0].path == "conflict.txt");

    // 9. Conclude merge commit
    auto commitRes = gitOps.createCommit(sandbox.root, {.message = "Merge branch 'feature_branch' resolved"});
    REQUIRE(commitRes.has_value());
    CHECK_FALSE(commitRes->commitSha.empty());

    // Completely clean working tree
    auto cleanStatus = gitOps.getWorkingTreeStatus(sandbox.root);
    REQUIRE(cleanStatus.has_value());
    CHECK(cleanStatus->isClean());
}

TEST_CASE("Conflict hunks get their own base when the markers have none", "[git][conflict][integration]")
{
    auto gitDiscovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(gitDiscovery.has_value());
    gf::infra::git::NativeGitCommandExecutor executor(gitDiscovery->directBinaryPath.empty()
                                                          ? gitDiscovery->discoveredInPath
                                                          : gitDiscovery->directBinaryPath);
    gf::infra::git::NativeRepositoryGitOps ops(executor);

    ConflictTestSandbox sandbox;
    const auto& repo = sandbox.root;
    const auto git = [&](std::vector<std::string> args, const bool mustSucceed = true)
    {
        auto res = executor.execute(gf::git::bo::GitCommand{.args = std::move(args), .workingDirectory = repo});
        REQUIRE(res.has_value());
        if (mustSucceed)
        {
            INFO(res->stderrBytes);
            REQUIRE(res->exitCode == 0);
        }
    };
    const auto write = [&](const std::string& text)
    {
        std::ofstream(repo / "f.txt", std::ios::binary | std::ios::trunc) << text;
    };
    git({"init", "-b", "main"});
    git({"config", "user.name", "GitFlux TestBot"});
    git({"config", "user.email", "testbot@gitflux.local"});
    git({"config", "merge.conflictStyle", "merge"}); // markers without the base section
    write("top-base\n1\n2\n3\n4\n5\n6\n7\n8\nbottom-base\n");
    git({"add", "f.txt"});
    git({"commit", "-m", "base"});
    git({"checkout", "-b", "feature"});
    write("top-theirs\n1\n2\n3\n4\n5\n6\n7\n8\nbottom-theirs\n");
    git({"commit", "-am", "theirs"});
    git({"checkout", "main"});
    write("top-ours\n1\n2\n3\n4\n5\n6\n7\n8\nbottom-ours\n");
    git({"commit", "-am", "ours"});
    git({"merge", "feature"}, false); // conflicts

    auto file = ops.getConflictFile(repo, "f.txt");
    REQUIRE(file.has_value());
    REQUIRE(file->hunks.size() == 2);
    // The working file may use CRLF (core.autocrlf): the base follows the file's line endings
    const auto noCr = [](std::string text)
    {
        std::erase(text, '\r');
        return text;
    };
    const bool crlf = file->hunks[0].oursContent.ends_with("\r\n");
    CHECK(noCr(file->hunks[0].oursContent) == "top-ours\n");
    CHECK(noCr(file->hunks[0].baseContent) == "top-base\n");
    CHECK(noCr(file->hunks[1].baseContent) == "bottom-base\n"); // not the whole stage-1 file
    CHECK(noCr(file->hunks[1].theirsContent) == "bottom-theirs\n");
    CHECK(file->hunks[1].baseContent.ends_with("\r\n") == crlf);

    // A missing stage is empty content; a broken repository is an error, not an empty side
    CHECK(ops.getFileStageContent(repo, "no-such-file.txt", 1).value_or("x").empty());
}
