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

    // Hovering shows buttons that the RowLayout places at its next polish, which can come several frames later
    // on slow CI runners (macOS): wait until the item's scene geometry stops changing before measuring or aiming.
    void waitForStableGeometry(QQuickItem* item)
    {
        const auto geometry = [item] { return QRectF(item->mapToScene(QPointF(0, 0)), item->size()); };
        QRectF last = geometry();
        for (int stableFrames = 0, attempt = 0; stableFrames < 3 && attempt < 60; ++attempt)
        {
            QTest::qWait(16);
            const QRectF now = geometry();
            stableFrames = (now == last) ? stableFrames + 1 : 0;
            last = now;
        }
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
                signal tabsChanged()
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
    REQUIRE(QTest::qWaitFor([&] { return closeButton->isVisible(); }, 1000));
    waitForStableGeometry(chip);
    waitForStableGeometry(closeButton);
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

    // The tab tooltip tells the key that jumps to it (position in the bar)
    auto* tabBar = findByObjectName(rootItem, QStringLiteral("tabBar"));
    REQUIRE(tabBar != nullptr);
    QVariant tooltip;
    const QVariant secondTab = QVariantMap{{QStringLiteral("tabIndex"), 1}, {QStringLiteral("name"), QStringLiteral("butterfly-pos")}};
    QMetaObject::invokeMethod(tabBar, "buildTabTooltipText", Q_RETURN_ARG(QVariant, tooltip), Q_ARG(QVariant, secondTab));
    CHECK(tooltip.toString().contains(QKeySequence(QStringLiteral("Ctrl+2")).toString(QKeySequence::NativeText)));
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
            property bool barVisible: true
            function notifyTabsChanged() { fakeSession.tabsChanged(); }
            QtObject {
                id: fakeSession
                signal tabsChanged()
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
                visible: host.barVisible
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
    window.setFlag(Qt::WindowStaysOnTopHint, true);
    window.resize(1200, 300);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    rootItem->setParentItem(window.contentItem());
    window.show();
    window.requestActivate();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(50);

    auto* chip = findByObjectName(rootItem, QStringLiteral("groupChip_g1"));
    REQUIRE(chip != nullptr);

    // The chip shows "open/total" while members are missing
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

    auto* addButton = findByObjectName(rootItem, QStringLiteral("groupAddButton_g1"));
    auto* menu = root->findChild<QObject*>(QStringLiteral("missingMembersMenu"));
    REQUIRE(addButton != nullptr);
    REQUIRE(menu != nullptr);
    CHECK_FALSE(addButton->isVisible());

    const auto menuItem = [&](const QString& name) -> QQuickItem*
    {
        auto* content = menu->property("contentItem").value<QQuickItem*>();
        auto* item = findByObjectName(content, name);
        return (item && item->width() > 10) ? item : nullptr;
    };
    const auto hoverPlus = [&]
    {
        if (!window.isActive())
        {
            window.requestActivate();
            QTest::qWait(20);
        }
        // Come from outside the bar, as a user does, and wait for hover/layout transitions to settle.
        QTest::mouseMove(&window, QPoint(1100, 280));
        static_cast<void>(QTest::qWaitFor([&] { return !addButton->isVisible(); }, 500));
        // Changing `missing` rebuilds the group delegates: look the chip up again instead of reusing `chip`
        auto* currentChip = findByObjectName(rootItem, QStringLiteral("groupChip_g1"));
        REQUIRE(currentChip != nullptr);
        QTest::mouseMove(&window, currentChip->mapToScene(QPointF(12, currentChip->height() / 2)).toPoint());
        REQUIRE(QTest::qWaitFor([&] { return addButton->isVisible() && addButton->width() >= 15.0; }, 1000));
        waitForStableGeometry(currentChip);
        waitForStableGeometry(addButton);
        for (int attempt = 0; attempt < 3; ++attempt)
        {
            QTest::mouseMove(&window, centerOf(addButton));
            if (QTest::qWaitFor([&] { return addButton->property("containsMouse").toBool(); }, 250))
            {
                break;
            }
            QTest::qWait(30);
        }
    };
    const auto waitMenuItem = [&](const QString& name)
    {
        QQuickItem* item = nullptr;
        REQUIRE(QTest::qWaitFor([&] { return (item = menuItem(name)) != nullptr; }, 1000));
        return item;
    };

    // Resting on the "+" opens the menu, no click needed
    hoverPlus();
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1000));
    CHECK(menu->property("count").toInt() == 4); // open all, separator, 2 members

    // Moving from the "+" into the menu keeps it open, also after the grace period
    QTest::mouseMove(&window, centerOf(waitMenuItem(QStringLiteral("missingMember_FileHub"))));
    QTest::qWait(600);
    CHECK(menu->property("visible").toBool());

    // Leaving the menu closes it
    QTest::mouseMove(&window, QPoint(1100, 280));
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1500));

    // One member at a time
    hoverPlus();
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1500));
    QQuickItem* fileHubItem = waitMenuItem(QStringLiteral("missingMember_FileHub"));
    QTest::mouseMove(&window, centerOf(fileHubItem));
    QTest::qWait(30);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(fileHubItem));
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1000));
    CHECK(root->property("openedMembers").toStringList() == QStringList{QStringLiteral("r4")});
    CHECK(root->property("openedAllOf").toString().isEmpty());

    // "Open all missing"
    hoverPlus();
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1000));
    QQuickItem* allItem = waitMenuItem(QStringLiteral("openAllMissingMembersItem"));
    QTest::mouseMove(&window, centerOf(allItem));
    QTest::qWait(30);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(allItem));
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1000));
    CHECK(root->property("openedAllOf").toString() == QStringLiteral("g1"));

    // The menu never outlives its tab bar (e.g. back to the Home)...
    hoverPlus();
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1000));
    QTest::mouseMove(&window, centerOf(waitMenuItem(QStringLiteral("openAllMissingMembersItem"))));
    QTest::qWait(30);
    root->setProperty("barVisible", false);
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1000));
    root->setProperty("barVisible", true);
    QTest::qWait(50);

    // ...or the tabs it was built for
    hoverPlus();
    REQUIRE(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }, 1000));
    QTest::mouseMove(&window, centerOf(waitMenuItem(QStringLiteral("openAllMissingMembersItem"))));
    QTest::qWait(30);
    QMetaObject::invokeMethod(root.get(), "notifyTabsChanged");
    REQUIRE(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }, 1000));

    // A single missing member opens on click, without a menu
    root->setProperty("missing", QVariantList{QVariantMap{{QStringLiteral("repoId"), QStringLiteral("r3")},
                                                          {QStringLiteral("name"), QStringLiteral("MifareWriter")}}});
    QTest::qWait(50);
    addButton = findByObjectName(rootItem, QStringLiteral("groupAddButton_g1"));
    REQUIRE(addButton != nullptr);
    hoverPlus();
    QTest::qWait(400);
    CHECK_FALSE(menu->property("visible").toBool());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerOf(addButton));
    QTest::qWait(50);
    CHECK(root->property("openedMembers").toStringList() == QStringList({QStringLiteral("r4"), QStringLiteral("r3")}));

    rootItem->setParentItem(nullptr);
}
