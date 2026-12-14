#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/qml/context_action_registry.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSet>
#include <QTemporaryDir>

TEST_CASE("Context actions have stable unique ids and reject stale or unrelated targets", "[desktop][context-actions]")
{
    gf::desktop::ContextActionRegistry registry;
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
