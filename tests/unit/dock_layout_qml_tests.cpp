#include <catch2/catch_test_macros.hpp>

#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/dock_layout_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QJsonDocument>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace
{
    using gf::tests::waitUntil;

    QPoint point(QQuickItem* item, double x = 0.5, double y = 0.5)
    {
        return item->mapToScene({item->width() * x, item->height() * y}).toPoint();
    }
}

TEST_CASE("Repository docking keeps the live panels while moving, cancelling and resetting", "[desktop][qml][dock]")
{
    if (!QCoreApplication::instance()) QQuickStyle::setStyle(QStringLiteral("Basic"));
    gf::tests::ensureQtApp();

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString repo = dir.path();
    gf::tests::runGit(repo, {"init", "-b", "main"});
    gf::tests::writeTextFile(repo + "/tracked.txt", "one\n");
    gf::tests::runGit(repo, {"add", "-A"});
    gf::tests::runGit(repo, {"-c", "user.name=Test", "-c", "user.email=test@example.com", "commit", "-m", "first"});

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(gf::desktop::pathToQString(gf::tests::mainQmlPath())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window);
    window->resize(1200, 640);
    window->show();
    window->requestActivate();
    REQUIRE(QTest::qWaitForWindowExposed(window));

    auto& session = bootstrap.workspaceSessionViewModel();
    session.openRepository("dock-test", "repo", repo);
    window->setProperty("currentView", QStringLiteral("session"));
    REQUIRE(session.waitForIdle());
    auto* content = window->contentItem();
    const auto item = [content](const char* name)
    {
        auto* found = gf::tests::findItemByName(content, QString::fromLatin1(name));
        INFO(name);
        REQUIRE(found);
        return found;
    };
    auto* panel = gf::tests::findItemByType(content, "CommitHistoryPanel");
    REQUIRE(panel);
    auto* host = item("repositoryDockHost");
    auto* model = session.dockLayout();
    REQUIRE(model);
    auto* inspector = item("dockInspector");
    auto* overlay = item("dockDropOverlay");
    auto* main = item("dockMain");
    REQUIRE(waitUntil([&] { return host->width() > 0 && inspector->x() > 0 && main->width() > 0; }));
    QPointer<QQuickItem> graph = gf::tests::findItemByType(panel, "CommitGraphTable");
    QPointer<QQuickItem> details = gf::tests::findItemByType(panel, "CommitInspectorPane");
    REQUIRE(graph);
    REQUIRE(details);

    const auto settleLayout = [&] {
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        REQUIRE(waitUntil([&] { return !frame.isEmpty(); }, 2000));
    };
    const auto drag = [&](const char* gripName, QPoint to)
    {
        auto* grip = item(gripName);
        CAPTURE(gripName, to.x(), to.y());
        // Qt Quick positions newly visible header controls during polish.
        settleLayout();
        CAPTURE(point(grip).x(), point(grip).y(), grip->width(), grip->height());
        REQUIRE(waitUntil([&] { return grip->isVisible() && grip->width() > 0; }));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, point(grip));
        QTest::mouseMove(window, to, 20);
        REQUIRE(waitUntil([&] { return overlay->isVisible(); }, 1500));
    };
    const auto release = [&](QPoint to)
    {
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
        REQUIRE_FALSE(overlay->isVisible());
    };
    const auto click = [&](const char* name)
    {
        auto* button = item(name);
        settleLayout();
        REQUIRE(waitUntil([&] { return button->isVisible() && button->width() > 0; }));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point(button));
    };

    SECTION("preview and Escape leave the open diff intact, a valid drop preserves the same objects")
    {
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
        REQUIRE(waitUntil([&] { return !panel->property("commitFiles").toList().isEmpty(); }));
        QMetaObject::invokeMethod(panel, "openFileDiff", Q_ARG(QVariant, panel->property("commitFiles").toList().front()));
        REQUIRE(waitUntil([&] { return panel->property("isDiffOpen").toBool(); }));
        QPointer<QQuickItem> diff = gf::tests::findItemByType(panel, "CommitDiffViewerPane");
        REQUIRE(diff);
        details->setProperty("fileSearchQuery", "tracked");
        const auto left = point(host, 0.15);
        drag("dockGrip_inspector", left);
        CHECK(item("dockPreview")->x() == 0);
        CHECK_FALSE(model->inspectorLeft());
        QTest::keyClick(window, Qt::Key_Escape);
        CHECK_FALSE(overlay->isVisible());
        release(left);
        REQUIRE_FALSE(model->inspectorLeft());
        CHECK(panel->property("isDiffOpen").toBool());

        const auto outside = point(host, 0.25, -0.02);
        drag("dockGrip_inspector", outside);
        release(outside);
        CHECK_FALSE(model->inspectorLeft());

        drag("dockGrip_inspector", left);
        const auto previewWidth = item("dockPreview")->width();
        release(left);
        REQUIRE(model->inspectorLeft());
        CHECK(inspector->x() == 0);
        CHECK(inspector->width() == previewWidth);
        CHECK(main->x() > 0);
        REQUIRE(diff);
        CHECK(diff == gf::tests::findItemByType(panel, "CommitDiffViewerPane"));
        CHECK(panel->property("selectedCommitRow").toInt() == 0);
        REQUIRE(details);
        CHECK(details->property("fileSearchQuery").toString() == "tracked");
    }

    SECTION("history and diff drag independently, resize, and switch tabs without reloading")
    {
        window->resize(1580, 860);
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
        REQUIRE(waitUntil([&] { return host->width() > 1500 && !panel->property("commitFiles").toList().isEmpty(); }));
        const auto file = panel->property("commitFiles").toList().front();
        QMetaObject::invokeMethod(panel, "openFileDiff", Q_ARG(QVariant, file));
        auto* holder = item("dockDiff");
        REQUIRE(waitUntil([&] { return holder->isVisible() && !session.commitDiffViewer()->isLoading(); }));
        QPointer<QQuickItem> viewer = gf::tests::findItemByType(panel, "CommitDiffViewerPane");
        REQUIRE(viewer);
        QSignalSpy reloads(session.commitDiffViewer(), &gf::desktop::DiffViewModel::diffLoaded);
        CHECK_FALSE(graph->isVisible());
        const auto right = point(host, 0.84);
        drag("dockGrip_diff", right);
        const auto preview = item("dockPreview")->position();
        release(right);
        REQUIRE(graph->isVisible());
        CHECK(holder->position() == preview);
        CHECK(holder->x() > main->x());
        CHECK(holder->y() == main->y());
        auto* handle = item("dockReviewHandle");
        const auto start = point(handle);
        const auto width = holder->width();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, start + QPoint(40, 0), 20);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(40, 0));
        REQUIRE(holder->width() == width - 40);
        handle->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Left);
        CHECK(holder->width() == width - 30);

        const auto bottom = point(host, 0.5, 0.93);
        drag("dockGrip_graph", bottom);
        release(bottom);
        CHECK(holder->y() < main->y());
        CHECK(holder->width() == main->width());
        const auto center = point(host);
        drag("dockGrip_diff", center);
        release(center);
        CHECK(holder->isVisible());
        CHECK_FALSE(graph->isVisible());
        click("dockGraphTab");
        CHECK(graph->isVisible());
        CHECK_FALSE(holder->isVisible());
        model->resetLayout();
        CHECK(holder->isVisible());
        CHECK_FALSE(graph->isVisible());
        CHECK_FALSE(item("dockGraphTab")->isVisible());
        CHECK(viewer == gf::tests::findItemByType(panel, "CommitDiffViewerPane"));
        CHECK(reloads.isEmpty());
        QMetaObject::invokeMethod(panel, "closeFileDiff");
        REQUIRE(graph->isVisible());
        const auto last = point(host, 0.92);
        drag("dockGrip_graph", last);
        release(last);
        CHECK(model->inspectorLeft());
    }

    SECTION("pinned staging remains independent of the selected commit and its file diff")
    {
        window->resize(1560, 850);
        gf::tests::writeTextFile(repo + "/tracked.txt", "two\n");
        session.refreshActiveTab();
        REQUIRE(session.waitForIdle());
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
        REQUIRE(waitUntil([&] { return panel->property("isWipSelected").toBool(); }));
        auto* staging = item("dockStaging");
        auto* box = gf::tests::findItemByType(staging, "WipCommitBox");
        REQUIRE(box);
        QPointer<QQuickItem> summary = gf::tests::findItemByType(box, "FluxTextField");
        REQUIRE(summary);
        summary->setProperty("text", QStringLiteral("Local draft"));
        auto* filters = item("stagingFilters");
        filters->setProperty("fileSearchQuery", "tracked");
        const auto left = point(host, 0.1);
        drag("dockGrip_staging", left);
        release(left);
        REQUIRE(model->stagingPosition() == "opposite");
        REQUIRE(staging->isVisible());
        CHECK(staging->mapToItem(host, QPointF{}).x() == 0);
        const auto initialWidth = staging->width();
        auto* handle = item("dockAuxiliaryHandle");
        const auto start = point(handle);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, start + QPoint(35, 0), 20);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(35, 0));
        CHECK(staging->width() == initialWidth + 35);

        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 1));
        REQUIRE(waitUntil([&] { return !panel->property("isWipSelected").toBool() &&
            !panel->property("commitFiles").toList().isEmpty(); }));
        CHECK(staging->isVisible());
        REQUIRE(details->isVisible());
        CHECK(details->property("fileSearchQuery").toString().isEmpty());
        CHECK(filters->property("fileSearchQuery").toString() == "tracked");
        const auto files = staging->property("files").toList();
        REQUIRE(files.size() == 1);
        REQUIRE(model->movePanel("diff", "bottom"));
        QMetaObject::invokeMethod(panel, "openWorkingDiff", Q_ARG(QVariant, files.front()));
        REQUIRE(waitUntil([&] { return panel->property("workingDiff").toBool() &&
            !session.commitDiffViewer()->isLoading(); }));
        CHECK(panel->property("selectedCommitRow").toInt() == 1);
        CHECK(session.commitDiffViewer()->currentRevision().isEmpty());
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
        REQUIRE(panel->property("isWipSelected").toBool());
        CHECK(panel->property("workingDiff").toBool());
        CHECK(panel->property("isDiffOpen").toBool());

        REQUIRE(session.workingTree()->stageFile(repo, "tracked.txt"));
        REQUIRE(waitUntil([&] { return panel->property("selectedFile").toMap().value("isStaged").toBool(); }));
        CHECK(panel->property("workingDiff").toBool());
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 1));
        REQUIRE(waitUntil([&] { return !panel->property("isWipSelected").toBool() &&
            !panel->property("commitFiles").toList().isEmpty(); }));
        QMetaObject::invokeMethod(panel, "openFileDiff", Q_ARG(QVariant, panel->property("commitFiles").toList().front()));
        REQUIRE(waitUntil([&] { return !session.commitDiffViewer()->currentRevision().isEmpty(); }));
        CHECK_FALSE(panel->property("workingDiff").toBool());
        REQUIRE(model->movePanel("staging", "tabs"));
        click("dockDetailsTab");
        CHECK_FALSE(staging->isVisible());
        click("dockStagingTab");
        CHECK(staging->isVisible());
        REQUIRE(summary);
        CHECK(summary->property("text").toString() == "Local draft");
        REQUIRE(model->movePanel("staging", "default"));
        CHECK_FALSE(staging->isVisible());
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
        REQUIRE(staging->isVisible());
        CHECK(summary->property("text").toString() == "Local draft");
    }

    SECTION("operation outcomes survive tab changes while staging follows the active repository")
    {
        auto* activity = item("dockOperations");
        auto* events = item("dockOperationsList");
        REQUIRE_FALSE(activity->isVisible());
        REQUIRE(session.branchManager()->createBranch(QStringLiteral("docking-test"), false));
        REQUIRE(waitUntil([&] { return events->property("count").toInt() == 1; }));
        REQUIRE(model->movePanel("operations", "tabs"));
        REQUIRE(activity->isVisible());
        CHECK(events->property("count").toInt() == 1);
        const auto left = point(host, 0.1);
        drag("dockGrip_operations", left);
        release(left);
        REQUIRE(model->movePanel("staging", "opposite"));
        CHECK_FALSE(activity->isVisible());
        click("dockAuxOperationsTab");
        REQUIRE(activity->isVisible());
        CHECK(events->property("count").toInt() == 1);
        model->setLocked(true);
        CHECK_FALSE(model->movePanel("staging", "tabs"));
        CHECK_FALSE(item("dockAuxiliaryHandle")->isEnabled());
        CHECK_FALSE(item("dockCloseOperations")->isVisible());
        model->setLocked(false);

        QTemporaryDir other;
        REQUIRE(other.isValid());
        gf::tests::runGit(other.path(), {"init", "-b", "main"});
        session.openRepository("other", "other", other.path());
        REQUIRE(session.waitForIdle());
        CHECK(events->property("count").toInt() == 1);
        CHECK(item("dockStaging")->property("files").toList().isEmpty());
        click("dockCloseOperations");
        CHECK_FALSE(activity->isVisible());
        CHECK(item("dockStaging")->isVisible());
        model->resetLayout();
        CHECK_FALSE(item("dockAuxiliaryHandle")->isVisible());
    }

    SECTION("the terminal moves as a single instance and its tabs keep their draft")
    {
        auto& vm = bootstrap.terminalViewModel();
        vm.setIsVisible(true);
        REQUIRE(waitUntil([&] { return item("dockTerminal")->isVisible(); }));
        QPointer<QQuickItem> terminal = item("dockTerminal");
        auto* input = terminal->property("cmdInput").value<QQuickItem*>();
        REQUIRE(input);
        input->setProperty("text", QStringLiteral("git status"));
        const int id = vm.activeTabId();
        auto target = point(host, 0.5, 0.12);
        drag("dockGrip_terminal", target);
        release(target);
        REQUIRE(terminal);
        CHECK(terminal->y() == 0);
        CHECK(terminal->width() == host->width());
        CHECK(main->y() > 0);
        const int initialHeight = qRound(terminal->height());
        auto* splitter = item("dockTerminalHandle");
        const auto start = point(splitter);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(window, start - QPoint(0, 25), 20);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start - QPoint(0, 25));
        CHECK(terminal->height() < initialHeight);

        target = point(host, 0.85, 0.5);
        drag("dockGrip_terminal", target);
        release(target);
        CHECK(model->terminalPosition() == "tabs");
        CHECK_FALSE(inspector->isVisible());
        click("dockDetailsTab");
        CHECK(inspector->isVisible());
        CHECK_FALSE(vm.isVisible());
        click("dockTerminalTab");
        REQUIRE(terminal);
        CHECK(vm.isVisible());
        CHECK(terminal == item("dockTerminal"));
        CHECK(vm.activeTabId() == id);
        CHECK(input->property("text").toString() == "git status");

        // The popup follows the prompt from the shallow top dock into the taller side tab.
        auto* history = item("terminalHistorySearchPopup");
        auto* prompt = item("promptBar");
        input->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_R, Qt::ControlModifier);
        REQUIRE(waitUntil([&] { return history->isVisible(); }));
        const auto initialTop = prompt->mapToItem(terminal, QPointF{}).y();
        window->resize(1200, 780);
        CHECK(waitUntil([&] {
            const auto promptTop = prompt->mapToItem(terminal, QPointF{}).y();
            return promptTop > initialTop && history->y() >= 0 && history->y() + history->height() == promptTop - 6;
        }, 1000));
    }

    SECTION("a working tree draft survives a full-width terminal and a move to the other side")
    {
        gf::tests::writeTextFile(repo + "/tracked.txt", "two\n");
        session.refreshActiveTab();
        REQUIRE(session.waitForIdle());
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
        REQUIRE(waitUntil([&] { return panel->property("isWipSelected").toBool(); }));
        auto* box = gf::tests::findItemByType(details, "WipCommitBox");
        REQUIRE(box);
        QPointer<QQuickItem> summary = gf::tests::findItemByType(box, "FluxTextField");
        REQUIRE(summary);
        summary->setProperty("text", QStringLiteral("Work in progress"));
        bootstrap.terminalViewModel().setIsVisible(true);
        REQUIRE(model->movePanel("terminal", "bottom"));
        const auto target = point(host, 0.1);
        drag("dockGrip_inspector", target);
        release(target);
        auto* lists = gf::tests::findItemByType(details, "CommitWipFilesSplitPane");
        REQUIRE(lists);
        REQUIRE(waitUntil([&] { return lists->height() >= 162 && box->y() >= lists->y() + lists->height(); }));
        REQUIRE(summary);
        summary->forceActiveFocus();
        auto* viewport = item("stagingViewport");
        REQUIRE(waitUntil([&] {
            auto pos = summary->mapToItem(viewport, QPointF{});
            return pos.y() >= 0 && pos.y() + summary->height() <= viewport->height();
        }, 1500));
        CHECK(summary->property("text").toString() == "Work in progress");
        CHECK(item("dockTerminal")->width() == host->width());
    }

    SECTION("file history temporarily replaces the hidden inspector and restores the terminal position")
    {
        bootstrap.terminalViewModel().setIsVisible(true);
        REQUIRE(model->movePanel("terminal", "top"));
        REQUIRE(model->movePanel("staging", "opposite"));
        REQUIRE(model->movePanel("diff", "tabs"));
        model->toggleInspector();
        REQUIRE_FALSE(inspector->isVisible());
        session.branchManager()->loadFileHistory(QStringLiteral("tracked.txt"));
        REQUIRE(waitUntil([&] { return panel->property("useDiffSidebar").toBool(); }));
        CHECK(inspector->isVisible());
        CHECK(item("dockTerminal")->y() > main->y());
        CHECK_FALSE(model->movePanel("inspector", "right"));
        CHECK_FALSE(item("dockStaging")->isVisible());
        REQUIRE(graph);
        CHECK(graph->parentItem() == item("dockSidebarGraph"));
        panel->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Escape);
        REQUIRE(waitUntil([&] { return !panel->property("useDiffSidebar").toBool(); }));
        CHECK_FALSE(inspector->isVisible());
        CHECK(item("dockTerminal")->y() == 0);
        CHECK(item("dockStaging")->isVisible());
        CHECK(model->diffPosition() == "tabs");
        CHECK(graph->parentItem() == main);
    }

    SECTION("the layout dialog and panel menu share placements, lock and presets")
    {
        auto* button = item("sessionLayoutButton");
        button->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        auto* dialog = host->findChild<QObject*>("dockPresetsDialog");
        REQUIRE(dialog);
        REQUIRE(waitUntil([&] { return dialog->property("opened").toBool(); }));
        REQUIRE(item("dockLayoutPreview")->property("cells").toList().size() >= 2);

        const auto keyActivate = [&](const char* name) {
            auto* control = item(name);
            REQUIRE(control->isVisible());
            REQUIRE(control->isEnabled());
            control->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Space);
        };
        keyActivate("dockPanel_inspector");
        keyActivate("dockPosition_left");
        REQUIRE(model->inspectorLeft());
        keyActivate("dockLock");
        CHECK(model->locked());
        CHECK_FALSE(item("dockPosition_right")->isEnabled());
        CHECK_FALSE(model->movePanel("inspector", "right"));
        keyActivate("dockLock");
        keyActivate("dockPanel_staging");
        keyActivate("dockPosition_tabs");
        REQUIRE(model->stagingPosition() == "tabs");

        REQUIRE(dialog->setProperty("page", "presets"));
        REQUIRE(dialog->setProperty("selectedId", "review"));
        keyActivate("dockApplyPreset");
        CHECK(model->diffPosition() == "right");
        REQUIRE(waitUntil([&] { return !dialog->property("visible").toBool(); }));

        auto* grip = item("dockGrip_inspector");
        grip->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        auto* menu = host->findChild<QObject*>("dockLayoutMenu");
        REQUIRE(menu);
        REQUIRE(waitUntil([&] { return menu->property("opened").toBool(); }));
        CHECK(menu->property("panel").toString() == "inspector");
        CHECK(menu->property("count").toInt() == 5);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        REQUIRE(waitUntil([&] { return model->inspectorLeft(); }, 1500));
    }
    REQUIRE(graph);
    CHECK(graph == gf::tests::findItemByType(panel, "CommitGraphTable"));
    REQUIRE(details);
    CHECK(details == gf::tests::findItemByType(panel, "CommitInspectorPane"));
}

TEST_CASE("Workspace docking saves presets and independent layouts in SQLite", "[desktop][dock][session]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dbDir;
    QTemporaryDir repoDir;
    REQUIRE(dbDir.isValid());
    REQUIRE(repoDir.isValid());
    gf::tests::runGit(repoDir.path(), {"init", "-b", "main"});
    const auto database = gf::desktop::qStringToPath(dbDir.filePath("session.db"));
    QString a, b, legacy, future, corrupt;
    QString customPreset;
    const auto asWorkspaceId = [](const QString& id) { return gf::workspaces::bo::WorkspaceId{id.toStdString()}; };
    {
        gf::desktop::AppBootstrap app(database);
        app.initialize();
        const auto registered = app.repositoryService().registerRepository({
            .localPath = gf::desktop::qStringToPath(repoDir.path()), .displayName = "Shared repository"});
        REQUIRE(registered);
        auto& store = app.workspaceService();
        const auto makeWorkspace = [&](const char* name) {
            const auto created = store.createWorkspace(name, {}, {registered->id});
            REQUIRE(created);
            return QString::fromStdString(created->id.value());
        };
        a = makeWorkspace("One");
        b = makeWorkspace("Two");
        legacy = makeWorkspace("Legacy");
        future = makeWorkspace("Future");
        corrupt = makeWorkspace("Invalid");
        auto data = store.loadOrCreateSession(asWorkspaceId(a));
        REQUIRE(data);
        data->customStateJson = R"({"other":{"keep":"yes"}})";
        REQUIRE(store.saveSession(*data));
        data = store.loadOrCreateSession(asWorkspaceId(future));
        REQUIRE(data);
        data->customStateJson = R"({"dockLayout":{"version":99,"unreadableByThisBuild":[1,2]},"other":"keep"})";
        REQUIRE(store.saveSession(*data));
        data = store.loadOrCreateSession(asWorkspaceId(corrupt));
        REQUIRE(data);
        data->customStateJson = R"({"dockLayout":{"version":1,"diff":"invalid-enum"}})";
        REQUIRE(store.saveSession(*data));

        auto& session = app.workspaceSessionViewModel();
        auto* dock = session.dockLayout();
        auto* layouts = session.layoutCoordinator();
        REQUIRE(layouts->apply("development"));
        session.openWorkspace(a);
        CHECK(dock->diffPosition() == "tabs");
        REQUIRE(layouts->apply("review"));
        dock->resizeInspector(520);
        REQUIRE(layouts->savePreset("  My review  "));
        CHECK_FALSE(layouts->savePreset("my REVIEW"));
        customPreset = layouts->presets().last().toMap().value("id").toString();
        REQUIRE(layouts->setDefaultPreset(customPreset));
        session.openWorkspace(b); // before the debounce timer fires
        CHECK(dock->stagingPosition() == "tabs");
        REQUIRE(layouts->apply("focus"));
        dock->setLocked(true);
        session.openWorkspace(a);
        CHECK(dock->diffPosition() == "right");
        CHECK(dock->snapshot().value("inspectorWidth").toInt() == 520);
        CHECK_FALSE(dock->locked());
        session.openWorkspace(future);
        CHECK(dock->diffPosition() == "replace");
        session.flushSessionState(); // a tabs-only write must preserve the newer dock object
        data = store.loadOrCreateSession(asWorkspaceId(future));
        REQUIRE(data);
        const auto object = QJsonDocument::fromJson(QByteArray::fromStdString(data->customStateJson)).object();
        CHECK(object.value("dockLayout").toObject().value("version").toInt() == 99);
        CHECK(object.value("other").toString() == "keep");
        session.openWorkspace(corrupt);
        CHECK(dock->diffPosition() == "replace");
        session.openWorkspace(legacy);
        CHECK(dock->diffPosition() == "tabs");
        session.openWorkspace(a);
    }
    {
        gf::desktop::AppBootstrap app(database);
        app.initialize();
        auto& session = app.workspaceSessionViewModel();
        auto* dock = session.dockLayout();
        auto* layouts = session.layoutCoordinator();
        CHECK(layouts->defaultPreset() == customPreset);
        CHECK(dock->diffPosition() == "tabs");
        REQUIRE(session.restoreLastSession());
        CHECK(dock->diffPosition() == "right");
        layouts->restoreDefault();
        CHECK(dock->diffPosition() == "tabs");
        session.openWorkspace(b);
        CHECK(dock->inspectorHidden());
        CHECK(dock->locked());
        auto data = app.workspaceService().loadOrCreateSession(asWorkspaceId(a));
        REQUIRE(data);
        const auto object = QJsonDocument::fromJson(QByteArray::fromStdString(data->customStateJson)).object();
        CHECK_FALSE(object.contains("dockLayout"));
        CHECK_FALSE(object.contains("layout"));
        CHECK(object.contains("knownMemberIds"));
        CHECK(object.value("other").toObject().value("keep").toString() == "yes");
        session.openWorkspace(a);
        REQUIRE(layouts->apply(customPreset));
        CHECK(dock->diffPosition() == "right");
        CHECK(dock->snapshot().value("inspectorWidth").toInt() == 520);
        REQUIRE(layouts->removePreset(customPreset));
        CHECK(layouts->defaultPreset() == "classic");
    }
}
