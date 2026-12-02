#include "support/viewmodel_test_prelude.hpp"

#include "desktop/qml/smooth_scroll_registry.hpp"
#include "desktop/qml/ui_utils.hpp"

#include <QPointingDevice>
#include <QWheelEvent>

namespace ui = gf::desktop::ui_utils;

TEST_CASE("UiUtils path helpers", "[ui][utils]")
{
    SECTION("urlToLocalPath keeps Windows drives and POSIX roots, and decodes")
    {
        CHECK(ui::urlToLocalPath(QStringLiteral("file:///D:/Projects/my%20repo")) == QStringLiteral("D:/Projects/my repo"));
        CHECK(ui::urlToLocalPath(QStringLiteral("file:///home/alex/x")) == QStringLiteral("/home/alex/x"));
        CHECK(ui::urlToLocalPath(QStringLiteral("file://server/share")) == QStringLiteral("server/share"));
        CHECK(ui::urlToLocalPath(QStringLiteral("D:/plain")) == QStringLiteral("D:/plain"));
    }

    SECTION("localPathToUrl")
    {
        CHECK(ui::localPathToUrl(QStringLiteral("D:\\Projects\\x")) == QStringLiteral("file:///D:/Projects/x"));
        CHECK(ui::localPathToUrl(QStringLiteral("/home/alex")) == QStringLiteral("file:///home/alex"));
        CHECK(ui::localPathToUrl(QString()).isEmpty());
    }

    SECTION("getDirectory / getFilename with both separators")
    {
        CHECK(ui::getDirectory(QStringLiteral("src/a/b.cpp")) == QStringLiteral("src/a/"));
        CHECK(ui::getDirectory(QStringLiteral("src\\a\\b.cpp")) == QStringLiteral("src\\a\\"));
        CHECK(ui::getDirectory(QStringLiteral("b.cpp")).isEmpty());
        CHECK(ui::getFilename(QStringLiteral("src/a/b.cpp")) == QStringLiteral("b.cpp"));
        CHECK(ui::getFilename(QStringLiteral("src\\a/b.cpp")) == QStringLiteral("b.cpp"));
        CHECK(ui::getFilename(QStringLiteral("b.cpp")) == QStringLiteral("b.cpp"));
        CHECK(ui::getFilename(QString()).isEmpty());
    }
}

TEST_CASE("UiUtils stash and branch helpers", "[ui][utils]")
{
    CHECK(ui::resolveStashIndex(QStringLiteral("stash@{0}")) == 0);
    CHECK(ui::resolveStashIndex(QStringLiteral("stash@{12}")) == 12);
    CHECK(ui::resolveStashIndex(QStringLiteral("stash@{x}")) == 0);
    CHECK(ui::resolveStashIndex(QStringLiteral("refs/stash@{3}")) == 0);
    CHECK(ui::resolveStashIndex(QString()) == 0);

    CHECK(ui::isSameBranchRef(QStringLiteral("main"), QStringLiteral("main")));
    CHECK(ui::isSameBranchRef(QStringLiteral("origin/main"), QStringLiteral("main")));
    CHECK(ui::isSameBranchRef(QStringLiteral("main"), QStringLiteral("origin/main")));
    CHECK_FALSE(ui::isSameBranchRef(QStringLiteral("upstream/main"), QStringLiteral("main")));
    CHECK_FALSE(ui::isSameBranchRef(QStringLiteral("main"), QString()));
    CHECK_FALSE(ui::isSameBranchRef(QString(), QString()));
}

TEST_CASE("UiUtils QML facade accepts urls and strings", "[ui][utils]")
{
    const gf::desktop::QmlUiUtils utils;
    CHECK(utils.urlToLocalPath(QVariant(QUrl(QStringLiteral("file:///D:/x")))) == QStringLiteral("D:/x"));
    CHECK(utils.urlToLocalPath(QVariant(QStringLiteral("file:///D:/x"))) == QStringLiteral("D:/x"));
}

TEST_CASE("SmoothScrollRegistry tracks owners and the active scroller", "[ui][scroll]")
{
    gf::desktop::SmoothScrollRegistry registry;
    QObject scrollerA;
    QObject scrollerB;
    auto flickable = std::make_unique<QObject>();

    registry.registerOwner(flickable.get(), &scrollerA);
    CHECK(registry.ownerOf(flickable.get()) == &scrollerA);
    CHECK(registry.ownerOf(nullptr) == nullptr);

    // Only the registered owner can unregister itself
    registry.unregisterOwner(flickable.get(), &scrollerB);
    CHECK(registry.ownerOf(flickable.get()) == &scrollerA);

    registry.setActiveScroller(&scrollerA);
    CHECK(registry.activeScroller() == &scrollerA);
    registry.unregisterOwner(flickable.get(), &scrollerA);
    CHECK(registry.ownerOf(flickable.get()) == nullptr);
    CHECK(registry.activeScroller() == nullptr); // unregistering clears the gesture owner

    // A destroyed Flickable leaves no entry behind; a destroyed scroller is not returned
    registry.registerOwner(flickable.get(), &scrollerB);
    QObject* const stale = flickable.get();
    flickable.reset();
    CHECK(registry.ownerOf(stale) == nullptr);

    QObject flickable2;
    {
        QObject temporaryScroller;
        registry.registerOwner(&flickable2, &temporaryScroller);
        registry.setActiveScroller(&temporaryScroller);
    }
    CHECK(registry.ownerOf(&flickable2) == nullptr);
    CHECK(registry.activeScroller() == nullptr);
}

TEST_CASE("SmoothWheelScroller registers in the C++ registry and scrolls on a touchpad gesture", "[qml][ui][scroll]")
{
    ensureQtApp();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import GitFlux.Native
        Item {
            width: 300; height: 300
            property alias list: list
            property alias scroller: scroller
            function ownerMatches() { return SmoothScrollRegistry.ownerOf(list) === scroller; }
            ListView {
                id: list
                anchors.fill: parent
                model: 500
                delegate: Rectangle { width: 300; height: 30; color: index % 2 ? "#222" : "#333" }
                SmoothWheelScroller { id: scroller }
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
                                                    / "src" / "desktop" / "ui" / "qml" / "views" / "ScrollProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> root(component.create());
    auto* item = qobject_cast<QQuickItem*>(root.get());
    REQUIRE(item != nullptr);

    QQuickWindow window;
    window.resize(300, 300);
    item->setParentItem(window.contentItem());
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));

    QVariant owned;
    QMetaObject::invokeMethod(item, "ownerMatches", Q_RETURN_ARG(QVariant, owned));
    CHECK(owned.toBool());

    // Touchpad gesture over the list: begin, a few updates, end
    static auto* touchpad = new QPointingDevice(QStringLiteral("test touchpad"), 4242, QInputDevice::DeviceType::TouchPad,
                                                QPointingDevice::PointerType::Finger,
                                                QInputDevice::Capability::Position | QInputDevice::Capability::Scroll
                                                    | QInputDevice::Capability::PixelScroll,
                                                1, 0);
    auto* list = item->property("list").value<QQuickItem*>();
    REQUIRE(list != nullptr);
    const QPointF pos(150, 150);
    const auto wheel = [&](QPoint pixelDelta, Qt::ScrollPhase phase)
    {
        QWheelEvent ev(pos, window.mapToGlobal(pos), pixelDelta, pixelDelta * 2, Qt::NoButton, Qt::NoModifier, phase,
                       false, Qt::MouseEventNotSynthesized, touchpad);
        QCoreApplication::sendEvent(&window, &ev);
    };
    wheel(QPoint(0, 0), Qt::ScrollBegin);
    for (int i = 0; i < 8; ++i)
    {
        wheel(QPoint(0, -40), Qt::ScrollUpdate);
        QTest::qWait(10);
    }
    wheel(QPoint(0, 0), Qt::ScrollEnd);
    CHECK(QTest::qWaitFor([&]() { return list->property("contentY").toReal() > 50.0; }, 2000));
}
