// Readability of every FluxActionButton of the views in both built-in themes (WCAG contrast ratio).

#include "support/viewmodel_test_prelude.hpp"
#include "support/qml_window_test_support.hpp"

#include "desktop/theme/theme_palette.hpp"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QQuickWindow>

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

TEST_CASE("OperationToast, RemoteRepoPicker and CloneProviderHeaderCard keep readable contrast in dark and light themes",
          "[qml][ui][theme][contrast]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    const auto viewsPath = viewsDir();

    for (const auto* themeId : {"dark", "light"})
    {
        bootstrap.themeManager().setActiveThemeId(QString::fromLatin1(themeId));
        const QColor backdrop = bootstrap.themeManager().surfaceElevated();
        INFO("theme=" << themeId);

        // 1. OperationToast: error, success and info must all have >= 3:1 contrast
        {
            QQmlComponent comp(&engine, QUrl::fromLocalFile(QString::fromStdString((viewsPath / "OperationToast.qml").string())));
            REQUIRE(comp.isReady());
            std::unique_ptr<QObject> toast(comp.create());
            REQUIRE(toast != nullptr);

            for (const char* kind : {"error", "success", "info"})
            {
                QMetaObject::invokeMethod(toast.get(), "show",
                                          Q_ARG(QVariant, QString::fromLatin1(kind)),
                                          Q_ARG(QVariant, QStringLiteral("Message")));
                const QColor bg = toast->property("color").value<QColor>();
                const QColor fg = toast->property("foreground").value<QColor>();
                INFO("OperationToast kind=" << kind << " fg=" << fg.name().toStdString()
                     << " bg=" << bg.name().toStdString());
                CHECK(contrast(fg, bg, backdrop) >= 3.0);
            }
        }

        // 2. RemoteRepoPicker: Choose/Change/Close pill in idle, hover, and open states
        {
            QQmlComponent comp(&engine, QUrl::fromLocalFile(QString::fromStdString((viewsPath / "RemoteRepoPicker.qml").string())));
            REQUIRE(comp.isReady());
            QQuickWindow window;
            window.resize(460, 120);
            std::unique_ptr<QQuickItem> picker(qobject_cast<QQuickItem*>(comp.create()));
            REQUIRE(picker != nullptr);
            picker->setWidth(420);
            picker->setParentItem(window.contentItem());
            window.show();
            QCoreApplication::processEvents();

            auto* pill = picker->findChild<QQuickItem*>(QStringLiteral("repoPickerActionPill"));
            auto* pillText = picker->findChild<QObject*>(QStringLiteral("repoPickerActionPillText"));
            auto* selectorMouse = picker->findChild<QQuickItem*>(QStringLiteral("repoSelectorMouse"));
            REQUIRE(pill != nullptr);
            REQUIRE(pillText != nullptr);
            REQUIRE(selectorMouse != nullptr);

            // Idle
            picker->setProperty("showRepoPicker", false);
            QCoreApplication::processEvents();
            CHECK(contrast(pillText->property("color").value<QColor>(),
                           pill->property("color").value<QColor>(), backdrop) >= 3.0);

            // Hover over selector box (verifies containsMouse hover color contrast)
            const QPointF hoverCenter = selectorMouse->mapToScene(
                QPointF(selectorMouse->width() / 2.0, selectorMouse->height() / 2.0));
            QTest::mouseMove(&window, hoverCenter.toPoint());
            QCoreApplication::processEvents();
            REQUIRE(selectorMouse->property("containsMouse").toBool());
            CHECK(contrast(pillText->property("color").value<QColor>(),
                           pill->property("color").value<QColor>(), backdrop) >= 3.0);

            // Open
            picker->setProperty("showRepoPicker", true);
            QCoreApplication::processEvents();
            CHECK(contrast(pillText->property("color").value<QColor>(),
                           pill->property("color").value<QColor>(), backdrop) >= 3.0);
        }

        // 3. CloneProviderHeaderCard: selected & unselected SSH / HTTPS pills in BOTH protocols
        {
            QQmlComponent hostComp(&engine);
            const QString qml = QStringLiteral(
                "import QtQuick\nimport \"%1\"\nimport \"%2\"\n"
                "CloneProviderHeaderCard {\n"
                "    theme: Theme\n"
                "    profilesVm: QtObject { property string activeProfileId: 'github'; property string activeProfileDisplayName: 'GitHub';"
                "        property string activeProfileUsername: 'octocat'; property string activeProfileIconSource: '';"
                "        property bool activeProfileHasSsh: true; property bool activeProfileHasToken: true;"
                "        property string selectedProtocol: 'ssh'; property string sshCheckState: ''; property bool sshCheckRelevant: false;"
                "        property string activeProfileHost: 'github.com'; property string sshCheckAccount: ''; property string sshCheckOutput: '';"
                "        property bool sshAutoSwitchedToHttps: false; function chooseProtocol(p) { selectedProtocol = p; } }\n"
                "}\n")
                .arg(QUrl::fromLocalFile(QString::fromStdString(viewsPath.string())).toString(),
                     QUrl::fromLocalFile(QString::fromStdString((viewsPath.parent_path() / "themes").string())).toString());
            hostComp.setData(qml.toUtf8(), QUrl::fromLocalFile(QString::fromStdString((viewsPath / "Host.qml").string())));
            INFO(hostComp.errorString().toStdString());
            REQUIRE(hostComp.isReady());
            std::unique_ptr<QObject> card(hostComp.create());
            REQUIRE(card != nullptr);

            auto* profilesVmObj = card->property("profilesVm").value<QObject*>();
            auto* sshPill = card->findChild<QObject*>(QStringLiteral("sshProtocolPill"));
            auto* sshText = card->findChild<QObject*>(QStringLiteral("sshProtocolPillText"));
            auto* httpsPill = card->findChild<QObject*>(QStringLiteral("httpsProtocolPill"));
            auto* httpsText = card->findChild<QObject*>(QStringLiteral("httpsProtocolPillText"));
            REQUIRE(profilesVmObj != nullptr);
            REQUIRE(sshPill != nullptr);
            REQUIRE(sshText != nullptr);
            REQUIRE(httpsPill != nullptr);
            REQUIRE(httpsText != nullptr);

            for (const char* proto : {"ssh", "https"})
            {
                QMetaObject::invokeMethod(profilesVmObj, "chooseProtocol",
                                          Q_ARG(QVariant, QString::fromLatin1(proto)));
                QCoreApplication::processEvents();
                REQUIRE(profilesVmObj->property("selectedProtocol").toString() == QString::fromLatin1(proto));
                INFO("CloneProviderHeaderCard selectedProtocol=" << proto);
                CHECK(contrast(sshText->property("color").value<QColor>(),
                               sshPill->property("color").value<QColor>(), backdrop) >= 3.0);
                CHECK(contrast(httpsText->property("color").value<QColor>(),
                               httpsPill->property("color").value<QColor>(), backdrop) >= 3.0);
            }
        }

        // 4. CommitFileFilterToolbar: Discard All pill in normal and hover states
        {
            QQmlComponent hostComp(&engine);
            const QString qml = QStringLiteral(
                "import QtQuick\nimport \"%1\"\nimport \"%2\"\n"
                "Item {\n"
                "    width: 400; height: 140\n"
                "    CommitFileFilterToolbar {\n"
                "        width: 380\n"
                "        theme: Theme\n"
                "        isWipSelected: true\n"
                "        sessionVm: QtObject { property var workingTree: QtObject { property bool isClean: false } }\n"
                "    }\n"
                "}\n")
                .arg(QUrl::fromLocalFile(QString::fromStdString(viewsPath.string())).toString(),
                     QUrl::fromLocalFile(QString::fromStdString((viewsPath.parent_path() / "themes").string())).toString());
            hostComp.setData(qml.toUtf8(), QUrl::fromLocalFile(QString::fromStdString((viewsPath / "DiscardHost.qml").string())));
            INFO(hostComp.errorString().toStdString());
            REQUIRE(hostComp.isReady());

            QQuickWindow window;
            window.resize(420, 160);
            std::unique_ptr<QQuickItem> host(qobject_cast<QQuickItem*>(hostComp.create()));
            REQUIRE(host != nullptr);
            host->setParentItem(window.contentItem());
            window.show();
            QCoreApplication::processEvents();

            auto* discardPill = host->findChild<QQuickItem*>(QStringLiteral("discardAllPill"));
            auto* discardText = host->findChild<QObject*>(QStringLiteral("discardAllText"));
            auto* discardMouse = host->findChild<QQuickItem*>(QStringLiteral("discardAllMouse"));
            REQUIRE(discardPill != nullptr);
            REQUIRE(discardText != nullptr);
            REQUIRE(discardMouse != nullptr);
            REQUIRE(discardPill->isVisible());

            // Normal state
            CHECK(contrast(discardText->property("color").value<QColor>(),
                           discardPill->property("color").value<QColor>(), backdrop) >= 3.0);

            // Hover state
            const QPointF discardCenter = discardMouse->mapToScene(
                QPointF(discardMouse->width() / 2.0, discardMouse->height() / 2.0));
            QTest::mouseMove(&window, discardCenter.toPoint());
            QCoreApplication::processEvents();
            REQUIRE(discardMouse->property("containsMouse").toBool());
            CHECK(contrast(discardText->property("color").value<QColor>(),
                           discardPill->property("color").value<QColor>(), backdrop) >= 3.0);
        }
    }
}

TEST_CASE("CommitFileFilterToolbar preserves fileSearchQuery binding after Escape and clear X", "[qml][ui][regression]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    const auto viewsPath = viewsDir();
    QQmlComponent hostComp(&engine);
    const QString qml = QStringLiteral(
        "import QtQuick\nimport \"%1\"\nimport \"%2\"\n"
        "Item {\n"
        "    id: host\n"
        "    width: 400; height: 200\n"
        "    property string query: 'initial'\n"
        "    CommitFileFilterToolbar {\n"
        "        id: tb\n"
        "        objectName: 'tb'\n"
        "        theme: Theme\n"
        "        width: 360\n"
        "        fileSearchQuery: host.query\n"
        "        onFileSearchQueryEdited: function(q) { host.query = q; }\n"
        "    }\n"
        "}\n")
        .arg(QUrl::fromLocalFile(QString::fromStdString(viewsPath.string())).toString(),
             QUrl::fromLocalFile(QString::fromStdString((viewsPath.parent_path() / "themes").string())).toString());
    hostComp.setData(qml.toUtf8(), QUrl::fromLocalFile(QString::fromStdString((viewsPath / "FilterHost.qml").string())));
    INFO(hostComp.errorString().toStdString());
    REQUIRE(hostComp.isReady());

    QQuickWindow window;
    window.resize(420, 220);
    std::unique_ptr<QQuickItem> host(qobject_cast<QQuickItem*>(hostComp.create()));
    REQUIRE(host != nullptr);
    host->setParentItem(window.contentItem());
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(30);

    auto* clearMouse = host->findChild<QQuickItem*>(QStringLiteral("clearFileSearchMouse"));
    REQUIRE(clearMouse != nullptr);
    QQuickItem* input = nullptr;
    for (auto* child : host->findChildren<QQuickItem*>())
    {
        if (QString::fromLatin1(child->metaObject()->className()).startsWith(QLatin1String("QQuickTextInput")))
        {
            input = child;
            break;
        }
    }
    REQUIRE(input != nullptr);
    CHECK(input->property("text").toString() == QStringLiteral("initial"));

    // Click the X clear button -> query becomes "", and the binding text: toolbar.fileSearchQuery stays intact
    const QPointF clearCenter = clearMouse->mapToScene(QPointF(clearMouse->width() / 2.0, clearMouse->height() / 2.0));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, clearCenter.toPoint());
    QCoreApplication::processEvents();
    CHECK(host->property("query").toString().isEmpty());
    CHECK(input->property("text").toString().isEmpty());

    // Subsequent external update to host.query MUST still propagate to input.text (binding not broken!)
    host->setProperty("query", QStringLiteral("after-clear"));
    QCoreApplication::processEvents();
    CHECK(input->property("text").toString() == QStringLiteral("after-clear"));

    // Press Escape inside the TextInput -> clears query and STILL keeps the binding alive
    input->forceActiveFocus();
    QCoreApplication::processEvents();
    QTest::keyClick(&window, Qt::Key_Escape);
    QCoreApplication::processEvents();
    CHECK(host->property("query").toString().isEmpty());
    CHECK(input->property("text").toString().isEmpty());

    host->setProperty("query", QStringLiteral("after-escape"));
    QCoreApplication::processEvents();
    CHECK(input->property("text").toString() == QStringLiteral("after-escape"));
}

TEST_CASE("WipCommitBox keeps visible repo draft when an in-flight commit for another repo succeeds",
          "[qml][ui][regression]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    const auto viewsPath = viewsDir();
    QQmlComponent hostComp(&engine);
    const QString qml = QStringLiteral(
        "import QtQuick\nimport \"%1\"\nimport \"%2\"\n"
        "Item {\n"
        "    id: host\n"
        "    width: 400; height: 240\n"
        "    QtObject {\n"
        "        id: fakeCommitBox\n"
        "        property bool isBusy: false\n"
        "        property string lastCommittedRepoPath: ''\n"
        "        signal commitSucceeded(string sha, string summary)\n"
        "        signal commitFailed(string message)\n"
        "    }\n"
        "    QtObject {\n"
        "        id: fakeSession\n"
        "        property string activeRepoPath: '/repoA'\n"
        "        property var commitBox: fakeCommitBox\n"
        "        property var workingTree: QtObject { property int stagedCount: 1 }\n"
        "    }\n"
        "    function switchTo(p) { fakeSession.activeRepoPath = p; }\n"
        "    function finishCommitFor(repoPath) {\n"
        "        fakeCommitBox.lastCommittedRepoPath = repoPath;\n"
        "        fakeCommitBox.commitSucceeded('abc1234', 'msg');\n"
        "    }\n"
        "    WipCommitBox {\n"
        "        id: box\n"
        "        objectName: 'wipBox'\n"
        "        width: 380\n"
        "        sessionVm: fakeSession\n"
        "        totalFilesCount: 1\n"
        "    }\n"
        "}\n")
        .arg(QUrl::fromLocalFile(QString::fromStdString(viewsPath.string())).toString(),
             QUrl::fromLocalFile(QString::fromStdString((viewsPath.parent_path() / "themes").string())).toString());
    hostComp.setData(qml.toUtf8(), QUrl::fromLocalFile(QString::fromStdString((viewsPath / "WipHost.qml").string())));
    INFO(hostComp.errorString().toStdString());
    REQUIRE(hostComp.isReady());

    std::unique_ptr<QQuickItem> host(qobject_cast<QQuickItem*>(hostComp.create()));
    REQUIRE(host != nullptr);

    QQuickItem* summaryField = nullptr;
    for (auto* child : host->findChildren<QQuickItem*>())
    {
        if (QString::fromLatin1(child->metaObject()->className()).startsWith(QLatin1String("FluxTextField")))
        {
            summaryField = child;
            break;
        }
    }
    REQUIRE(summaryField != nullptr);

    // Type draft in Repo A, then switch to Repo B and type Repo B's draft
    summaryField->setProperty("text", QStringLiteral("feat: repo A"));
    QMetaObject::invokeMethod(host.get(), "switchTo", Q_ARG(QVariant, QStringLiteral("/repoB")));
    QCoreApplication::processEvents();
    summaryField->setProperty("text", QStringLiteral("fix: repo B"));

    // Repo A's commit finishes while Repo B is visible -> Repo B's visible field MUST remain intact
    QMetaObject::invokeMethod(host.get(), "finishCommitFor", Q_ARG(QVariant, QStringLiteral("/repoA")));
    QCoreApplication::processEvents();
    CHECK(summaryField->property("text").toString() == QStringLiteral("fix: repo B"));

    // Switching back to Repo A shows an empty draft (since Repo A was committed)
    QMetaObject::invokeMethod(host.get(), "switchTo", Q_ARG(QVariant, QStringLiteral("/repoA")));
    QCoreApplication::processEvents();
    CHECK(summaryField->property("text").toString().isEmpty());
}

TEST_CASE("DiffListSelectionMouseArea ignores disabled empty cells in split view", "[qml][ui][diff][regression]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    const auto viewsPath = viewsDir();
    QQmlComponent hostComp(&engine);
    const QString qml = QStringLiteral(
        "import QtQuick\nimport \"%1\"\n"
        "Item {\n"
        "    id: host\n"
        "    width: 500; height: 100\n"
        "    property int selAnchorRow: -1\n"
        "    property int selAnchorCol: 0\n"
        "    property int selFocusRow: -1\n"
        "    property int selFocusCol: 0\n"
        "    property string selTarget: ''\n"
        "    property int selHunkIndex: -1\n"
        "    property int contextMenuRow: -1\n"
        "    property string contextMenuTarget: ''\n"
        "    property int contextMenuHunkIndex: -1\n"
        "    property var copyMenu: QtObject { function popup(item, x, y) {} }\n"
        "    signal selectionStateChanged()\n"
        "    ListView {\n"
        "        id: lv\n"
        "        anchors.fill: parent\n"
        "        model: 1\n"
        "        delegate: DiffSelectableRow {\n"
        "            width: lv.width; height: 24\n"
        "            isHeaderRow: false\n"
        "            leftCodeEdit: DiffCodeText { x: 40; width: 200; height: 24; rowDisabled: true; plainText: '' }\n"
        "            rightCodeEdit: DiffCodeText { x: 291; width: 200; height: 24; rowDisabled: false; plainText: 'added line'; styledText: 'added line' }\n"
        "        }\n"
        "    }\n"
        "    DiffListSelectionMouseArea {\n"
        "        id: ma\n"
        "        objectName: 'selMouse'\n"
        "        anchors.fill: parent\n"
        "        panel: host\n"
        "        listView: lv\n"
        "        viewType: 'split'\n"
        "    }\n"
        "}\n")
        .arg(QUrl::fromLocalFile(QString::fromStdString(viewsPath.string())).toString());
    hostComp.setData(qml.toUtf8(), QUrl::fromLocalFile(QString::fromStdString((viewsPath / "SelHost.qml").string())));
    INFO(hostComp.errorString().toStdString());
    REQUIRE(hostComp.isReady());

    QQuickWindow window;
    window.resize(500, 100);
    std::unique_ptr<QQuickItem> host(qobject_cast<QQuickItem*>(hostComp.create()));
    REQUIRE(host != nullptr);
    host->setParentItem(window.contentItem());
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(30);

    auto* selMouse = host->findChild<QQuickItem*>(QStringLiteral("selMouse"));
    REQUIRE(selMouse != nullptr);

    // Click on the disabled left split cell (x=100, y=12) -> must NOT start selection or set contextMenuRow
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 12));
    QCoreApplication::processEvents();
    CHECK_FALSE(selMouse->property("isSelecting").toBool());
    CHECK(host->property("selAnchorRow").toInt() == -1);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 12));

    QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, QPoint(100, 12));
    QCoreApplication::processEvents();
    CHECK(host->property("contextMenuRow").toInt() == -1);
    CHECK(host->property("contextMenuTarget").toString().isEmpty());

    // Click on the active right split cell (x=340, y=12) -> MUST start selection
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(340, 12));
    QCoreApplication::processEvents();
    CHECK(selMouse->property("isSelecting").toBool());
    CHECK(host->property("selAnchorRow").toInt() == 0);
    CHECK(host->property("selTarget").toString() == QStringLiteral("split-right"));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(340, 12));
}

TEST_CASE("Main window Escape shortcut respects currentView and open modals, and WorkspaceSessionView manages toast/modals on tab switch",
          "[qml][ui][regression]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    gf::desktop::AppBootstrap bootstrap(":memory:");
    bootstrap.initialize();
    QQmlApplicationEngine engine;
    bootstrap.registerWithQml(engine);

    engine.load(QUrl::fromLocalFile(QString::fromStdString(gf::tests::mainQmlPath().string())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
    REQUIRE(win != nullptr);

    // A-28: Even if terminal is visible with pager active, Escape shortcut stays disabled on Home view
    auto* escShortcut = win->findChild<QObject*>(QStringLiteral("globalEscapeShortcut"));
    REQUIRE(escShortcut != nullptr);
    auto* settingsModal = win->findChild<QObject*>(QStringLiteral("settingsModal"));
    REQUIRE(settingsModal != nullptr);

    CHECK(win->property("currentView").toString() == QStringLiteral("home"));
    CHECK_FALSE(escShortcut->property("enabled").toBool());

    // Open session view and verify BOTH top-level (SettingsModal) AND deeply nested modals
    // (CommitGraphMenus's discardAllConfirmDialog) disable the global Escape shortcut via ModalOverlayWatcher
    win->setProperty("currentView", QStringLiteral("session"));
    QCoreApplication::processEvents();
    QMetaObject::invokeMethod(settingsModal, "open");
    QCoreApplication::processEvents();
    CHECK(win->property("hasModalOpen").toBool());
    CHECK_FALSE(escShortcut->property("enabled").toBool());
    QMetaObject::invokeMethod(settingsModal, "close");
    QCoreApplication::processEvents();
    CHECK_FALSE(win->property("hasModalOpen").toBool());

    auto* nestedDialog = win->findChild<QObject*>(QStringLiteral("discardAllConfirmDialog"));
    REQUIRE(nestedDialog != nullptr);
    QMetaObject::invokeMethod(nestedDialog, "open");
    QCoreApplication::processEvents();
    CHECK(nestedDialog->property("opened").toBool());
    CHECK(win->property("hasModalOpen").toBool());
    CHECK_FALSE(escShortcut->property("enabled").toBool());
    QMetaObject::invokeMethod(nestedDialog, "close");
    QCoreApplication::processEvents();
    CHECK_FALSE(win->property("hasModalOpen").toBool());

    // bbd19a1 + CRIT-12: OperationToast clears on tab switch and ForcePushConfirmModal closes on activeTabChanged
    auto* toast = win->findChild<QObject*>(QStringLiteral("operationToast"));
    auto* forcePushModal = win->findChild<QObject*>(QStringLiteral("forcePushConfirmModal"));
    REQUIRE(toast != nullptr);
    REQUIRE(forcePushModal != nullptr);

    QMetaObject::invokeMethod(toast, "showError", Q_ARG(QVariant, QStringLiteral("Repo A error")));
    QMetaObject::invokeMethod(forcePushModal, "openForRequest",
                              Q_ARG(QVariant, QStringLiteral("origin")),
                              Q_ARG(QVariant, QStringLiteral("main")),
                              Q_ARG(QVariant, false),
                              Q_ARG(QVariant, false),
                              Q_ARG(QVariant, false),
                              Q_ARG(QVariant, QStringLiteral("History diverged")),
                              Q_ARG(QVariant, QStringLiteral("rejected non-fast-forward")));
    QCoreApplication::processEvents();
    CHECK(toast->property("visible").toBool());
    CHECK(forcePushModal->property("opened").toBool());

    emit bootstrap.workspaceSessionViewModel().activeTabChanged();
    QCoreApplication::processEvents();
    CHECK_FALSE(toast->property("visible").toBool());
    CHECK_FALSE(forcePushModal->property("opened").toBool());
}
