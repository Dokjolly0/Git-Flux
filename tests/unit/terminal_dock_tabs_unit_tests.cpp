#include "support/terminal_test_prelude.hpp"

TEST_CASE("TerminalDockPanel: Ctrl+Shift+T opens new terminal tabs and Ctrl+W closes idle tabs or confirms on running tabs", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto& panelObj = fx.panelObj;
    auto* cmdInput = fx.cmdInput;

    REQUIRE(vm.tabs().size() == 1);
    REQUIRE(vm.isVisible());
    cmdInput->forceActiveFocus();
    QCoreApplication::processEvents();

    // Ctrl+Shift+T opens tab 2
    QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QCoreApplication::processEvents();
    REQUIRE(vm.tabs().size() == 2);
    CHECK(vm.activeTabIndex() == 1);
    CHECK(cmdInput->hasActiveFocus());

    // Ctrl+Shift+N does NOT open a terminal tab anymore (stays at 2)
    QTest::keyClick(&window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
    QCoreApplication::processEvents();
    CHECK(vm.tabs().size() == 2);

    // Start a running command in tab 2
#ifdef _WIN32
    vm.executeCommand(QStringLiteral("set /p line="));
#else
    vm.executeCommand(QStringLiteral("read line"));
#endif
    REQUIRE(QTest::qWaitFor([&]() { return vm.isRunning(); }, 3000));
    QCoreApplication::processEvents();

    auto* closeDialog = panelObj->findChild<QObject*>(QStringLiteral("closeRunningTabDialog"));
    REQUIRE(closeDialog != nullptr);
    CHECK_FALSE(closeDialog->property("opened").toBool());

    // Ctrl+W on running tab opens confirmation dialog instead of closing immediately
    QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
    QCoreApplication::processEvents();
    REQUIRE(closeDialog->property("opened").toBool());
    CHECK(vm.tabs().size() == 2);
    CHECK(vm.isRunning());

    // Clicking Cancel keeps the running tab open and restores focus to prompt
    auto* cancelBtn = panelObj->findChild<QQuickItem*>(QStringLiteral("cancelCloseTabBtn"));
    REQUIRE(cancelBtn != nullptr);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(cancelBtn));
    QCoreApplication::processEvents();
    CHECK_FALSE(closeDialog->property("opened").toBool());
    CHECK(vm.tabs().size() == 2);
    CHECK(vm.isRunning());
    CHECK(cmdInput->hasActiveFocus());

    // Ctrl+W again -> Confirm terminates running command and closes tab 2
    QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
    QCoreApplication::processEvents();
    REQUIRE(closeDialog->property("opened").toBool());
    auto* confirmBtn = panelObj->findChild<QQuickItem*>(QStringLiteral("confirmCloseTabBtn"));
    REQUIRE(confirmBtn != nullptr);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(confirmBtn));
    QCoreApplication::processEvents();

    CHECK_FALSE(closeDialog->property("opened").toBool());
    REQUIRE(vm.tabs().size() == 1);
    CHECK(vm.isVisible());
    CHECK_FALSE(vm.isRunning());
    CHECK(cmdInput->hasActiveFocus());

    // Ctrl+W on the remaining idle tab closes immediately without dialog and hides the dock
    QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
    QCoreApplication::processEvents();
    CHECK_FALSE(closeDialog->property("opened").toBool());
    CHECK(vm.tabs().isEmpty());
    CHECK_FALSE(vm.isVisible());
}

TEST_CASE("TerminalDockPanel: Tab rename via double-click or context menu and active tab shell switch via badge or menu", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* panelItem = fx.panelItem;
    auto& panelObj = fx.panelObj;
    auto* cmdInput = fx.cmdInput;

    auto* tabMa0 = findQuickItemByName(panelItem, QStringLiteral("termTabMouseArea_0"));
    auto* renameDialog = panelObj->findChild<QObject*>(QStringLiteral("renameTabDialog"));
    auto* renameInput = findQuickItemByName(panelItem, QStringLiteral("renameTabInput"));
    if (!renameInput) renameInput = panelObj->findChild<QQuickItem*>(QStringLiteral("renameTabInput"));
    auto* tabMenu = panelObj->findChild<QObject*>(QStringLiteral("tabContextMenu"));
    auto* tabMenuRename = findQuickItemByName(panelItem, QStringLiteral("tabMenuRenameItem"));
    if (!tabMenuRename) tabMenuRename = panelObj->findChild<QQuickItem*>(QStringLiteral("tabMenuRenameItem"));
    REQUIRE(tabMa0 != nullptr);
    REQUIRE(renameDialog != nullptr);
    REQUIRE(renameInput != nullptr);
    REQUIRE(tabMenu != nullptr);
    REQUIRE(tabMenuRename != nullptr);

    // 1. Double-click on the title of tab 0 opens rename dialog and updates tab title on Enter. Not on the tab
    // center: the active tab's shell badge sits there and takes the clicks.
    auto* tabTitle0 = findQuickItemByName(panelItem, QStringLiteral("termTabTitle_0"));
    REQUIRE(tabTitle0 != nullptr);
    QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(tabTitle0));
    QCoreApplication::processEvents();
    REQUIRE(renameDialog->property("opened").toBool());
    CHECK(renameInput->hasActiveFocus());

    renameInput->setProperty("text", QStringLiteral("Build"));
    QTest::keyClick(&window, Qt::Key_Return);
    QCoreApplication::processEvents();
    CHECK_FALSE(renameDialog->property("opened").toBool());
    REQUIRE(vm.tabs().size() == 1);
    CHECK(vm.tabs().at(0).toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Build"));
    auto* title0 = findQuickItemByName(panelItem, QStringLiteral("termTabTitle_0"));
    REQUIRE(title0 != nullptr);
    CHECK(title0->property("text").toString() == QStringLiteral("Build"));
    CHECK(cmdInput->hasActiveFocus());

    // 2. Right-click on tab 0 opens context menu -> Rename updates title to "Server"
    tabMa0 = findQuickItemByName(panelItem, QStringLiteral("termTabMouseArea_0"));
    REQUIRE(tabMa0 != nullptr);
    REQUIRE(QTest::qWaitFor([&]() { return tabMa0->height() > 10.0; }, 1000));
    QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, centerInWindow(tabMa0));
    REQUIRE(QTest::qWaitFor([&]() { return tabMenu->property("opened").toBool(); }, 1000));

    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(tabMenuRename));
    QCoreApplication::processEvents();
    REQUIRE(renameDialog->property("opened").toBool());
    renameInput->setProperty("text", QStringLiteral("Server"));
    auto* confirmRenameBtn = panelObj->findChild<QQuickItem*>(QStringLiteral("confirmRenameTabBtn"));
    REQUIRE(confirmRenameBtn != nullptr);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(confirmRenameBtn));
    QCoreApplication::processEvents();
    CHECK(vm.tabs().at(0).toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Server"));

    // 3. Switch active tab shell via shell badge and via tab context menu (when >= 2 shells available)
    const QVariantList shells = vm.availableShells();
    if (shells.size() > 1)
    {
        const QString firstShell = vm.activeShellId();
        QString otherShell;
        for (const QVariant& sv : shells)
        {
            const QString sid = sv.toMap().value(QStringLiteral("id")).toString();
            if (!sid.isEmpty() && sid != firstShell)
            {
                otherShell = sid;
                break;
            }
        }
        REQUIRE_FALSE(otherShell.isEmpty());

        auto* shellBadge = findQuickItemByName(panelItem, QStringLiteral("activeTabShellBadge"));
        auto* shellMenu = panelObj->findChild<QObject*>(QStringLiteral("activeTabShellMenu"));
        REQUIRE(shellBadge != nullptr);
        REQUIRE(shellMenu != nullptr);
        CHECK(shellBadge->isVisible());
        REQUIRE(QTest::qWaitFor([&]() { return shellBadge->height() > 10.0 && shellBadge->width() > 10.0; }, 1000));

        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(shellBadge));
        REQUIRE(QTest::qWaitFor([&]() { return shellMenu->property("opened").toBool(); }, 1000));

        auto* shellMenuContent = shellMenu->property("contentItem").value<QQuickItem*>();
        auto* otherShellItem = findQuickItemByName(shellMenuContent, QStringLiteral("shellBadgeMenuItem_") + otherShell);
        REQUIRE(otherShellItem != nullptr);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(otherShellItem));
        QCoreApplication::processEvents();
        CHECK(vm.activeShellId() == otherShell);
        CHECK(cmdInput->hasActiveFocus());

        // Switch back via tab right-click context menu
        tabMa0 = findQuickItemByName(panelItem, QStringLiteral("termTabMouseArea_0"));
        REQUIRE(tabMa0 != nullptr);
        REQUIRE(QTest::qWaitFor([&]() { return tabMa0->height() > 10.0; }, 1000));
        QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, centerInWindow(tabMa0));
        REQUIRE(QTest::qWaitFor([&]() { return tabMenu->property("opened").toBool(); }, 1000));

        auto* tabMenuContent = tabMenu->property("contentItem").value<QQuickItem*>();
        auto* backShellItem = findQuickItemByName(tabMenuContent, QStringLiteral("tabMenuShell_") + firstShell);
        REQUIRE(backShellItem != nullptr);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(backShellItem));
        QCoreApplication::processEvents();
        CHECK(vm.activeShellId() == firstShell);
        CHECK(cmdInput->hasActiveFocus());
    }
}

TEST_CASE("TerminalDockPanel: Per-tab color customization via rename dialog, quick color dialog and ViewModel API", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& window = fx.window;
    auto* panelItem = fx.panelItem;
    auto& panelObj = fx.panelObj;
    auto* cmdInput = fx.cmdInput;

    REQUIRE(vm.tabColorPalette().size() >= 6);
    CHECK(vm.activeTabColor().isEmpty());

    auto* promptRepoText = findQuickItemByName(panelItem, QStringLiteral("promptRepoText"));
    auto* promptBranchChipText = findQuickItemByName(panelItem, QStringLiteral("promptBranchChipText"));
    REQUIRE(promptRepoText != nullptr);
    REQUIRE(promptBranchChipText != nullptr);
    // On first open (default color), repo name and branch chip share the same default accent (#38BDF8)
    CHECK(promptRepoText->property("color").toString().compare(QStringLiteral("#38bdf8"), Qt::CaseInsensitive) == 0);
    CHECK(promptBranchChipText->property("color").toString().compare(QStringLiteral("#38bdf8"), Qt::CaseInsensitive) == 0);

    // Invalid color strings are ignored, valid hex colors are accepted and isolated per tab
    vm.setTabColor(0, QStringLiteral("not-a-color"));
    CHECK(vm.activeTabColor().isEmpty());

    // Open rename dialog on tab 0, pick emerald color + save
    auto* tabMa0 = findQuickItemByName(panelItem, QStringLiteral("termTabMouseArea_0"));
    auto* renameDialog = panelObj->findChild<QObject*>(QStringLiteral("renameTabDialog"));
    auto* renameInput = panelObj->findChild<QQuickItem*>(QStringLiteral("renameTabInput"));
    REQUIRE(tabMa0 != nullptr);
    REQUIRE(renameDialog != nullptr);
    REQUIRE(renameInput != nullptr);

    // Double-click on the title: the tab center holds the active tab's shell badge
    auto* tabTitle0 = findQuickItemByName(panelItem, QStringLiteral("termTabTitle_0"));
    REQUIRE(tabTitle0 != nullptr);
    QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(tabTitle0));
    QCoreApplication::processEvents();
    REQUIRE(renameDialog->property("opened").toBool());

    auto* renameContent = renameDialog->property("contentItem").value<QQuickItem*>();
    auto* emeraldSwatch = findQuickItemByName(renameContent, QStringLiteral("renameTabSwatch_#34D399"));
    REQUIRE(emeraldSwatch != nullptr);
    REQUIRE(QTest::qWaitFor([&]() { return emeraldSwatch->x() > 10.0 && emeraldSwatch->width() > 10.0; }, 1000));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(emeraldSwatch));
    QCoreApplication::processEvents();

    renameInput->setProperty("text", QStringLiteral("Server"));
    QTest::keyClick(&window, Qt::Key_Return);
    QCoreApplication::processEvents();
    INFO("after renameDialog activeTabColor=" << vm.activeTabColor().toStdString());
    CHECK(vm.activeTabColor() == QStringLiteral("#34D399"));
    CHECK(vm.tabs().at(0).toMap().value(QStringLiteral("accentColor")).toString() == QStringLiteral("#34D399"));

    auto* dot0 = findQuickItemByName(panelItem, QStringLiteral("termTabDot_0"));
    REQUIRE(dot0 != nullptr);
    CHECK(dot0->property("color").toString().compare(QStringLiteral("#34d399"), Qt::CaseInsensitive) == 0);

    // Create tab 2 -> starts with default empty color, while tab 0 retains #34D399
    vm.createTab();
    QCoreApplication::processEvents();
    REQUIRE(vm.tabs().size() == 2);
    CHECK(vm.activeTabIndex() == 1);
    CHECK(vm.activeTabColor().isEmpty());
    CHECK(vm.tabs().at(0).toMap().value(QStringLiteral("accentColor")).toString() == QStringLiteral("#34D399"));

    // Right-click tab 1 -> "Colore scheda..." opens quick color dialog -> 1-click applies #FBBF24
    auto* tabMa1 = findQuickItemByName(panelItem, QStringLiteral("termTabMouseArea_1"));
    auto* tabMenu = panelObj->findChild<QObject*>(QStringLiteral("tabContextMenu"));
    auto* colorDialog = panelObj->findChild<QObject*>(QStringLiteral("tabColorDialog"));
    REQUIRE(tabMa1 != nullptr);
    REQUIRE(tabMenu != nullptr);
    REQUIRE(colorDialog != nullptr);
    REQUIRE(QTest::qWaitFor([&]() { return tabMa1->height() > 10.0; }, 1000));

    QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, centerInWindow(tabMa1));
    REQUIRE(QTest::qWaitFor([&]() { return tabMenu->property("opened").toBool(); }, 1000));
    auto* tabMenuContent = tabMenu->property("contentItem").value<QQuickItem*>();
    auto* tabMenuColor = findQuickItemByName(tabMenuContent, QStringLiteral("tabMenuColorItem"));
    REQUIRE(tabMenuColor != nullptr);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(tabMenuColor));
    QCoreApplication::processEvents();
    REQUIRE(colorDialog->property("opened").toBool());
    // Let the menu finish its exit transition, as a user would: while it is still closing it is in the popup
    // stack, and closing the color dialog would give it the focus back instead of the prompt
    REQUIRE(QTest::qWaitFor([&]() { return !tabMenu->property("visible").toBool(); }, 1000));

    auto* colorContent = colorDialog->property("contentItem").value<QQuickItem*>();
    auto* amberSwatch = findQuickItemByName(colorContent, QStringLiteral("quickTabSwatch_#FBBF24"));
    REQUIRE(amberSwatch != nullptr);
    REQUIRE(QTest::qWaitFor([&]() { return amberSwatch->x() > 10.0 && amberSwatch->width() > 10.0; }, 1000));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centerInWindow(amberSwatch));
    QCoreApplication::processEvents();

    INFO("after colorDialog activeTabColor=" << vm.activeTabColor().toStdString());
    CHECK_FALSE(colorDialog->property("opened").toBool());
    CHECK(vm.activeTabColor() == QStringLiteral("#FBBF24"));
    CHECK(cmdInput->hasActiveFocus());
    CHECK(promptRepoText->property("color").toString().compare(QStringLiteral("#fbbf24"), Qt::CaseInsensitive) == 0);
    CHECK(promptBranchChipText->property("color").toString().compare(QStringLiteral("#fbbf24"), Qt::CaseInsensitive) == 0);

    // Switching back to tab 0 restores its emerald color; resetting to default restores #38BDF8
    vm.setActiveTabIndex(0);
    QCoreApplication::processEvents();
    CHECK(vm.activeTabColor() == QStringLiteral("#34D399"));
    CHECK(promptRepoText->property("color").toString().compare(QStringLiteral("#34d399"), Qt::CaseInsensitive) == 0);
    CHECK(promptBranchChipText->property("color").toString().compare(QStringLiteral("#34d399"), Qt::CaseInsensitive) == 0);

    vm.setTabColor(0, QString());
    QCoreApplication::processEvents();
    CHECK(vm.activeTabColor().isEmpty());
    CHECK(promptRepoText->property("color").toString().compare(QStringLiteral("#38bdf8"), Qt::CaseInsensitive) == 0);
    CHECK(promptBranchChipText->property("color").toString().compare(QStringLiteral("#38bdf8"), Qt::CaseInsensitive) == 0);
}


TEST_CASE("TerminalDockPanel: a tab dialog keeps its tab when other tabs close", "[qml][ui][terminal]")
{
    TerminalDockPanelFixture fx;
    auto& vm = fx.vm;
    auto& panelObj = fx.panelObj;

    vm.createTab();
    vm.createTab();
    REQUIRE(vm.tabs().size() == 3);
    vm.renameTab(2, QStringLiteral("target"));
    const int targetId = vm.tabs().at(2).toMap().value(QStringLiteral("id")).toInt();

    QObject* dialogs = nullptr;
    for (auto* obj : panelObj->findChildren<QObject*>())
    {
        if (QString::fromLatin1(obj->metaObject()->className()).startsWith(QLatin1String("TerminalTabDialogs")))
        {
            dialogs = obj;
            break;
        }
    }
    REQUIRE(dialogs != nullptr);
    auto* renameDialog = panelObj->findChild<QObject*>(QStringLiteral("renameTabDialog"));
    REQUIRE(renameDialog != nullptr);

    QMetaObject::invokeMethod(dialogs, "openRename", Q_ARG(QVariant, 2), Q_ARG(QVariant, QStringLiteral("target")),
                              Q_ARG(QVariant, QString()));
    QCoreApplication::processEvents();
    vm.closeTab(0); // the dialog's tab is now at index 1, and index 2 no longer exists
    QCoreApplication::processEvents();

    auto* renameInput = panelObj->findChild<QQuickItem*>(QStringLiteral("renameTabInput"));
    REQUIRE(renameInput != nullptr);
    renameInput->setProperty("text", QStringLiteral("renamed"));
    QMetaObject::invokeMethod(renameDialog, "submitRename");
    QCoreApplication::processEvents();

    REQUIRE(vm.tabs().size() == 2);
    for (const auto& t : vm.tabs())
    {
        const auto tab = t.toMap();
        if (tab.value(QStringLiteral("id")).toInt() == targetId)
            CHECK(tab.value(QStringLiteral("title")).toString() == QStringLiteral("renamed"));
        else
            CHECK(tab.value(QStringLiteral("title")).toString() != QStringLiteral("renamed"));
    }
}
