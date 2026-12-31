#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"
#include "support/qml_window_test_support.hpp"

TEST_CASE("Flux UI Kit QML components load and instantiate cleanly", "[qml][ui]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QQmlEngine engine;
    const auto qmlBaseDir = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml";

    auto requireValidComponent = [&](const std::filesystem::path& filePath) -> std::unique_ptr<QObject>
    {
        QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromStdString(filePath.string())));
        INFO("QML component errors for " << filePath.string() << ": " << component.errorString().toStdString());
        REQUIRE(component.isReady());
        std::unique_ptr<QObject> obj(component.create());
        REQUIRE(obj != nullptr);
        return obj;
    };

    auto themeObj = requireValidComponent(qmlBaseDir / "themes" / "FluxTheme.qml");
    CHECK(themeObj->property("radiusSm").toInt() == 8);
    CHECK(themeObj->property("radiusMd").toInt() == 10);
    CHECK(themeObj->property("radiusLg").toInt() == 14);
    CHECK(themeObj->property("animFast").toInt() == 120);

    auto menuObj = requireValidComponent(qmlBaseDir / "views" / "FluxMenu.qml");
    CHECK(menuObj->property("topPadding").toReal() == 6.0);

    auto menuItemObj = requireValidComponent(qmlBaseDir / "views" / "FluxMenuItem.qml");
    CHECK_FALSE(menuItemObj->property("isDestructive").toBool());
    // Explicit flag (icons are no longer part of the label)
    menuItemObj->setProperty("destructive", true);
    CHECK(menuItemObj->property("isDestructive").toBool());
    menuItemObj->setProperty("destructive", false);
    // Labels naming a destructive action are still recognised
    menuItemObj->setProperty("text", QStringLiteral("Delete branch..."));
    CHECK(menuItemObj->property("isDestructive").toBool());

    auto separatorObj = requireValidComponent(qmlBaseDir / "views" / "FluxMenuSeparator.qml");
    CHECK(separatorObj->property("implicitHeight").toReal() == 9.0);

    auto checkBoxObj = requireValidComponent(qmlBaseDir / "views" / "FluxCheckBox.qml");
    CHECK(checkBoxObj->property("fontSize").toInt() == 11);

    auto branchSwitcherObj = requireValidComponent(qmlBaseDir / "views" / "BranchSwitcherDropdown.qml");
    CHECK(branchSwitcherObj->property("implicitHeight").toInt() == 32);

    requireValidComponent(qmlBaseDir / "views" / "CreateBranchModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "CreateTagModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "CreateWorktreeModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "PullRequestModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "BranchManagerModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "StashManagerModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "BatchProgressModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "ConflictResolverModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "CloneRepositoryModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "DiffOverviewScrollBar.qml");
    requireValidComponent(qmlBaseDir / "views" / "DiffHunkStageActions.qml");
    requireValidComponent(qmlBaseDir / "views" / "DiffViewerPanel.qml");
    requireValidComponent(qmlBaseDir / "views" / "MarkdownPreviewView.qml");
    requireValidComponent(qmlBaseDir / "views" / "RichFilePreviewView.qml");
    requireValidComponent(qmlBaseDir / "views" / "EditCommitMessageModal.qml");
    requireValidComponent(qmlBaseDir / "views" / "CommitHistoryPanel.qml");
    requireValidComponent(qmlBaseDir / "views" / "WorkspaceSessionView.qml");

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine appEngine;
    bootstrap.registerWithQml(appEngine);
    {
        QQmlComponent hubComp(&appEngine, QUrl::fromLocalFile(QString::fromStdString((qmlBaseDir / "views" / "HomeHubView.qml").string())));
        INFO("QML component errors for HomeHubView.qml: " << hubComp.errorString().toStdString());
        REQUIRE(hubComp.isReady());
        std::unique_ptr<QObject> hubObj(hubComp.create());
        REQUIRE(hubObj != nullptr);
    }
    {
        QQmlComponent quickOpenComp(&appEngine, QUrl::fromLocalFile(QString::fromStdString((qmlBaseDir / "views" / "QuickOpenModal.qml").string())));
        INFO("QML component errors for QuickOpenModal.qml: " << quickOpenComp.errorString().toStdString());
        REQUIRE(quickOpenComp.isReady());
        std::unique_ptr<QObject> quickOpenObj(quickOpenComp.create());
        REQUIRE(quickOpenObj != nullptr);
    }

    SECTION("Topbar Stash and Pop buttons are visible only when WIP changes or stashes exist")
    {
        TestContext ctx;
        auto r1Res = ctx.repoService->registerRepository({
            .localPath = ctx.repoAPath,
            .displayName = "Repo 1"
        });
        REQUIRE(r1Res.has_value());

        MockFullGitOps mockOps;
        mockOps.statusToReturn = gf::git::bo::RepoWorkingTreeStatus{}; // clean working tree
        mockOps.stashesToReturn.clear();                               // 0 stashes

        gf::git::bl::GitWorkingTreeService statusService(mockOps);
        gf::git::bl::GitStagingService stagingService(mockOps);
        gf::git::bl::GitDiffService diffService(mockOps);
        gf::git::bl::GitBranchService branchService(mockOps);
        gf::git::bl::GitHistoryService historyService(mockOps);
        gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
        gf::git::bl::GitStashService stashService(mockOps);
        gf::git::bl::GitRebaseService rebaseService(mockOps);
        gf::git::bl::GitConflictService conflictService(mockOps);

        WorkspaceSessionViewModel sessionVm(
            *ctx.repoService,
            *ctx.workspaceService,
            statusService,
            stagingService,
            diffService,
            branchService,
            historyService,
            remoteMergeService,
            stashService,
            rebaseService,
            conflictService
        );

        auto sessionViewObj = requireValidComponent(qmlBaseDir / "views" / "WorkspaceSessionView.qml");
        sessionViewObj->setProperty("sessionVm", QVariant::fromValue(static_cast<QObject*>(&sessionVm)));

        // The toolbar buttons come from Loaders (toolbar profile): look them up in the visual tree.
        auto* sessionViewItem = qobject_cast<QQuickItem*>(sessionViewObj.get());
        REQUIRE(sessionViewItem);
        auto* stashBtn = gf::tests::findItemByName(sessionViewItem, QStringLiteral("topbarStashButton"));
        auto* popBtn = gf::tests::findItemByName(sessionViewItem, QStringLiteral("topbarPopButton"));
        REQUIRE(stashBtn != nullptr);
        REQUIRE(popBtn != nullptr);

        // 1. Clean working tree and 0 stashes -> neither Stash nor Pop is shown
        sessionVm.openRepository(
            QString::fromStdString(r1Res->id.value()),
            QStringLiteral("Repo 1"),
            QString::fromStdString(ctx.repoAPath.string())
        );
        REQUIRE(sessionVm.waitForIdle());
        CHECK_FALSE(sessionViewObj->property("hasWipChanges").toBool());
        CHECK_FALSE(sessionViewObj->property("hasStashes").toBool());
        CHECK_FALSE(stashBtn->property("visible").toBool());
        CHECK_FALSE(popBtn->property("visible").toBool());

        // 2. WIP changes present and 0 stashes -> only Stash is shown, Pop is hidden
        gf::git::bo::WorkingTreeFileItem dirtyFile{
            .path = "src/main.cpp",
            .originalPath = {},
            .kind = gf::git::bo::FileChangeKind::Modified,
            .statusCode = 'M'
        };
        mockOps.statusToReturn.unstagedFiles = {dirtyFile};
        sessionVm.checkWorkingTreeUpdates();
        REQUIRE(sessionVm.waitForIdle());
        CHECK(sessionViewObj->property("hasWipChanges").toBool());
        CHECK_FALSE(sessionViewObj->property("hasStashes").toBool());
        CHECK(stashBtn->property("visible").toBool());
        CHECK_FALSE(popBtn->property("visible").toBool());

        // 3. Stash pushed (clean WIP, 1 stash) -> Stash is hidden, Pop is shown
        mockOps.statusToReturn.unstagedFiles.clear();
        mockOps.stashesToReturn = {
            gf::git::bo::GitStashItem{
                .index = 0,
                .selector = "stash@{0}",
                .commitSha = "abc1234",
                .dateIso = "2026-11-18",
                .message = "WIP on main",
                .branchName = "main"
            }
        };
        REQUIRE(sessionVm.stashManager()->push(QStringLiteral("WIP on main")));
        REQUIRE(sessionVm.waitForIdle());
        CHECK_FALSE(sessionViewObj->property("hasWipChanges").toBool());
        CHECK(sessionViewObj->property("hasStashes").toBool());
        CHECK(sessionViewObj->property("stashCount").toInt() == 1);
        CHECK_FALSE(stashBtn->property("visible").toBool());
        CHECK(popBtn->property("visible").toBool());

        // 4. Both WIP changes and 1 stash present -> both Stash and Pop are shown
        mockOps.statusToReturn.unstagedFiles = {dirtyFile};
        sessionVm.checkWorkingTreeUpdates();
        REQUIRE(sessionVm.waitForIdle());
        CHECK(sessionViewObj->property("hasWipChanges").toBool());
        CHECK(sessionViewObj->property("hasStashes").toBool());
        CHECK(stashBtn->property("visible").toBool());
        CHECK(popBtn->property("visible").toBool());
    }

    SECTION("DiffOverviewScrollBar computes thumb geometry and scrolls attached Flickable")
    {
        QQmlComponent flickComp(&engine);
        flickComp.setData(
            "import QtQuick\n"
            "Flickable {\n"
            "    width: 300\n"
            "    height: 200\n"
            "    contentWidth: 300\n"
            "    contentHeight: 2000\n"
            "}\n",
            QUrl()
        );
        REQUIRE(flickComp.isReady());
        std::unique_ptr<QObject> flickObj(flickComp.create());
        REQUIRE(flickObj != nullptr);

        auto barObj = requireValidComponent(qmlBaseDir / "views" / "DiffOverviewScrollBar.qml");
        CHECK(barObj->property("implicitWidth").toInt() == 28);
        barObj->setProperty("width", 28);
        barObj->setProperty("height", 200);
        barObj->setProperty("flickable", QVariant::fromValue(flickObj.get()));

        QVariantList markers;
        markers.append(QVariantMap{{"start", 0.1}, {"end", 0.2}, {"side", "old"}});
        markers.append(QVariantMap{{"start", 0.5}, {"end", 0.6}, {"side", "new"}});
        barObj->setProperty("markers", markers);

        CHECK(barObj->property("scrollable").toBool());
        CHECK(barObj->property("maxScroll").toReal() == 1800.0);
        CHECK(barObj->property("thumbY").toReal() == 0.0);

        const double maxThumbY = barObj->property("maxThumbY").toReal();
        REQUIRE(maxThumbY > 0.0);

        // Scroll to the midpoint of the track
        QMetaObject::invokeMethod(barObj.get(), "scrollToThumbY", Q_ARG(QVariant, maxThumbY * 0.5));
        CHECK(flickObj->property("contentY").toReal() == 900.0);
        CHECK(barObj->property("thumbY").toReal() == maxThumbY * 0.5);

        // Scroll to the bottom of the track
        QMetaObject::invokeMethod(barObj.get(), "scrollToThumbY", Q_ARG(QVariant, maxThumbY));
        CHECK(flickObj->property("contentY").toReal() == 1800.0);
    }

    SECTION("DiffViewerPanel selection and copy integration")
    {
        MockFullGitOps mockOps;
        gf::git::bl::GitDiffService diffService(mockOps);
        DiffViewModel diffVm(diffService);

        gf::git::bo::DiffHunk hunk;
        hunk.header = "@@ -1,1 +1,2 @@";
        hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "alpha"});
        hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 2, .content = "beta"});
        mockOps.diffToReturn.oldPath = "sample.txt";
        mockOps.diffToReturn.newPath = "sample.txt";
        mockOps.diffToReturn.hunks = {hunk};

        REQUIRE(diffVm.loadDiff(QString::fromStdString(std::filesystem::temp_directory_path().string()), "sample.txt", "unstaged"));
        REQUIRE(diffVm.waitForIdle());

        auto panelObj = requireValidComponent(qmlBaseDir / "views" / "DiffViewerPanel.qml");
        QQuickWindow window;
        window.resize(1200, 800);
        auto* panelItem = qobject_cast<QQuickItem*>(panelObj.get());
        REQUIRE(panelItem != nullptr);
        panelItem->setParentItem(window.contentItem());
        panelItem->setSize(QSizeF(1200, 800));
        window.show();
        QCoreApplication::processEvents();

        static thread_local int s_rangeErrorCount = 0;
        s_rangeErrorCount = 0;
        const auto prevHandler = qInstallMessageHandler(
            [](QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
            {
                if (msg.contains(QStringLiteral("RangeError")) || msg.contains(QStringLiteral("Maximum call stack")))
                {
                    ++s_rangeErrorCount;
                }
                (void)type;
                (void)ctx;
            });

        panelObj->setProperty("diffViewer", QVariant::fromValue(static_cast<QObject*>(&diffVm)));
        QCoreApplication::processEvents();

        CHECK_FALSE(panelObj->property("hasSelection").toBool());
        QMetaObject::invokeMethod(panelObj.get(), "selectAllInActiveView");
        QCoreApplication::processEvents();
        CHECK(panelObj->property("hasSelection").toBool());
        CHECK(panelObj->property("selTarget").toString() == "split-right");
        CHECK(s_rangeErrorCount == 0);

        // Rapid file switching with active selection and mixed modes must not recurse or stall
        const QString repoStr = QString::fromStdString(std::filesystem::temp_directory_path().string());
        for (int i = 0; i < 6; ++i)
        {
            const QString nextPath = (i % 2 == 0) ? QStringLiteral("doc_%1.md").arg(i) : QStringLiteral("src_%1.cpp").arg(i);
            mockOps.diffToReturn.oldPath = nextPath.toStdString();
            mockOps.diffToReturn.newPath = nextPath.toStdString();
            REQUIRE(diffVm.loadDiff(repoStr, nextPath, "unstaged"));
            CHECK(diffVm.loadingFilePath() == nextPath);
        }
        REQUIRE(diffVm.waitForIdle());
        QCoreApplication::processEvents();
        CHECK(diffVm.filePath() == "src_5.cpp");
        CHECK(diffVm.loadingFilePath().isEmpty());
        CHECK(s_rangeErrorCount == 0);

        QMetaObject::invokeMethod(panelObj.get(), "clearSelection");
        QCoreApplication::processEvents();
        CHECK_FALSE(panelObj->property("hasSelection").toBool());
        CHECK(s_rangeErrorCount == 0);

        qInstallMessageHandler(prevHandler);
        panelItem->setParentItem(nullptr);
    }

    SECTION("Native Scene Graph items (CommitGraphRoutes and CircularAvatarMask) instantiate without QML Canvas")
    {
        QQmlComponent probe(&engine);
        probe.setData(R"(
            import QtQuick
            import GitFlux.Native
            import "views"
            import "themes"

            Item {
                width: 240
                height: 80
                FluxTheme { id: theme }

                CommitGraphLaneCell {
                    objectName: "laneCell"
                    width: 120
                    height: 36
                    theme: theme
                    sha: "abc1234"
                    graphLane: 1
                    graphColor: "#06B6D4"
                    structuredDecorations: [{ name: "main", type: "local", isHead: true }]
                    graphRoutes: [
                        { fromLane: 0, toLane: 0, color: "#06B6D4", type: 0, dashed: false },
                        { fromLane: 1, toLane: 0, color: "#A855F7", type: 1, dashed: true }
                    ]
                }

                FluxAvatarBadge {
                    objectName: "avatarBadge"
                    x: 130
                    width: 32
                    height: 32
                    initials: "GF"
                    ringColor: "#06B6D4"
                    ringWidth: 1.5
                }
            }
        )", QUrl::fromLocalFile(QString::fromStdString((qmlBaseDir / "NativeGraphProbe.qml").string())));

        INFO("QML errors: " << probe.errorString().toStdString());
        REQUIRE(probe.isReady());
        std::unique_ptr<QObject> root(probe.create());
        REQUIRE(root != nullptr);

        auto* laneCell = root->findChild<QQuickItem*>(QStringLiteral("laneCell"));
        auto* avatarBadge = root->findChild<QQuickItem*>(QStringLiteral("avatarBadge"));
        REQUIRE(laneCell != nullptr);
        REQUIRE(avatarBadge != nullptr);

        // Neither component should instantiate a heavy QML Canvas anymore
        auto containsCanvas = [](QQuickItem* parent)
        {
            std::function<bool(QQuickItem*)> walk = [&](QQuickItem* it) -> bool
            {
                if (!it) return false;
                if (QString::fromLatin1(it->metaObject()->className()).contains(QLatin1String("Canvas")))
                {
                    return true;
                }
                for (auto* c : it->childItems())
                {
                    if (walk(c)) return true;
                }
                return false;
            };
            return walk(parent);
        };
        CHECK_FALSE(containsCanvas(laneCell));
        CHECK_FALSE(containsCanvas(avatarBadge));
    }
}

