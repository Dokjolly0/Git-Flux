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
    const qreal chipWidth = chip->width();
    const QPoint closeCenter = centerOf(closeButton);
    CHECK(closeButton->opacity() == 0.0);
    // MouseArea.enabled (whether it takes the mouse), not Item::isEnabled()
    CHECK_FALSE(closeButton->property("enabled").toBool());

    // Hover the chip's label, then move onto the close button: it shows and stays where it was
    QTest::mouseMove(&window, centerOf(chip) - QPoint(static_cast<int>(chip->width() / 4), 0));
    QTest::qWait(30);
    CHECK(closeButton->opacity() == 1.0);
    CHECK(chip->width() == chipWidth);

    QTest::mouseMove(&window, closeCenter);
    QTest::qWait(30);
    CHECK(closeButton->opacity() == 1.0);
    CHECK(closeButton->property("enabled").toBool());
    CHECK(centerOf(closeButton) == closeCenter);
    CHECK(chip->width() == chipWidth);

    // A few more moves around the close button never make the chip flicker
    for (int dx : {-3, 3, -1, 1, 0})
    {
        QTest::mouseMove(&window, closeCenter + QPoint(dx, 0));
        QTest::qWait(10);
        CHECK(closeButton->opacity() == 1.0);
        CHECK(chip->width() == chipWidth);
    }

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, closeCenter);
    QTest::qWait(10);
    CHECK(root->property("closedGroupId").toString() == QStringLiteral("g1"));
    rootItem->setParentItem(nullptr);
}
