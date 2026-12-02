#include "support/viewmodel_test_prelude.hpp"

#include "desktop/theme/flux_icon_provider.hpp"

#include <QFile>
#include <QQmlContext>

using gf::desktop::FluxIconProvider;

namespace
{
    std::filesystem::path qmlRootDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml";
    }

    QString iconUrl(const char* file)
    {
        return QUrl::fromLocalFile(QString::fromStdString((qmlRootDir() / "icons" / file).string())).toString();
    }

    QByteArray readIcon(const char* file)
    {
        QFile f(QString::fromStdString((qmlRootDir() / "icons" / file).string()));
        REQUIRE(f.open(QIODevice::ReadOnly));
        return f.readAll();
    }

    /// True when the pixel is opaque enough and close to `expected` (antialiasing tolerance).
    bool pixelIs(const QImage& image, int x, int y, const QColor& expected)
    {
        const QColor c = image.pixelColor(x, y);
        INFO("pixel (" << x << "," << y << ") = " << c.name(QColor::HexArgb).toStdString()
             << ", expected " << expected.name().toStdString());
        return c.alpha() > 200
            && std::abs(c.red() - expected.red()) < 40
            && std::abs(c.green() - expected.green()) < 40
            && std::abs(c.blue() - expected.blue()) < 40;
    }

    bool waitReady(QObject* icon)
    {
        QElapsedTimer timer;
        timer.start();
        while (icon->property("status").toInt() == 2 /* Loading */ && timer.elapsed() < 2000)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return icon->property("status").toInt() == 1 /* Ready */;
    }
} // namespace

TEST_CASE("FluxIconProvider paints the accent layer with its own color", "[icons][provider]")
{
    ensureQtApp();
    const QColor primary(QStringLiteral("#2563EB")); // blue
    const QColor accent(QStringLiteral("#16A34A"));  // green

    // circle-check: the ring is the primary layer, the check mark the accent layer
    const QByteArray recolored = FluxIconProvider::recolor(readIcon("circle-check.svg"), primary, accent);
    CHECK_FALSE(recolored.contains("currentColor"));
    CHECK(recolored.contains("data-layer=\"accent\" stroke=\"#16a34a\""));

    // 48 px = 2x the 24 px viewBox: the ring (r=10, stroke 2) passes through (24, 4), the check through (22, 28)
    const QImage image = FluxIconProvider::render(recolored, QSize(48, 48));
    REQUIRE_FALSE(image.isNull());
    CHECK(pixelIs(image, 24, 4, primary));
    CHECK(pixelIs(image, 22, 28, accent));
    CHECK(image.pixelColor(0, 0).alpha() == 0); // transparent background

    // An icon without accent layer stays fully primary
    const QImage mono = FluxIconProvider::render(FluxIconProvider::recolor(readIcon("circle.svg"), primary, accent),
                                                 QSize(48, 48));
    CHECK(pixelIs(mono, 24, 4, primary));
}

TEST_CASE("FluxIconProvider resolves image ids and honours the requested size", "[icons][provider]")
{
    ensureQtApp();
    FluxIconProvider provider;
    const QString id = QString::fromLatin1(QUrl::toPercentEncoding(iconUrl("file-plus.svg")))
        + QStringLiteral("?p=%23dc2626&a=%23facc15");

    QSize size;
    const QImage image = provider.requestImage(id, &size, QSize(32, 32));
    REQUIRE_FALSE(image.isNull());
    CHECK(size == QSize(32, 32));
    CHECK(image.size() == QSize(32, 32));

    // Missing accent: everything uses the primary color; unknown file: empty image, no crash
    CHECK_FALSE(provider.requestImage(id.left(id.indexOf(QLatin1Char('?'))) + QStringLiteral("?p=%23dc2626"),
                                      &size, QSize(16, 16)).isNull());
    CHECK(provider.requestImage(QStringLiteral("file%3A%2F%2F%2Fmissing.svg?p=%23ffffff"), &size, QSize(16, 16)).isNull());
}

TEST_CASE("FluxIcon switches to the provider only for real two-color icons", "[qml][ui][icons][provider]")
{
    ensureQtApp();
    QQmlEngine engine;
    FluxIconProvider::install(engine);
    FluxIconProvider::install(engine); // idempotent

    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            property alias single: single
            property alias sameAccent: sameAccent
            property alias twoColors: twoColors
            property alias disabledTwo: disabledTwo
            FluxIcon { id: single; name: "success"; color: "#2563eb" }
            FluxIcon { id: sameAccent; name: "success"; color: "#2563eb"; accentColor: "#2563eb" }
            FluxIcon { id: twoColors; name: "success"; color: "#2563eb"; accentColor: "#16a34a" }
            FluxIcon { id: disabledTwo; name: "success"; enabled: false; color: "#2563eb"; accentColor: "#16a34a" }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlRootDir() / "views" / "ProviderProbe.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> root(component.create());
    REQUIRE(root != nullptr);

    auto* single = root->property("single").value<QObject*>();
    auto* sameAccent = root->property("sameAccent").value<QObject*>();
    auto* twoColors = root->property("twoColors").value<QObject*>();
    auto* disabledTwo = root->property("disabledTwo").value<QObject*>();

    CHECK_FALSE(single->property("multiColor").toBool());
    CHECK_FALSE(sameAccent->property("multiColor").toBool());
    CHECK_FALSE(disabledTwo->property("multiColor").toBool());
    REQUIRE(twoColors->property("multiColor").toBool());

    // Single color: a glyph of the icon font, no image; two colors: the glyph is replaced by the provider image
    CHECK_FALSE(single->property("text").toString().isEmpty());
    CHECK(twoColors->property("text").toString().isEmpty());
    REQUIRE(waitReady(twoColors));
    CHECK(waitReady(single));
}
