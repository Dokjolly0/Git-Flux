#include "support/viewmodel_test_prelude.hpp"
#include <QQmlContext>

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

TEST_CASE (
"QuickOpenViewModel searches groups and repositories together"
,
"[desktop][mvvm]"
)
 {
    TestContext ctx;
    auto api = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoAPath, .displayName = "api-gateway"});
    auto web = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoBPath, .displayName = "web-client"});
    auto docs = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoCPath, .displayName = "api-docs"});

    auto backend = *ctx.groupService->createGroup("Backend API", {api.id}, "#34D399");
    auto platform = *ctx.groupService->createGroup("Platform", {web.id, docs.id});
    auto frontend = *ctx.groupService->createGroup("Frontend", {web.id});

    QuickOpenViewModel vm(*ctx.groupService, *ctx.repoService);
    vm.refreshCatalog();
    CHECK_FALSE(vm.isSearching());
    CHECK(vm.searchResults().isEmpty());

    SECTION("A query returns both sections, each preceded by its header")
    {
        vm.setFilterText(QStringLiteral("api"));
        REQUIRE(vm.isSearching());

        const auto results = vm.searchResults();
        // header(groups), Backend API, Platform (via api-docs), header(repositories), api-gateway, api-docs
        REQUIRE(results.size() == 6);
        CHECK(results[0].toMap().value("kind").toString() == "header");
        CHECK(results[0].toMap().value("section").toString() == "groups");
        CHECK(results[0].toMap().value("count").toInt() == 2);

        const auto byName = results[1].toMap();
        CHECK(byName.value("kind").toString() == "group");
        CHECK(byName.value("name").toString() == "Backend API");
        CHECK(byName.value("matchedByName").toBool());

        // A group matches through the names of its repositories
        const auto viaRepo = results[2].toMap();
        CHECK(viaRepo.value("name").toString() == "Platform");
        CHECK_FALSE(viaRepo.value("matchedByName").toBool());
        CHECK(viaRepo.value("matchedRepositories").toStringList() == QStringList{"api-docs"});

        CHECK(results[3].toMap().value("section").toString() == "repositories");
        CHECK(results[3].toMap().value("count").toInt() == 2);
        CHECK(results[4].toMap().value("kind").toString() == "repository");
        // Repositories keep the catalog order: compare as a set
        QStringList repoNames{results[4].toMap().value("displayName").toString(),
                              results[5].toMap().value("displayName").toString()};
        repoNames.sort();
        CHECK(repoNames == QStringList{"api-docs", "api-gateway"});
    }

    SECTION("Empty sections are omitted")
    {
        vm.setFilterText(QStringLiteral("frontend"));
        const auto results = vm.searchResults();
        REQUIRE(results.size() == 2);
        CHECK(results[0].toMap().value("section").toString() == "groups");
        CHECK(results[1].toMap().value("id").toString() == QString::fromStdString(frontend.id.value()));
    }

    SECTION("No match yields no results; clearing the filter leaves search mode")
    {
        vm.setFilterText(QStringLiteral("zzz"));
        CHECK(vm.isSearching());
        CHECK(vm.searchResults().isEmpty());

        vm.setFilterText(QStringLiteral("  "));
        CHECK_FALSE(vm.isSearching());
        CHECK(vm.searchResults().isEmpty());
        CHECK(vm.availableGroups().size() == 3);
    }

    SECTION("Repositories included by a selected group expose the group color")
    {
        vm.toggleGroup(QString::fromStdString(backend.id.value()));
        const QString apiId = QString::fromStdString(api.id.value());
        CHECK(vm.groupCoverageColors().value(apiId).toString().compare("#34D399", Qt::CaseInsensitive) == 0);
        CHECK(vm.resolvedRepositories()[0].toMap().value("sourceGroupColor").toString()
                  .compare("#34D399", Qt::CaseInsensitive) == 0);
        CHECK_FALSE(vm.groupCoverageColors().contains(QString::fromStdString(web.id.value())));

        // The first selected group decides the color of a shared repository
        vm.toggleGroup(QString::fromStdString(platform.id.value()));
        const QString webId = QString::fromStdString(web.id.value());
        CHECK(vm.groupCoverageColors().value(webId).toString() ==
              QString::fromUtf8(platform.resolvedColor().data(), static_cast<qsizetype>(platform.resolvedColor().size())));
    }
}

namespace
{
    QQuickItem* findQuickOpenItem(QQuickItem* root, const char* objectName)
    {
        return root->findChild<QQuickItem*>(QString::fromLatin1(objectName));
    }
} // namespace

TEST_CASE (
"QuickOpenModal shows unified results while searching and drives them from the keyboard"
,
"[qml][ui][quickopen]"
)
 {
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    TestContext ctx;
    auto api = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoAPath, .displayName = "api-gateway"});
    auto web = *ctx.repoService->registerRepository(RegisterRepositoryRequest{.localPath = ctx.repoBPath, .displayName = "web-client"});
    auto backend = *ctx.groupService->createGroup("Backend API", {api.id});
    (void)web;

    QuickOpenViewModel vm(*ctx.groupService, *ctx.repoService);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("quickOpenVm"), &vm);

    const auto qmlPath = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views" / "QuickOpenModal.qml";
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromStdString(qmlPath.string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> object(component.create());
    auto* modal = qobject_cast<QQuickItem*>(object.get());
    REQUIRE(modal != nullptr);

    QQuickWindow window;
    window.resize(900, 640);
    modal->setParentItem(window.contentItem());
    modal->setWidth(900);
    modal->setHeight(640);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));

    QMetaObject::invokeMethod(modal, "open");
    auto* tabs = findQuickOpenItem(modal, "quickOpenModeTabs");
    auto* results = findQuickOpenItem(modal, "quickOpenSearchResults");
    auto* filter = findQuickOpenItem(modal, "quickOpenFilterField");
    REQUIRE(tabs != nullptr);
    REQUIRE(results != nullptr);
    REQUIRE(filter != nullptr);
    CHECK(tabs->isVisible());
    CHECK_FALSE(results->isVisible());

    // Typing switches to the unified list and hides the tabs
    filter->forceActiveFocus();
    for (const char c : {'a', 'p', 'i'})
    {
        QTest::keyClick(&window, c);
    }
    CHECK(vm.filterText() == QStringLiteral("api"));
    CHECK_FALSE(tabs->isVisible());
    CHECK(results->isVisible());
    // header(groups), Backend API, header(repositories), api-gateway
    CHECK(results->property("count").toInt() == 4);
    // The cursor starts on the first result, not on the header
    CHECK(results->property("currentIndex").toInt() == 1);

    // Enter toggles the group under the cursor
    QTest::keyClick(&window, Qt::Key_Return);
    CHECK(vm.selectedGroupIds() == QStringList{QString::fromStdString(backend.id.value())});

    // Down skips the repositories header and lands on api-gateway, already covered by the group:
    // Enter must not pick it individually
    QTest::keyClick(&window, Qt::Key_Down);
    CHECK(results->property("currentIndex").toInt() == 3);
    QTest::keyClick(&window, Qt::Key_Return);
    CHECK(vm.selectedRepositoryIds().isEmpty());

    // Ctrl+Enter opens the session and closes the modal
    QSignalSpy sessionSpy(&vm, &QuickOpenViewModel::quickSessionStarted);
    QTest::keyClick(&window, Qt::Key_Return, Qt::ControlModifier);
    REQUIRE(sessionSpy.count() == 1);
    CHECK(sessionSpy.takeFirst().at(0).toStringList() == QStringList{QString::fromStdString(api.id.value())});
    CHECK_FALSE(modal->isVisible());
}

TEST_CASE (
"QuickOpenModal blocks hover and wheel for the views underneath"
,
"[qml][ui][quickopen]"
)
 {
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    TestContext ctx;
    QuickOpenViewModel vm(*ctx.groupService, *ctx.repoService);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("quickOpenVm"), &vm);

    // Stand-in for the Home: hover-enabled buttons (tooltips follow `hovered`) and a flickable
    QQmlComponent underComponent(&engine);
    underComponent.setData(R"(
        import QtQuick
        import QtQuick.Controls
        Item {
            width: 900; height: 640
            property alias backdropButton: backdropButton
            property alias centerButton: centerButton
            property alias list: list
            Button { id: backdropButton; x: 2; y: 2; width: 24; height: 24; hoverEnabled: true }
            ListView {
                id: list
                x: 300; y: 40; width: 300; height: 400
                model: 100
                delegate: Button { width: 300; height: 30; hoverEnabled: true }
            }
            Button { id: centerButton; x: 430; y: 590; width: 40; height: 24; hoverEnabled: true }
        }
    )", QUrl());
    INFO("QML errors: " << underComponent.errorString().toStdString());
    std::unique_ptr<QObject> underObject(underComponent.create());
    auto* under = qobject_cast<QQuickItem*>(underObject.get());
    REQUIRE(under != nullptr);

    const auto qmlPath = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views" / "QuickOpenModal.qml";
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromStdString(qmlPath.string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> object(component.create());
    auto* modal = qobject_cast<QQuickItem*>(object.get());
    REQUIRE(modal != nullptr);

    QQuickWindow window;
    window.resize(900, 640);
    under->setParentItem(window.contentItem());
    modal->setParentItem(window.contentItem());
    modal->setWidth(900);
    modal->setHeight(640);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    QMetaObject::invokeMethod(modal, "open");

    auto* backdropButton = under->property("backdropButton").value<QQuickItem*>();
    auto* centerButton = under->property("centerButton").value<QQuickItem*>();
    auto* list = under->property("list").value<QQuickItem*>();
    REQUIRE(backdropButton != nullptr);
    REQUIRE(centerButton != nullptr);
    REQUIRE(list != nullptr);

    // Over the darkened backdrop
    QTest::mouseMove(&window, QPoint(14, 14));
    QTest::qWait(20);
    CHECK_FALSE(backdropButton->property("hovered").toBool());

    // Over the modal container (footer area)
    QTest::mouseMove(&window, QPoint(450, 602));
    QTest::qWait(20);
    CHECK_FALSE(centerButton->property("hovered").toBool());

    // The wheel must not scroll what is underneath
    // Header area of the modal: nothing there consumes the wheel on its own
    const QPointF wheelPos(450, 70);
    QWheelEvent wheel(wheelPos, window.mapToGlobal(wheelPos.toPoint()), QPoint(), QPoint(0, -360),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&window, &wheel);
    QTest::qWait(50);
    CHECK(list->property("contentY").toReal() == 0.0);
}
