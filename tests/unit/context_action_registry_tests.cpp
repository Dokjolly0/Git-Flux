#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/qml/context_action_registry.hpp"
#include "desktop/qml/flux_icon_catalog.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/fake_settings_store.hpp"
#include "support/qt_test_app.hpp"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QSet>
#include <QTemporaryDir>

#include <utility>

TEST_CASE("Context actions have stable unique ids and reject stale or unrelated targets", "[desktop][context-actions]")
{
    gf::desktop::ContextActionRegistry registry;
    gf::desktop::FluxIconCatalog icons;
    QSet<QString> ids;
    for (const auto& context : registry.contexts())
    {
        const auto actions = registry.actions(context);
        REQUIRE_FALSE(actions.isEmpty());
        for (const auto& entry : actions)
        {
            const auto data = entry.toMap();
            const auto id = data.value("id").toString();
            CHECK_FALSE(ids.contains(id));
            ids.insert(id);
            CHECK_FALSE(data.value("title").toString().isEmpty());
            const auto icon = data.value("icon").toString();
            CHECK((icon.isEmpty() || icons.has(icon)));
            CHECK(registry.canDispatch(context, id, "repo-a", "repo-a", true));
            CHECK_FALSE(registry.canDispatch(context, id, "repo-a", "repo-b", true));
            CHECK_FALSE(registry.canDispatch(context, id, "repo-a", "repo-a", false));
        }
    }
    CHECK_FALSE(registry.canDispatch("branch", "commit.copySha", "repo-a", "repo-a", true));
    CHECK_FALSE(registry.canDispatch("commit", "shell.command", "repo-a", "repo-a", true));
    CHECK(registry.action("commit.resetHard").value("confirm").toBool());
    CHECK(registry.action("stash.drop").value("confirm").toBool());
    CHECK(registry.action("file.history").value("shortcut").toString() == "history.fileHistory");
}

TEST_CASE("Context menus dispatch the clicked file and cancel pending changes on repository switch",
          "[desktop][qml][context-actions]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir a;
    QTemporaryDir b;
    REQUIRE(a.isValid());
    REQUIRE(b.isValid());
    gf::tests::runGit(a.path(), {"init", "-b", "main"});
    gf::tests::runGit(b.path(), {"init", "-b", "main"});
    gf::tests::writeTextFile(a.filePath("tracked.txt"), "one\n");
    gf::tests::runGit(a.path(), {"add", "-A"});
    gf::tests::runGit(a.path(), {"-c", "user.name=Test", "-c", "user.email=test@example.com", "commit", "-m", "first"});

    gf::desktop::AppBootstrap app(":memory:");
    app.initialize();
    QQmlApplicationEngine engine;
    app.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(gf::desktop::pathToQString(gf::tests::mainQmlPath())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window);
    auto& session = app.workspaceSessionViewModel();
    session.openRepository("a", "One", a.path());
    window->setProperty("currentView", "session");
    window->show();
    REQUIRE(QTest::qWaitForWindowExposed(window));
    REQUIRE(session.waitForIdle());
    auto* panel = gf::tests::findItemByType(window->contentItem(), "CommitHistoryPanel");
    REQUIRE(panel);
    auto* menus = gf::tests::findItemByType(panel, "CommitGraphMenus");
    REQUIRE(menus);

    auto* changed = menus->findChild<QObject*>("fileActionMenu");
    REQUIRE(changed);
    REQUIRE(QMetaObject::invokeMethod(menus, "openChangedFileMenu", Q_ARG(QVariant, "tracked.txt")));
    REQUIRE(gf::tests::waitUntil([&] { return changed->property("opened").toBool(); }));
    REQUIRE(QMetaObject::invokeMethod(changed, "invoke", Q_ARG(QVariant, "file.history"), Q_ARG(QVariant, false)));
    REQUIRE(gf::tests::waitUntil([&] { return session.branchManager()->fileHistoryPath() == "tracked.txt"; }));
    REQUIRE(QMetaObject::invokeMethod(changed, "close"));

    auto* commit = menus->findChild<QObject*>("commitActionMenu");
    REQUIRE(commit);
    REQUIRE(QMetaObject::invokeMethod(menus, "openCommitMenu",
        Q_ARG(QVariant, session.branchManager()->commitHistory()->getCommit(0).value("sha")),
        Q_ARG(QVariant, "first"), Q_ARG(QVariant, QVariantList{})));
    REQUIRE(gf::tests::waitUntil([&] { return commit->property("opened").toBool(); }));
    auto* reset = commit->findChild<QObject*>("contextAction_commit.resetHard");
    REQUIRE(reset);
    REQUIRE(QMetaObject::invokeMethod(commit, "invoke", Q_ARG(QVariant, "commit.resetHard"), Q_ARG(QVariant, false)));
    auto* confirmation = commit->findChild<QObject*>("contextActionConfirmation");
    REQUIRE(confirmation);
    REQUIRE(gf::tests::waitUntil([&] { return confirmation->property("opened").toBool(); }));

    session.openRepository("b", "Two", b.path());
    REQUIRE(session.waitForIdle());
    REQUIRE(gf::tests::waitUntil([&] { return !confirmation->property("visible").toBool(); }));
    REQUIRE(QMetaObject::invokeMethod(changed, "invoke", Q_ARG(QVariant, "file.history"), Q_ARG(QVariant, false)));
    CHECK(session.branchManager()->fileHistoryPath().isEmpty());
}

TEST_CASE("The default commit and branch menus keep their reset submenus customizable",
          "[desktop][context-actions][settings]")
{
    using gf::desktop::ContextActionRegistry;
    gf::tests::FakeSettingsStore store;
    ContextActionRegistry registry;
    registry.setStore(&store);
    CHECK(registry.action("branch.resetHard").value("confirm").toBool());
    CHECK(registry.submenuTitle("anything").isEmpty());

    const auto submenuOf = [](const QVariantList& rows, const QString& title) -> QVariantMap {
        for (const auto& row : rows)
            if (row.toMap().value("kind") == "submenu" && row.toMap().value("title") == title) return row.toMap();
        return {};
    };
    for (const auto& [context, id] : {std::pair{"commit", "commit.reset"}, std::pair{"branch", "branch.reset"}})
    {
        const auto title = registry.submenuTitle(id);
        REQUIRE_FALSE(title.isEmpty());
        const auto group = submenuOf(registry.layout(context), title);
        REQUIRE_FALSE(group.isEmpty());
        const auto children = group.value("children").toList();
        REQUIRE(children.size() == 3);
        CHECK(children.back().toMap().value("id") == QString(context) + ".resetHard");

        // Unnamed in the editor (so it follows the language); a user title then replaces the default one.
        auto rows = registry.editorLayout(context);
        bool renamed = false;
        for (auto& row : rows)
        {
            auto map = row.toMap();
            if (map.value("id") != id) continue;
            CHECK(map.value("title").toString().isEmpty());
            map["title"] = "Move here";
            row = map;
            renamed = true;
        }
        REQUIRE(renamed);
        REQUIRE(registry.saveLayout(context, rows));
        CHECK_FALSE(submenuOf(registry.layout(context), "Move here").isEmpty());
        CHECK(submenuOf(registry.layout(context), title).isEmpty());
    }
}

TEST_CASE("Custom menus normalize stable ids and round trip through storage and a JSON file",
          "[desktop][context-actions][settings]")
{
    using gf::desktop::ContextActionRegistry;
    gf::tests::FakeSettingsStore store;
    ContextActionRegistry registry;
    registry.setStore(&store);
    const auto item = [](const char* id, const bool hidden = false) -> QVariantMap {
        return {{"kind", "action"}, {"id", QString::fromLatin1(id)}, {"hidden", hidden}};
    };
    const QVariantMap separator{{"kind", "separator"}};
    const QVariantMap submenu{{"kind", "submenu"}, {"title", "Review"},
        {"children", QVariantList{item("commit.cherryPick"), item("commit.copySha"),
            item("repository.remove"), QVariantMap{{"kind", "submenu"}, {"children", QVariantList{item("commit.checkout")}}}}}};
    const QVariantList configured{separator, item("commit.copySha", true), separator, separator,
        item("anything.shell"), submenu, item("commit.revert"), separator};
    REQUIRE(registry.saveLayout("commit", configured));
    CHECK(registry.editorLayout("commit").size() == 4);
    const auto effective = registry.layout("commit");
    REQUIRE(effective.size() == 2);
    CHECK(effective.front().toMap().value("title") == "Review");
    const auto children = effective.front().toMap().value("children").toList();
    REQUIRE(children.size() == 1);
    CHECK(children.front().toMap().value("id") == "commit.cherryPick");
    CHECK(effective.back().toMap().value("id") == "commit.revert");
    REQUIRE(registry.saveLayout("file", {}));
    CHECK(registry.layout("file").isEmpty());

    ContextActionRegistry reopened;
    reopened.setStore(&store);
    CHECK(reopened.layout("commit") == effective);
    CHECK(reopened.layout("file").isEmpty());
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const auto jsonFile = QUrl::fromLocalFile(directory.filePath("menus.json"));
    REQUIRE(registry.exportFile(jsonFile));
    REQUIRE(reopened.resetAll());
    CHECK_FALSE(reopened.layout("file").isEmpty());
    REQUIRE(reopened.importFile(jsonFile));
    CHECK(reopened.layout("file").isEmpty());
    REQUIRE(reopened.resetLayout("file"));
    CHECK(reopened.layout("file").size() == 2);
    CHECK(reopened.layout("commit") == effective);

    gf::tests::writeTextFile(jsonFile.toLocalFile(), R"({"version":99,"menus":{"file":[]}})");
    CHECK_FALSE(reopened.importFile(jsonFile));
    CHECK(reopened.layout("commit") == effective);

    const std::string future = R"({"version":99,"menus":{"file":[]},"newField":true})";
    REQUIRE(store.set("ui.contextMenus", future));
    ContextActionRegistry olderBuild;
    olderBuild.setStore(&store);
    CHECK_FALSE(olderBuild.layout("file").isEmpty());
    CHECK_FALSE(olderBuild.saveLayout("file", {}));
    CHECK(store.get("ui.contextMenus").value().value() == future);
}

TEST_CASE("An empty context menu can open its editor and changes update the actual menu",
          "[desktop][qml][context-actions]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir repo;
    REQUIRE(repo.isValid());
    gf::tests::runGit(repo.path(), {"init", "-b", "main"});
    gf::desktop::AppBootstrap app(":memory:");
    app.initialize();
    QQmlApplicationEngine engine;
    app.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(gf::desktop::pathToQString(gf::tests::mainQmlPath())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window);
    auto& session = app.workspaceSessionViewModel();
    session.openRepository("repo", "Repo", repo.path());
    window->setProperty("currentView", "session");
    window->resize(1120, 640);
    window->show();
    REQUIRE(QTest::qWaitForWindowExposed(window));
    REQUIRE(session.waitForIdle());
    auto* menuOwner = gf::tests::findItemByType(window->contentItem(), "CommitGraphMenus");
    REQUIRE(menuOwner);
    auto* menu = menuOwner->findChild<QObject*>("fileActionMenu");
    REQUIRE(menu);
    auto* registry = engine.singletonInstance<gf::desktop::ContextActionRegistry*>(
        qmlTypeId("GitFlux.Native", 1, 0, "ContextActions"));
    REQUIRE(registry);
    REQUIRE(registry->saveLayout("file", {}));
    REQUIRE(QMetaObject::invokeMethod(menuOwner, "openChangedFileMenu", Q_ARG(QVariant, "tracked.txt")));
    REQUIRE(gf::tests::waitUntil([&] { return menu->property("opened").toBool(); }));
    CHECK(menu->property("count").toInt() == 1);
    auto* customize = menu->findChild<QQuickItem*>("customizeContextMenu");
    REQUIRE(customize);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QQuickItem* page = nullptr;
    REQUIRE(gf::tests::waitUntil([&] {
        page = gf::tests::findItemByName(window->contentItem(), QStringLiteral("settingsContextMenusPage"));
        return page && page->isVisible();
    }));
    CHECK(page->property("contextId").toString() == "file");
    const auto editor = [&] { return gf::tests::findItemByName(page, QStringLiteral("contextEditPane")); };
    const auto preview = [&] { return gf::tests::findItemByName(page, QStringLiteral("contextPreviewPane")); };
    REQUIRE(editor());
    REQUIRE(preview());
    CHECK(editor()->isVisible());
    REQUIRE(preview()->isVisible()); // both columns at the minimum desktop window size

    const auto wide = page->width();
    page->setWidth(530);
    REQUIRE(gf::tests::waitUntil([&] { return !preview()->isVisible(); }, 1000));
    REQUIRE(page->setProperty("compactView", "preview"));
    CHECK(preview()->isVisible());
    CHECK_FALSE(editor()->isVisible());
    REQUIRE(page->setProperty("compactView", "items"));
    page->setWidth(wide);
    REQUIRE(gf::tests::waitUntil([&] { return editor()->isVisible() && preview()->isVisible(); }, 1000));
    REQUIRE(page->setProperty("rows", QVariantList{
        QVariantMap{{"kind", "action"}, {"id", "file.history"}},
        QVariantMap{{"kind", "action"}, {"id", "file.copyPath"}}}));
    const auto control = [&](const char* name) {
        QQuickItem* controlItem = nullptr;
        REQUIRE(gf::tests::waitUntil([&] {
            controlItem = gf::tests::findItemByName(page, QString::fromLatin1(name));
            return controlItem && controlItem->isVisible() && controlItem->width() > 0;
        }, 2000));
        return controlItem;
    };
    const auto row = [&](const char* name) {
        auto* gripItem = control(name);
        return gripItem->mapToScene({gripItem->width() / 2, gripItem->height() / 2}).toPoint();
    };
    QSignalSpy frame(window, &QQuickWindow::frameSwapped);
    window->update();
    REQUIRE(gf::tests::waitUntil([&] { return !frame.isEmpty(); }, 2000));
    const auto from = row("contextGrip_file.copyPath");
    const auto to = row("contextGrip_file.history");
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(window, to, 20);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
    REQUIRE(gf::tests::waitUntil([&] {
        return page->property("rows").toList().first().toMap().value("id") == "file.copyPath";
    }, 1000));
    auto* visibility = control("contextVisibility_file.history");
    visibility->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    REQUIRE(page->property("rows").toList().last().toMap().value("hidden").toBool());
    auto* save = gf::tests::findItemByName(page, QStringLiteral("saveContextMenu"));
    REQUIRE(save);
    save->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    REQUIRE(gf::tests::waitUntil([&] { return !page->property("dirty").toBool(); }));
    auto* settings = window->findChild<QObject*>("settingsModal");
    REQUIRE(settings);
    REQUIRE(QMetaObject::invokeMethod(settings, "close"));
    REQUIRE(gf::tests::waitUntil([&] { return !settings->property("visible").toBool(); }));
    REQUIRE(QMetaObject::invokeMethod(menuOwner, "openChangedFileMenu", Q_ARG(QVariant, "tracked.txt")));
    REQUIRE(gf::tests::waitUntil([&] { return menu->property("opened").toBool(); }));
    CHECK(menu->property("count").toInt() == 3); // copy path, separator, customize
    CHECK(menu->findChild<QObject*>("contextAction_file.copyPath"));
    CHECK_FALSE(menu->findChild<QObject*>("contextAction_file.history"));
}
