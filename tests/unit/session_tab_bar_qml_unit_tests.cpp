#include "support/viewmodel_test_prelude.hpp"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

namespace
{
    std::filesystem::path qmlViewsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "views";
    }

    QQuickItem* findByObjectName(QQuickItem* root, const QString& name)
    {
        if (!root) return nullptr;
        if (root->objectName() == name) return root;
        for (auto* child : root->childItems())
        {
            if (auto* found = findByObjectName(child, name)) return found;
        }
        return nullptr;
    }

    QPoint centerOf(QQuickItem* item)
    {
        return item->mapToScene(QPointF(item->width() / 2.0, item->height() / 2.0)).toPoint();
    }
} // namespace

TEST_CASE("SessionTabBar: the close button of an expanded group stays put under the mouse", "[qml][ui][tabs]")
{
    ensureQtApp();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    // A fake session with one expanded group of two tabs
    component.setData(R"(
        import QtQuick
        Item {
            id: host
            width: 1200
            height: 200
            property string closedGroupId: ""
            QtObject {
                id: fakeSession
                property int activeTabIndex: 0
                property string sessionKind: "single"
                property string currentGroupName: ""
                property string currentGroupColor: ""
                property bool hasOpenTabs: true
                property var tabClusters: [{
                    groupId: "g1", groupName: "Ciemme", groupColor: "#F87171", isUngrouped: false,
                    tabs: [ { tabIndex: 0, name: "butterfly", groups: [], groupIds: ["g1"] },
                            { tabIndex: 1, name: "butterfly-pos", groups: [], groupIds: ["g1"] } ]
                }]
                function closeTab(i) {}
                function closeAllTabs() {}
                function closeTabsInGroup(id) { host.closedGroupId = id; }
            }
            // Room above the bar, as in the app: tooltips open above their item instead of over it
            SessionTabBar {
                objectName: "tabBar"
                y: 100
                width: parent.width
                height: 44
                sessionVm: fakeSession
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir() / "TabBarProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(1200, 200);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    rootItem->setParentItem(window.contentItem());
    window.show();
    window.requestActivate();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    QTest::qWait(50);

    auto* closeButton = findByObjectName(rootItem, QStringLiteral("groupCloseButton_g1"));
    auto* chip = findByObjectName(rootItem, QStringLiteral("groupChip_g1"));
    REQUIRE(closeButton != nullptr);
    REQUIRE(chip != nullptr);
    CHECK_FALSE(closeButton->isVisible());

    // Hover the chip's label: the buttons show; then move onto the close button: it stays where it was
    QTest::mouseMove(&window, chip->mapToScene(QPointF(12, chip->height() / 2)).toPoint());
    QTest::qWait(30);
    REQUIRE(closeButton->isVisible());
    const qreal chipWidth = chip->width();
    const QPoint closeCenter = centerOf(closeButton);

    QTest::mouseMove(&window, closeCenter);
    QTest::qWait(30);
    CHECK(closeButton->isVisible());
    CHECK(centerOf(closeButton) == closeCenter);
    CHECK(chip->width() == chipWidth);

    // A few more moves around the close button never make the chip flicker
    for (int dx : {-3, 3, -1, 1, 0})
    {
        QTest::mouseMove(&window, closeCenter + QPoint(dx, 0));
        QTest::qWait(10);
        CHECK(closeButton->isVisible());
        CHECK(chip->width() == chipWidth);
    }

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, closeCenter);
    QTest::qWait(10);
    CHECK(root->property("closedGroupId").toString() == QStringLiteral("g1"));
    rootItem->setParentItem(nullptr);
}

TEST_CASE("SessionTabBar: the group chip counts missing members and reopens them", "[qml][ui][tabs]")
{
    ensureQtApp();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            id: host
            width: 1200
            height: 300
            property var openedMembers: []
            property string openedAllOf: ""
            property var missing: [ { repoId: "r3", name: "MifareWriter" }, { repoId: "r4", name: "FileHub" } ]
            QtObject {
                id: fakeSession
                property int activeTabIndex: 0
                property string sessionKind: "single"
                property string currentGroupName: ""
                property string currentGroupColor: ""
                property bool hasOpenTabs: true
                property var tabClusters: [{
                    groupId: "g1", groupName: "Ciemme", groupColor: "#F87171", isUngrouped: false,
                    memberCount: 4, openMemberCount: 4 - host.missing.length, missingMembers: host.missing,
                    tabs: [ { tabIndex: 0, name: "butterfly", groups: [], groupIds: ["g1"] },
                            { tabIndex: 1, name: "butterfly-pos", groups: [], groupIds: ["g1"] } ]
                }]
                function closeTab(i) {}
                function closeAllTabs() {}
                function closeTabsInGroup(id) {}
                function openGroupMember(id) { host.openedMembers = host.openedMembers.concat([id]); }
                function openMissingGroupMembers(id) { host.openedAllOf = id; }
            }
            SessionTabBar {
                objectName: "tabBar"
                y: 100
                width: parent.width
                height: 44
                sessionVm: fakeSession
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir() / "TabBarProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(1200, 300);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    rootItem->setParentItem(window.contentItem());
    window.show();
    window.requestActivate();
    REQUIRE(QTest::qWaitForWindowActive(&window));
    QTest::qWait(50);

    // The chip shows "open/total" while members are missing
    auto* chip = findByObjectName(rootItem, QStringLiteral("groupChip_g1"));
    REQUIRE(chip != nullptr);
    bool countShown = false;
    std::function<void(QQuickItem*)> findCount = [&](QQuickItem* it)
    {
        for (auto* c : it->childItems())
        {
            if (c->isVisible() && c->property("text").toString() == QStringLiteral("2/4")) countShown = true;
            findCount(c);
        }
    };
    findCount(chip);
    CHECK(countShown);

    // Several missing: the "+" opens a menu with "open all" and one entry per member
    auto* addButton = findByObjectName(rootItem, QStringLiteral("groupAddButton_g1"));
    REQUIRE(addButton != nullptr);
    CHECK_FALSE(addButton->isVisible());
    QTest::mouseMove(&window, chip->mapToScene(QPointF(12, chip->height() / 2)).toPoint());
    QTest::qWait(30);
    CHECK(addButton->isVisible());
    QTest::mouseMove(&window, centerOf(addButton));
    QTest::qWait(30);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(addButton));
    auto* menu = root->findChild<QObject*>(QStringLiteral("missingMembersMenu"));
    REQUIRE(menu != nullptr);
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1000));
    CHECK(menu->property("count").toInt() == 4); // open all, separator, 2 members

    auto* menuContent = menu->property("contentItem").value<QQuickItem*>();
    QQuickItem* fileHubItem = nullptr;
    REQUIRE(QTest::qWaitFor([&] {
        fileHubItem = findByObjectName(menuContent, QStringLiteral("missingMember_FileHub"));
        return fileHubItem != nullptr && fileHubItem->width() > 10;
    }, 1000));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(fileHubItem));
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1000));
    CHECK(root->property("openedMembers").toStringList() == QStringList{QStringLiteral("r4")});
    CHECK(root->property("openedAllOf").toString().isEmpty());

    // "Open all missing" (the mouse comes back over the chip first, which shows the "+")
    QTest::mouseMove(&window, chip->mapToScene(QPointF(12, chip->height() / 2)).toPoint());
    QTest::qWait(30);
    QTest::mouseMove(&window, centerOf(addButton));
    QTest::qWait(30);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(addButton));
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1000));
    QQuickItem* allItem = nullptr;
    REQUIRE(QTest::qWaitFor([&] {
        allItem = findByObjectName(menu->property("contentItem").value<QQuickItem*>(), QStringLiteral("openAllMissingMembersItem"));
        return allItem != nullptr && allItem->width() > 10;
    }, 1000));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(allItem));
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1000));
    CHECK(root->property("openedAllOf").toString() == QStringLiteral("g1"));

    // A single missing member opens directly, without a menu
    root->setProperty("missing", QVariantList{QVariantMap{{QStringLiteral("repoId"), QStringLiteral("r3")},
                                                          {QStringLiteral("name"), QStringLiteral("MifareWriter")}}});
    QTest::qWait(50);
    addButton = findByObjectName(rootItem, QStringLiteral("groupAddButton_g1"));
    chip = findByObjectName(rootItem, QStringLiteral("groupChip_g1"));
    REQUIRE(addButton != nullptr);
    QTest::mouseMove(&window, chip->mapToScene(QPointF(12, chip->height() / 2)).toPoint());
    QTest::qWait(30);
    QTest::mouseMove(&window, centerOf(addButton));
    QTest::qWait(30);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(addButton));
    QTest::qWait(50);
    CHECK_FALSE(menu->property("visible").toBool());
    CHECK(root->property("openedMembers").toStringList() == QStringList({QStringLiteral("r4"), QStringLiteral("r3")}));

    rootItem->setParentItem(nullptr);
}
