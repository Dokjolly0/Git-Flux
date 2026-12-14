#include <catch2/catch_test_macros.hpp>

#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/i18n/language_manager.hpp"
#include "desktop/qml/context_action_registry.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/theme/theme_palette.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTranslator>

namespace
{
    void populateHistory(const QString& repo, const int count)
    {
        gf::tests::runGit(repo, {"init", "-b", "main"});
        QByteArray input = "blob\nmark :1\ndata 3\none\n";
        for (int i = 0; i < count; ++i)
        {
            const auto message = "Synthetic history " + QByteArray::number(i);
            input += "commit refs/heads/main\nmark :" + QByteArray::number(i + 2)
                + "\ncommitter Tests <test@example.com> 1700000000 +0000\ndata " + QByteArray::number(message.size())
                + "\n" + message + "\n";
            if (i == 0) input += "M 100644 :1 tracked.txt\n";
            else input += "from :" + QByteArray::number(i + 1) + "\n";
            input += "\n";
        }
        input += "done\n";
        QProcess git;
        git.setWorkingDirectory(repo);
        git.start(QStringLiteral("git"), {"fast-import", "--quiet"});
        REQUIRE(git.waitForStarted());
        REQUIRE(git.write(input) == input.size());
        git.closeWriteChannel();
        REQUIRE(git.waitForFinished(30000));
        INFO(git.readAllStandardError().constData());
        REQUIRE(git.exitCode() == 0);
        gf::tests::runGit(repo, {"reset", "--hard", "main"});
    }
}

TEST_CASE("Workspace customization supports a large graph, minimum window size, and both languages",
          "[desktop][qml][phase6]")
{
    using gf::tests::waitUntil;
    using gf::settings::bo::AppLanguage;

    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    constexpr int commits = 2000;
    populateHistory(dir.path(), commits);

    gf::desktop::AppBootstrap app(":memory:");
    app.initialize();
    QQmlApplicationEngine engine;
    app.registerWithQml(engine);
    gf::desktop::LanguageManager languages(&engine, [](const AppLanguage language) -> std::unique_ptr<QTranslator> {
        if (language != AppLanguage::Italian) return {};
        auto translator = std::make_unique<QTranslator>();
        if (!translator->load(QStringLiteral(GF_TEST_TRANSLATIONS_DIR "/git_flux_it.qm"))) return {};
        return translator;
    });
    engine.load(QUrl::fromLocalFile(gf::desktop::pathToQString(gf::tests::mainQmlPath())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window);
    window->resize(1120, 640);
    window->show();
    REQUIRE(QTest::qWaitForWindowExposed(window));

    auto& session = app.workspaceSessionViewModel();
    QElapsedTimer clock;
    clock.start();
    session.openRepository("graph-test", "Graph", dir.path());
    window->setProperty("currentView", "session");
    REQUIRE(session.waitForIdle(30000));
    auto* content = window->contentItem();
    auto* panel = gf::tests::findItemByType(content, "CommitHistoryPanel");
    REQUIRE(panel);
    auto* history = session.branchManager()->commitHistory();
    REQUIRE(history->rowCount() == commits);
    const auto millisToOpen = clock.elapsed();

    REQUIRE(QMetaObject::invokeMethod(panel, "selectCommitByIndex", Q_ARG(QVariant, commits - 1)));
    REQUIRE(waitUntil([&] { return !panel->property("commitFiles").toList().isEmpty(); }));
    REQUIRE(QMetaObject::invokeMethod(panel, "openFileDiff",
        Q_ARG(QVariant, panel->property("commitFiles").toList().first())));
    REQUIRE(waitUntil([&] { return !session.commitDiffViewer()->isLoading(); }));
    auto* graph = gf::tests::findItemByType(panel, "CommitGraphTable");
    auto* diff = gf::tests::findItemByType(panel, "CommitDiffViewerPane");
    auto* host = gf::tests::findItemByName(panel, "repositoryDockHost");
    REQUIRE(graph);
    REQUIRE(diff);
    REQUIRE(host);
    auto* dock = session.dockLayout();
    // The first status refresh can rewrite .git/index (racy timestamps right after `reset --hard`, common on
    // Windows): the polling watcher (300 ms, then up to 1 s of debounce) reloads the history once more. Wait
    // until the history stays unchanged for longer than that, so only reloads caused by the layout are counted.
    {
        QSignalSpy settling(history, &QAbstractItemModel::modelReset);
        QElapsedTimer quiet;
        QElapsedTimer total;
        quiet.start();
        total.start();
        qsizetype seen = 0;
        while ((quiet.elapsed() < 1500 || !session.waitForIdle(0)) && total.elapsed() < 15000)
        {
            QTest::qWait(50);
            if (settling.count() != seen)
            {
                seen = settling.count();
                quiet.restart();
            }
        }
        REQUIRE(session.waitForIdle());
    }
    QSignalSpy reloads(history, &QAbstractItemModel::modelReset);
    QSignalSpy diffLoads(session.commitDiffViewer(), &gf::desktop::DiffViewModel::diffLoaded);
    clock.restart();
    for (int i = 0; i < 50; ++i)
    {
        REQUIRE(dock->movePanel("diff", i % 2 == 0 ? "right" : "tabs"));
        REQUIRE(dock->movePanel("inspector", i % 2 == 0 ? "left" : "right"));
    }
    const auto millisToMove = clock.elapsed();
    const auto settle = [&] {
        QSignalSpy frames(window, &QQuickWindow::frameSwapped);
        window->update();
        REQUIRE(waitUntil([&] { return !frames.isEmpty(); }, 3000));
    };
    settle();
    INFO("Device pixel ratio " << window->devicePixelRatio());
    CHECK(window->width() == 1120);
    CHECK(window->height() == 640);
    CHECK(graph == gf::tests::findItemByType(panel, "CommitGraphTable"));
    CHECK(diff == gf::tests::findItemByType(panel, "CommitDiffViewerPane"));
    CHECK(history->rowCount() == commits);
    CHECK(panel->property("selectedCommitRow").toInt() == commits - 1);
    CHECK(reloads.isEmpty());
    CHECK(diffLoads.isEmpty());

    auto* layoutButton = gf::tests::findItemByName(content, "sessionLayoutButton");
    REQUIRE(layoutButton);
    auto* catalog = engine.singletonInstance<gf::desktop::ContextActionRegistry*>(
        qmlTypeId("GitFlux.Native", 1, 0, "ContextActions"));
    REQUIRE(catalog);
    app.themeManager().setActiveThemeId(QStringLiteral("light"));
    languages.apply(AppLanguage::Italian);
    REQUIRE(languages.hasTranslator());
    settle();
    CHECK(layoutButton->property("tooltipText").toString() == "Layout dei pannelli");
    CHECK(catalog->action("file.copyPath").value("title") == "Copia percorso file");

    app.themeManager().setActiveThemeId(QStringLiteral("dark"));
    languages.apply(AppLanguage::English);
    settle();
    CHECK(layoutButton->property("tooltipText").toString() == "Panel layout");
    CHECK(catalog->action("file.copyPath").value("title") == "Copy file path");

    qInfo().noquote() << "Workspace timings, commits" << commits << "open ms" << millisToOpen
                      << "100 placements ms" << millisToMove << "device pixel ratio" << window->devicePixelRatio();
}
