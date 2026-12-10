// Escape in the real main window: closes the diff, clears the search, leaves the file history (with its diff).
// A window-level Shortcut or a Keys handler accepting the key by default once swallowed every Escape.
#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/commit_history_list_model.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include <filesystem>
#include <functional>

namespace
{
    using gf::tests::mainQmlPath;
    using gf::tests::waitUntil;

    void git(const QString& repo, const QStringList& args) { gf::tests::runGit(repo, args); }
    void writeFile(const QString& path, const QString& text) { gf::tests::writeTextFile(path, text); }
    QQuickItem* findByType(QQuickItem* root, const char* prefix) { return gf::tests::findItemByType(root, prefix); }
} // namespace

TEST_CASE("Escape closes the diff, clears the search and leaves the file history", "[desktop][qml][history]")
{
    gf::tests::ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString repo = dir.path();
    git(repo, {"init", "-b", "main"});
    git(repo, {"config", "user.name", "Test"});
    git(repo, {"config", "user.email", "test@example.com"});
    for (int i = 1; i <= 3; ++i)
    {
        writeFile(repo + "/tracked.txt", QStringLiteral("line %1\n").arg(i).repeated(i));
        writeFile(repo + QStringLiteral("/other%1.txt").arg(i), QStringLiteral("x\n"));
        git(repo, {"add", "-A"});
        git(repo, {"commit", "-m", QStringLiteral("commit %1").arg(i)});
    }

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(QString::fromStdString(mainQmlPath().string())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window != nullptr);
    window->resize(1400, 860);
    window->show();
    window->requestActivate();

    auto& session = bootstrap.workspaceSessionViewModel();
    session.openRepository(QStringLiteral("esc-test"), QStringLiteral("repo"), repo);
    window->setProperty("currentView", QStringLiteral("session"));
    REQUIRE(session.waitForIdle());

    QQuickItem* panel = nullptr;
    REQUIRE(waitUntil([&]() { return (panel = findByType(window->contentItem(), "CommitHistoryPanel")) != nullptr; }));
    auto* history = session.branchManager()->commitHistory();
    REQUIRE(waitUntil([&]() { return history->rowCount() >= 3; }));
    const auto isDiffOpen = [&]() { return panel->property("isDiffOpen").toBool(); };
    const auto escape = [&]()
    {
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(50);
    };

    SECTION("history shortcuts do nothing while the Home hub is shown")
    {
        // The file history picker (a Dialog, so a QObject child of the panel)
        const auto pickerOpen = [&]()
        {
            for (auto* obj : panel->findChildren<QObject*>())
            {
                if (QString::fromLatin1(obj->metaObject()->className()).startsWith(QLatin1String("FileHistoryModal")))
                    return obj->property("visible").toBool();
            }
            return false;
        };
        window->setProperty("currentView", QStringLiteral("home"));
        QTest::qWait(100);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTest::qWait(100);
        CHECK_FALSE(pickerOpen());

        window->setProperty("currentView", QStringLiteral("session"));
        QTest::qWait(100);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        CHECK(waitUntil(pickerOpen, 2000)); // on the session view the shortcut still works
    }

    SECTION("arrow keys in a text field do not change the selected commit")
    {
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 1));
        REQUIRE(waitUntil([&]() { return panel->property("selectedCommitRow").toInt() == 1; }));
        QMetaObject::invokeMethod(panel, "focusCommitSearch");
        QTest::qWait(100);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Up);
        QTest::keyClick(window, Qt::Key_Up);
        QTest::qWait(100);
        CHECK(panel->property("selectedCommitRow").toInt() == 1);

        // With the focus on the panel itself the arrows still move through the list
        QMetaObject::invokeMethod(panel, "forceActiveFocus");
        QTest::qWait(50);
        QTest::keyClick(window, Qt::Key_Down);
        CHECK(waitUntil([&]() { return panel->property("selectedCommitRow").toInt() == 2; }, 2000));
    }

    SECTION("a diff opened from the commit files")
    {
        QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 1));
        REQUIRE(waitUntil([&]() { return !panel->property("commitFiles").toList().isEmpty(); }));
        QMetaObject::invokeMethod(panel, "openFileDiff",
                                  Q_ARG(QVariant, panel->property("commitFiles").toList().front()));
        REQUIRE(waitUntil(isDiffOpen));
        // Outside a file/line history the diff takes the place of the graph: no sidebar
        CHECK_FALSE(panel->property("useDiffSidebar").toBool());
        QTest::qWait(200);
        escape();
        CHECK_FALSE(isDiffOpen());
    }

    SECTION("file history: one Escape leaves the history and its diff")
    {
        session.branchManager()->loadFileHistory(QStringLiteral("tracked.txt"));
        REQUIRE(waitUntil([&]() { return !session.branchManager()->fileHistoryPath().isEmpty(); }));
        REQUIRE(waitUntil(isDiffOpen)); // the history opens on its file's diff
        CHECK(panel->property("useDiffSidebar").toBool());
        QTest::qWait(200);
        escape();
        CHECK(session.branchManager()->fileHistoryPath().isEmpty());
        CHECK_FALSE(isDiffOpen());
        QTest::qWait(200);
        CHECK_FALSE(isDiffOpen()); // nothing reopens it once out of the history
    }

    SECTION("file history: Escape clears the search first, then leaves the history")
    {
        session.branchManager()->loadFileHistory(QStringLiteral("tracked.txt"));
        REQUIRE(waitUntil([&]() { return !session.branchManager()->fileHistoryPath().isEmpty(); }));
        REQUIRE(waitUntil(isDiffOpen));
        QTest::qWait(200);

        QMetaObject::invokeMethod(panel, "focusCommitSearch");
        QTest::qWait(100);
        for (const char c : {'c', 'o', 'm'}) QTest::keyClick(window, c);
        REQUIRE(waitUntil([&]() { return !history->property("searchFilter").toString().isEmpty(); }));
        QTest::qWait(100);
        escape();
        CHECK(history->property("searchFilter").toString().isEmpty());
        CHECK_FALSE(session.branchManager()->fileHistoryPath().isEmpty());

        escape(); // empty search field: Escape goes on to the panel
        CHECK(session.branchManager()->fileHistoryPath().isEmpty());
        CHECK_FALSE(isDiffOpen());
    }

    SECTION("file history: a search is cleared first even with the focus in the diff")
    {
        session.branchManager()->loadFileHistory(QStringLiteral("tracked.txt"));
        REQUIRE(waitUntil([&]() { return !session.branchManager()->fileHistoryPath().isEmpty(); }));
        REQUIRE(waitUntil(isDiffOpen));
        QTest::qWait(200);
        QMetaObject::invokeMethod(panel, "focusCommitSearch");
        QTest::qWait(50);
        for (const char c : {'c', 'o', 'm'}) QTest::keyClick(window, c);
        REQUIRE(waitUntil([&]() { return !history->property("searchFilter").toString().isEmpty(); }));
        QMetaObject::invokeMethod(panel, "forceActiveFocus"); // as after a click in the diff
        QTest::qWait(100);
        escape();
        CHECK(history->property("searchFilter").toString().isEmpty());
        CHECK_FALSE(session.branchManager()->fileHistoryPath().isEmpty());
        escape();
        CHECK(session.branchManager()->fileHistoryPath().isEmpty());
        CHECK_FALSE(isDiffOpen());
    }
}
