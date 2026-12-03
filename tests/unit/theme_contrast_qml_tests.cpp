// Readability of every FluxActionButton of the views in both built-in themes (WCAG contrast ratio).

#include "support/viewmodel_test_prelude.hpp"

#include "desktop/theme/theme_palette.hpp"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <cmath>
#include <map>

namespace
{
    double channel(const double c)
    {
        return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    }

    double luminance(const QColor& c)
    {
        return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
    }

    /// WCAG 2 contrast ratio; a translucent background is composed over `backdrop`.
    double contrast(const QColor& fg, QColor bg, const QColor& backdrop)
    {
        if (bg.alphaF() < 1.0)
        {
            const double a = bg.alphaF();
            bg = QColor::fromRgbF(static_cast<float>(bg.redF() * a + backdrop.redF() * (1 - a)),
                                  static_cast<float>(bg.greenF() * a + backdrop.greenF() * (1 - a)),
                                  static_cast<float>(bg.blueF() * a + backdrop.blueF() * (1 - a)));
        }
        const double l1 = luminance(fg);
        const double l2 = luminance(bg);
        return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
    }

    std::filesystem::path viewsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "views";
    }

    struct Offender
    {
        QString where;
        double ratio;
    };

    /// Contrast problems of the buttons created by every view, with the active theme.
    std::vector<Offender> collectOffenders(QQmlEngine& engine, const QColor& backdrop)
    {
        // Bold 11-12 px labels: 3:1 is the floor (WCAG large/bold text and UI components)
        constexpr double minimumRatio = 3.0;
        std::vector<Offender> offenders;

        QDirIterator it(QString::fromStdString(viewsDir().string()), {QStringLiteral("*.qml")}, QDir::Files);
        while (it.hasNext())
        {
            const QString path = it.next();
            QQmlComponent component(&engine, QUrl::fromLocalFile(path));
            if (!component.isReady()) continue; // views needing a parent context are covered elsewhere
            std::unique_ptr<QObject> root(component.create());
            if (!root) continue;

            for (QObject* obj : root->findChildren<QObject*>())
            {
                if (!QString::fromLatin1(obj->metaObject()->className()).startsWith(QLatin1String("FluxActionButton")))
                {
                    continue;
                }
                const QString label = obj->property("text").toString().isEmpty()
                    ? obj->property("iconName").toString()
                    : obj->property("text").toString();
                const QString where = QFileInfo(path).fileName() + QStringLiteral(" [") + label + QStringLiteral("]");

                const auto check = [&](const char* fgName, const char* bgName, const QString& state)
                {
                    const double ratio = contrast(obj->property(fgName).value<QColor>(),
                                                  obj->property(bgName).value<QColor>(), backdrop);
                    if (ratio < minimumRatio) offenders.push_back({where + QLatin1Char(' ') + state, ratio});
                };
                // The colors the button draws (FluxActionButton swaps unreadable requests)
                check("shownTextColor", "baseColor", QStringLiteral("normal"));
                check("shownHoverTextColor", "hoverColor", QStringLiteral("hover"));
                check("shownIconColor", "baseColor", QStringLiteral("icon"));
                check("shownHoverIconColor", "hoverColor", QStringLiteral("hover icon"));
            }
        }
        return offenders;
    }
} // namespace

TEST_CASE("Action buttons stay readable in the dark and light themes", "[qml][ui][theme][contrast]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    for (const auto* themeId : {"dark", "light"})
    {
        bootstrap.themeManager().setActiveThemeId(QString::fromLatin1(themeId));
        const auto offenders = collectOffenders(engine, bootstrap.themeManager().surfaceElevated());
        for (const auto& o : offenders)
        {
            UNSCOPED_INFO(themeId << ": " << o.where.toStdString() << " contrast " << o.ratio);
        }
        CHECK(offenders.empty());
    }
}

TEST_CASE("Views share the Theme singleton instead of creating FluxTheme objects", "[qml][ui][theme]")
{
    // Every `FluxTheme {}` carried ~50 bindings to gfTheme; buttons, cards and delegates each made one
    const auto qmlDir = viewsDir().parent_path();
    int scanned = 0;
    QDirIterator it(QString::fromStdString(qmlDir.string()), {QStringLiteral("*.qml")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString path = it.next();
        if (path.contains(QLatin1String("/themes/"))) continue;
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
        ++scanned;
        INFO(path.toStdString());
        CHECK_FALSE(QString::fromUtf8(file.readAll()).contains(QLatin1String("FluxTheme {")));
    }
    CHECK(scanned > 50);
}
