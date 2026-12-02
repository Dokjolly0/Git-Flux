#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

#include <functional>

namespace
{
    std::filesystem::path qmlViewsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "views";
    }

    /// Visible items with `objectName` in the visual tree (ListView delegates are not QObject children).
    void collectVisible(QQuickItem* item, const QString& objectName, QList<QQuickItem*>& out)
    {
        if (item->objectName() == objectName && item->isVisible())
        {
            out.append(item);
        }
        for (QQuickItem* child : item->childItems())
        {
            collectVisible(child, objectName, out);
        }
    }

    QList<QQuickItem*> visibleItems(QQuickItem* root, const char* objectName)
    {
        QList<QQuickItem*> out;
        collectVisible(root, QString::fromLatin1(objectName), out);
        return out;
    }

    void settle()
    {
        for (int i = 0; i < 10; ++i)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
    }

    gf::git::bo::FileDiff makeDiff(bool newFile, bool deletedFile)
    {
        gf::git::bo::DiffHunk hunk;
        gf::git::bo::FileDiff diff;
        diff.oldPath = "sample.txt";
        diff.newPath = "sample.txt";
        diff.isNewFile = newFile;
        diff.isDeletedFile = deletedFile;
        if (newFile)
        {
            hunk.header = "@@ -0,0 +1,2 @@";
            hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 1, .content = "alpha"});
            hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 2, .content = "beta"});
        }
        else if (deletedFile)
        {
            hunk.header = "@@ -1,2 +0,0 @@";
            hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 1, .content = "alpha"});
            hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 2, .content = "beta"});
        }
        else
        {
            hunk.header = "@@ -1,1 +1,2 @@";
            hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "alpha"});
            hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 2, .content = "beta"});
        }
        diff.hunks = {hunk};
        return diff;
    }
} // namespace

TEST_CASE (
"Split view shows added and deleted files on a single full-width column"
,
"[qml][ui][diff]"
)
 {
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    MockFullGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel diffVm(diffService);
    REQUIRE(diffVm.viewMode() == QStringLiteral("split"));

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
                                QString::fromStdString((qmlViewsDir() / "DiffViewerPanel.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> panelObj(component.create());
    auto* panel = qobject_cast<QQuickItem*>(panelObj.get());
    REQUIRE(panel != nullptr);

    QQuickWindow window;
    window.resize(1200, 800);
    panel->setParentItem(window.contentItem());
    panel->setSize(QSizeF(1200, 800));
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    panelObj->setProperty("diffViewer", QVariant::fromValue(static_cast<QObject*>(&diffVm)));

    const QString repo = QString::fromStdString(std::filesystem::temp_directory_path().string());
    const auto load = [&](bool newFile, bool deletedFile)
    {
        mockOps.diffToReturn = makeDiff(newFile, deletedFile);
        REQUIRE(diffVm.loadDiff(repo, QStringLiteral("sample.txt"), QStringLiteral("unstaged")));
        REQUIRE(diffVm.waitForIdle());
        settle();
    };

    SECTION("New file: only the right (new) column, at full width")
    {
        load(true, false);
        CHECK(panelObj->property("splitSingleSide").toString() == QStringLiteral("right"));
        CHECK(diffVm.viewMode() == QStringLiteral("split")); // the user's mode is untouched

        const auto right = visibleItems(panel, "splitRightColumn");
        REQUIRE_FALSE(right.isEmpty());
        CHECK(visibleItems(panel, "splitLeftColumn").isEmpty());
        CHECK(right.first()->width() > 1000); // the whole row, not half of it

        // Select all targets the only visible column
        QMetaObject::invokeMethod(panelObj.get(), "selectAllInActiveView");
        CHECK(panelObj->property("selTarget").toString() == QStringLiteral("split-right"));
    }

    SECTION("Deleted file: only the left (old) column, at full width")
    {
        load(false, true);
        CHECK(panelObj->property("splitSingleSide").toString() == QStringLiteral("left"));
        CHECK(diffVm.viewMode() == QStringLiteral("split"));

        const auto left = visibleItems(panel, "splitLeftColumn");
        REQUIRE_FALSE(left.isEmpty());
        CHECK(visibleItems(panel, "splitRightColumn").isEmpty());
        CHECK(left.first()->width() > 1000);

        QMetaObject::invokeMethod(panelObj.get(), "selectAllInActiveView");
        CHECK(panelObj->property("selTarget").toString() == QStringLiteral("split-left"));
    }

    SECTION("Modified file: regular two-column split, also after an added file")
    {
        load(true, false);
        load(false, false);
        CHECK(panelObj->property("splitSingleSide").toString().isEmpty());

        const auto left = visibleItems(panel, "splitLeftColumn");
        const auto right = visibleItems(panel, "splitRightColumn");
        REQUIRE_FALSE(left.isEmpty());
        REQUIRE_FALSE(right.isEmpty());
        CHECK(left.first()->width() < 700);
        CHECK(right.first()->width() < 700);
    }

    panel->setParentItem(nullptr);
}
