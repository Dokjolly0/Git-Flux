#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"

#include <QQmlContext>

#include <functional>

namespace
{
    std::filesystem::path qmlViewsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
            / "src" / "desktop" / "ui" / "qml" / "views";
    }

    /// Lets queued completions and QML bindings settle.
    bool waitUntil(const std::function<bool()>& condition, int timeoutMs = 3000)
    {
        QElapsedTimer timer;
        timer.start();
        while (!condition() && timer.elapsed() < timeoutMs)
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return condition();
    }
} // namespace

TEST_CASE (
"EditCommitMessageModal closes once the reword operation completes"
,
"[qml][ui][commits][reword]"
)
 {
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    MockFullGitOps mockOps;
    mockOps.setCommitLog({
        gf::git::bo::GitCommitLogItem{.sha = "c2c2c2c2c2", .subject = "second", .refDecorations = {"HEAD -> main"}},
        gf::git::bo::GitCommitLogItem{.sha = "c1c1c1c1c1", .subject = "first"},
    });
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);

    const auto repo = std::filesystem::temp_directory_path() / "gf-reword-modal";
    std::filesystem::create_directories(repo);
    branchVm.setRepositoryPath(QString::fromStdString(repo.string()));
    REQUIRE(branchVm.waitForIdle());

    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(
                                QString::fromStdString((qmlViewsDir() / "EditCommitMessageModal.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    QQuickWindow window;
    window.resize(900, 640);
    std::unique_ptr<QObject> object(component.createWithInitialProperties(
        {{QStringLiteral("branchManager"), QVariant::fromValue(static_cast<QObject*>(&branchVm))}}));
    REQUIRE(object != nullptr);
    // Popups need a window to attach their overlay to
    object->setParent(window.contentItem());
    object->setProperty("parent", QVariant::fromValue(static_cast<QObject*>(window.contentItem())));
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));

    const QVariantMap commit{
        {QStringLiteral("sha"), QStringLiteral("c1c1c1c1c1")},
        {QStringLiteral("subject"), QStringLiteral("first")},
        {QStringLiteral("body"), QString()},
    };
    QMetaObject::invokeMethod(object.get(), "openForCommit",
                              Q_ARG(QVariant, QVariant(commit)), Q_ARG(QVariant, QVariant(false)));
    REQUIRE(waitUntil([&] { return object->property("visible").toBool(); }));

    auto* subjectField = object->findChild<QObject*>(QStringLiteral("editCommitSubjectField"));
    REQUIRE(subjectField != nullptr);
    subjectField->setProperty("text", QStringLiteral("first (edited)"));

    QSignalSpy finishedSpy(&branchVm, &BranchManagerViewModel::operationFinished);
    QMetaObject::invokeMethod(object.get(), "submit");

    REQUIRE(waitUntil([&] { return finishedSpy.count() > 0; }));
    CHECK(finishedSpy.at(0).at(1).toBool());
    CHECK(mockOps.rewordCalls == 1);

    // The modal must leave the "Saving..." state and close
    CHECK(waitUntil([&] { return !object->property("visible").toBool(); }));
    CHECK_FALSE(object->property("isSaving").toBool());

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}


TEST_CASE (
"FluxBranchOpWatcher reports the outcome of the awaited operation only"
,
"[qml][ui][commits]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitBranchService branchService(mockOps);
    gf::git::bl::GitHistoryService historyService(mockOps);
    gf::git::bl::GitRemoteMergeService remoteMergeService(mockOps);
    BranchManagerViewModel branchVm(branchService, historyService, remoteMergeService);
    const auto repo = std::filesystem::temp_directory_path() / "gf-op-watcher";
    std::filesystem::create_directories(repo);
    branchVm.setRepositoryPath(QString::fromStdString(repo.string()));
    REQUIRE(branchVm.waitForIdle());

    // Used the way the dialogs use it: as a child type of another component
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            id: host
            property var vm: null
            property int successes: 0
            property var failures: []
            readonly property int pending: watcher.pendingOperationId
            function arm(id) { watcher.pendingOperationId = id; }
            FluxBranchOpWatcher {
                id: watcher
                branchManager: host.vm
                onSucceeded: host.successes++
                onFailed: message => host.failures = host.failures.concat([message])
            }
        }
    )", QUrl::fromLocalFile(QString::fromStdString((qmlViewsDir() / "WatcherHost.qml").string())));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> host(component.createWithInitialProperties(
        {{QStringLiteral("vm"), QVariant::fromValue(static_cast<QObject*>(&branchVm))}}));
    REQUIRE(host != nullptr);

    const auto settle = [&]
    {
        REQUIRE(branchVm.waitForIdle());
        waitUntil([] { return false; }, 50); // pump queued completions and bindings
    };

    // An operation nobody waits for is ignored
    REQUIRE(branchVm.createTag(QStringLiteral("ignored")));
    settle();
    CHECK(host->property("successes").toInt() == 0);

    // The awaited operation succeeds: reported once, then the watcher disarms
    REQUIRE(branchVm.createTag(QStringLiteral("v1")));
    QMetaObject::invokeMethod(host.get(), "arm", Q_ARG(QVariant, branchVm.lastOperationId()));
    settle();
    CHECK(host->property("successes").toInt() == 1);
    CHECK(host->property("pending").toInt() == 0);

    // A failing operation is reported through `failed` with its message
    REQUIRE(branchVm.rewordCommit(QStringLiteral("c1"), QStringLiteral("   ")));
    QMetaObject::invokeMethod(host.get(), "arm", Q_ARG(QVariant, branchVm.lastOperationId()));
    settle();
    CHECK(host->property("successes").toInt() == 1);
    const auto failures = host->property("failures").toList();
    REQUIRE(failures.size() == 1);
    CHECK_FALSE(failures.at(0).toString().isEmpty());

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}
