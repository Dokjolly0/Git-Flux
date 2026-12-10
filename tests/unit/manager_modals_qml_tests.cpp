// Real mouse clicks on the row actions of the Branch Manager and Stash Manager modals.

#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"
#include "support/qml_window_test_support.hpp"

#include <QQmlContext>
#include <QTest>

namespace
{
    std::filesystem::path viewsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "views";
    }

    /// Window hosting one modal (`<type> { id: modal; <vmProperty>: vm }`), opened at once.
    std::unique_ptr<QQuickWindow> openModalWindow(QQmlEngine& engine, const QString& type, const QString& vmProperty,
                                                  QObject* vm)
    {
        engine.rootContext()->setContextProperty(QStringLiteral("testVm"), vm);
        QQmlComponent component(&engine);
        const QString url = QUrl::fromLocalFile(QString::fromStdString(viewsDir().generic_string())).toString();
        component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window {
    width: 900; height: 700; visible: true
    V.%2 { id: modal; objectName: "modal"; %3: testVm; Component.onCompleted: open() }
})").arg(url, type, vmProperty).toUtf8(), QUrl());
        INFO(component.errorString().toStdString());
        auto* window = qobject_cast<QQuickWindow*>(component.create());
        REQUIRE(window != nullptr);
        REQUIRE(QTest::qWaitForWindowExposed(window));
        return std::unique_ptr<QQuickWindow>(window);
    }

    /// First visible item of the tree with this objectName.
    QQuickItem* findVisibleByName(QQuickItem* root, const QString& name)
    {
        if (root->objectName() == name && root->isVisible() && root->width() > 0) return root;
        for (auto* child : root->childItems())
        {
            if (auto* found = findVisibleByName(child, name)) return found;
        }
        return nullptr;
    }

    void clickCenter(QQuickWindow* window, QQuickItem* item)
    {
        const QPoint center = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseMove(window, center);
        QTest::qWait(30);
        QTest::mouseClick(window, Qt::LeftButton, {}, center);
    }
} // namespace

TEST_CASE("Branch Manager row buttons receive hover and clicks", "[qml][ui][branch]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    MockFullGitOps mockOps;
    mockOps.branchesToReturn = {
        gf::git::bo::GitBranch{.name = "develop", .isCurrent = true},
        gf::git::bo::GitBranch{.name = "feat-x", .isCurrent = false},
    };
    gf::git::bl::GitBranchService branchSvc(mockOps);
    gf::git::bl::GitHistoryService histSvc(mockOps);
    gf::git::bl::GitRemoteMergeService remoteSvc(mockOps);
    gf::desktop::BranchManagerViewModel vm(branchSvc, histSvc, remoteSvc);
    vm.setRepositoryPath(QString::fromStdString(std::filesystem::temp_directory_path().string()));
    REQUIRE(vm.waitForIdle());

    QQmlEngine engine;
    auto window = openModalWindow(engine, QStringLiteral("BranchManagerModal"), QStringLiteral("branchManager"), &vm);

    QQuickItem* deleteButton = nullptr;
    REQUIRE(gf::tests::waitUntil([&] {
        return (deleteButton = findVisibleByName(window->contentItem(), QStringLiteral("branchDeleteButton"))) != nullptr;
    }));

    // A MouseArea over the row used to swallow hover and presses before the buttons
    const QPoint center = deleteButton->mapToScene(QPointF(deleteButton->width() / 2, deleteButton->height() / 2)).toPoint();
    QTest::mouseMove(window.get(), center);
    REQUIRE(gf::tests::waitUntil([&] { return deleteButton->property("hovered").toBool(); }, 2000));

    clickCenter(window.get(), deleteButton);
    REQUIRE(vm.waitForIdle());
    REQUIRE(mockOps.deletedBranches == std::vector<std::string>{"feat-x"});
}

TEST_CASE("Stash Manager row buttons receive clicks", "[qml][ui][stash]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    MockFullGitOps mockOps;
    mockOps.stashesToReturn = {gf::git::bo::GitStashItem{
        .index = 0, .selector = "stash@{0}", .commitSha = "1111", .dateIso = "2026-11-07T12:00:00Z",
        .message = "Stash #1", .branchName = "main"}};
    gf::git::bl::GitStashService stashService(mockOps);
    StashManagerViewModel vm(stashService);
    vm.setRepoPath(QString::fromStdString(std::filesystem::temp_directory_path().string()));
    vm.refresh();
    REQUIRE(vm.waitForIdle());

    QQmlEngine engine;
    auto window = openModalWindow(engine, QStringLiteral("StashManagerModal"), QStringLiteral("stashManager"), &vm);

    QQuickItem* dropButton = nullptr;
    REQUIRE(gf::tests::waitUntil([&] {
        return (dropButton = findVisibleByName(window->contentItem(), QStringLiteral("stashDropButton"))) != nullptr;
    }));
    clickCenter(window.get(), dropButton);
    REQUIRE(vm.waitForIdle());
    REQUIRE(mockOps.stashDropCalled);
}

TEST_CASE("Closing the rename dialog forgets a rename whose result never came", "[qml][ui][branch]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QString url = QUrl::fromLocalFile(QString::fromStdString(viewsDir().generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 800; height: 600; visible: true
    V.CommitGraphMenus { id: menus; objectName: "menus"; anchors.fill: parent } })").arg(url).toUtf8(), QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* menus = window->findChild<QObject*>(QStringLiteral("menus"));
    REQUIRE(menus != nullptr);

    QObject* renameModal = nullptr;
    for (auto* obj : menus->findChildren<QObject*>())
    {
        if (obj->property("targetBranch").isValid() && obj->metaObject()->indexOfMethod("openRenameBranch(QVariant)") >= 0)
        {
            renameModal = obj;
            break;
        }
    }
    REQUIRE(renameModal != nullptr);
    QMetaObject::invokeMethod(renameModal, "openRenameBranch", Q_ARG(QVariant, QStringLiteral("feature")));
    menus->setProperty("pendingRenameOperationId", 42); // a rename in flight
    QMetaObject::invokeMethod(renameModal, "close");
    REQUIRE(gf::tests::waitUntil([&] { return !renameModal->property("visible").toBool(); }, 2000));
    CHECK(menus->property("pendingRenameOperationId").toInt() == 0);
}

TEST_CASE("The WIP commit draft belongs to its repository", "[qml][ui][commit]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QString url = QUrl::fromLocalFile(QString::fromStdString(viewsDir().generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 400; height: 300; visible: true
    property alias box: box
    QtObject { id: fakeSession; objectName: "session"; property string activeRepoPath: "A" }
    V.WipCommitBox { id: box; objectName: "box"; anchors.fill: parent; sessionVm: fakeSession } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* session = window->findChild<QObject*>(QStringLiteral("session"));
    auto* box = window->findChild<QQuickItem*>(QStringLiteral("box"));
    REQUIRE(session != nullptr);
    REQUIRE(box != nullptr);
    const auto field = [&](const char* placeholderStart) -> QObject*
    {
        for (auto* obj : box->findChildren<QObject*>())
        {
            if (obj->property("placeholderText").toString().startsWith(QLatin1String(placeholderStart))) return obj;
        }
        return nullptr;
    };
    auto* summary = field("Commit summary");
    REQUIRE(summary != nullptr);

    summary->setProperty("text", QStringLiteral("feat: work on A"));
    session->setProperty("activeRepoPath", QStringLiteral("B"));
    CHECK(summary->property("text").toString().isEmpty()); // B has no draft
    summary->setProperty("text", QStringLiteral("fix: work on B"));
    session->setProperty("activeRepoPath", QStringLiteral("A"));
    CHECK(summary->property("text").toString() == QStringLiteral("feat: work on A"));
    session->setProperty("activeRepoPath", QStringLiteral("B"));
    CHECK(summary->property("text").toString() == QStringLiteral("fix: work on B"));
}

TEST_CASE("Filter fields follow their property after the user typed", "[qml][ui][filters]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QString url = QUrl::fromLocalFile(QString::fromStdString(viewsDir().generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 600; height: 400; visible: true
    V.ArchiveDiffView { objectName: "archive"; anchors.fill: parent } })").arg(url).toUtf8(), QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* archive = window->findChild<QObject*>(QStringLiteral("archive"));
    REQUIRE(archive != nullptr);
    QObject* field = nullptr;
    for (auto* obj : archive->findChildren<QObject*>())
    {
        if (obj->property("placeholderText").toString().startsWith(QLatin1String("Filter files in the archive")))
        {
            field = obj;
            break;
        }
    }
    REQUIRE(field != nullptr);

    // The user types (real key events: an assignment from C++ would keep the QML binding)
    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(QTest::qWaitForWindowExposed(quickWindow));
    QMetaObject::invokeMethod(field, "forceActiveFocus");
    QTest::qWait(30);
    for (const char c : std::string("readme")) QTest::keyClick(quickWindow, c);
    QTest::qWait(30);
    CHECK(archive->property("archiveFilterText").toString() == QStringLiteral("readme"));
    archive->setProperty("archiveFilterText", QString()); // another archive opens: the filter is reset
    CHECK(field->property("text").toString().isEmpty());
}

TEST_CASE("The clone dialog fits a window of the minimum height", "[qml][ui][layout]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(QString::fromStdString(gf::tests::mainQmlPath().string())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window != nullptr);
    window->resize(1000, 640);
    window->show();
    REQUIRE(QTest::qWaitForWindowExposed(window));

    QQuickItem* hub = nullptr;
    REQUIRE(gf::tests::waitUntil([&] { return (hub = gf::tests::findItemByType(window->contentItem(), "HomeHubView")) != nullptr; }));
    QMetaObject::invokeMethod(hub, "openCloneModal");
    QObject* modal = nullptr;
    REQUIRE(gf::tests::waitUntil([&]
    {
        for (auto* obj : window->findChildren<QObject*>())
        {
            if (QString::fromLatin1(obj->metaObject()->className()).startsWith(QLatin1String("CloneRepositoryModal")) &&
                obj->property("visible").toBool())
            {
                modal = obj;
                return true;
            }
        }
        return false;
    }));
    // The tallest state: token editor, repository picker and SSH guide open
    modal->setProperty("showTokenConfig", true);
    modal->setProperty("showRepoPicker", true);
    modal->setProperty("sshGuideExpanded", true);
    QTest::qWait(300); // enter transition and layout
    INFO("dialog height " << modal->property("height").toDouble());
    CHECK(modal->property("height").toDouble() <= 640.0);
    CHECK(modal->property("y").toDouble() >= 0.0);
    // What does not fit scrolls instead of being squeezed or cut off
    QObject* panel = nullptr;
    for (auto* obj : window->findChildren<QObject*>())
    {
        if (obj->objectName() == QLatin1String("cloneRightPanel")) panel = obj;
    }
    REQUIRE(panel != nullptr);
    INFO("panel " << panel->property("height").toDouble() << " content " << panel->property("contentHeight").toDouble());
    CHECK(panel->property("contentHeight").toDouble() > panel->property("height").toDouble());
}
