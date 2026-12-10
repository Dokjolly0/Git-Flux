#include "support/viewmodel_test_prelude.hpp"

#include "desktop/qml/smooth_scroll_registry.hpp"
#include "desktop/qml/ui_utils.hpp"

#include <QDirIterator>
#include <QFile>
#include <QPointingDevice>
#include <QRegularExpression>
#include <QWheelEvent>

namespace ui = gf::desktop::ui_utils;

TEST_CASE("UiUtils path helpers", "[ui][utils]")
{
    SECTION("urlToLocalPath keeps Windows drives and POSIX roots, and decodes")
    {
        CHECK(ui::urlToLocalPath(QStringLiteral("file:///D:/Projects/my%20repo")) == QStringLiteral("D:/Projects/my repo"));
        CHECK(ui::urlToLocalPath(QStringLiteral("file:///home/alex/x")) == QStringLiteral("/home/alex/x"));
        CHECK(ui::urlToLocalPath(QStringLiteral("file://server/share")) == QStringLiteral("//server/share"));
        CHECK(ui::urlToLocalPath(QStringLiteral("file:///D:/C%23%20%25/x")) == QStringLiteral("D:/C# %/x"));
        CHECK(ui::urlToLocalPath(QStringLiteral("file://D:/x y")) == QStringLiteral("D:/x y"));
        CHECK(ui::urlToLocalPath(QStringLiteral(R"(file://C:\Users\x)")) == QStringLiteral(R"(C:\Users\x)"));
        CHECK(ui::urlToLocalPath(QStringLiteral("D:/plain")) == QStringLiteral("D:/plain"));
    }

    SECTION("localPathToUrl")
    {
        CHECK(ui::localPathToUrl(QStringLiteral("D:\\Projects\\x")) == QStringLiteral("file:///D:/Projects/x"));
        CHECK(ui::localPathToUrl(QStringLiteral("/home/alex")) == QStringLiteral("file:///home/alex"));
        CHECK(ui::localPathToUrl(QString()).isEmpty());
        CHECK(ui::localPathToUrl(QStringLiteral("D:/My Projects/C#")) == QStringLiteral("file:///D:/My%20Projects/C%23"));
        CHECK(ui::localPathToUrl(QStringLiteral(R"(\\server\share)")) == QStringLiteral("file://server/share"));
        // Round trip, including characters that are special in URLs
        for (const auto& p : {QStringLiteral("D:/a b/c#d/e%f"), QStringLiteral("/home/x y"), QStringLiteral("D:/caff\u00e8")})
        {
            CHECK(ui::urlToLocalPath(ui::localPathToUrl(p)) == p);
        }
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

TEST_CASE("QML converts file URLs only through UiUtils", "[ui][utils][qml]")
{
    // Hand-made conversions ("file://" + path, url.substring(7)) broke Windows drives, UNC paths and
    // percent-encoded characters in the folder pickers; UiUtils.urlToLocalPath / localPathToUrl handle them.
    const auto qmlDir = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml";
    int scanned = 0;
    QDirIterator it(QString::fromStdString(qmlDir.string()), {QStringLiteral("*.qml"), QStringLiteral("*.js")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString text = QString::fromUtf8(file.readAll());
        ++scanned;
        INFO(path.toStdString());
        CHECK_FALSE(text.contains(QLatin1String("\"file://")));
    }
    CHECK(scanned > 50);
}

TEST_CASE("QML files using Overlay or SplitHandle import QtQuick.Controls for Qt 6.4 compatibility",
          "[ui][utils][qml]")
{
    // On Qt 6.4 (Ubuntu 24.04), `import QtQuick.Controls.Basic` alone does not expose the attached
    // `Overlay` or `SplitHandle` types; files referencing them must also `import QtQuick.Controls`.
    const auto qmlDir = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml";
    const QRegularExpression attachedRef(QStringLiteral(R"(\b(?:Overlay|SplitHandle)\.)"));
    const QRegularExpression controlsImport(QStringLiteral(R"(^\s*import\s+QtQuick\.Controls\s*$)"),
                                            QRegularExpression::MultilineOption);
    int checked = 0;
    QDirIterator it(QString::fromStdString(qmlDir.string()), {QStringLiteral("*.qml")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString text = QString::fromUtf8(file.readAll());
        QString stripped;
        for (const QString& line : text.split(QLatin1Char('\n')))
        {
            const qsizetype commentPos = line.indexOf(QLatin1String("//"));
            stripped += (commentPos >= 0 ? line.left(commentPos) : line);
            stripped += QLatin1Char('\n');
        }
        if (attachedRef.match(stripped).hasMatch())
        {
            ++checked;
            INFO(path.toStdString());
            CHECK(controlsImport.match(stripped).hasMatch());
        }
    }
    CHECK(checked >= 25);
}
