// History of a selection in the real main window: select lines in a commit's diff, Ctrl+Shift+H, then the
// block's commits are listed with the restricted diff; "whole file", "all file commits" and Escape.
#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/commit_history_list_model.hpp"
#include "desktop/viewmodels/diff_line_list_model.hpp"
#include "desktop/viewmodels/diff_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using gf::tests::waitUntil;

namespace
{
    QString numberedLines(const QStringList& changed)
    {
        QString text;
        for (int i = 1; i <= 12; ++i)
        {
            const QString key = QString::number(i);
            text += (changed.contains(key) ? QStringLiteral("changed %1\n") : QStringLiteral("line %1\n")).arg(i);
        }
        return text;
    }
} // namespace

TEST_CASE("History of the selected lines from a commit's diff", "[desktop][qml][history][linehistory]")
{
    gf::tests::ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    // c1 creates tracked.txt, c2 changes line 5, c3 touches another file, c4 changes line 9
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString repo = dir.path();
    gf::tests::runGit(repo, {"init", "-b", "main"});
    gf::tests::runGit(repo, {"config", "user.name", "Test"});
    gf::tests::runGit(repo, {"config", "user.email", "test@example.com"});
    gf::tests::runGit(repo, {"config", "core.autocrlf", "false"});
    const auto commit = [&](const QString& message)
    {
        gf::tests::runGit(repo, {"add", "-A"});
        gf::tests::runGit(repo, {"commit", "-m", message});
    };
    gf::tests::writeTextFile(repo + "/tracked.txt", numberedLines({}));
    commit("c1");
    gf::tests::writeTextFile(repo + "/tracked.txt", numberedLines({"5"}));
    commit("c2");
    gf::tests::writeTextFile(repo + "/other.txt", "x\n");
    commit("c3");
    gf::tests::writeTextFile(repo + "/tracked.txt", numberedLines({"5", "9"}));
    commit("c4");

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(QString::fromStdString(gf::tests::mainQmlPath().string())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window != nullptr);
    window->resize(1400, 860);
    window->show();
    window->requestActivate();

    auto& session = bootstrap.workspaceSessionViewModel();
    session.openRepository(QStringLiteral("line-history-test"), QStringLiteral("repo"), repo);
    window->setProperty("currentView", QStringLiteral("session"));
    REQUIRE(session.waitForIdle());

    QQuickItem* panel = nullptr;
    REQUIRE(waitUntil([&]() { return (panel = gf::tests::findItemByType(window->contentItem(), "CommitHistoryPanel")) != nullptr; }));
    auto* branchVm = session.branchManager();
    auto* history = branchVm->commitHistory();
    auto* viewer = session.commitDiffViewer();
    REQUIRE(waitUntil([&]() { return history->rowCount() == 4; }));
    const auto isDiffOpen = [&]() { return panel->property("isDiffOpen").toBool(); };

    // Open tracked.txt of c4 (HEAD, row 0) in the inline view
    viewer->setViewMode(QStringLiteral("inline"));
    QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, 0));
    REQUIRE(waitUntil([&]() { return !panel->property("commitFiles").toList().isEmpty(); }));
    QVariant trackedFile;
    for (const auto& f : panel->property("commitFiles").toList())
    {
        if (f.toMap().value("path").toString() == "tracked.txt") trackedFile = f;
    }
    REQUIRE(trackedFile.isValid());
    QMetaObject::invokeMethod(panel, "openFileDiff", Q_ARG(QVariant, trackedFile));
    REQUIRE(waitUntil([&]() { return isDiffOpen() && viewer->filePath() == "tracked.txt" && !viewer->isLoading(); }));

    QQuickItem* diffPanel = nullptr;
    REQUIRE(waitUntil([&]() { return (diffPanel = gf::tests::findItemByType(window->contentItem(), "DiffViewerPanel")) != nullptr; }));
    const auto selectRows = [&](const int fromRow, const int toRow)
    {
        diffPanel->setProperty("selTarget", QStringLiteral("inline"));
        diffPanel->setProperty("selHunkIndex", -1);
        diffPanel->setProperty("selAnchorRow", fromRow);
        diffPanel->setProperty("selAnchorCol", 0);
        diffPanel->setProperty("selFocusRow", toRow);
        diffPanel->setProperty("selFocusCol", 3);
    };
    const auto pressSelectionHistory = [&]()
    {
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::qWait(50);
    };

    SECTION("a selection without code lines explains why there is no history")
    {
        QSignalSpy notice(panel, SIGNAL(noticeRequested(QString)));
        selectRows(0, 0); // the hunk header only
        diffPanel->setProperty("selFocusCol", 5);
        pressSelectionHistory();
        CHECK(notice.count() == 1);
        CHECK_FALSE(branchVm->lineHistoryActive());
    }

    SECTION("Ctrl+Shift+H lists the block's commits, then the switches and Escape")
    {
        // From the row of line 7 to the row of the new line 9 (the context size decides where they are)
        auto* lines = viewer->linesModel();
        int fromRow = -1;
        int toRow = -1;
        for (int r = 0; r < lines->rowCount(); ++r)
        {
            const int newLine = lines->data(lines->index(r, 0), gf::desktop::DiffLineListModel::NewLineNumberRole).toInt();
            if (newLine == 7 && fromRow < 0) fromRow = r;
            if (newLine == 9) toRow = r;
        }
        REQUIRE(fromRow > 0);
        REQUIRE(toRow > fromRow);
        selectRows(fromRow, toRow);
        const QVariantMap range = viewer->selectionLineRange(QStringLiteral("inline"), fromRow, toRow);
        REQUIRE(range.value("startLine").toInt() == 7);
        REQUIRE(range.value("endLine").toInt() == 9);

        pressSelectionHistory();
        REQUIRE(waitUntil([&]() { return branchVm->lineHistoryActive() && !branchVm->isLoadingLineHistory(); }));
        CHECK(branchVm->lineHistoryPath() == "tracked.txt");
        CHECK(branchVm->lineHistoryStartLine() == 7);
        // c4 changed line 9, c1 created the lines; c2 (line 5) and c3 (another file) did not touch them
        REQUIRE(waitUntil([&]() { return history->rowCount() == 2; }));
        CHECK(history->getCommit(0).value("subject").toString() == "c4");
        CHECK(history->getCommit(1).value("subject").toString() == "c1");

        // The newest one opens on the block alone
        REQUIRE(waitUntil([&]() { return isDiffOpen() && viewer->isLineRangeDiff() && !viewer->isLoading(); }));
        CHECK(viewer->currentRevision() == history->getCommit(0).value("sha").toString());
        auto* banner = gf::tests::findItemByName(window->contentItem(), QStringLiteral("lineHistoryBanner"));
        REQUIRE(banner != nullptr);
        CHECK(banner->isVisible());

        // Whole file: the full diff with the block marked
        QMetaObject::invokeMethod(panel, "setLineHistoryFullFile", Q_ARG(QVariant, true));
        REQUIRE(waitUntil([&]() { return !viewer->isLineRangeDiff() && !viewer->isLoading(); }));
        CHECK(viewer->highlightStartLine() == 7);
        CHECK(viewer->highlightEndLine() == 9);
        QMetaObject::invokeMethod(panel, "setLineHistoryFullFile", Q_ARG(QVariant, false));
        REQUIRE(waitUntil([&]() { return viewer->isLineRangeDiff() && !viewer->isLoading(); }));

        // All file commits: c2 joins the list (it changed the file, not the block)
        branchVm->setLineHistoryShowAll(true);
        REQUIRE(waitUntil([&]() { return history->rowCount() == 3; }));
        const int c2Row = history->indexOfSha(history->getCommit(1).value("sha").toString());
        CHECK(history->getCommit(c2Row).value("subject").toString() == "c2");
        CHECK_FALSE(history->getCommit(c2Row).value("touchesSelection").toBool());
        CHECK(history->nextRowTouchingSelection(0, 1) == 2); // c4 -> c1, skipping c2

        // Escape leaves the mode and its diff in one go
        panel->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Escape);
        REQUIRE(waitUntil([&]() { return !branchVm->lineHistoryActive() && history->rowCount() == 4; }));
        CHECK_FALSE(isDiffOpen());
        CHECK_FALSE(banner->isVisible());
    }
}
