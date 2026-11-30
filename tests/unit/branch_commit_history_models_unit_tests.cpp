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
                .authorEmail = "alexviolattolibero.it@gmail.com",
                .authorDateIso = "2026-10-28T14:29:51+01:00",
                .committerName = "Dokjolly0",
                .committerEmail = "alexviolattolibero.it@gmail.com",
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
        CHECK(model.data(idx, CommitHistoryListModel::CommitterNameRole).toString() == "Dokjolly0");
        // Avatar should resolve to Dokjolly0's GitHub avatar because authorName has spaces while committerName is a GitHub handle
        CHECK(model.data(idx, CommitHistoryListModel::AuthorAvatarUrlRole).toString() == "https://github.com/Dokjolly0.png?size=64");
        CHECK(model.data(idx, CommitHistoryListModel::CommitterAvatarUrlRole).toString() == "https://github.com/Dokjolly0.png?size=64");

        std::vector<gf::git::bo::GitCommitLogItem> fullNameCommits = {
            gf::git::bo::GitCommitLogItem{
                .sha = "1e4ae7a000000000000000000000000000000000",
                .shortSha = "1e4ae7a",
                .parents = {"parent1"},
                .authorName = "Alex Violatto",
                .authorEmail = "alexviolattolibero.it@gmail.com",
                .authorDateIso = "2026-11-10T09:56:48+01:00",
                .committerName = "Alex Violatto",
                .committerEmail = "alexviolattolibero.it@gmail.com",
                .committerDateIso = "2026-11-10T09:56:48+01:00",
                .subject = "fix(desktop,git): prevent main-thread UI freeze",
                .body = "",
                .refDecorations = {}
            }
        };
        model.setCommits(fullNameCommits);
        REQUIRE(model.rowCount() == 1);
        auto idxFull = model.index(0);
        CHECK(model.data(idxFull, CommitHistoryListModel::AuthorAvatarUrlRole).toString() == "https://github.com/Dokjolly0.png?size=64");
        CHECK(model.data(idxFull, CommitHistoryListModel::CommitterAvatarUrlRole).toString() == "https://github.com/Dokjolly0.png?size=64");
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
                .authorName = "Dokjolly0",
                .authorEmail = "alexviolattolibero.it@gmail.com",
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
                .authorName = "Dokjolly0",
                .authorEmail = "alexviolattolibero.it@gmail.com",
                .authorDateIso = "2026-11-08T16:41:20Z",
                .subject = "feat(windows): add console for debugging",
                .refDecorations = {"origin/main"}
            },
            gf::git::bo::GitCommitLogItem{
                .sha = "root111122223333444455556666777788889999",
                .shortSha = "root111",
                .parents = {},
                .authorName = "Dokjolly0",
                .authorEmail = "alexviolattolibero.it@gmail.com",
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
        CHECK(model.findTargetBranchAt(1, "develop") == "origin/main"); // Aligned main+origin/main shows origin/main
        CHECK(model.findTargetBranchAt(1, "main").isEmpty()); // Same branch ref excluded
        CHECK(model.findTargetBranchAt(1, "origin/main").isEmpty());
        CHECK(model.findTargetBranchAt(2, "develop") == "feature/ui"); // Local preferred over remote
        CHECK(model.findTargetBranchAt(2, "feature/ui") == "origin/release"); // Fallback to remote when local is excluded
        CHECK(model.findTargetBranchAt(3, "develop").isEmpty()); // Tag-only commit
        CHECK(model.findTargetBranchAt(4, "develop").isEmpty()); // Stash commit
        CHECK(model.findTargetBranchAt(5, "develop").isEmpty()); // Plain commit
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
}

