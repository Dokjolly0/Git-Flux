#include "support/viewmodel_test_prelude.hpp"

TEST_CASE (
"BranchListModel and CommitHistoryListModel MVVM representations"
,
"[viewmodel][models][branch][history]"
)
 {
    ensureQtApp();

    SECTION("BranchListModel handles branch roles and reset") {
        BranchListModel model;
        CHECK(model.rowCount() == 0);

        std::vector<gf::git::bo::GitBranch> branches = {
            gf::git::bo::GitBranch{
                .name = "main",
                .shortName = "main",
                .fullName = "refs/heads/main",
                .targetCommitSha = "aaaa1111",
                .upstream = "origin/main",
                .ahead = 2,
                .behind = 1,
                .isCurrent = true,
                .isDetached = false,
                .type = gf::git::bo::BranchType::Local
            },
            gf::git::bo::GitBranch{
                .name = "origin/feature",
                .shortName = "feature",
                .fullName = "refs/remotes/origin/feature",
                .targetCommitSha = "bbbb2222",
                .upstream = {},
                .ahead = 0,
                .behind = 0,
                .isCurrent = false,
                .isDetached = false,
                .type = gf::git::bo::BranchType::Remote
            }
        };

        model.setBranches(branches);
        REQUIRE(model.rowCount() == 2);

        auto idx0 = model.index(0);
        CHECK(model.data(idx0, BranchListModel::NameRole).toString() == "main");
        CHECK(model.data(idx0, BranchListModel::ShortNameRole).toString() == "main");
        CHECK(model.data(idx0, BranchListModel::IsCurrentRole).toBool() == true);
        CHECK(model.data(idx0, BranchListModel::IsRemoteRole).toBool() == false);
        CHECK(model.data(idx0, BranchListModel::UpstreamRole).toString() == "origin/main");
        CHECK(model.data(idx0, BranchListModel::AheadCountRole).toLongLong() == 2);
        CHECK(model.data(idx0, BranchListModel::BehindCountRole).toLongLong() == 1);
        CHECK(model.data(idx0, BranchListModel::TargetShaRole).toString() == "aaaa1111");

        auto idx1 = model.index(1);
        CHECK(model.data(idx1, BranchListModel::IsRemoteRole).toBool() == true);
        CHECK(model.data(idx1, BranchListModel::IsCurrentRole).toBool() == false);
    }

    SECTION("CommitHistoryListModel handles commit roles and reset") {
        CommitHistoryListModel model;
        CHECK(model.rowCount() == 0);

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "1234567890abcdef",
                .shortSha = "1234567",
                .parents = {"parent1", "parent2"},
                .authorName = "Author A",
                .authorEmail = "a@test.com",
                .authorDateIso = "2026-11-07T12:00:00Z",
                .subject = "Commit Subject",
                .body = "Commit Body",
                .refDecorations = {"HEAD -> main", "tag: v1.0"}
            }
        };

        model.setCommits(commits);
        REQUIRE(model.rowCount() == 1);

        auto idx0 = model.index(0);
        CHECK(model.data(idx0, CommitHistoryListModel::ShaRole).toString() == "1234567890abcdef");
        CHECK(model.data(idx0, CommitHistoryListModel::ShortShaRole).toString() == "1234567");
        CHECK(model.data(idx0, CommitHistoryListModel::SubjectRole).toString() == "Commit Subject");
        CHECK(model.data(idx0, CommitHistoryListModel::BodyRole).toString() == "Commit Body");
        CHECK(model.data(idx0, CommitHistoryListModel::AuthorNameRole).toString() == "Author A");
        CHECK(model.data(idx0, CommitHistoryListModel::AuthorEmailRole).toString() == "a@test.com");
        CHECK(model.data(idx0, CommitHistoryListModel::AuthorDateRole).toString() == "2026-11-07T12:00:00Z");

        auto decs = model.data(idx0, CommitHistoryListModel::DecorationsRole).toStringList();
        REQUIRE(decs.size() == 2);
        CHECK(decs[0] == "HEAD -> main");
        CHECK(decs[1] == "tag: v1.0");

        auto parents = model.data(idx0, CommitHistoryListModel::ParentsRole).toStringList();
        REQUIRE(parents.size() == 2);
        CHECK(parents[0] == "parent1");
        CHECK(parents[1] == "parent2");

        CHECK(model.maxLanes() >= 1);
        CHECK(model.data(idx0, CommitHistoryListModel::GraphLaneRole).toInt() == 0);
        CHECK_FALSE(model.data(idx0, CommitHistoryListModel::GraphColorRole).toString().isEmpty());
        CHECK(model.data(idx0, CommitHistoryListModel::IsMergeRole).toBool() == true);

        auto commitMap = model.getCommit(0);
        CHECK(commitMap["sha"].toString() == "1234567890abcdef");
        CHECK(commitMap["subject"].toString() == "Commit Subject");
        CHECK(commitMap["isMerge"].toBool() == true);
    }

    SECTION("CommitHistoryListModel avatar fallback to committer handle when author has full name") {
        CommitHistoryListModel model;

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "24b15a77bd443e57d0442722d32b37afac24c01c",
                .shortSha = "24b15a7",
                .parents = {"parent1"},
                .authorName = "Alex Violatto",
                .authorEmail = "octocat@example.com",
                .authorDateIso = "2026-10-28T14:29:51+01:00",
                .committerName = "octocat",
                .committerEmail = "octocat@example.com",
                .committerDateIso = "2026-10-31T23:33:08+01:00",
                .subject = "perf(transfer): pace data-channel sender",
                .body = "benchmark details",
                .refDecorations = {}
            }
        };

        model.setCommits(commits);
        REQUIRE(model.rowCount() == 1);

        auto idx = model.index(0);
        CHECK(model.data(idx, CommitHistoryListModel::AuthorNameRole).toString() == "Alex Violatto");
        CHECK(model.data(idx, CommitHistoryListModel::CommitterNameRole).toString() == "octocat");
        // The model stays offline until the setting reaches it: no remote avatar URLs
        CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString().isEmpty());
        CHECK(model.data(idx, CommitHistoryListModel::CommitterAvatarUrlRole).toString().isEmpty());

        // Online lookup without a remote: nothing is guessed from the names, the views show initials
        model.setOnlineAvatarLookup(true);
        CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString().isEmpty());

        // With a GitHub remote, the committer's handle names the GitHub account
        model.setAvatarSource(gf::desktop::services::avatarSourceForRemote(QStringLiteral("git@github.com:o/r.git"), nullptr));
        CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString() == "https://github.com/octocat.png?size=64");
        CHECK(model.data(idx, CommitHistoryListModel::CommitterAvatarUrlRole).toString() == "https://github.com/octocat.png?size=64");

        std::vector<gf::git::bo::GitCommitLogItem> fullNameCommits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "1e4ae7a000000000000000000000000000000000",
                .shortSha = "1e4ae7a",
                .parents = {"parent1"},
                .authorName = "Alex Violatto",
                .authorEmail = "octocat@example.com",
                .authorDateIso = "2026-11-10T09:56:48+01:00",
                .committerName = "Alex Violatto",
                .committerEmail = "octocat@example.com",
                .committerDateIso = "2026-11-10T09:56:48+01:00",
                .subject = "fix(desktop,git): prevent main-thread UI freeze",
                .body = "",
                .refDecorations = {}
            }
        };
        model.setCommits(fullNameCommits);
        REQUIRE(model.rowCount() == 1);
        auto idxFull = model.index(0);
        // Full names on both sides: no handle to go by
        CHECK(model.data(idxFull, CommitHistoryListModel::AuthorAvatarUrlRole).toString().isEmpty());
        CHECK(model.data(idxFull, CommitHistoryListModel::CommitterAvatarUrlRole).toString().isEmpty());
        model.setAvatarSource({});
        CHECK(model.data(idx, CommitHistoryListModel::IsMergeRole).toBool() == false);
    }

    SECTION("CommitHistoryListModel resolves the HEAD commit and looks up rows by SHA") {
        CommitHistoryListModel model;
        CHECK(model.headSha().isEmpty());

        // Attached HEAD: "HEAD -> <branch>"
        model.setCommits({
            gf::git::bo::GitCommitLogItem{.sha = "aaaa", .refDecorations = {"origin/main"}},
            gf::git::bo::GitCommitLogItem{.sha = "bbbb", .refDecorations = {"HEAD -> main", "tag: v1.0"}},
            gf::git::bo::GitCommitLogItem{.sha = "cccc"}
        });
        CHECK(model.headSha() == "bbbb");
        CHECK(model.indexOfSha("bbbb") == 1);
        CHECK(model.indexOfSha("cccc") == 2);
        CHECK(model.indexOfSha("missing") == -1);
        CHECK(model.indexOfSha("") == -1);

        // Detached HEAD: plain "HEAD"; remote HEAD pointers don't count
        model.setCommits({
            gf::git::bo::GitCommitLogItem{.sha = "aaaa", .refDecorations = {"origin/HEAD", "origin/main"}},
            gf::git::bo::GitCommitLogItem{.sha = "cccc", .refDecorations = {"HEAD"}}
        });
        CHECK(model.headSha() == "cccc");

        // The WIP row shifts real commits down by one
        model.setWip(true, 2);
        CHECK(model.indexOfSha("cccc") == 2);

        // HEAD not in the list (e.g. file history filter)
        model.setCommits({gf::git::bo::GitCommitLogItem{.sha = "dddd"}});
        CHECK(model.headSha().isEmpty());
    }

    SECTION("CommitHistoryListModel filters commits by message, author, or SHA") {
        CommitHistoryListModel model;

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "aaaa111122223333444455556666777788889999",
                .shortSha = "aaaa111",
                .authorName = "Alice Dev",
                .authorEmail = "alice@example.com",
                .subject = "feat(auth): implement oauth login"
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "bbbb111122223333444455556666777788889999",
                .shortSha = "bbbb111",
                .authorName = "Bob Coder",
                .authorEmail = "bob@example.com",
                .subject = "fix(memory): resolve heap buffer overflow"
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "cccc111122223333444455556666777788889999",
                .shortSha = "cccc111",
                .authorName = "Charlie Docs",
                .authorEmail = "charlie@example.com",
                .subject = "docs(readme): update build instructions"
            }
        };

        model.setCommits(commits);
        CHECK(model.totalCommitsCount() == 3);
        CHECK(model.rowCount() == 3);

        // Filter by subject keyword
        model.setSearchFilter("oauth");
        CHECK(model.rowCount() == 1);
        CHECK(model.data(model.index(0), CommitHistoryListModel::SubjectRole).toString().contains("oauth"));

        // Filter by author name (case-insensitive)
        model.setSearchFilter("bob");
        CHECK(model.rowCount() == 1);
        CHECK(model.data(model.index(0), CommitHistoryListModel::AuthorNameRole).toString() == "Bob Coder");

        // Filter by short SHA
        model.setSearchFilter("cccc");
        CHECK(model.rowCount() == 1);
        CHECK(model.data(model.index(0), CommitHistoryListModel::ShortShaRole).toString() == "cccc111");

        // Clear filter
        model.setSearchFilter("");
        CHECK(model.rowCount() == 3);
        CHECK(model.totalCommitsCount() == 3);
    }

    SECTION("CommitHistoryListModel isolates gh-pages and orphan branches in dedicated lanes") {
        CommitHistoryListModel model;

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "46be7d4111112222333344445555666677778888",
                .shortSha = "46be7d4",
                .parents = {"94b5697d5d17b77ba65be7b14767ea07e35347c8"},
                .authorName = "octocat",
                .authorEmail = "octocat@example.com",
                .authorDateIso = "2026-11-08T18:00:44Z",
                .subject = "feat(git): implement remote clone engine",
                .refDecorations = {"HEAD -> develop"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "2465a5b5a62988a6aba43096644e2a7b4284af1d",
                .shortSha = "2465a5b",
                .parents = {}, // Orphan commit
                .authorName = "GitHub Actions",
                .authorEmail = "actions@github.com",
                .authorDateIso = "2026-11-08T16:53:06Z",
                .subject = "deploy: build website",
                .refDecorations = {"origin/gh-pages"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "94b5697d5d17b77ba65be7b14767ea07e35347c8",
                .shortSha = "94b5697",
                .parents = {"root111122223333444455556666777788889999"},
                .authorName = "octocat",
                .authorEmail = "octocat@example.com",
                .authorDateIso = "2026-11-08T16:41:20Z",
                .subject = "feat(windows): add console for debugging",
                .refDecorations = {"origin/main"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "root111122223333444455556666777788889999",
                .shortSha = "root111",
                .parents = {},
                .authorName = "octocat",
                .authorEmail = "octocat@example.com",
                .authorDateIso = "2026-11-08T10:00:00Z",
                .subject = "Initial commit",
                .refDecorations = {}
            }
        };

        model.setCommits(commits);
        REQUIRE(model.rowCount() == 4);

        auto idxDevelop = model.index(0);
        auto idxGhPages = model.index(1);
        auto idxMain = model.index(2);
        auto idxRoot = model.index(3);

        // gh-pages must be identified as orphan
        CHECK(model.data(idxGhPages, CommitHistoryListModel::IsOrphanRole).toBool() == true);
        // develop, main and root must NOT be identified as orphan
        CHECK(model.data(idxDevelop, CommitHistoryListModel::IsOrphanRole).toBool() == false);
        CHECK(model.data(idxMain, CommitHistoryListModel::IsOrphanRole).toBool() == false);
        CHECK(model.data(idxRoot, CommitHistoryListModel::IsOrphanRole).toBool() == false);

        // gh-pages must be in Lane 0 (shifted to the left of the main trunk in Lane 1)
        int ghPagesLane = model.data(idxGhPages, CommitHistoryListModel::GraphLaneRole).toInt();
        int mainLane = model.data(idxMain, CommitHistoryListModel::GraphLaneRole).toInt();
        int developLane = model.data(idxDevelop, CommitHistoryListModel::GraphLaneRole).toInt();
        CHECK(ghPagesLane == 0);
        CHECK(mainLane == 1);
        CHECK(developLane == 1);
        CHECK(ghPagesLane < mainLane); // gh-pages is to the left of main

        // On the gh-pages row, Lane 1 must have a pass-through route (|) passing down for main
        auto routes = model.data(idxGhPages, CommitHistoryListModel::GraphRoutesRole).toList();
        REQUIRE(routes.size() == 1);
        auto r0 = routes[0].toMap();
        CHECK(r0["fromLane"].toInt() == 1);
        CHECK(r0["toLane"].toInt() == 1);
        CHECK(r0["type"].toInt() == 0); // straight pass-through route

        // Check structured decorations for gh-pages badge
        auto decs = model.data(idxGhPages, CommitHistoryListModel::StructuredDecorationsRole).toList();
        REQUIRE(decs.size() == 1);
        auto badge = decs[0].toMap();
        CHECK(badge["isOrphan"].toBool() == true);
        CHECK(badge["iconName"].toString() == "file-text"); // gh-pages badge
        CHECK(badge["label"].toString().contains("gh-pages"));
        CHECK(badge["bgColor"].toString() == "#2E1065");
        CHECK(badge["borderColor"].toString() == "#A855F7");
        CHECK(badge["fgColor"].toString() == "#E9D5FF");

        // Commit map checks
        auto commitMapGhPages = model.getCommit(1);
        CHECK(commitMapGhPages["isOrphan"].toBool() == true);
        CHECK(commitMapGhPages["graphLane"].toInt() == 0);
    }

    SECTION("CommitHistoryListModel renders stashes GitKraken-style without internal helper commits or merge lines")
    {
        CommitHistoryListModel model;

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "stash0_sha",
                .shortSha = "stash0s",
                .parents = {"base_sha", "idx_sha", "untracked_sha"},
                .authorName = "Developer",
                .authorEmail = "dev@test.com",
                .authorDateIso = "2026-11-18T12:05:00Z",
                .subject = "On main: my stashed work",
                .refDecorations = {"refs/stash"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "untracked_sha",
                .shortSha = "untr000",
                .parents = {},
                .authorName = "Developer",
                .authorEmail = "dev@test.com",
                .authorDateIso = "2026-11-18T12:05:00Z",
                .subject = "untracked files on main: base_sh base commit",
                .refDecorations = {}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "idx_sha",
                .shortSha = "idx0000",
                .parents = {"base_sha"},
                .authorName = "Developer",
                .authorEmail = "dev@test.com",
                .authorDateIso = "2026-11-18T12:05:00Z",
                .subject = "index on main: base_sh base commit",
                .refDecorations = {}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "base_sha",
                .shortSha = "base_sh",
                .parents = {"root_sha"},
                .authorName = "Developer",
                .authorEmail = "dev@test.com",
                .authorDateIso = "2026-11-18T11:00:00Z",
                .subject = "base commit",
                .refDecorations = {"HEAD -> main"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "root_sha",
                .shortSha = "root_sh",
                .parents = {},
                .authorName = "Developer",
                .authorEmail = "dev@test.com",
                .authorDateIso = "2026-11-18T10:00:00Z",
                .subject = "initial commit",
                .refDecorations = {}
            }
        };

        model.setCommits(commits);

        // Internal helper commits (index on ... and untracked files on ...) are stripped
        REQUIRE(model.rowCount() == 3);

        const auto idxStash = model.index(0);
        const auto idxBase = model.index(1);
        const auto idxRoot = model.index(2);

        CHECK(model.data(idxStash, CommitHistoryListModel::ShaRole).toString() == "stash0_sha");
        CHECK(model.data(idxStash, CommitHistoryListModel::IsStashRole).toBool() == true);
        CHECK(model.data(idxStash, CommitHistoryListModel::IsMergeRole).toBool() == false);
        CHECK(model.data(idxStash, CommitHistoryListModel::IsOrphanRole).toBool() == false);
        CHECK(model.data(idxStash, CommitHistoryListModel::StashSelectorRole).toString() == "stash@{0}");

        // Only base commit remains as parent
        const auto stashParents = model.data(idxStash, CommitHistoryListModel::ParentsRole).toStringList();
        REQUIRE(stashParents.size() == 1);
        CHECK(stashParents[0] == "base_sha");

        // Stash sits in a side lane off the main trunk (lane 1), while HEAD stays on lane 0
        const int stashLane = model.data(idxStash, CommitHistoryListModel::GraphLaneRole).toInt();
        const int baseLane = model.data(idxBase, CommitHistoryListModel::GraphLaneRole).toInt();
        CHECK(baseLane == 0);
        CHECK(stashLane == 1);
        CHECK(model.data(idxRoot, CommitHistoryListModel::GraphLaneRole).toInt() == 0);
        CHECK(model.data(idxStash, CommitHistoryListModel::GraphColorRole).toString() == "#F59E0B");

        // Stash route is dashed and base commit receives a dashed inbound curve from the stash lane
        const auto stashRoutes = model.data(idxStash, CommitHistoryListModel::GraphRoutesRole).toList();
        REQUIRE(stashRoutes.size() == 1);
        CHECK(stashRoutes[0].toMap()["dashed"].toBool() == true);
        CHECK(stashRoutes[0].toMap()["fromLane"].toInt() == stashLane);

        const auto baseRoutes = model.data(idxBase, CommitHistoryListModel::GraphRoutesRole).toList();
        bool foundDashedCurveToBase = false;
        for (const auto& rv : baseRoutes)
        {
            const auto rm = rv.toMap();
            if (rm["dashed"].toBool() && rm["fromLane"].toInt() == stashLane && rm["toLane"].toInt() == baseLane)
            {
                foundDashedCurveToBase = true;
            }
        }
        CHECK(foundDashedCurveToBase);

        // Structured badge is a stash badge, NOT a remote branch badge
        const auto decs = model.data(idxStash, CommitHistoryListModel::StructuredDecorationsRole).toList();
        REQUIRE(decs.size() == 1);
        CHECK(decs[0].toMap()["type"].toString() == "stash");
        CHECK(decs[0].toMap()["label"].toString() == "stash@{0}");
        CHECK(decs[0].toMap()["iconName"].toString() == "stash");

        // Adding WIP attaches WIP to HEAD (base_sha), not to the stash commit
        model.setWip(true, 2);
        REQUIRE(model.rowCount() == 4);
        CHECK(model.data(model.index(0), CommitHistoryListModel::ShaRole).toString() == "WIP");
        CHECK(model.data(model.index(0), CommitHistoryListModel::ParentsRole).toStringList() == QStringList{"base_sha"});
    }

    SECTION("CommitHistoryListModel computes reachable commit counts for branch tips in-memory") {
        CommitHistoryListModel model;

        // DAG:
        //   c0 (root) <- c1 (tag: v1.0) <- c3 <- c4 (HEAD -> main, origin/main)
        //             <- c2 (feature/x)  <-/
        //   g0 <- g1 (gh-pages)
        //   stash0 -> base c4
        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "stash0",
                .parents = {"c4"},
                .subject = "WIP on main",
                .refDecorations = {"refs/stash"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c4",
                .parents = {"c3"},
                .subject = "release prep",
                .refDecorations = {"HEAD -> main", "origin/main"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c3",
                .parents = {"c1", "c2"},
                .subject = "merge feature/x",
                .refDecorations = {}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c2",
                .parents = {"c0"},
                .subject = "feature work",
                .refDecorations = {"feature/x"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c1",
                .parents = {"c0"},
                .subject = "tagged commit",
                .refDecorations = {"tag: v1.0"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c0",
                .parents = {},
                .subject = "initial",
                .refDecorations = {}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "g1",
                .parents = {"g0"},
                .subject = "publish docs",
                .refDecorations = {"gh-pages"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "g0",
                .parents = {},
                .subject = "init gh-pages",
                .refDecorations = {}
            }
        };

        model.setCommits(commits);
        model.setWip(true, 1);

        CHECK(model.data(model.index(0), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0); // WIP
        CHECK(model.data(model.index(model.indexOfSha("stash0")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0);
        CHECK(model.data(model.index(model.indexOfSha("c4")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 5);
        CHECK(model.data(model.index(model.indexOfSha("c3")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0);
        CHECK(model.data(model.index(model.indexOfSha("c2")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 2);
        CHECK(model.data(model.index(model.indexOfSha("c1")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0);
        CHECK(model.data(model.index(model.indexOfSha("c0")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0);
        CHECK(model.data(model.index(model.indexOfSha("g1")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 2);

        CHECK(model.getCommit(model.indexOfSha("c4"))["branchCommitCount"].toInt() == 5);

        // Filtering rows preserves the true full-DAG branch commit count
        model.setSearchFilter("feature work");
        REQUIRE(model.rowCount() == 1);
        CHECK(model.data(model.index(0), CommitHistoryListModel::ShaRole).toString() == "c2");
        CHECK(model.data(model.index(0), CommitHistoryListModel::BranchCommitCountRole).toInt() == 2);
        model.setSearchFilter("");

        // Partial DAG (e.g. file history mode) suppresses branch commit counts
        model.setCommits(commits, false);
        CHECK(model.data(model.index(model.indexOfSha("c4")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0);
        CHECK(model.data(model.index(model.indexOfSha("c2")), CommitHistoryListModel::BranchCommitCountRole).toInt() == 0);
    }

    SECTION("CommitHistoryListModel::findTargetBranchAt resolves local/remote target branches and ignores tags, stashes, or same ref") {
        CommitHistoryListModel model;

        gf::git::bo::GitCommitLogItem c0;
        c0.sha = "aaaa000";
        c0.shortSha = "aaaa000";
        c0.subject = "Main aligned with origin";
        c0.refDecorations = {"HEAD -> main", "origin/main", "tag: v1.0.0"};

        gf::git::bo::GitCommitLogItem c1;
        c1.sha = "bbbb111";
        c1.shortSha = "bbbb111";
        c1.subject = "Feature and remote";
        c1.refDecorations = {"feature/ui", "origin/release"};

        gf::git::bo::GitCommitLogItem c2;
        c2.sha = "cccc222";
        c2.shortSha = "cccc222";
        c2.subject = "Tag only commit";
        c2.refDecorations = {"tag: v0.9.0"};

        gf::git::bo::GitCommitLogItem c3;
        c3.sha = "dddd333";
        c3.shortSha = "dddd333";
        c3.subject = "Stash commit";
        c3.refDecorations = {"refs/stash"};

        gf::git::bo::GitCommitLogItem c4;
        c4.sha = "eeee444";
        c4.shortSha = "eeee444";
        c4.subject = "Plain commit";

        model.setCommits({c0, c1, c2, c3, c4});
        model.setWip(true, 2); // Index 0 is WIP, commits shift to 1..5

        CHECK(model.findTargetBranchAt(-1, "develop").isEmpty());
        CHECK(model.findTargetBranchAt(99, "develop").isEmpty());
        CHECK(model.findTargetBranchAt(0, "develop").isEmpty()); // WIP row
        CHECK(model.findTargetBranchAt(1, "develop") == "main"); // Aligned main+origin/main shows local main (synced)
        CHECK(model.findTargetBranchAt(1, "main").isEmpty()); // Same branch ref excluded
        CHECK(model.findTargetBranchAt(1, "origin/main").isEmpty());
        CHECK(model.findTargetBranchAt(2, "develop") == "feature/ui"); // Local preferred over remote
        CHECK(model.findTargetBranchAt(2, "feature/ui") == "origin/release"); // Fallback to remote when local is excluded
        CHECK(model.findTargetBranchAt(3, "develop").isEmpty()); // Tag-only commit
        CHECK(model.findTargetBranchAt(4, "develop").isEmpty()); // Stash commit
        CHECK(model.findTargetBranchAt(5, "develop").isEmpty()); // Plain commit

        // Every target of a row: local branches first, then remote ones, without the dragged branch.
        CHECK(model.targetBranchesAt(2, "develop") == QStringList{"feature/ui", "origin/release"});
        CHECK(model.targetBranchesAt(2, "feature/ui") == QStringList{"origin/release"});
        CHECK(model.targetBranchesAt(1, "develop") == QStringList{"main"});
        CHECK(model.targetBranchesAt(3, "develop").isEmpty());
        CHECK(model.targetBranchesAt(0, "develop").isEmpty());

        model.setKnownRemotes({"origin", "upstream"});
        CHECK(model.isRemoteBranchName("origin/main"));
        CHECK(model.isRemoteBranchName("upstream/dev"));
        CHECK_FALSE(model.isRemoteBranchName("feature/ui"));
        CHECK_FALSE(model.isRemoteBranchName("main"));
    }

    SECTION("CommitHistoryListModel infers owning branch for commits without a branch tip") {
        CommitHistoryListModel model;

        // DAG:
        // D2 [HEAD -> develop, origin/develop] -> parents: [D1, X2]
        // X2 (deleted merged branch) -> parents: [X1]
        // X1 -> parents: [D1]
        // F2 [feature/old] -> parents: [F1]
        // F1 -> parents: [M2]
        // D1 (merge of F2) -> parents: [M2, F2]
        // M2 [main, origin/main] -> parents: [M1]
        // M1 -> parents: []
        // G2 [origin/gh-pages] -> parents: [G1]
        // G1 -> parents: []
        // S0 [refs/stash] -> parents: [D2]
        auto makeCommit = [](std::string sha, std::string subj, std::vector<std::string> parents, std::vector<std::string> decs = {}) {
            gf::git::bo::GitCommitLogItem c;
            c.sha = std::move(sha);
            c.shortSha = c.sha;
            c.subject = std::move(subj);
            c.parents = std::move(parents);
            c.refDecorations = std::move(decs);
            return c;
        };

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            makeCommit("S0", "On develop: stash", {"D2"}, {"refs/stash"}),
            makeCommit("D2", "Merge deleted branch into develop", {"D1", "X2"}, {"HEAD -> develop", "origin/develop"}),
            makeCommit("X2", "Deleted feature tip", {"X1"}),
            makeCommit("X1", "Deleted feature base", {"D1"}),
            makeCommit("F2", "Old feature tip", {"F1"}, {"feature/old"}),
            makeCommit("F1", "Old feature work", {"M2"}),
            makeCommit("D1", "Develop commit", {"M2", "F2"}),
            makeCommit("M2", "Main tip", {"M1"}, {"main", "origin/main"}),
            makeCommit("M1", "Initial main commit", {}),
            makeCommit("G2", "Pages tip", {"G1"}, {"origin/gh-pages"}),
            makeCommit("G1", "Pages older commit", {})
        };

        model.setCommits(commits, true);
        model.setWip(true, 1);

        auto inferred = [&](const QString& sha) {
            const int row = model.indexOfSha(sha);
            REQUIRE(row >= 0);
            return model.data(model.index(row), CommitHistoryListModel::InferredBranchRole).toString();
        };

        CHECK(model.data(model.index(0), CommitHistoryListModel::InferredBranchRole).toString().isEmpty()); // WIP
        CHECK(inferred("S0").isEmpty()); // Stash
        CHECK(inferred("D2") == "develop");
        CHECK(inferred("D1") == "develop");
        CHECK(inferred("X2") == "develop"); // Deleted merged branch falls back to develop
        CHECK(inferred("X1") == "develop");
        CHECK(inferred("F2") == "feature/old");
        CHECK(inferred("F1") == "feature/old"); // Existing feature branch keeps its first-parent commits
        CHECK(inferred("M2") == "main");
        CHECK(inferred("M1") == "main");
        CHECK(inferred("G2") == "origin/gh-pages");
        CHECK(inferred("G1") == "origin/gh-pages");
        CHECK(model.data(model.index(model.indexOfSha("G1")), CommitHistoryListModel::InferredBranchColorRole).toString() == "#A855F7");

        // Filtering preserves the full-DAG inferred branch
        model.setSearchFilter("Old feature work");
        REQUIRE(model.rowCount() == 1);
        CHECK(model.data(model.index(0), CommitHistoryListModel::InferredBranchRole).toString() == "feature/old");
        // Progressive reachable commit counts work even on intermediate commits and while filtered
        CHECK(model.reachableCommitCount("F1") == 3); // F1 -> M2 -> M1
        model.setSearchFilter("");

        // Verify progressive reachableCommitCount along the DAG (no double-counting on merges)
        CHECK(model.reachableCommitCount("WIP") == 0);
        CHECK(model.reachableCommitCount("S0") == 0);
        CHECK(model.reachableCommitCount("M1") == 1);
        CHECK(model.reachableCommitCount("M2") == 2);
        CHECK(model.reachableCommitCount("F1") == 3);
        CHECK(model.reachableCommitCount("F2") == 4);
        CHECK(model.reachableCommitCount("D1") == 5); // D1 + M2 + M1 + F2 + F1
        CHECK(model.reachableCommitCount("X1") == 6); // X1 + D1 subtree (5)
        CHECK(model.reachableCommitCount("X2") == 7);
        CHECK(model.reachableCommitCount("D2") == 8); // D2 + D1(5) + X2 + X1 (no double-count)
        CHECK(model.reachableCommitCount("G1") == 1);
        CHECK(model.reachableCommitCount("G2") == 2);

        // Partial DAG suppresses reachableCommitCount
        model.setCommits(commits, false);
        CHECK(model.reachableCommitCount("D1") == 0);
        CHECK(model.reachableCommitCount("M1") == 0);
    }

    SECTION("CommitHistoryListModel prefers local badges with sync indicator when aligned with remotes") {
        CommitHistoryListModel model;
        model.setKnownRemotes({"origin", "upstream", "gitlab"});

        std::vector<gf::git::bo::GitCommitLogItem> commits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "c0",
                .shortSha = "c0",
                .subject = "HEAD main synced with origin",
                .refDecorations = {"HEAD -> main", "origin/main", "tag: v1.0"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c1",
                .shortSha = "c1",
                .subject = "Non-HEAD branch with slash synced with multiple remotes",
                .refDecorations = {"feature/ui", "origin/feature/ui", "upstream/feature/ui"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c2",
                .shortSha = "c2",
                .subject = "Local branch with slash only (not pushed) plus unrelated remote",
                .refDecorations = {"fix/login", "gitlab/release"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c3",
                .shortSha = "c3",
                .subject = "Local branch synced with custom remote",
                .refDecorations = {"deploy", "gitlab/deploy"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c4",
                .shortSha = "c4",
                .subject = "Remote-only branch",
                .refDecorations = {"origin/hotfix"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "c5",
                .shortSha = "c5",
                .subject = "Local and remote gh-pages aligned",
                .refDecorations = {"gh-pages", "origin/gh-pages"}
            }
        };

        model.setCommits(commits);
        REQUIRE(model.rowCount() == 6);

        // c0: HEAD -> main + origin/main -> single synced local HEAD badge + tag
        {
            const auto decs = model.data(model.index(0), CommitHistoryListModel::StructuredDecorationsRole).toList();
            REQUIRE(decs.size() == 2);
            const auto mainBadge = decs[0].toMap();
            CHECK(mainBadge["name"].toString() == "main");
            CHECK(mainBadge["label"].toString() == "main");
            CHECK(mainBadge["type"].toString() == "local");
            CHECK(mainBadge["isHead"].toBool() == true);
            CHECK(mainBadge["isSynced"].toBool() == true);
            CHECK(mainBadge["syncedRemotes"].toStringList() == QStringList{"origin/main"});
            CHECK(mainBadge["iconName"].toString() == "check");
            CHECK(mainBadge["trailingIconName"].toString() == "monitor");
            CHECK(mainBadge["secondaryTrailingIconName"].toString() == "cloud");
            CHECK(mainBadge["bgColor"].toString() == "#0E7490");
            CHECK(mainBadge["borderColor"].toString() == "#06B6D4");

            CHECK(decs[1].toMap()["type"].toString() == "tag");
            CHECK(decs[1].toMap()["name"].toString() == "v1.0");
        }

        // c1: feature/ui + origin/feature/ui + upstream/feature/ui -> single synced local badge
        {
            const auto decs = model.data(model.index(1), CommitHistoryListModel::StructuredDecorationsRole).toList();
            REQUIRE(decs.size() == 1);
            const auto b = decs[0].toMap();
            CHECK(b["name"].toString() == "feature/ui");
            CHECK(b["label"].toString() == "feature/ui");
            CHECK(b["type"].toString() == "local");
            CHECK(b["isHead"].toBool() == false);
            CHECK(b["isSynced"].toBool() == true);
            CHECK(b["syncedRemotes"].toStringList() == QStringList{"origin/feature/ui", "upstream/feature/ui"});
            CHECK(b["iconName"].toString().isEmpty());
            CHECK(b["trailingIconName"].toString() == "monitor");
            CHECK(b["secondaryTrailingIconName"].toString() == "cloud");
            CHECK(b["bgColor"].toString() == "#064E3B");
            CHECK(b["borderColor"].toString() == "#10B981");
        }

        // c2: fix/login (local with slash, unsynced) + gitlab/release (unmatched custom remote)
        {
            const auto decs = model.data(model.index(2), CommitHistoryListModel::StructuredDecorationsRole).toList();
            REQUIRE(decs.size() == 2);
            const auto localBadge = decs[0].toMap();
            CHECK(localBadge["name"].toString() == "fix/login");
            CHECK(localBadge["type"].toString() == "local");
            CHECK(localBadge["isSynced"].toBool() == false);
            CHECK(localBadge["syncedRemotes"].toStringList().isEmpty());
            CHECK(localBadge["trailingIconName"].toString() == "monitor");
            CHECK(localBadge["secondaryTrailingIconName"].toString().isEmpty());

            const auto remoteBadge = decs[1].toMap();
            CHECK(remoteBadge["name"].toString() == "gitlab/release");
            CHECK(remoteBadge["label"].toString() == "gitlab/release");
            CHECK(remoteBadge["type"].toString() == "remote");
            CHECK(remoteBadge["isSynced"].toBool() == false);
            CHECK(remoteBadge["trailingIconName"].toString() == "cloud");
            CHECK(remoteBadge["secondaryTrailingIconName"].toString().isEmpty());
        }

        // c3: deploy + gitlab/deploy -> synced with custom remote
        {
            const auto decs = model.data(model.index(3), CommitHistoryListModel::StructuredDecorationsRole).toList();
            REQUIRE(decs.size() == 1);
            const auto b = decs[0].toMap();
            CHECK(b["name"].toString() == "deploy");
            CHECK(b["type"].toString() == "local");
            CHECK(b["isSynced"].toBool() == true);
            CHECK(b["syncedRemotes"].toStringList() == QStringList{"gitlab/deploy"});
            CHECK(b["trailingIconName"].toString() == "monitor");
            CHECK(b["secondaryTrailingIconName"].toString() == "cloud");
        }

        // c4: origin/hotfix -> remote-only badge
        {
            const auto decs = model.data(model.index(4), CommitHistoryListModel::StructuredDecorationsRole).toList();
            REQUIRE(decs.size() == 1);
            const auto b = decs[0].toMap();
            CHECK(b["name"].toString() == "origin/hotfix");
            CHECK(b["label"].toString() == "hotfix");
            CHECK(b["type"].toString() == "remote");
            CHECK(b["isSynced"].toBool() == false);
            CHECK(b["trailingIconName"].toString() == "cloud");
            CHECK(b["secondaryTrailingIconName"].toString().isEmpty());
        }

        // c5: gh-pages + origin/gh-pages -> synced local orphan badge
        {
            const auto decs = model.data(model.index(5), CommitHistoryListModel::StructuredDecorationsRole).toList();
            REQUIRE(decs.size() == 1);
            const auto b = decs[0].toMap();
            CHECK(b["name"].toString() == "gh-pages");
            CHECK(b["type"].toString() == "local");
            CHECK(b["isOrphan"].toBool() == true);
            CHECK(b["isSynced"].toBool() == true);
            CHECK(b["syncedRemotes"].toStringList() == QStringList{"origin/gh-pages"});
            CHECK(b["iconName"].toString() == "file-text");
            CHECK(b["trailingIconName"].toString() == "monitor");
            CHECK(b["secondaryTrailingIconName"].toString() == "cloud");
            CHECK(b["bgColor"].toString() == "#2E1065");
        }
    }
}

TEST_CASE("CommitGraphTable: branch badge drag works on primary badge and from extra refs popup", "[qml][ui][branch][drag]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    CommitHistoryListModel historyModel;
    historyModel.setKnownRemotes({"origin"});
    historyModel.setCommits({
        gf::git::bo::GitCommitLogItem{
            .sha = "aaaa1111",
            .shortSha = "aaaa111",
            .parents = {"bbbb2222"},
            .authorName = "Dev",
            .authorEmail = "dev@test.com",
            .authorDateIso = "2026-12-02T10:00:00Z",
            .subject = "Multi-branch tip",
            .refDecorations = {"HEAD -> main", "origin/main", "feature/a", "origin/feature/a"}
        },
        gf::git::bo::GitCommitLogItem{
            .sha = "bbbb2222",
            .shortSha = "bbbb222",
            .parents = {},
            .authorName = "Dev",
            .authorEmail = "dev@test.com",
            .authorDateIso = "2026-12-01T10:00:00Z",
            .subject = "Develop tip",
            .refDecorations = {"develop", "origin/develop"}
        }
    });

    QQmlEngine engine;
    const auto qmlViewsDir = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views";

    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            id: host
            width: 900
            height: 400
            property var historyModel: null
            property string draggingBranchName: ""
            property string hoveredTargetBranch: ""
            property string droppedSource: ""
            property string droppedTarget: ""
            property int dragStartedCount: 0

            QtObject {
                id: fakeBranchManager
                property var commitHistory: host.historyModel
                property string fileHistoryPath: ""
                property bool hasRawMultiSelection: false
                property int selectedCommitsCount: 0
                property int multiSelectRevision: 0
                function isShaSelected(s) { return false; }
                function isShaEffectivelySelected(s) { return false; }
            }

            CommitGraphTable {
                id: table
                objectName: "graphTable"
                anchors.fill: parent
                branchManager: fakeBranchManager
                coordinateHost: host
                draggingBranchName: host.draggingBranchName
                hoveredTargetBranch: host.hoveredTargetBranch

                onBranchDragStarted: function (name) {
                    host.dragStartedCount += 1;
                    host.draggingBranchName = name;
                }
                onBranchDragMoved: function (hx, hy) {
                    host.hoveredTargetBranch = table.findBranchAtHostPos(host, hx, hy, host.draggingBranchName);
                }
                onBranchDragDropped: function (src, tgt, hx, hy) {
                    host.droppedSource = src;
                    host.droppedTarget = tgt;
                }
                onBranchDragCleared: {
                    table.resetDragOverlay();
                    host.draggingBranchName = "";
                    host.hoveredTargetBranch = "";
                }
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir / "DragProbe.qml").string())));

    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(900, 400);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    root->setProperty("historyModel", QVariant::fromValue(static_cast<QObject*>(&historyModel)));
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    REQUIRE(rootItem != nullptr);
    rootItem->setParentItem(window.contentItem());
    window.show();
    QCoreApplication::processEvents();
    QTest::qWait(50);

    // 1) Drag the primary branch badge ("main") on a multi-branch commit directly, without opening the +N popup
    auto* tableItem = rootItem->findChild<QQuickItem*>(QStringLiteral("graphTable"));
    REQUIRE(tableItem != nullptr);

    QQuickItem* dragOverlay = nullptr;
    for (auto* child : tableItem->findChildren<QQuickItem*>())
    {
        if (child->property("pendingBranchName").isValid())
        {
            dragOverlay = child;
            break;
        }
    }
    REQUIRE(dragOverlay != nullptr);
    const QPointF overlayOrigin = dragOverlay->mapToScene(QPointF(0, 0));

    // Find row 0's primary badge and "+1" chip in the visual tree
    std::function<QQuickItem*(QQuickItem*, const std::function<bool(QQuickItem*)>&)> findVisual =
        [&](QQuickItem* item, const std::function<bool(QQuickItem*)>& pred) -> QQuickItem*
    {
        if (!item) return nullptr;
        if (pred(item)) return item;
        for (auto* c : item->childItems())
        {
            if (auto* found = findVisual(c, pred)) return found;
        }
        return nullptr;
    };

    QQuickItem* primaryBadge = findVisual(tableItem, [](QQuickItem* it) {
        return it->property("badgeBranchName").toString() == QLatin1String("main") && it->isVisible();
    });
    REQUIRE(primaryBadge != nullptr);
    const QPoint primaryCenter = primaryBadge->mapToScene(
        QPointF(primaryBadge->width() / 2.0, primaryBadge->height() / 2.0)).toPoint();

    QQuickItem* developBadge = findVisual(tableItem, [](QQuickItem* it) {
        return it->property("badgeBranchName").toString() == QLatin1String("develop") && it->isVisible();
    });
    REQUIRE(developBadge != nullptr);
    const QPoint developCenter = developBadge->mapToScene(
        QPointF(developBadge->width() / 2.0, developBadge->height() / 2.0)).toPoint();

    const QPoint midPt(primaryCenter.x(), (primaryCenter.y() + developCenter.y()) / 2);

    {
        QMouseEvent pressEv(QEvent::MouseButtonPress, primaryCenter, primaryCenter, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &pressEv);
        QCoreApplication::processEvents();
    }
    {
        QMouseEvent move1(QEvent::MouseMove, midPt, midPt, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &move1);
        QCoreApplication::processEvents();
    }
    {
        QMouseEvent move2(QEvent::MouseMove, developCenter, developCenter, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &move2);
        QCoreApplication::processEvents();
    }

    CHECK(root->property("dragStartedCount").toInt() == 1);
    CHECK(root->property("draggingBranchName").toString() == "main");
    CHECK(root->property("hoveredTargetBranch").toString() == "develop");

    {
        QMouseEvent relEv(QEvent::MouseButtonRelease, developCenter, developCenter, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &relEv);
        QCoreApplication::processEvents();
    }

    CHECK(root->property("droppedSource").toString() == "main");
    CHECK(root->property("droppedTarget").toString() == "develop");
    CHECK(root->property("draggingBranchName").toString().isEmpty());

    // 2) Open the "+1" popup on row 0 and drag the secondary branch ("feature/a") from inside the popup onto "develop"
    root->setProperty("droppedSource", QString());
    root->setProperty("droppedTarget", QString());

    QObject* extraPopup = nullptr;
    for (auto* obj : tableItem->findChildren<QObject*>())
    {
        if (obj->objectName() == QLatin1String("extraRefsPopup"))
        {
            // Row 0's popup belongs to the refCell with 2 decorations
            auto* parentItem = qobject_cast<QQuickItem*>(obj->parent());
            if (parentItem && parentItem->isVisible())
            {
                extraPopup = obj;
                break;
            }
        }
    }
    // Fallback: search via visual tree parent items (ListView delegates are visual children)
    if (!extraPopup)
    {
        std::function<QObject*(QQuickItem*)> findPopup = [&](QQuickItem* item) -> QObject*
        {
            if (!item) return nullptr;
            for (auto* ch : item->children())
            {
                if (ch->objectName() == QLatin1String("extraRefsPopup") && item->isVisible())
                {
                    return ch;
                }
            }
            for (auto* c : item->childItems())
            {
                if (auto* found = findPopup(c)) return found;
            }
            return nullptr;
        };
        extraPopup = findPopup(tableItem);
    }
    REQUIRE(extraPopup != nullptr);

    QMetaObject::invokeMethod(extraPopup, "open");
    QCoreApplication::processEvents();
    QTest::qWait(30);
    REQUIRE(extraPopup->property("opened").toBool() == true);

    // Find the "feature/a" MouseArea inside the open popup contentItem
    auto* popupContent = qvariant_cast<QQuickItem*>(extraPopup->property("contentItem"));
    REQUIRE(popupContent != nullptr);

    QQuickItem* featureMouseArea = findVisual(popupContent, [](QQuickItem* it) {
        if (!it->property("isDraggableBranch").isValid()) return false;
        auto* badge = it->parentItem();
        if (!badge) return false;
        const auto md = badge->property("modelData").toMap();
        return md.value(QStringLiteral("name")).toString() == QLatin1String("feature/a");
    });
    REQUIRE(featureMouseArea != nullptr);

    const QPoint popupItemCenter = featureMouseArea->mapToScene(
        QPointF(featureMouseArea->width() / 2.0, featureMouseArea->height() / 2.0)).toPoint();
    const QPoint popupDragMid(popupItemCenter.x(), popupItemCenter.y() + 12);

    {
        QMouseEvent pressEv(QEvent::MouseButtonPress, popupItemCenter, popupItemCenter, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &pressEv);
        QCoreApplication::processEvents();
    }
    {
        QMouseEvent move1(QEvent::MouseMove, popupDragMid, popupDragMid, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &move1);
        QCoreApplication::processEvents();
    }
    {
        QMouseEvent move2(QEvent::MouseMove, developCenter, developCenter, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &move2);
        QCoreApplication::processEvents();
    }

    CHECK(root->property("dragStartedCount").toInt() == 2);
    CHECK(root->property("draggingBranchName").toString() == "feature/a");
    CHECK(root->property("hoveredTargetBranch").toString() == "develop");
    CHECK(extraPopup->property("opacity").toDouble() == 0.0);

    {
        QMouseEvent relEv(QEvent::MouseButtonRelease, developCenter, developCenter, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &relEv);
        QCoreApplication::processEvents();
    }

    CHECK(root->property("droppedSource").toString() == "feature/a");
    CHECK(root->property("droppedTarget").toString() == "develop");
    CHECK(root->property("draggingBranchName").toString().isEmpty());
    CHECK(extraPopup->property("opened").toBool() == false);
    (void)overlayOrigin;
}

TEST_CASE("CommitHistoryListModel computes preferred branch and P95 message column widths",
          "[viewmodel][model][history][columns]")
{
    ensureQtApp();

    CommitHistoryListModel model;
    QSignalSpy widthsSpy(&model, &CommitHistoryListModel::preferredColumnWidthsChanged);

    // 1. Short branch and short subjects: branch column stays compact, well below default 220px
    std::vector<gf::git::bo::GitCommitLogItem> shortCommits;
    for (int i = 0; i < 20; ++i)
    {
        gf::git::bo::GitCommitLogItem item;
        item.sha = "a0000000000000000000000000000000000000" + std::to_string(10 + i);
        item.shortSha = item.sha.substr(0, 7);
        item.subject = "Fix minor bug #" + std::to_string(i);
        item.authorName = "Dev";
        if (i == 0) item.refDecorations = {"HEAD -> main"};
        if (i < 19) item.parents = {"a0000000000000000000000000000000000000" + std::to_string(11 + i)};
        shortCommits.push_back(std::move(item));
    }
    model.setCommits(shortCommits);
    const int shortBranchW = model.preferredBranchColWidth();
    const int shortMsgW = model.preferredMessageColWidth();
    CHECK(shortBranchW >= 110);
    CHECK(shortBranchW < 220);
    CHECK(shortMsgW >= 140);
    CHECK(shortMsgW < 300);
    CHECK(widthsSpy.count() >= 1);

    // 2. Adding a single 180-char outlier among 21 commits must NOT inflate P95 message width
    auto withOutlier = shortCommits;
    withOutlier.back().subject = std::string(180, 'W');
    model.setCommits(withOutlier);
    CHECK(model.preferredMessageColWidth() <= shortMsgW + 30);

    // 3. Long branch name + multiple extra refs expands preferredBranchColWidth beyond 220px (clamped <= 480)
    auto longBranchCommits = shortCommits;
    longBranchCommits[0].refDecorations = {
        "HEAD -> feature/adaptive-commit-graph-branch-column-sizing-test",
        "origin/feature/adaptive-commit-graph-branch-column-sizing-test",
        "tag: v0.2.0"
    };
    model.setCommits(longBranchCommits);
    CHECK(model.preferredBranchColWidth() > 260);
    CHECK(model.preferredBranchColWidth() <= 480);
}

TEST_CASE("CommitGraphTable adaptively expands and shrinks the branch column and respects manual resize",
          "[qml][viewmodel][history][columns]")
{
    ensureQtApp();
    registerNativeQmlTypes();

    const auto qmlViewsDir =
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views";

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            id: host
            width: 1300
            height: 400
            property int mockPrefBranch: 360
            property int mockPrefMsg: 280
            property int mockMaxLanes: 2

            QtObject {
                id: mockHistory
                property int maxLanes: host.mockMaxLanes
                property int preferredBranchColWidth: host.mockPrefBranch
                property int preferredMessageColWidth: host.mockPrefMsg
                property int totalCommitsCount: 10
                property int filteredCommitsCount: 10
                property string searchFilter: ""
            }

            QtObject {
                id: fakeBranchManager
                property var commitHistory: mockHistory
                property string fileHistoryPath: ""
                property bool hasRawMultiSelection: false
                property int selectedCommitsCount: 0
                property int multiSelectRevision: 0
                function isShaSelected(s) { return false; }
                function isShaEffectivelySelected(s) { return false; }
            }

            CommitGraphTable {
                id: table
                objectName: "graphTable"
                anchors.fill: parent
                branchManager: fakeBranchManager
                coordinateHost: host
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir / "AdaptiveColumnsProbe.qml").string())));

    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    auto* table = root->findChild<QObject*>(QStringLiteral("graphTable"));
    REQUIRE(table != nullptr);

    // 1. Wide viewport (1300px) with long branches (360) and short messages (280): expands to fit branches
    CHECK(table->property("effBranchTagWidth").toInt() == 360);

    // 2. Medium viewport (900px) with partial slack: expands above 220 only by the spare room after P95 messages
    //    otherFixed = graph(68) + author(130) + date(155) = 353 -> avail = 547 -> at 220 msg=327, slack=47 -> 267
    root->setProperty("width", 900);
    CHECK(table->property("effBranchTagWidth").toInt() == 267);

    // 3. Narrower viewport (760px) with short branches (145) and long messages (420): shrinks below 220 to 145
    root->setProperty("mockPrefBranch", 145);
    root->setProperty("mockPrefMsg", 420);
    root->setProperty("width", 760);
    CHECK(table->property("effBranchTagWidth").toInt() == 145);

    // 4. Very narrow viewport (500px): shrinks proportionally together with the other columns (< 145, >= 90)
    root->setProperty("width", 500);
    const int veryNarrowBranchW = table->property("effBranchTagWidth").toInt();
    CHECK(veryNarrowBranchW >= 90);
    CHECK(veryNarrowBranchW < 145);

    // 5. Manual resize overrides auto mode, and resetTableColumnWidths() restores auto mode
    root->setProperty("mockPrefBranch", 360);
    root->setProperty("mockPrefMsg", 280);
    root->setProperty("width", 1300);
    table->setProperty("customBranchTagColWidth", 250);
    CHECK(table->property("effBranchTagWidth").toInt() == 250);
    REQUIRE(QMetaObject::invokeMethod(table, "resetTableColumnWidths"));
    CHECK(table->property("effBranchTagWidth").toInt() == 360);
}




TEST_CASE("Commit graph: an orphan merged as second parent leaves no ghost lane", "[unit][graph]")
{
    ensureQtApp();
    CommitHistoryListModel model;
    const auto commit = [](std::string sha, std::vector<std::string> parents, std::vector<std::string> refs)
    {
        gf::git::bo::GitCommitLogItem c;
        c.sha = sha;
        c.shortSha = sha.substr(0, 7);
        c.parents = std::move(parents);
        c.authorName = "Test";
        c.authorEmail = "test@example.com";
        c.authorDateIso = "2026-11-08T10:00:00Z";
        c.subject = sha;
        c.refDecorations = std::move(refs);
        return c;
    };
    // main: M merges the unrelated gh-pages history (G) into A (--allow-unrelated-histories)
    const std::string m = "m000000000000000000000000000000000000000";
    const std::string g = "g000000000000000000000000000000000000000";
    const std::string a = "a000000000000000000000000000000000000000";
    model.setCommits({commit(m, {a, g}, {"HEAD -> main"}), commit(g, {}, {"origin/gh-pages"}), commit(a, {}, {})});
    REQUIRE(model.rowCount() == 3);

    // Last row: nothing passes through anymore (the merge's second-parent lane was a ghost down to the end)
    const auto lastRoutes = model.data(model.index(2), CommitHistoryListModel::GraphRoutesRole).toList();
    for (const auto& r : lastRoutes)
    {
        INFO("route " << r.toMap().value("fromLane").toInt() << "->" << r.toMap().value("toLane").toInt());
        CHECK(r.toMap().value("type").toInt() != 0);
    }
}

TEST_CASE("Commit history notifies its properties after the model reset", "[unit][graph][models]")
{
    ensureQtApp();
    CommitHistoryListModel model;
    bool inReset = false;
    bool notifiedDuringReset = false;
    QObject::connect(&model, &QAbstractItemModel::modelAboutToBeReset, &model, [&] { inReset = true; });
    QObject::connect(&model, &QAbstractItemModel::modelReset, &model, [&] { inReset = false; });
    QObject::connect(&model, &CommitHistoryListModel::maxLanesChanged, &model, [&] { notifiedDuringReset |= inReset; });
    QObject::connect(&model, &CommitHistoryListModel::preferredColumnWidthsChanged, &model,
                     [&] { notifiedDuringReset |= inReset; });
    QSignalSpy countSpy(&model, &CommitHistoryListModel::filteredCommitsCountChanged);

    gf::git::bo::GitCommitLogItem a;
    a.sha = "a000000000000000000000000000000000000000";
    a.shortSha = "a000000";
    a.subject = "a very long commit subject that changes the preferred message column width";
    a.authorName = "Test";
    a.authorEmail = "test@example.com";
    a.authorDateIso = "2026-11-08T10:00:00Z";
    a.refDecorations = {"HEAD -> main"};
    model.setCommits({a});
    CHECK_FALSE(notifiedDuringReset);
    CHECK(countSpy.count() >= 1); // a binding on filteredCommitsCount sees the new rows (no search involved)
    CHECK(model.property("filteredCommitsCount").toInt() == 1);
}

TEST_CASE("CommitGraphTable: hovering a branch badge opens the refs, a drop on a row offers all its branches",
          "[qml][ui][branch][drag]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    CommitHistoryListModel historyModel;
    historyModel.setKnownRemotes({"origin"});
    historyModel.setCommits({
        gf::git::bo::GitCommitLogItem{
            .sha = "aaaa1111", .shortSha = "aaaa111", .parents = {"bbbb2222"},
            .authorName = "Dev", .authorEmail = "dev@test.com", .authorDateIso = "2026-12-02T10:00:00Z",
            .subject = "Two branches here",
            .refDecorations = {"HEAD -> main", "feature/a", "origin/feature/b"}
        },
        gf::git::bo::GitCommitLogItem{
            .sha = "bbbb2222", .shortSha = "bbbb222", .parents = {},
            .authorName = "Dev", .authorEmail = "dev@test.com", .authorDateIso = "2026-12-01T10:00:00Z",
            .subject = "Develop tip",
            .refDecorations = {"develop"}
        }
    });

    QQmlEngine engine;
    const auto qmlViewsDir = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views";

    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            id: host
            width: 900
            height: 400
            property var historyModel: null
            property string draggingBranchName: ""
            property string hoveredTargetBranch: ""
            property string droppedSource: ""
            property string droppedTarget: ""
            property var droppedChoices: []
            property string fastForwardTarget: ""
            property alias menus: graphMenus

            QtObject {
                id: fakeBranchManager
                property var commitHistory: host.historyModel
                property string fileHistoryPath: ""
                property bool hasRawMultiSelection: false
                property int selectedCommitsCount: 0
                property int multiSelectRevision: 0
                signal fastForwardCheckReady(string targetBranch, string sourceBranch, bool possible)
                signal operationFinished(int operationId, bool success, string message)
                function isShaSelected(s) { return false; }
                function isShaEffectivelySelected(s) { return false; }
                function requestFastForwardCheck(target, source) { host.fastForwardTarget = target; }
            }

            CommitGraphTable {
                id: table
                objectName: "graphTable"
                anchors.fill: parent
                branchManager: fakeBranchManager
                coordinateHost: host
                draggingBranchName: host.draggingBranchName
                hoveredTargetBranch: host.hoveredTargetBranch

                onBranchDragStarted: function (name) { host.draggingBranchName = name; }
                onBranchDragMoved: function (hx, hy) {
                    host.hoveredTargetBranch = table.findBranchAtHostPos(host, hx, hy, host.draggingBranchName);
                }
                onBranchDragDropped: function (src, tgt, hx, hy, choices) {
                    host.droppedSource = src;
                    host.droppedTarget = tgt;
                    host.droppedChoices = choices;
                }
                onBranchDragCleared: {
                    table.resetDragOverlay();
                    host.draggingBranchName = "";
                    host.hoveredTargetBranch = "";
                }
            }

            CommitGraphMenus {
                id: graphMenus
                branchManager: fakeBranchManager
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir / "DropChoiceProbe.qml").string())));

    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(900, 400);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    root->setProperty("historyModel", QVariant::fromValue(static_cast<QObject*>(&historyModel)));
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    REQUIRE(rootItem != nullptr);
    rootItem->setParentItem(window.contentItem());
    window.show();
    QCoreApplication::processEvents();
    QTest::qWait(50);

    auto* tableItem = rootItem->findChild<QQuickItem*>(QStringLiteral("graphTable"));
    REQUIRE(tableItem != nullptr);
    std::function<QQuickItem*(QQuickItem*, const std::function<bool(QQuickItem*)>&)> findVisual =
        [&](QQuickItem* item, const std::function<bool(QQuickItem*)>& pred) -> QQuickItem*
    {
        if (!item) return nullptr;
        if (pred(item)) return item;
        for (auto* c : item->childItems())
        {
            if (auto* found = findVisual(c, pred)) return found;
        }
        return nullptr;
    };
    const auto badgeNamed = [&](const char* name)
    {
        return findVisual(tableItem, [name](QQuickItem* it) {
            return it->property("badgeBranchName").toString() == QLatin1String(name) && it->isVisible();
        });
    };
    const auto centerOf = [](QQuickItem* item)
    {
        return item->mapToScene(QPointF(item->width() / 2.0, item->height() / 2.0)).toPoint();
    };
    const auto send = [&window](QEvent::Type type, const QPoint& pt, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        QMouseEvent ev(type, pt, pt, button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &ev);
        QCoreApplication::processEvents();
    };

    QQuickItem* mainBadge = badgeNamed("main");
    QQuickItem* developBadge = badgeNamed("develop");
    REQUIRE(mainBadge != nullptr);
    REQUIRE(developBadge != nullptr);

    // Row 0's refs popup (the cell holds three refs: one badge and "+2").
    auto* refCell = mainBadge->parentItem()->parentItem();
    REQUIRE(refCell != nullptr);
    QObject* popup = nullptr;
    for (auto* obj : refCell->findChildren<QObject*>())
    {
        if (obj->objectName() == QLatin1String("extraRefsPopup")) popup = obj;
    }
    REQUIRE(popup != nullptr);

    // 1) Hovering the branch badge, not only "+2", opens the refs; leaving closes them.
    QTest::mouseMove(&window, QPoint(5, 395));
    QTest::mouseMove(&window, centerOf(mainBadge));
    REQUIRE(QTest::qWaitFor([&]() { return popup->property("opened").toBool(); }, 1000));
    QTest::mouseMove(&window, QPoint(880, 380));
    REQUIRE(QTest::qWaitFor([&]() { return !popup->property("opened").toBool(); }, 1500));

    // 2) "develop" dropped on row 0 away from its badge: every branch of the row is offered.
    const QPoint developCenter = centerOf(developBadge);
    const QPoint mainCenter = centerOf(mainBadge);
    const QPoint rowZeroAway(600, mainCenter.y());
    send(QEvent::MouseButtonPress, developCenter, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, QPoint(developCenter.x() + 20, developCenter.y() - 10), Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseMove, rowZeroAway, Qt::NoButton, Qt::LeftButton);
    CHECK(root->property("draggingBranchName").toString() == "develop");
    CHECK(root->property("hoveredTargetBranch").toString() == "main");
    send(QEvent::MouseButtonRelease, rowZeroAway, Qt::LeftButton, Qt::NoButton);
    CHECK(root->property("droppedSource").toString() == "develop");
    CHECK(root->property("droppedChoices").toStringList()
          == QStringList{"main", "feature/a", "origin/feature/b"});

    // 3) Dropped right on the "main" badge: no choice to make.
    root->setProperty("droppedChoices", QVariant());
    send(QEvent::MouseButtonPress, developCenter, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, QPoint(developCenter.x() + 20, developCenter.y() - 10), Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseMove, mainCenter, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, mainCenter, Qt::LeftButton, Qt::NoButton);
    CHECK(root->property("droppedTarget").toString() == "main");
    CHECK(root->property("droppedChoices").toStringList() == QStringList{"main"});
    QTest::qWait(300);
    if (popup->property("opened").toBool()) QMetaObject::invokeMethod(popup, "close");

    // 4) Several choices open the chooser; picking one opens the actions for that branch.
    auto* menus = qvariant_cast<QObject*>(root->property("menus"));
    REQUIRE(menus != nullptr);
    QMetaObject::invokeMethod(menus, "openBranchDropMenu",
                              Q_ARG(QVariant, QStringLiteral("develop")), Q_ARG(QVariant, QStringLiteral("main")),
                              Q_ARG(QVariant, 100.0), Q_ARG(QVariant, 100.0),
                              Q_ARG(QVariant, QVariant(QStringList{"main", "feature/a"})));
    QObject* chooser = nullptr;
    QObject* featureItem = nullptr;
    for (auto* obj : menus->findChildren<QObject*>())
    {
        if (obj->objectName() == QLatin1String("branchTargetMenu")) chooser = obj;
    }
    REQUIRE(chooser != nullptr);
    REQUIRE(QTest::qWaitFor([&]() { return chooser->property("opened").toBool(); }, 1000));
    REQUIRE(QTest::qWaitFor([&]()
    {
        for (auto* obj : chooser->findChildren<QObject*>())
        {
            if (obj->objectName() == QLatin1String("branchTarget_feature/a")) featureItem = obj;
        }
        if (!featureItem)
        {
            // Menu items are re-parented into the menu's content model.
            const QVariant model = chooser->property("contentModel");
            if (auto* objModel = qvariant_cast<QObject*>(model))
            {
                for (auto* obj : objModel->findChildren<QObject*>())
                {
                    if (obj->objectName() == QLatin1String("branchTarget_feature/a")) featureItem = obj;
                }
            }
        }
        return featureItem != nullptr;
    }, 1000));
    QMetaObject::invokeMethod(featureItem, "triggered");
    REQUIRE(QTest::qWaitFor([&]() { return root->property("fastForwardTarget").toString() == "feature/a"; }, 1000));
}

TEST_CASE("CommitGraphTable shows inline commit description only in remaining space when enabled",
          "[qml][ui][branch][inline-description]")
{
    gf::tests::ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    CommitHistoryListModel historyModel;
    historyModel.setCommits({
        gf::git::bo::GitCommitLogItem{
            .sha = "1111111111111111111111111111111111111111",
            .shortSha = "1111111",
            .parents = {"2222222222222222222222222222222222222222"},
            .authorName = "Alice",
            .subject = "Short title",
            .body = "First line of body\n\nSecond   line with extra spaces",
            .refDecorations = {"HEAD -> main"},
        },
        gf::git::bo::GitCommitLogItem{
            .sha = "2222222222222222222222222222222222222222",
            .shortSha = "2222222",
            .parents = {"3333333333333333333333333333333333333333"},
            .authorName = "Bob",
            .subject = "No body commit",
            .body = "",
        },
        gf::git::bo::GitCommitLogItem{
            .sha = "3333333333333333333333333333333333333333",
            .shortSha = "3333333",
            .parents = {},
            .authorName = "Carol",
            .subject = "This commit subject is intentionally extremely long so that it completely fills the entire commit message column with no space remaining at all",
            .body = "Should stay hidden when no room remains",
        },
    });

    QQmlEngine engine;
    gf::desktop::registerNativeQmlTypes();
    gf::desktop::FluxIconProvider::install(engine);

    const std::filesystem::path qmlViewsDir =
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views";

    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import "."
        import "../themes"

        Item {
            id: host
            width: 1000
            height: 300
            property var historyModel: null
            property bool showDescription: false

            QtObject {
                id: fakeBranchManager
                property var commitHistory: host.historyModel
                property bool isBusy: false
                property int multiSelectRevision: 0
                property string fileHistoryPath: ""
                property bool lineHistoryActive: false
                function isShaSelected(s) { return false; }
                function isShaEffectivelySelected(s) { return false; }
            }

            CommitGraphTable {
                id: table
                objectName: "graphTable"
                anchors.fill: parent
                coordinateHost: host
                branchManager: fakeBranchManager
                showInlineCommitDescription: host.showDescription
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir / "InlineDescriptionProbe.qml").string())));

    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(1000, 300);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    root->setProperty("historyModel", QVariant::fromValue(static_cast<QObject*>(&historyModel)));
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    REQUIRE(rootItem != nullptr);
    rootItem->setParentItem(window.contentItem());
    window.show();
    QCoreApplication::processEvents();
    QTest::qWait(50);

    auto* tableItem = rootItem->findChild<QQuickItem*>(QStringLiteral("graphTable"));
    REQUIRE(tableItem != nullptr);

    std::function<void(QQuickItem*, std::vector<QQuickItem*>&)> collectDescriptions =
        [&](QQuickItem* item, std::vector<QQuickItem*>& out)
    {
        if (!item) return;
        if (item->objectName() == QLatin1String("commitInlineDescriptionText"))
        {
            out.push_back(item);
        }
        for (auto* child : item->childItems())
        {
            collectDescriptions(child, out);
        }
    };

    const auto findRowText = [](QQuickItem* descItem, const QString& siblingName) -> QQuickItem*
    {
        if (!descItem || !descItem->parentItem()) return nullptr;
        for (auto* child : descItem->parentItem()->childItems())
        {
            if (child->objectName() == siblingName) return child;
        }
        return nullptr;
    };

    // Disabled by default: every inline description is hidden
    std::vector<QQuickItem*> descriptions;
    collectDescriptions(tableItem, descriptions);
    REQUIRE(descriptions.size() == 3);
    for (auto* desc : descriptions)
    {
        CHECK_FALSE(desc->isVisible());
    }

    // Enable the option
    root->setProperty("showDescription", true);
    QCoreApplication::processEvents();
    QTest::qWait(30);

    int visibleCount = 0;
    for (auto* desc : descriptions)
    {
        auto* subject = findRowText(desc, QStringLiteral("commitSubjectText"));
        REQUIRE(subject != nullptr);
        const QString subjText = subject->property("text").toString();

        if (subjText == QLatin1String("Short title"))
        {
            CHECK(desc->isVisible());
            CHECK(desc->property("text").toString() == QStringLiteral("First line of body Second line with extra spaces"));
            CHECK(desc->x() > subject->x() + subject->width());
            CHECK(desc->width() >= 24.0);
            ++visibleCount;
        }
        else if (subjText == QLatin1String("No body commit"))
        {
            CHECK_FALSE(desc->isVisible());
        }
        else
        {
            // Very long subject: no room left, so description stays hidden and subject is never squeezed
            CHECK_FALSE(desc->isVisible());
            CHECK(subject->width() > 200.0);
        }
    }
    CHECK(visibleCount == 1);
}
