#include "support/viewmodel_test_prelude.hpp"

TEST_CASE (
"QuickOpenViewModel provides multi-group selection and deterministic deduplication"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    auto repoA = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoAPath, .displayName = "Repo A"});
    auto repoB = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoBPath, .displayName = "Repo B"});
    auto repoC = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoCPath, .displayName = "Repo C"});

    // Grp 1: [A, B]
    // Grp 2: [B, C] -> B is shared
    auto grp1 = *ctx.groupService->createGroup("Frontend Group", {repoA.id, repoB.id});
    auto grp2 = *ctx.groupService->createGroup("Backend Group", {repoB.id, repoC.id});

    QuickOpenViewModel vm(*ctx.groupService, *ctx.repoService);

    CHECK(vm.selectedGroupIds().isEmpty());
    CHECK(vm.hasSelection() == false);
    CHECK(vm.resolvedRepositoriesCount() == 0);
    CHECK(vm.deduplicatedCount() == 0);

    const QString g1Id = QString::fromStdString(grp1.id.value());
    const QString g2Id = QString::fromStdString(grp2.id.value());

    // Select Group 1
    vm.toggleGroup(g1Id);
    CHECK(vm.selectedGroupIds().size() == 1);
    CHECK(vm.hasSelection() == true);
    CHECK(vm.resolvedRepositoriesCount() == 2);
    CHECK(vm.deduplicatedCount() == 0);

    // Select Group 2 as well -> B is shared!
    vm.toggleGroup(g2Id);
    CHECK(vm.selectedGroupIds().size() == 2);
    CHECK(vm.resolvedRepositoriesCount() == 3); // A, B, C
    CHECK(vm.deduplicatedCount() == 1); // 1 duplicate united

    // Verify resolved repo details
    const auto resolved = vm.resolvedRepositories();
    REQUIRE(resolved.size() == 3);
    CHECK(resolved[0].toMap().value("displayName").toString().toStdString() == "Repo A");
    CHECK(resolved[1].toMap().value("displayName").toString().toStdString() == "Repo B");
    CHECK(resolved[2].toMap().value("displayName").toString().toStdString() == "Repo C");

    // Open Quick Session
    QSignalSpy sessionSpy(&vm, &QuickOpenViewModel::quickSessionStarted);
    bool sessionStarted = vm.openQuickSession();
    REQUIRE(sessionStarted);
    REQUIRE(sessionSpy.count() == 1);
    const auto passedIds = sessionSpy.takeFirst().at(0).toStringList();
    CHECK(passedIds.size() == 3);

    // Clear selection
    vm.clearSelection();
    CHECK(vm.selectedGroupIds().isEmpty());
    CHECK(vm.resolvedRepositoriesCount() == 0);
    CHECK(vm.deduplicatedCount() == 0);

    // Guard on empty open session
    QSignalSpy errorSpy(&vm, &QuickOpenViewModel::errorOccurred);
    CHECK_FALSE(vm.openQuickSession());
    CHECK(errorSpy.count() == 1);
}


TEST_CASE (
"QuickOpenViewModel mixes groups and individual repositories"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    auto repoA = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoAPath, .displayName = "Repo A"});
    auto repoB = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoBPath, .displayName = "Repo B"});
    auto repoC = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoCPath, .displayName = "Repo C"});

    // Grp 1: [A, B]; C belongs to no group
    auto grp1 = *ctx.groupService->createGroup("Frontend Group", {repoA.id, repoB.id});

    QuickOpenViewModel vm(*ctx.groupService, *ctx.repoService);
    vm.refreshCatalog();
    CHECK(vm.totalGroupsCount() == 1);
    CHECK(vm.totalRepositoriesCount() == 3);
    CHECK(vm.availableRepositories().size() == 3);

    const QString g1Id = QString::fromStdString(grp1.id.value());
    const QString aId = QString::fromStdString(repoA.id.value());
    const QString cId = QString::fromStdString(repoC.id.value());

    SECTION("Only individual repositories")
    {
        vm.toggleRepository(cId);
        CHECK(vm.hasSelection());
        CHECK(vm.selectedGroupIds().isEmpty());
        REQUIRE(vm.resolvedRepositoriesCount() == 1);
        const auto entry = vm.resolvedRepositories()[0].toMap();
        CHECK(entry.value("displayName").toString() == "Repo C");
        CHECK(entry.value("isExplicit").toBool());
        CHECK(entry.value("sourceGroups").toStringList().isEmpty());
        CHECK(vm.groupCoverage().isEmpty());

        QSignalSpy sessionSpy(&vm, &QuickOpenViewModel::quickSessionStarted);
        REQUIRE(vm.openQuickSession());
        CHECK(sessionSpy.takeFirst().at(0).toStringList() == QStringList{cId});

        vm.toggleRepository(cId);
        CHECK_FALSE(vm.hasSelection());
        CHECK(vm.resolvedRepositoriesCount() == 0);
    }

    SECTION("Group plus an extra repository")
    {
        vm.toggleGroup(g1Id);
        vm.toggleRepository(cId);
        REQUIRE(vm.resolvedRepositoriesCount() == 3);
        CHECK(vm.deduplicatedCount() == 0);

        const auto resolved = vm.resolvedRepositories();
        CHECK(resolved[0].toMap().value("sourceGroups").toStringList() == QStringList{"Frontend Group"});
        CHECK_FALSE(resolved[0].toMap().value("isExplicit").toBool());
        CHECK(resolved[2].toMap().value("displayName").toString() == "Repo C");
        CHECK(resolved[2].toMap().value("isExplicit").toBool());

        const auto coverage = vm.groupCoverage();
        CHECK(coverage.value(aId).toStringList() == QStringList{"Frontend Group"});
        CHECK_FALSE(coverage.contains(cId));

        vm.clearSelection();
        CHECK(vm.selectedRepositoryIds().isEmpty());
        CHECK(vm.selectedGroupIds().isEmpty());
        CHECK(vm.resolvedRepositoriesCount() == 0);
    }

    SECTION("Individual repository already included by a selected group is merged")
    {
        vm.toggleRepository(aId);
        vm.toggleGroup(g1Id);
        REQUIRE(vm.resolvedRepositoriesCount() == 2);
        CHECK(vm.deduplicatedCount() == 1);
        const auto first = vm.resolvedRepositories()[0].toMap();
        CHECK(first.value("isExplicit").toBool());
        CHECK(first.value("sourceGroups").toStringList() == QStringList{"Frontend Group"});

        // Deselecting the group keeps the individual pick
        vm.toggleGroup(g1Id);
        REQUIRE(vm.resolvedRepositoriesCount() == 1);
        CHECK(vm.resolvedRepositories()[0].toMap().value("id").toString() == aId);
    }

    SECTION("Filter applies to groups and repositories")
    {
        vm.setFilterText("repo c");
        CHECK(vm.availableRepositories().size() == 1);
        CHECK(vm.availableGroups().isEmpty());

        vm.setFilterText("frontend");
        CHECK(vm.availableGroups().size() == 1);
        CHECK(vm.availableRepositories().isEmpty());

        vm.setFilterText({});
        CHECK(vm.availableRepositories().size() == 3);
    }

    SECTION("Refreshing the catalog drops selections of removed repositories")
    {
        vm.toggleRepository(cId);
        REQUIRE(ctx.repoService->unregisterRepository(repoC.id).has_value());
        vm.refreshCatalog();
        CHECK(vm.selectedRepositoryIds().isEmpty());
        CHECK(vm.resolvedRepositoriesCount() == 0);
    }
}
