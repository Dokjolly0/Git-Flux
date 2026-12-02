#include "support/terminal_test_prelude.hpp"

TEST_CASE("ThemeManager provides dark and light palettes with live QML updates", "[qml][ui][theme][terminal]")
{
    ensureTerminalTestQtApp();

    ThemeManager themeMgr;
    REQUIRE(themeMgr.activeThemeId() == QStringLiteral("dark"));
    REQUIRE(themeMgr.isDark());
    REQUIRE(themeMgr.accentPalette().size() == 8);
    CHECK(themeMgr.defaultTabAccent() == QColor(QStringLiteral("#38BDF8")));
    CHECK(themeMgr.currentQPalette().color(QPalette::Window) == themeMgr.surface());

    QSignalSpy themeSpy(&themeMgr, &ThemeManager::themeChanged);
    themeMgr.setActiveThemeId(QStringLiteral("light"));
    CHECK(themeSpy.count() == 1);
    CHECK(themeMgr.activeThemeId() == QStringLiteral("light"));
    CHECK_FALSE(themeMgr.isDark());
    CHECK(themeMgr.canvas() == QColor(QStringLiteral("#F8FAFC")));
    CHECK(themeMgr.textPrimary() == QColor(QStringLiteral("#0F172A")));
    CHECK(themeMgr.currentQPalette().color(QPalette::Window) == QColor(QStringLiteral("#FFFFFF")));

    // Unknown theme id is ignored safely without altering active theme
    themeMgr.setActiveThemeId(QStringLiteral("nonexistent"));
    CHECK(themeMgr.activeThemeId() == QStringLiteral("light"));
    CHECK(themeSpy.count() == 1);

    // Live QML bindings in TerminalDockPanel react to gfTheme switches (dark -> light -> dark)
    themeMgr.setActiveThemeId(QStringLiteral("dark"));
    const auto qmlPath = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views" / "TerminalDockPanel.qml";
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("gfTheme"), &themeMgr);

    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromStdString(qmlPath.string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    std::unique_ptr<QObject> panelObj(component.create());
    REQUIRE(panelObj != nullptr);
    auto* panelItem = qobject_cast<QQuickItem*>(panelObj.get());
    REQUIRE(panelItem != nullptr);

    auto findByName = [](QQuickItem* root, const QString& name) -> QQuickItem*
    {
        std::vector<QQuickItem*> stack{root};
        while (!stack.empty())
        {
            QQuickItem* cur = stack.back();
            stack.pop_back();
            if (cur->objectName() == name) return cur;
            for (QQuickItem* child : cur->childItems()) stack.push_back(child);
        }
        return nullptr;
    };

    auto* islandBody = findByName(panelItem, QStringLiteral("terminalIslandBody"));
    auto* headerBar = findByName(panelItem, QStringLiteral("terminalHeaderBar"));
    auto* promptRepoText = findByName(panelItem, QStringLiteral("promptRepoText"));
    REQUIRE(islandBody != nullptr);
    REQUIRE(headerBar != nullptr);
    REQUIRE(promptRepoText != nullptr);

    CHECK(islandBody->property("color").value<QColor>() == QColor(QStringLiteral("#080B10")));
    CHECK(headerBar->property("color").value<QColor>() == QColor(QStringLiteral("#0A0E15")));
    CHECK(promptRepoText->property("color").value<QColor>() == QColor(QStringLiteral("#38BDF8")));

    themeMgr.setActiveThemeId(QStringLiteral("light"));
    QCoreApplication::processEvents();
    CHECK(islandBody->property("color").value<QColor>() == QColor(QStringLiteral("#F8FAFC")));
    CHECK(headerBar->property("color").value<QColor>() == QColor(QStringLiteral("#F1F5F9")));
    CHECK(promptRepoText->property("color").value<QColor>() == QColor(QStringLiteral("#0284C7")));

    themeMgr.setActiveThemeId(QStringLiteral("dark"));
    QCoreApplication::processEvents();
    CHECK(themeMgr.activeThemeId() == QStringLiteral("dark"));
    CHECK(islandBody->property("color").value<QColor>() == QColor(QStringLiteral("#080B10")));
}
