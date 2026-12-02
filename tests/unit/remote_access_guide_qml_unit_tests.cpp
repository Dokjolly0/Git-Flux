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

    QStringList g_layoutWarnings;

    void captureLayoutWarnings(QtMsgType, const QMessageLogContext&, const QString& msg)
    {
        if (msg.contains(QStringLiteral("polish loop")))
        {
            g_layoutWarnings.append(msg);
        }
    }
} // namespace

TEST_CASE("RemoteAccessGuide: shown in a scrollable card, it lays out without polish loops", "[qml][ui][profiles]")
{
    ensureQtApp();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    // Same structure as the SSH check card of CloneProviderHeaderCard.qml: the guide gets its content as soon as
    // there is an issue, also while its Flickable is hidden (guide collapsed), which gives it no width
    component.setData(R"(
        import QtQuick
        import QtQuick.Layouts
        Item {
            id: host
            width: 820
            height: 600
            property bool issue: false
            property bool expanded: false
            ColumnLayout {
                anchors.fill: parent
                Text { text: "header"; Layout.fillWidth: true }
                Flickable {
                    id: guideFlick
                    visible: host.issue && host.expanded
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(guide.implicitHeight, 260)
                    clip: true
                    contentWidth: width
                    contentHeight: guide.implicitHeight
                    RemoteAccessGuide {
                        id: guide
                        objectName: "guide"
                        width: guideFlick.width - 10
                        guide: host.issue ? ({
                            summary: "The server name does not resolve: check the internet connection and the host name.",
                            steps: [ { title: "Check the server name", command: "nslookup github.com" },
                                     { title: "Check again", action: "recheckSsh", actionLabel: "Check again" } ]
                        }) : ({})
                        logText: "ssh: Could not resolve hostname github.com"
                    }
                }
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir() / "GuideProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(820, 600);
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);
    auto* rootItem = qobject_cast<QQuickItem*>(root.get());
    rootItem->setParentItem(window.contentItem());
    window.show();

    g_layoutWarnings.clear();
    const auto previous = qInstallMessageHandler(captureLayoutWarnings);
    QTest::qWait(50);
    root->setProperty("issue", true); // content set, guide collapsed
    QTest::qWait(200);
    root->setProperty("expanded", true);
    QTest::qWait(200);
    // Once expanded, the guide shows its steps with a real width
    auto* guideItem = root->findChild<QQuickItem*>(QStringLiteral("guide"));
    REQUIRE(guideItem != nullptr);
    CHECK(guideItem->property("hasRoom").toBool());
    CHECK(guideItem->width() > 700.0);
    CHECK(guideItem->implicitHeight() > 80.0);
    root->setProperty("expanded", false);
    QTest::qWait(100);
    root->setProperty("issue", false);
    QTest::qWait(50);
    root->setProperty("issue", true);
    QTest::qWait(200);
    qInstallMessageHandler(previous);

    INFO("warnings: " << g_layoutWarnings.join(QStringLiteral("\n")).toStdString());
    CHECK(g_layoutWarnings.isEmpty());
    rootItem->setParentItem(nullptr);
}
