#include <catch2/catch_test_macros.hpp>

#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/qml/context_action_registry.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/diff_viewmodel.hpp"
#include "desktop/viewmodels/dock_layout_viewmodel.hpp"
#include "desktop/viewmodels/layout_coordinator.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "infrastructure/persistence/settings/sqlite_settings_store.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

namespace
{
    using gf::desktop::AppBootstrap;
    using gf::infra::persistence::settings::SqliteSettingsStore;
    using gf::infra::persistence::sqlite::SqliteConnection;
    using gf::tests::waitUntil;

    QJsonObject parse(const std::string& json) { return QJsonDocument::fromJson(QByteArray::fromStdString(json)).object(); }
    QJsonObject parse(const QByteArray& json) { return QJsonDocument::fromJson(json).object(); }
    std::string compact(const QJsonObject& object)
    {
        return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
    }

    /// A repository with a committed text, Markdown and SVG file, each modified in the working tree.
    QString makeRepository(const QTemporaryDir& dir)
    {
        const auto repo = dir.filePath("repo");
        QDir().mkpath(repo);
        gf::tests::runGit(repo, {"init", "-b", "main"});
        gf::tests::writeTextFile(repo + "/tracked.txt", "one\ntwo\nthree\n");
        gf::tests::writeTextFile(repo + "/notes.md", "# Notes\n\nfirst\n");
        gf::tests::writeTextFile(repo + "/icon.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"><rect width=\"8\" height=\"8\"/></svg>\n");
        gf::tests::runGit(repo, {"add", "-A"});
        gf::tests::runGit(repo, {"-c", "user.name=Test", "-c", "user.email=test@example.com", "commit", "-m", "first"});
        gf::tests::writeTextFile(repo + "/tracked.txt", "one\nTWO\nthree\n");
        gf::tests::writeTextFile(repo + "/notes.md", "# Notes\n\nsecond\n");
        gf::tests::writeTextFile(repo + "/icon.svg",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"><circle r=\"4\"/></svg>\n");
        return repo;
    }

    /// Raw access to the settings of a database while no AppBootstrap uses it.
    struct RawSettings
    {
        explicit RawSettings(const std::filesystem::path& database)
            : connection(SqliteConnection::open(database).value()), store(connection) {}

        std::string get(const char* key) { return store.get(key).value().value_or(std::string()); }
        void set(const char* key, const std::string& value) { REQUIRE(store.set(key, value)); }

        SqliteConnection connection;
        SqliteSettingsStore store;
    };

    struct WorkspaceStore
    {
        AppBootstrap& app;

        QJsonObject custom(const QString& id)
        {
            const auto data = app.workspaceService().loadOrCreateSession(gf::workspaces::bo::WorkspaceId{id.toStdString()});
            REQUIRE(data);
            return parse(data->customStateJson);
        }

        void setCustom(const QString& id, const char* json)
        {
            auto data = app.workspaceService().loadOrCreateSession(gf::workspaces::bo::WorkspaceId{id.toStdString()});
            REQUIRE(data);
            data->customStateJson = json;
            REQUIRE(app.workspaceService().saveSession(*data));
        }

        QJsonObject sections(const QString& id)
        {
            return custom(id).value("layout").toObject().value("sections").toObject();
        }
    };

    QString registerRepository(AppBootstrap& app, const QString& repo)
    {
        const auto registered = app.repositoryService().registerRepository({
            .localPath = gf::desktop::qStringToPath(repo), .displayName = "Shared repository"});
        REQUIRE(registered);
        return QString::fromStdString(registered->id.value());
    }

    QString makeWorkspace(AppBootstrap& app, const char* name, const QString& repoId)
    {
        const auto created = app.workspaceService().createWorkspace(
            name, {}, {gf::repositories::bo::RepositoryId{repoId.toStdString()}});
        REQUIRE(created);
        return QString::fromStdString(created->id.value());
    }

    bool hasChange(const QVariantMap& preview, const char* field, const char* kind)
    {
        for (const auto& item : preview.value("changes").toList())
        {
            const auto change = item.toMap();
            if (change.value("field") == QLatin1String(field) && change.value("kind") == QLatin1String(kind)) return true;
        }
        return false;
    }

    bool hasExcluded(const QVariantMap& preview, const char* section)
    {
        for (const auto& item : preview.value("excluded").toList())
            if (item.toMap().value("section") == QLatin1String(section)) return true;
        return false;
    }

    QVariantList toolbarWithout(const QVariantList& rows, const char* hidden)
    {
        QVariantList result;
        for (const auto& item : rows)
        {
            auto row = item.toMap();
            if (row.value("id") == QLatin1String(hidden)) row.insert("hidden", true);
            result.push_back(row);
        }
        return result;
    }

    bool showsAction(const QVariantList& rows, const char* id)
    {
        return std::ranges::any_of(rows, [&](const QVariant& row) { return row.toMap().value("id") == QLatin1String(id); });
    }

    QString presetId(gf::desktop::LayoutCoordinator& layouts, const char* name)
    {
        for (const auto& item : layouts.presets())
            if (item.toMap().value("name") == QLatin1String(name)) return item.toMap().value("id").toString();
        return {};
    }

    QJsonObject presetEntry(RawSettings& raw, const QString& id)
    {
        for (const auto& item : parse(raw.get("layout.dock.presets")).value("presets").toArray())
            if (item.toObject().value("id") == id) return item.toObject();
        return {};
    }
}

TEST_CASE("Workspaces save only the layout sections they change, the diff field by field",
          "[desktop][layouts][session]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto repo = makeRepository(dir);
    const auto database = gf::desktop::qStringToPath(dir.filePath("session.db"));
    QString one, two, legacy, futureDock, newer, fields;
    QJsonObject newerLayout;
    {
        AppBootstrap app(database);
        app.initialize();
        WorkspaceStore store{app};
        const auto repoId = registerRepository(app, repo);
        one = makeWorkspace(app, "One", repoId);
        two = makeWorkspace(app, "Two", repoId);
        legacy = makeWorkspace(app, "Legacy", repoId);
        futureDock = makeWorkspace(app, "FutureDock", repoId);
        newer = makeWorkspace(app, "Newer", repoId);
        fields = makeWorkspace(app, "Fields", repoId);
        store.setCustom(legacy, R"({"dockLayout":{"version":1,"diff":"right"}})");
        store.setCustom(futureDock, R"({"dockLayout":{"version":99,"unreadable":[1]}})");
        store.setCustom(newer, R"({"layout":{"version":99,"sections":{"dock":{"version":1,"diff":"right"}},"next":true}})");
        newerLayout = store.custom(newer).value("layout").toObject();
        store.setCustom(fields, R"({"layout":{"version":2,"sections":{"diff":{"version":1,"mode":"inline","futureField":"x"}}}})");

        auto& session = app.workspaceSessionViewModel();
        auto& settings = app.settingsViewModel();
        auto* layouts = session.layoutCoordinator();
        auto* dock = session.dockLayout();
        auto* viewer = session.diffViewer();
        settings.setDiffDefaultViewMode("split");

        // Inheritance per section: resizing a panel stores the dock only; the diff keeps following the settings.
        session.openWorkspace(one);
        REQUIRE(session.waitForIdle());
        CHECK(layouts->workspaceScoped());
        CHECK(layouts->targetName() == "One");
        dock->resizeInspector(500);
        session.flushSessionState();
        CHECK(store.sections(one).keys() == QStringList{"dock"});
        settings.setDiffDefaultViewMode("hunk");
        CHECK(viewer->viewMode() == "hunk");
        CHECK(layouts->diffProfile().value("mode") == "hunk");

        // Field precedence: Code Review stores only the mode. Two changes before one write are both saved.
        REQUIRE(layouts->apply("review"));
        dock->resizeInspector(520);
        session.flushSessionState();
        auto sections = store.sections(one);
        CHECK(sections.value("dock").toObject().value("inspectorWidth").toInt() == 520);
        CHECK(sections.value("dock").toObject().value("diff").toString() == "right");
        CHECK(sections.value("diff").toObject() == QJsonObject{{"version", 1}, {"mode", "split"}});
        CHECK(layouts->diffOverrides() == QStringList{"mode"});
        CHECK(viewer->viewMode() == "split");
        settings.setDiffDefaultContextLines(25);
        CHECK(viewer->contextLines() == 25); // not overridden: follows the settings
        settings.setDiffDefaultViewMode("inline");
        CHECK(viewer->viewMode() == "split"); // overridden by the workspace

        // Code Review -> Focus: Focus changes the panels and leaves a mode chosen on the fly.
        REQUIRE(viewer->loadDiff(repo, "tracked.txt", "unstaged"));
        REQUIRE(viewer->waitForIdle());
        viewer->setViewMode("inline");
        REQUIRE(layouts->apply("focus"));
        CHECK(dock->diffPosition() == "tabs");
        CHECK(viewer->viewMode() == "inline");

        // Inline on the fly -> Code Review with the profile already split: the open diff returns to split.
        auto preview = layouts->preview("review", {"diff"});
        CHECK(preview.value("ok").toBool());
        CHECK(preview.value("workspace").toBool());
        CHECK(preview.value("target") == "One");
        CHECK_FALSE(hasChange(preview, "mode", "change"));
        CHECK(hasChange(preview, "mode", "viewer"));
        REQUIRE(layouts->apply("review", {"diff"}));
        CHECK(viewer->viewMode() == "split");
        CHECK(dock->diffPosition() == "tabs"); // the dock part was not selected

        // A workspace switch reinitializes the viewers even when both profiles are equal.
        settings.setDiffDefaultViewMode("split");
        viewer->setViewMode("inline");
        session.openWorkspace(two);
        REQUIRE(session.waitForIdle());
        CHECK(viewer->viewMode() == "split");
        // Pinning: the value is inherited and equal to the preset, the workspace now fixes it.
        preview = layouts->preview("review", {"diff"});
        CHECK(hasChange(preview, "mode", "pin"));
        CHECK_FALSE(hasChange(preview, "mode", "change"));

        // Fields unknown to this version survive a dock edit and a preset.
        session.openWorkspace(fields);
        REQUIRE(session.waitForIdle());
        CHECK(viewer->viewMode() == "inline");
        dock->resizeInspector(480);
        session.flushSessionState();
        CHECK(store.sections(fields).value("diff").toObject().value("futureField") == "x");
        REQUIRE(layouts->apply("review"));
        session.flushSessionState();
        CHECK(store.sections(fields).value("diff").toObject().value("futureField") == "x");
        CHECK(store.sections(fields).value("diff").toObject().value("mode") == "split");

        // 6.2 layouts migrate on the first layout write.
        session.openWorkspace(legacy);
        REQUIRE(session.waitForIdle());
        CHECK(dock->diffPosition() == "right");
        dock->resizeInspector(450);
        session.flushSessionState();
        CHECK_FALSE(store.custom(legacy).contains("dockLayout"));
        CHECK(store.sections(legacy).value("dock").toObject().value("diff") == "right");

        // A newer dock shows Classic and survives a diff change as raw JSON.
        session.openWorkspace(futureDock);
        REQUIRE(session.waitForIdle());
        CHECK(dock->diffPosition() == "replace");
        session.flushSessionState(); // tabs only
        CHECK(store.custom(futureDock).value("dockLayout").toObject().value("version").toInt() == 99);
        REQUIRE(layouts->apply("review", {"diff"}));
        session.flushSessionState();
        CHECK(store.sections(futureDock).value("dock").toObject()
              == QJsonObject{{"version", 99}, {"unreadable", QJsonArray{1}}});

        // A newer layout is read-only until the shared layout is used again.
        session.openWorkspace(newer);
        REQUIRE(session.waitForIdle());
        CHECK(layouts->readOnly());
        CHECK(dock->diffPosition() == "replace");
        dock->resizeInspector(600);
        session.flushSessionState();
        CHECK(store.custom(newer).value("layout").toObject() == newerLayout);
        CHECK_FALSE(layouts->preview("review").value("ok").toBool());
        CHECK_FALSE(layouts->apply("review"));
        session.openWorkspace(one);
        REQUIRE(session.waitForIdle());
    }
    {
        AppBootstrap app(database);
        app.initialize();
        WorkspaceStore store{app};
        auto& session = app.workspaceSessionViewModel();
        auto* layouts = session.layoutCoordinator();
        auto* dock = session.dockLayout();
        auto* registry = gf::desktop::ContextActionRegistry::shared();
        REQUIRE(registry);
        CHECK(store.custom(newer).value("layout").toObject() == newerLayout);

        session.openWorkspace(one);
        REQUIRE(session.waitForIdle());
        CHECK(dock->diffPosition() == "tabs"); // Focus, then Code Review for the diff only
        CHECK(session.diffViewer()->viewMode() == "split");

        // A toolbar preset keeps hidden buttons, so they can be shown again from the editor.
        REQUIRE(registry->saveLayout("toolbar", toolbarWithout(registry->editorLayout("toolbar"), "toolbar.branch")));
        REQUIRE(layouts->savePreset("No branch button", {"toolbar"}));
        const auto noBranch = presetId(*layouts, "No branch button");
        REQUIRE(registry->resetLayout("toolbar"));
        CHECK(showsAction(layouts->toolbarItems(), "toolbar.branch"));
        REQUIRE(layouts->apply(noBranch));
        CHECK(layouts->toolbarOverridden());
        CHECK_FALSE(showsAction(layouts->toolbarItems(), "toolbar.branch"));
        CHECK(showsAction(layouts->toolbarProfile(), "toolbar.branch"));
        session.flushSessionState();
        CHECK(store.sections(one).keys() == QStringList({"diff", "dock", "toolbar"}));

        // The three restores have their own scope.
        layouts->resetSection("diff");
        session.flushSessionState();
        CHECK(store.sections(one).keys() == QStringList({"dock", "toolbar"}));
        layouts->resetSection("toolbar");
        CHECK(showsAction(layouts->toolbarItems(), "toolbar.branch"));
        session.openWorkspace(fields);
        REQUIRE(session.waitForIdle());
        layouts->resetSection("diff");
        session.openWorkspace(newer);
        REQUIRE(session.waitForIdle());
        layouts->useShared();
        CHECK_FALSE(layouts->readOnly());
        session.openWorkspace(two);
        REQUIRE(session.waitForIdle());
    }
    {
        AppBootstrap app(database);
        app.initialize();
        WorkspaceStore store{app};
        CHECK(store.sections(one).keys() == QStringList{"dock"});
        CHECK_FALSE(store.sections(fields).contains("diff")); // neither the mode nor the unknown field come back
        CHECK_FALSE(store.custom(newer).contains("layout"));
        auto& session = app.workspaceSessionViewModel();
        session.openWorkspace(newer);
        REQUIRE(session.waitForIdle());
        CHECK_FALSE(session.layoutCoordinator()->readOnly());
    }
}

TEST_CASE("The preset catalog keeps entries it cannot apply and the startup default uses only the dock",
          "[desktop][layouts][presets]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto repo = makeRepository(dir);
    const auto database = gf::desktop::qStringToPath(dir.filePath("session.db"));
    {
        AppBootstrap app(database);
        app.initialize(); // creates the schema
    }
    const QJsonObject future{{"id", "custom/future"}, {"name", "Future"},
                             {"sections", QJsonObject{{"future", QJsonObject{{"version", 3}}}}}};
    const QJsonObject broken{{"id", "custom/broken"}, {"name", "Broken"},
                             {"sections", QJsonObject{{"dock", QJsonObject{{"version", 1}, {"diff", "nowhere"}}}}}};
    const QJsonObject diffOnly{{"id", "custom/diff"}, {"name", "Diff only"}, {"extra", "keep"},
                               {"sections", QJsonObject{{"diff", QJsonObject{{"version", 1}, {"mode", "hunk"}}}}}};
    {
        RawSettings raw(database);
        raw.set("layout.dock.presets", compact(QJsonObject{{"version", 2}, {"default", "custom/diff"},
                                                           {"presets", QJsonArray{future, broken, diffOnly}}}));
    }
    {
        AppBootstrap app(database);
        app.initialize();
        auto& session = app.workspaceSessionViewModel();
        auto& settings = app.settingsViewModel();
        auto* layouts = session.layoutCoordinator();
        auto* dock = session.dockLayout();
        auto* viewer = session.diffViewer();

        // Without layout.dock.global the dock starts from the default preset's dock, Classic when it has none.
        CHECK(layouts->defaultPreset() == "custom/diff");
        CHECK(dock->diffPosition() == "replace");
        CHECK(settings.diffDefaultViewMode() == "split");
        QStringList unusable;
        for (const auto& item : layouts->presets())
            if (!item.toMap().value("applicable").toBool()) unusable << item.toMap().value("id").toString();
        CHECK(unusable == QStringList({"custom/future", "custom/broken"}));
        CHECK_FALSE(layouts->setDefaultPreset("custom/future"));
        CHECK_FALSE(layouts->preview("custom/future").value("ok").toBool());

        // Restoring the default preset applies all of its sections.
        layouts->restoreDefault();
        CHECK(settings.diffDefaultViewMode() == "hunk");
        CHECK(dock->diffPosition() == "replace");

        // Capture: the session's profile, not the viewer state, and the whole file when it is the preference.
        session.openRepository("repo", "repo", repo);
        REQUIRE(session.waitForIdle());
        settings.setDiffDefaultContextLines(10);
        REQUIRE(viewer->loadDiff(repo, "tracked.txt", "unstaged"));
        REQUIRE(viewer->waitForIdle());
        viewer->setViewMode("blame");
        viewer->toggleFullContext();
        CHECK(viewer->isFullContext());
        REQUIRE(layouts->savePreset("Captured", {"diff"}));
        settings.setDiffDefaultContextLines(-1);
        REQUIRE(layouts->savePreset("Whole file", {"diff"}));
        settings.setDiffDefaultContextLines(10);
        viewer->setViewMode("split");
    }
    {
        RawSettings raw(database);
        const auto catalog = parse(raw.get("layout.dock.presets"));
        const auto entries = catalog.value("presets").toArray();
        CHECK(entries.size() == 5);
        CHECK(entries.contains(future));
        CHECK(entries.contains(broken));
        CHECK(entries.contains(diffOnly));
    }
    {
        AppBootstrap app(database);
        app.initialize();
        auto& session = app.workspaceSessionViewModel();
        auto* layouts = session.layoutCoordinator();
        RawSettings raw(database);
        const auto captured = presetEntry(raw, presetId(*layouts, "Captured")).value("sections").toObject();
        CHECK(captured.keys() == QStringList{"diff"});
        CHECK(captured.value("diff").toObject().value("mode") == "hunk");
        CHECK(captured.value("diff").toObject().value("contextLines").toInt() == 10);
        const auto whole = presetEntry(raw, presetId(*layouts, "Whole file")).value("sections").toObject();
        CHECK(whole.value("diff").toObject().value("contextLines").toInt() == -1);

        REQUIRE(layouts->apply(presetId(*layouts, "Whole file")));
        CHECK(app.settingsViewModel().diffDefaultContextLines() == -1);
        session.openRepository("repo", "repo", repo);
        REQUIRE(session.waitForIdle());
        auto* viewer = session.diffViewer();
        REQUIRE(viewer->loadDiff(repo, "tracked.txt", "unstaged"));
        REQUIRE(viewer->waitForIdle());
        CHECK(viewer->isFullContext());
    }
}

TEST_CASE("A preset applied to the shared layout is stored in one transaction", "[desktop][layouts][presets]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto database = gf::desktop::qStringToPath(dir.filePath("session.db"));
    QString all;
    {
        AppBootstrap app(database);
        app.initialize();
        auto& session = app.workspaceSessionViewModel();
        auto* layouts = session.layoutCoordinator();
        auto* registry = gf::desktop::ContextActionRegistry::shared();
        REQUIRE(registry);
        REQUIRE(session.dockLayout()->movePanel("diff", "right"));
        app.settingsViewModel().setDiffDefaultViewMode("inline");
        REQUIRE(registry->saveLayout("toolbar", toolbarWithout(registry->editorLayout("toolbar"), "toolbar.branch")));
        REQUIRE(layouts->savePreset("All"));
        all = presetId(*layouts, "All");
        session.dockLayout()->resetLayout();
        app.settingsViewModel().setDiffDefaultViewMode("split");
        REQUIRE(registry->resetLayout("toolbar"));
        session.flushSessionState();
    }
    std::string storedMenus;
    {
        RawSettings raw(database);
        storedMenus = raw.get("ui.contextMenus");
        // The toolbar is the last write of the transaction: make it fail.
        REQUIRE(raw.connection.execute(
            "CREATE TRIGGER reject_menus_insert BEFORE INSERT ON app_settings WHEN NEW.key = 'ui.contextMenus' "
            "BEGIN SELECT RAISE(ABORT, 'rejected'); END;"
            "CREATE TRIGGER reject_menus_update BEFORE UPDATE ON app_settings WHEN NEW.key = 'ui.contextMenus' "
            "BEGIN SELECT RAISE(ABORT, 'rejected'); END;"));
    }
    const auto unchanged = [&](AppBootstrap& app)
    {
        auto& session = app.workspaceSessionViewModel();
        CHECK(session.dockLayout()->diffPosition() == "replace");
        CHECK(app.settingsViewModel().diffDefaultViewMode() == "split");
        CHECK(showsAction(session.layoutCoordinator()->toolbarItems(), "toolbar.branch"));
    };
    {
        AppBootstrap app(database);
        app.initialize();
        auto* layouts = app.workspaceSessionViewModel().layoutCoordinator();
        CHECK(layouts->preview(all).value("ok").toBool());
        CHECK_FALSE(layouts->apply(all));
        CHECK_FALSE(layouts->saveError().isEmpty());
        unchanged(app);
    }
    {
        AppBootstrap app(database);
        app.initialize();
        unchanged(app);
        RawSettings raw(database);
        CHECK(raw.get("ui.contextMenus") == storedMenus);
    }
}

TEST_CASE("A toolbar configuration from a newer version is excluded from presets and kept as is",
          "[desktop][layouts][toolbar]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto database = gf::desktop::qStringToPath(dir.filePath("session.db"));
    {
        AppBootstrap app(database);
        app.initialize();
    }
    const std::string newerMenus = R"({"version":9,"menus":{"toolbar":[]}})";
    {
        RawSettings raw(database);
        raw.set("ui.contextMenus", newerMenus);
        const QJsonObject preset{{"id", "custom/tb"}, {"name", "Toolbar and dock"},
            {"sections", QJsonObject{{"dock", QJsonObject{{"version", 1}, {"diff", "left"}}},
                                     {"toolbar", QJsonObject{{"version", 1}, {"items", QJsonArray{
                                         QJsonObject{{"kind", "action"}, {"id", "toolbar.push"}}}}}}}}};
        raw.set("layout.dock.presets", compact(QJsonObject{{"version", 2}, {"default", "classic"},
                                                           {"presets", QJsonArray{preset}}}));
    }
    {
        AppBootstrap app(database);
        app.initialize();
        auto& session = app.workspaceSessionViewModel();
        auto* layouts = session.layoutCoordinator();
        auto* registry = gf::desktop::ContextActionRegistry::shared();
        REQUIRE(registry);
        CHECK_FALSE(registry->writable());
        CHECK_FALSE(registry->prepareLayout("toolbar", registry->editorLayout("toolbar")).has_value());
        const auto preview = layouts->preview("custom/tb");
        CHECK(preview.value("ok").toBool());
        CHECK(hasExcluded(preview, "toolbar"));
        CHECK(preview.value("sections").toStringList() == QStringList{"dock"});
        REQUIRE(layouts->apply("custom/tb"));
        CHECK(session.dockLayout()->diffPosition() == "left");
    }
    {
        AppBootstrap app(database);
        app.initialize();
        CHECK(app.workspaceSessionViewModel().dockLayout()->diffPosition() == "left");
        RawSettings raw(database);
        CHECK(raw.get("ui.contextMenus") == newerMenus);
    }
}

TEST_CASE("The toolbar profile keeps one spacer and no submenus", "[desktop][layouts][toolbar]")
{
    gf::tests::ensureQtApp();
    gf::desktop::ContextActionRegistry registry;
    const QVariantList rows{
        QVariantMap{{"kind", "action"}, {"id", "toolbar.push"}},
        QVariantMap{{"kind", "spacer"}, {"hidden", true}},
        QVariantMap{{"kind", "submenu"}, {"title", "Group"},
                    {"children", QVariantList{QVariantMap{{"kind", "action"}, {"id", "toolbar.pull"}}}}},
        QVariantMap{{"kind", "action"}, {"id", "commit.copySha"}},
        QVariantMap{{"kind", "spacer"}},
        QVariantMap{{"kind", "action"}, {"id", "toolbar.terminal"}, {"hidden", true}}};
    const auto normalized = registry.normalize("toolbar", rows, true);
    REQUIRE(normalized.size() == 3);
    CHECK(normalized.at(0).toMap().value("id") == "toolbar.push");
    CHECK(normalized.at(1).toMap() == QVariantMap{{"kind", "spacer"}});
    CHECK(normalized.at(2).toMap().value("hidden").toBool());
    CHECK(registry.normalize("toolbar", rows, false).size() == 2);
    const auto appended = registry.normalize("toolbar", {QVariantMap{{"kind", "action"}, {"id", "toolbar.pull"}}}, true);
    REQUIRE(appended.size() == 2);
    CHECK(appended.last().toMap().value("kind") == "spacer");
    const auto defaults = registry.layout("toolbar");
    REQUIRE(defaults.size() == 9);
    CHECK(defaults.at(5).toMap().value("kind") == "spacer");
}

TEST_CASE("A failed workspace layout write stays visible and can be retried", "[desktop][layouts][session]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto repo = makeRepository(dir);
    const auto database = gf::desktop::qStringToPath(dir.filePath("session.db"));
    QString one;
    {
        AppBootstrap app(database);
        app.initialize();
        one = makeWorkspace(app, "One", registerRepository(app, repo));
    }
    {
        AppBootstrap app(database);
        app.initialize();
        WorkspaceStore store{app};
        auto& session = app.workspaceSessionViewModel();
        auto* layouts = session.layoutCoordinator();
        session.openWorkspace(one);
        REQUIRE(session.waitForIdle());
        session.flushSessionState();
        RawSettings raw(database);
        REQUIRE(raw.connection.execute(
            "CREATE TRIGGER reject_sessions BEFORE UPDATE ON workspace_sessions "
            "BEGIN SELECT RAISE(ABORT, 'rejected'); END;"));
        REQUIRE(layouts->apply("review"));
        CHECK(session.dockLayout()->diffPosition() == "right"); // applied in memory at once
        session.flushSessionState();
        CHECK(layouts->saveError() == QStringLiteral("Could not save the workspace layout."));
        REQUIRE(raw.connection.execute("DROP TRIGGER reject_sessions;"));
        layouts->retrySave();
        CHECK(layouts->saveError().isEmpty());
        CHECK(store.sections(one).value("diff").toObject().value("mode") == "split");
    }
    {
        // A shared preset applied while the last session is waiting to be written does not cancel that write.
        AppBootstrap app(database);
        app.initialize();
        auto& session = app.workspaceSessionViewModel();
        RawSettings raw(database);
        const auto before = raw.get("internal.session.last");
        session.openRepository("repo", "repo", repo);
        REQUIRE(session.waitForIdle());
        REQUIRE(session.layoutCoordinator()->apply("review"));
        // Written by the session timer, before the bootstrap's final flush.
        CHECK(waitUntil([&] { return raw.get("internal.session.last") != before; }, 3000));
    }
}

TEST_CASE("The preview promises an effect on the open diff only for fields that apply to its file",
          "[desktop][layouts][presets]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto repo = makeRepository(dir);
    AppBootstrap app(":memory:");
    app.initialize();
    auto& session = app.workspaceSessionViewModel();
    auto& settings = app.settingsViewModel();
    auto* layouts = session.layoutCoordinator();
    auto* viewer = session.diffViewer();
    session.openRepository("repo", "repo", repo);
    REQUIRE(session.waitForIdle());

    settings.setDiffSvgPreview(true);
    REQUIRE(layouts->savePreset("Svg", {"diff"}));
    settings.setDiffSvgPreview(false);
    const auto svg = presetId(*layouts, "Svg");

    REQUIRE(viewer->loadDiff(repo, "tracked.txt", "unstaged"));
    REQUIRE(viewer->waitForIdle());
    auto preview = layouts->preview(svg);
    CHECK(hasChange(preview, "svgPreview", "change"));
    CHECK_FALSE(hasChange(preview, "svgPreview", "viewer"));
    CHECK_FALSE(hasChange(preview, "mode", "viewer"));

    REQUIRE(viewer->loadDiff(repo, "icon.svg", "unstaged"));
    REQUIRE(viewer->waitForIdle());
    REQUIRE(viewer->isSvgPreviewable());
    CHECK_FALSE(viewer->isRichPreviewRendered());
    preview = layouts->preview(svg);
    CHECK(hasChange(preview, "svgPreview", "viewer"));
    REQUIRE(layouts->apply(svg));
    CHECK(viewer->isRichPreviewRendered());
}

TEST_CASE("The repository toolbar follows the toolbar profile", "[desktop][layouts][toolbar][qml]")
{
    gf::tests::ensureQtApp();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto repo = makeRepository(dir);
    AppBootstrap app(":memory:");
    app.initialize();
    auto* registry = gf::desktop::ContextActionRegistry::shared();
    REQUIRE(registry);
    // Terminal moves to the centered group, Branch is hidden.
    QVariantList rows;
    for (const auto& item : registry->editorLayout("toolbar"))
    {
        auto row = item.toMap();
        if (row.value("id") == "toolbar.terminal") continue;
        if (row.value("id") == "toolbar.branch") row.insert("hidden", true);
        if (row.value("kind") == "spacer") rows.push_back(QVariantMap{{"kind", "action"}, {"id", "toolbar.terminal"}});
        rows.push_back(row);
    }
    REQUIRE(registry->saveLayout("toolbar", rows));

    QQmlApplicationEngine engine;
    app.registerWithQml(engine);
    engine.load(QUrl::fromLocalFile(gf::desktop::pathToQString(gf::tests::mainQmlPath())));
    REQUIRE_FALSE(engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    REQUIRE(window);
    window->resize(1200, 640);
    window->show();
    REQUIRE(QTest::qWaitForWindowExposed(window));
    auto& session = app.workspaceSessionViewModel();
    session.openRepository("repo", "repo", repo);
    window->setProperty("currentView", QStringLiteral("session"));
    REQUIRE(session.waitForIdle());
    auto* content = window->contentItem();
    const auto slot = [&](const char* id) { return gf::tests::findItemByName(content, QString::fromLatin1(id)); };

    REQUIRE(waitUntil([&] { return slot("toolbarSlot_toolbar.terminal") != nullptr; }));
    CHECK(slot("toolbarSlot_toolbar.terminal")->parentItem()->objectName() == "toolbarCenterGroup");
    CHECK(slot("toolbarSlot_toolbar.plugins")->parentItem()->objectName() == "toolbarEndGroup");
    CHECK(slot("toolbarSlot_toolbar.branch") == nullptr);
    CHECK(slot("toolbarSlot_toolbar.pull")->x() < slot("toolbarSlot_toolbar.terminal")->x());

    // Restoring the shared toolbar brings the button back.
    REQUIRE(registry->resetLayout("toolbar"));
    REQUIRE(waitUntil([&] { return slot("toolbarSlot_toolbar.branch") != nullptr; }));
    CHECK(slot("toolbarSlot_toolbar.terminal")->parentItem()->objectName() == "toolbarEndGroup");

    // A layout that could not be saved stays visible in the tab bar.
    auto* warning = slot("sessionLayoutSaveError");
    REQUIRE(warning);
    CHECK_FALSE(warning->isVisible());
    session.layoutCoordinator()->setSaveError(QStringLiteral("Could not save the workspace layout."));
    CHECK(waitUntil([&] { return warning->isVisible(); }));
    session.layoutCoordinator()->setSaveError({});
}
