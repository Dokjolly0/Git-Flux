#pragma once

// Common includes and fixtures shared by the terminal ViewModel / QML unit tests.

#include <catch2/catch_test_macros.hpp>

#include "core/modules/terminal/bl/git_catalog_service.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/theme/theme_palette.hpp"
#include "desktop/viewmodels/terminal_session_viewmodel.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/terminal/native_terminal_process_runner.hpp"
#include "support/qt_test_app.hpp"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <filesystem>
#include <memory>
#include <vector>

using namespace gf::desktop;
using namespace gf::terminal::bl;
using namespace gf::terminal::bo;

/// Creates the offscreen application (with the Basic Quick Controls style) used by the terminal tests.
inline void ensureTerminalTestQtApp()
{
    if (!QCoreApplication::instance())
    {
        // The style must be chosen before the application object exists.
        QQuickStyle::setStyle(QStringLiteral("Basic"));
    }
    gf::tests::ensureQtApp();
}

[[nodiscard]] inline std::filesystem::path terminalGitExecutable()
{
    const auto discovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(discovery.has_value());
    return discovery->directBinaryPath.empty() ? discovery->discoveredInPath : discovery->directBinaryPath;
}

/// A TerminalSessionViewModel with two executed commands, shown through TerminalDockPanel.qml
/// inside an active offscreen window.
struct TerminalDockPanelFixture
{
    // Must be the first member: the Qt application has to exist before the engine and window below.
    struct AppInit
    {
        AppInit() { ensureTerminalTestQtApp(); }
    } appInit;

    std::filesystem::path gitExe;
    gf::infra::git::NativeGitCommandExecutor gitExec;
    gf::infra::terminal::NativeTerminalProcessRunner runner;
    GitCatalogService catalog;
    QTemporaryDir tempRoot;
    TerminalSessionViewModel vm;
    QQmlEngine engine;
    ClipboardBridge clipboardBridge;
    std::unique_ptr<QObject> panelObj;
    QQuickItem* panelItem = nullptr;
    QQuickWindow window;
    QQuickItem* outputEdit = nullptr;
    QQuickItem* cmdInput = nullptr;

    TerminalDockPanelFixture()
        : gitExe(terminalGitExecutable()),
          gitExec(gitExe),
          runner(gitExe),
          catalog(&gitExec),
          vm(&runner, &catalog, &gitExec)
    {
        REQUIRE(tempRoot.isValid());

        vm.setActiveRepository(QStringLiteral("id-qml"), QStringLiteral("QmlRepo"), tempRoot.path(),
                               QStringLiteral("main"));
        vm.setIsVisible(true);
        vm.executeCommand(QStringLiteral("echo alpha_line beta_line gamma_line"));
        REQUIRE(vm.waitForIdle(5000));
        vm.executeCommand(QStringLiteral("echo second_cmd"));
        REQUIRE(vm.waitForIdle(5000));

        const auto qmlPath = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "views" / "TerminalDockPanel.qml";
        engine.rootContext()->setContextProperty(QStringLiteral("gfClipboard"), &clipboardBridge);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromStdString(qmlPath.string())));
        INFO("QML errors: " << component.errorString().toStdString());
        REQUIRE(component.isReady());

        panelObj.reset(component.create());
        REQUIRE(panelObj != nullptr);
        panelItem = qobject_cast<QQuickItem*>(panelObj.get());
        REQUIRE(panelItem != nullptr);

        window.resize(900, 420);
        panelItem->setParentItem(window.contentItem());
        panelItem->setSize(QSizeF(900, 420));
        panelObj->setProperty("terminalVm", QVariant::fromValue(static_cast<QObject*>(&vm)));
        window.show();
        window.requestActivate();
        QCoreApplication::processEvents();
        REQUIRE(QTest::qWaitForWindowActive(&window));

        outputEdit = panelItem->findChild<QQuickItem*>(QStringLiteral("outputTextEdit"));
        cmdInput = panelItem->findChild<QQuickItem*>(QStringLiteral("cmdInput"));
        REQUIRE(outputEdit != nullptr);
        REQUIRE(cmdInput != nullptr);
        REQUIRE(outputEdit->property("text").toString().contains(QStringLiteral("alpha_line")));
    }
};

// Helpers for the dock panel tests.
[[nodiscard]] inline QPoint centerInWindow(QQuickItem* item, qreal rx = 0.5, qreal ry = 0.5)
{
    const QPointF p = item->mapToScene(QPointF(item->width() * rx, item->height() * ry));
    return QPoint(static_cast<int>(p.x()), static_cast<int>(p.y()));
}

[[nodiscard]] inline QQuickItem* findQuickItemByName(QQuickItem* root, const QString& name)
{
    if (!root) return nullptr;
    std::vector<QQuickItem*> stack{root};
    while (!stack.empty())
    {
        QQuickItem* cur = stack.back();
        stack.pop_back();
        if (cur->objectName() == name) return cur;
        for (QQuickItem* child : cur->childItems())
        {
            stack.push_back(child);
        }
    }
    return nullptr;
}
