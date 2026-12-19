#include <catch2/catch_test_macros.hpp>

#include "core/modules/settings/bl/settings_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "support/fake_settings_store.hpp"
#include "support/qt_test_app.hpp"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QAccessible>
#include <QTest>

#include <atomic>
#include <filesystem>
#include <format>
#include <functional>
#include <fstream>
#include <memory>

using gf::desktop::AiEvidencePreviewViewModel;
using gf::desktop::SettingsViewModel;

namespace
{
    /// Real git, with a count of every command: the preview must run none until the user asks.
    class CountingGit final : public gf::git::ports::IGitCommandExecutor
    {
    public:
        explicit CountingGit(const std::filesystem::path& executable) : inner_(executable) {}

        std::atomic<int> calls{0};
        using IGitCommandExecutor::execute;

        std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
        execute(const gf::git::bo::GitCommand& command, const std::stop_token stopToken) override
        {
            ++calls;
            return inner_.execute(command, stopToken);
        }

    private:
        gf::infra::git::NativeGitCommandExecutor inner_;
    };

    struct PreviewRig
    {
        std::filesystem::path root;
        std::unique_ptr<CountingGit> git;
        gf::tests::FakeSettingsStore store;
        gf::settings::bl::SettingsService service{store};
        SettingsViewModel settings{service};

        PreviewRig()
        {
            gf::tests::ensureQtApp();
            root = std::filesystem::temp_directory_path() / "gf_ai_preview_vm_test";
            std::filesystem::remove_all(root);
            std::filesystem::create_directories(root);
            const auto discovered = gf::infra::git::GitDiscovery::discover();
            REQUIRE(discovered.has_value());
            git = std::make_unique<CountingGit>(discovered->directBinaryPath.empty() ? discovered->discoveredInPath
                                                                                     : discovered->directBinaryPath);
            run({"init", "-q", "-b", "main"});
            run({"config", "user.name", "T"});
            run({"config", "user.email", "t@x"});
            run({"config", "commit.gpgsign", "false"});
            write("src/app.cpp", "int main() { return 0; }\n");
            run({"add", "-A"});
            run({"commit", "-q", "-m", "feat(app): first", "-m", "Body."});
            git->calls = 0;
        }

        ~PreviewRig()
        {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
        }

        void write(const std::string& relative, const std::string& text) const
        {
            const auto path = root / gf::core::utf8ToPath(relative);
            std::filesystem::create_directories(path.parent_path());
            std::ofstream(path, std::ios::binary) << text;
        }

        void run(std::vector<std::string> args) const
        {
            const auto result = git->execute(gf::git::bo::GitCommand{.args = std::move(args), .workingDirectory = root});
            REQUIRE(result.has_value());
            REQUIRE(result->exitCode == 0);
        }

        [[nodiscard]] QString path() const { return gf::desktop::pathToQString(root); }
    };

    bool waitIdle(const AiEvidencePreviewViewModel& vm)
    {
        return QTest::qWaitFor([&vm]() { return !vm.isBuilding(); }, 10000);
    }
} // namespace

TEST_CASE("AI preview runs no git without the switch and the user's request", "[viewmodel][ai]")
{
    PreviewRig rig;
    rig.write("src/app.cpp", "int main() { return 1; }\n");
    rig.run({"add", "-A"});
    rig.git->calls = 0;

    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);
    CHECK_FALSE(vm.aiEnabled());
    CHECK_FALSE(vm.isAvailableFor(QStringLiteral("repo")));
    CHECK_FALSE(vm.open(rig.path(), QStringLiteral("repo")));
    CHECK_FALSE(vm.errorMessage().isEmpty());
    CHECK_FALSE(vm.hasPack());

    // Turning AI on, changing modes and staging more: still nothing until open()
    rig.settings.setAiEnabled(true);
    CHECK(vm.aiEnabled());
    CHECK(vm.isAvailableFor(QStringLiteral("repo")));
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    rig.write("src/more.cpp", "int more = 1;\n");
    vm.markStale();
    vm.refresh();
    QTest::qWait(50);
    CHECK(rig.git->calls == 0);

    // Disabled for this repository: refused without git
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("disabled")));
    CHECK_FALSE(vm.isAvailableFor(QStringLiteral("repo")));
    CHECK_FALSE(vm.open(rig.path(), QStringLiteral("repo")));
    CHECK(rig.git->calls == 0);
}

TEST_CASE("AI preview shows coverage, excerpts, style and the secret state", "[viewmodel][ai]")
{
    PreviewRig rig;
    rig.write("src/app.cpp", "int main()\n{\n    const int answer = 42;\n    return answer;\n}\n");
    rig.write("package-lock.json", "{\"lockfileVersion\": 3}\n");
    rig.write(".env", "TOKEN=abc\n");
    rig.run({"add", "-A"});
    rig.git->calls = 0;
    rig.settings.setAiEnabled(true);

    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(waitIdle(vm));
    INFO(vm.errorMessage().toStdString());
    REQUIRE(vm.hasPack());
    CHECK(rig.git->calls > 0);
    CHECK(vm.stagedFiles() == 3);
    CHECK(vm.evidenceFiles() == 1);
    CHECK(vm.excludedFiles() == 1);
    CHECK(vm.coverageText() == QStringLiteral("3 files staged, 1 with excerpts, 1 metadata only, 1 excluded"));
    CHECK(vm.estimatedTokens() > 0);
    CHECK(vm.estimatedTokens() <= vm.budgetTokens());
    CHECK_FALSE(vm.headerText().contains(QStringLiteral(".env")));
    REQUIRE_FALSE(vm.excerpts().isEmpty());
    CHECK(vm.excerpts().first().toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("answer")));
    // The user sees which file was left out; the model only gets its count
    for (const auto& row : vm.files())
    {
        const auto map = row.toMap();
        if (map.value(QStringLiteral("path")).toString() == QStringLiteral(".env"))
        {
            CHECK(map.value(QStringLiteral("kind")).toString() == QStringLiteral("excluded"));
        }
    }
    CHECK(vm.style().value(QStringLiteral("sampled")).toInt() == 1);
    CHECK(vm.style().value(QStringLiteral("suggestedScope")).toString() == QStringLiteral("app"));
    // Send with confirmation and no Gitleaks: not scanned, not blocked
    CHECK(vm.mode() == QStringLiteral("send_with_confirmation"));
    CHECK(vm.secretState() == QStringLiteral("not_scanned"));
    CHECK(vm.externalSendAllowed());

    // A staging change only marks the preview; the refresh is the user's
    const int callsBefore = rig.git->calls;
    rig.write("src/app.cpp", "int main() { return 7; }\n");
    rig.run({"add", "-A"});
    const int afterAdd = rig.git->calls;
    CHECK(afterAdd == callsBefore + 1);
    vm.markStale();
    CHECK(vm.stale());
    CHECK_FALSE(vm.externalSendAllowed());
    CHECK(rig.git->calls == afterAdd);
    vm.refresh();
    REQUIRE(waitIdle(vm));
    CHECK_FALSE(vm.stale());
    CHECK(vm.excerpts().first().toMap().value(QStringLiteral("text")).toString().contains(QStringLiteral("return 7")));

    // Local only: nothing can leave, no scan needed
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    CHECK(vm.mode() == QStringLiteral("local_only"));
    CHECK(vm.stale()); // the secret check no longer applies: refresh on request
    vm.refresh();
    REQUIRE(waitIdle(vm));
    CHECK(vm.secretState() == QStringLiteral("not_needed"));
    CHECK_FALSE(vm.externalSendAllowed());

    // Switching AI off drops the content at once
    rig.settings.setAiEnabled(false);
    CHECK_FALSE(vm.hasPack());
    CHECK(vm.repositoryPath().isEmpty());
    CHECK(vm.excerpts().isEmpty());
}

TEST_CASE("AI preview reports an empty staging and conflicts in words", "[viewmodel][ai]")
{
    PreviewRig rig;
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(waitIdle(vm));
    CHECK_FALSE(vm.hasPack());
    CHECK(vm.errorMessage().startsWith(QStringLiteral("Nothing is staged")));
    vm.close();
    CHECK(vm.errorMessage().isEmpty());
}

TEST_CASE("Commit AI controls follow repository availability and staging", "[qml][ai]")
{
    gf::tests::ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 400; height: 300; visible: true
    QtObject { id: fakeTree; objectName: "tree"; property int stagedCount: 2 }
    QtObject { id: fakeSession; property string activeRepoPath: "/repo"; property string activeRepoId: "r1"; property var workingTree: fakeTree }
    QtObject {
        id: fakeAi; objectName: "ai"
        property bool aiEnabled: false
        property string blocked: ""
        signal availabilityChanged()
        signal proposalAccepted(string repositoryPath, string subject, string body, bool includeBody)
        function isAvailableFor(id) { return id !== blocked; }
    }
    V.WipCommitBox { objectName: "box"; anchors.fill: parent; sessionVm: fakeSession; aiEvidenceVm: fakeAi } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* ai = window->findChild<QObject*>(QStringLiteral("ai"));
    auto* button = window->findChild<QQuickItem*>(QStringLiteral("aiGenerateButton"));
    auto* menuButton = window->findChild<QQuickItem*>(QStringLiteral("aiGenerateMenuButton"));
    auto* tree = window->findChild<QObject*>(QStringLiteral("tree"));
    REQUIRE(ai != nullptr);
    REQUIRE(menuButton != nullptr);
    REQUIRE(tree != nullptr);
    REQUIRE(button != nullptr);
    CHECK_FALSE(button->isVisible());
    CHECK_FALSE(menuButton->isVisible());

    ai->setProperty("aiEnabled", true);
    CHECK(button->isVisible());
    CHECK(button->isEnabled());
    CHECK(menuButton->isVisible());
    CHECK(menuButton->isEnabled());
    tree->setProperty("stagedCount", 0);
    CHECK_FALSE(button->isEnabled());
    CHECK_FALSE(menuButton->isEnabled());

    ai->setProperty("blocked", QStringLiteral("r1")); // the repository is now Disabled
    QMetaObject::invokeMethod(ai, "availabilityChanged");
    CHECK_FALSE(button->isVisible());
    CHECK_FALSE(menuButton->isVisible());
}

TEST_CASE("The AI preview dialog opens inside the window wherever its owner sits", "[qml][ai]")
{
    PreviewRig rig;
    rig.write("src/app.cpp", "int main()\n{\n    return 3;\n}\n");
    rig.run({"add", "-A"});
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    // As in WipCommitBox: the dialog belongs to an item in the lower right part of the window
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 1200; height: 800; visible: true
    property alias dialog: dialog
    Item { x: 900; y: 600; width: 280; height: 180
        V.AiEvidencePreviewModal { id: dialog; objectName: "dialog" } } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* dialog = window->property("dialog").value<QObject*>();
    REQUIRE(dialog != nullptr);
    dialog->setProperty("previewVm", QVariant::fromValue(static_cast<QObject*>(&vm)));

    QVariant opened;
    QMetaObject::invokeMethod(dialog, "openForRepository", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")));
    REQUIRE(opened.toBool());
    REQUIRE(waitIdle(vm));
    REQUIRE(QTest::qWaitFor([dialog]() { return dialog->property("opened").toBool(); }, 3000));

    auto* content = dialog->property("contentItem").value<QQuickItem*>();
    REQUIRE(content != nullptr);
    const QPointF topLeft = content->mapToScene(QPointF(0, 0));
    const QPointF bottomRight = content->mapToScene(QPointF(content->width(), content->height()));
    INFO("content from " << topLeft.x() << "," << topLeft.y() << " to " << bottomRight.x() << "," << bottomRight.y());
    CHECK(topLeft.x() >= 0);
    CHECK(topLeft.y() >= 0);
    CHECK(bottomRight.x() <= 1200);
    CHECK(bottomRight.y() <= 800);
}

TEST_CASE("The AI preview dialog shows the coverage and closes with AI", "[qml][ai]")
{
    PreviewRig rig;
    rig.write("src/app.cpp", "int main()\n{\n    return 3;\n}\n");
    rig.run({"add", "-A"});
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 900; height: 700; visible: true
    property alias dialog: dialog
    V.AiEvidencePreviewModal { id: dialog; objectName: "dialog" } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* dialog = window->property("dialog").value<QObject*>();
    REQUIRE(dialog != nullptr);
    dialog->setProperty("previewVm", QVariant::fromValue(static_cast<QObject*>(&vm)));

    QVariant opened;
    QMetaObject::invokeMethod(dialog, "openForRepository", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")));
    REQUIRE(opened.toBool());
    REQUIRE(waitIdle(vm));
    REQUIRE(QTest::qWaitFor([dialog]() { return dialog->property("opened").toBool(); }, 3000));
    auto* coverage = window->findChild<QObject*>(QStringLiteral("aiPreviewCoverage"));
    if (!coverage)
    {
        // Popups reparent their content to the overlay
        auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
        REQUIRE(quickWindow != nullptr);
        coverage = quickWindow->contentItem()->findChild<QObject*>(QStringLiteral("aiPreviewCoverage"));
    }
    REQUIRE(coverage != nullptr);
    CHECK(coverage->property("text").toString() == QStringLiteral("1 file staged, 1 with excerpts, 0 metadata only"));

    // No local engine connected: the local button is there and disabled (task 7.5c)
    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(quickWindow != nullptr);
    auto* localButton = quickWindow->contentItem()->findChild<QQuickItem*>(QStringLiteral("aiGenerateLocalButton"));
    REQUIRE(localButton != nullptr);
    CHECK(localButton->isVisible());
    CHECK_FALSE(localButton->isEnabled());

    // Assistive technology (task 7.6): names, roles and the current choice of the segmented control
    const auto accessible = [quickWindow](const char* objectName) -> QAccessibleInterface*
    {
        auto* item = quickWindow->contentItem()->findChild<QQuickItem*>(QString::fromLatin1(objectName));
        return item ? QAccessible::queryAccessibleInterface(item) : nullptr;
    };
    auto* language = accessible("aiLanguageControl");
    REQUIRE(language != nullptr);
    CHECK(language->role() == QAccessible::Grouping);
    CHECK(language->text(QAccessible::Name) == QStringLiteral("Message language"));
    int radios = 0;
    int checked = 0;
    std::function<void(QAccessibleInterface*)> visit = [&](QAccessibleInterface* node)
    {
        for (int i = 0; i < node->childCount(); ++i)
        {
            auto* child = node->child(i);
            if (!child) continue;
            if (child->role() == QAccessible::RadioButton)
            {
                ++radios;
                if (child->state().checked)
                {
                    ++checked;
                    CHECK(child->text(QAccessible::Name) == QStringLiteral("Automatic"));
                }
            }
            visit(child);
        }
    };
    visit(language);
    CHECK(radios == 3);
    CHECK(checked == 1);
    auto* note = accessible("aiNoteField");
    REQUIRE(note != nullptr);
    CHECK(note->role() == QAccessible::EditableText);
    CHECK(note->text(QAccessible::Name) == QStringLiteral("Reason for the change"));
    auto* progress = accessible("aiLocalGenerationProgress");
    REQUIRE(progress != nullptr);
    CHECK(progress->text(QAccessible::Name) == QStringLiteral("Local generation progress"));

    // Keyboard: the note field takes the focus and Tab leaves it for the next control
    auto* noteItem = quickWindow->contentItem()->findChild<QQuickItem*>(QStringLiteral("aiNoteField"));
    REQUIRE(noteItem != nullptr);
    noteItem->forceActiveFocus(Qt::TabFocusReason);
    REQUIRE(noteItem->hasActiveFocus());
    QTest::keyClick(quickWindow, Qt::Key_Tab);
    CHECK_FALSE(noteItem->hasActiveFocus());
    CHECK(quickWindow->activeFocusItem() != nullptr);

    // "Check my draft" (task 7b.1): the action is chosen in the panel, the empty commit box is explained
    auto* generatePanel = quickWindow->contentItem()->findChild<QQuickItem*>(QStringLiteral("aiGeneratePanel"));
    auto* draftSection = quickWindow->contentItem()->findChild<QQuickItem*>(QStringLiteral("aiDraftCheckSection"));
    auto* draftLine = quickWindow->contentItem()->findChild<QQuickItem*>(QStringLiteral("aiDraftToCheck"));
    auto* providerButton = quickWindow->contentItem()->findChild<QQuickItem*>(QStringLiteral("aiGenerateButton"));
    REQUIRE(generatePanel != nullptr);
    REQUIRE(draftSection != nullptr);
    REQUIRE(draftLine != nullptr);
    REQUIRE(providerButton != nullptr);
    CHECK_FALSE(draftSection->isVisible());
    vm.setTask(QStringLiteral("review"));
    CHECK(draftSection->isVisible());
    CHECK(draftLine->property("text").toString().contains(QStringLiteral("write a subject first")));
    CHECK(localButton->property("text").toString() == QStringLiteral("Check locally"));
    CHECK(providerButton->property("text").toString() == QStringLiteral("Check draft..."));
    vm.setCurrentDraft(QStringLiteral("fix(app): return 3"), {});
    CHECK(draftLine->property("text").toString() == QStringLiteral("Draft to check: fix(app): return 3"));
    vm.setTask(QStringLiteral("message"));

    // Local only: the panel stays, with the local engine as the only way; the provider row is gone (a 7.5c fix)
    REQUIRE(rig.settings.setAiRepositoryMode(QStringLiteral("repo"), QStringLiteral("local_only")));
    vm.refresh();
    REQUIRE(waitIdle(vm));
    CHECK(vm.mode() == QStringLiteral("local_only"));
    CHECK(generatePanel->isVisible());
    CHECK(localButton->isVisible());
    CHECK_FALSE(providerButton->isVisible());

    rig.settings.setAiEnabled(false);
    CHECK(QTest::qWaitFor([dialog]() { return !dialog->property("visible").toBool(); }, 3000));
    CHECK_FALSE(vm.hasPack());
}

TEST_CASE("The explain dialog reads the selection only and leaves the diff usable", "[qml][ai][explain]")
{
    PreviewRig rig;
    rig.write("src/app.cpp", "int main()\n{\n    return 3;\n}\n");
    rig.write("tests/app_test.cpp", "CHECK(run() == 3);\n");
    rig.run({"add", "-A"});
    rig.run({"commit", "-q", "-m", "fix(app): return 3"});
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 1200; height: 700; visible: true
    property alias dialog: dialog
    V.AiEvidencePreviewModal { id: dialog; objectName: "dialog" } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* dialog = window->property("dialog").value<QObject*>();
    REQUIRE(dialog != nullptr);
    dialog->setProperty("previewVm", QVariant::fromValue(static_cast<QObject*>(&vm)));

    QString head;
    {
        const auto result = rig.git->execute(gf::git::bo::GitCommand{.args = {"rev-parse", "HEAD"}, .workingDirectory = rig.root});
        REQUIRE(result.has_value());
        head = QString::fromStdString(result->stdoutBytes).trimmed();
    }
    QVariant opened;
    QMetaObject::invokeMethod(dialog, "openForCommit", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")), Q_ARG(QVariant, head));
    REQUIRE(opened.toBool());
    REQUIRE(waitIdle(vm));
    REQUIRE(QTest::qWaitFor([dialog]() { return dialog->property("opened").toBool(); }, 3000));
    // Beside the diff, not over it: not modal, on the right
    CHECK_FALSE(dialog->property("modal").toBool());
    CHECK(dialog->property("title").toString() == QStringLiteral("Explain selection with AI"));
    CHECK(dialog->property("x").toReal() > 300);

    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(quickWindow != nullptr);
    const auto item = [quickWindow](const char* name)
    { return quickWindow->contentItem()->findChild<QQuickItem*>(QString::fromLatin1(name)); };
    REQUIRE(item("aiSelectionText") != nullptr);
    CHECK(item("aiSelectionText")->isVisible());
    CHECK(item("aiSelectionText")->property("text").toString().startsWith(QStringLiteral("Commit %1 against its parent").arg(head.left(7))));
    REQUIRE(item("aiSelectionTests") != nullptr);
    CHECK(item("aiSelectionTests")->property("text").toString()
          == QStringLiteral("Test files added or changed in the selection: tests/app_test.cpp. Not run: GitFlux runs no test."));
    // A selection has one action and sends no note
    CHECK_FALSE(item("aiTaskControl")->isVisible());
    CHECK_FALSE(item("aiNoteField")->isVisible());
    CHECK(item("aiGenerateLocalButton")->property("text").toString() == QStringLiteral("Explain locally"));
    CHECK(item("aiGenerateButton")->property("text").toString() == QStringLiteral("Explain..."));
    CHECK((item("aiParentControl") == nullptr || !item("aiParentControl")->isVisible())); // one parent only

    // The staging view of the same dialog is the usual preview again
    QMetaObject::invokeMethod(dialog, "close");
    REQUIRE(QTest::qWaitFor([dialog]() { return !dialog->property("visible").toBool(); }, 3000));
    rig.write("src/app.cpp", "int main() { return 4; }\n");
    rig.run({"add", "-A"});
    QMetaObject::invokeMethod(dialog, "openForRepository", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")));
    REQUIRE(opened.toBool());
    REQUIRE(waitIdle(vm));
    CHECK(dialog->property("modal").toBool());
    CHECK_FALSE(item("aiSelectionText")->isVisible());
    CHECK(item("aiTaskControl")->isVisible());
}

TEST_CASE("The summary dialog shows the range before any model runs", "[qml][ai][explain][range]")
{
    PreviewRig rig;
    const auto headOf = [&rig]()
    {
        const auto result = rig.git->execute(gf::git::bo::GitCommand{.args = {"rev-parse", "HEAD"}, .workingDirectory = rig.root});
        REQUIRE(result.has_value());
        return QString::fromStdString(result->stdoutBytes).trimmed();
    };
    rig.run({"update-ref", "refs/remotes/origin/main", headOf().toStdString()});
    rig.run({"checkout", "-q", "-b", "feature"});
    rig.write("src/app.cpp", "int main()\n{\n    return 3;\n}\n");
    rig.run({"commit", "-qam", "fix(app): return 3"});
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 1200; height: 700; visible: true
    property alias dialog: dialog
    V.AiEvidencePreviewModal { id: dialog; objectName: "dialog" } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* dialog = window->property("dialog").value<QObject*>();
    REQUIRE(dialog != nullptr);
    dialog->setProperty("previewVm", QVariant::fromValue(static_cast<QObject*>(&vm)));

    QVariant opened;
    QMetaObject::invokeMethod(dialog, "openForRange", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")), Q_ARG(QVariant, QStringLiteral("feature")));
    REQUIRE(opened.toBool());
    REQUIRE(waitIdle(vm));
    REQUIRE(QTest::qWaitFor([dialog]() { return dialog->property("opened").toBool(); }, 3000));
    CHECK_FALSE(dialog->property("modal").toBool());
    CHECK(dialog->property("title").toString() == QStringLiteral("Summarize before push with AI"));

    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(quickWindow != nullptr);
    const auto item = [quickWindow](const char* name)
    { return quickWindow->contentItem()->findChild<QQuickItem*>(QString::fromLatin1(name)); };
    REQUIRE(item("aiSelectionText") != nullptr);
    CHECK(item("aiSelectionText")->property("text").toString().startsWith(QStringLiteral("1 commit of feature after origin/main")));
    // No upstream: said, with what is used instead
    REQUIRE(item("aiRangeUpstream") != nullptr);
    CHECK(item("aiRangeUpstream")->isVisible());
    CHECK(item("aiRangeUpstream")->property("text").toString().startsWith(QStringLiteral("The branch has no upstream")));
    REQUIRE(item("aiRangeCommits") != nullptr);
    CHECK(item("aiRangeCommits")->isVisible());
    CHECK(item("aiRangeCommits")->property("count").toInt() == 1);
    REQUIRE(item("aiRangeBaseControl") != nullptr);
    CHECK(item("aiRangeBaseControl")->isVisible()); // origin/main and main
    CHECK(item("aiGenerateButton")->property("text").toString() == QStringLiteral("Summarize..."));
    CHECK(item("aiGenerateLocalButton")->property("text").toString() == QStringLiteral("Summarize locally"));
    CHECK_FALSE(item("aiTaskControl")->isVisible());
    CHECK_FALSE(item("aiNoteField")->isVisible());
}

TEST_CASE("Assess two commits: the dialog leaves the staging usable and its rows show the highlighted group", "[qml][ai][split]")
{
    PreviewRig rig;
    rig.write("src/app.cpp", "int main()\n{\n    return 3;\n}\n");
    rig.run({"add", "-A"});
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui"
        / "qml" / "views";
    const QString url = QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString();
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 1200; height: 700; visible: true
    property alias dialog: dialog
    property alias files: files
    V.CommitFilesPane { id: files; width: 400; height: 200; isWipSelected: true
        pathFiles: [{ path: "src/app.cpp", isStaged: true, kind: "modified" }, { path: "docs/a.md", isStaged: true, kind: "added" }] }
    V.AiEvidencePreviewModal { id: dialog; objectName: "dialog" } })").arg(url).toUtf8(),
                      QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* dialog = window->property("dialog").value<QObject*>();
    REQUIRE(dialog != nullptr);
    dialog->setProperty("previewVm", QVariant::fromValue(static_cast<QObject*>(&vm)));

    QVariant opened;
    QMetaObject::invokeMethod(dialog, "openForRepository", Q_RETURN_ARG(QVariant, opened), Q_ARG(QVariant, rig.path()),
                              Q_ARG(QVariant, QStringLiteral("repo")));
    REQUIRE(opened.toBool());
    REQUIRE(waitIdle(vm));
    REQUIRE(QTest::qWaitFor([dialog]() { return dialog->property("opened").toBool(); }, 3000));
    CHECK(dialog->property("modal").toBool());

    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(quickWindow != nullptr);
    const auto item = [quickWindow](const char* name)
    { return quickWindow->contentItem()->findChild<QQuickItem*>(QString::fromLatin1(name)); };

    // The action: beside the staging, not modal; one staged file is explained before any model runs
    vm.setTask(QStringLiteral("split"));
    CHECK_FALSE(dialog->property("modal").toBool());
    CHECK(dialog->property("x").toDouble() == 20.0);
    REQUIRE(item("aiSplitIntro") != nullptr);
    CHECK(item("aiSplitIntro")->isVisible());
    CHECK(item("aiSplitIntro")->property("text").toString() == QStringLiteral("A split needs at least two staged files the model may see."));
    CHECK(item("aiGenerateButton")->property("text").toString() == QStringLiteral("Assess..."));
    CHECK(item("aiGenerateLocalButton")->property("text").toString() == QStringLiteral("Assess locally"));
    CHECK_FALSE(item("aiGenerateLocalButton")->isEnabled());
    CHECK(item("aiNoteField")->isVisible()); // the note is part of the content, as for a message

    rig.write("docs/a.md", "# A\n");
    rig.run({"add", "-A"});
    vm.refresh();
    REQUIRE(waitIdle(vm));
    CHECK(item("aiSplitIntro")->property("text").toString().startsWith(QStringLiteral("Proposes whether the staged files")));

    vm.setTask(QStringLiteral("message"));
    CHECK(dialog->property("modal").toBool());

    // A staged row of the list shows a highlighted group without being selected
    auto* files = window->property("files").value<QQuickItem*>();
    REQUIRE(files != nullptr);
    files->setProperty("highlightedPaths", QStringList{QStringLiteral("docs/a.md")});
    QList<QQuickItem*> rows;
    std::function<void(QQuickItem*)> collect = [&](QQuickItem* node)
    {
        for (auto* child : node->childItems())
        {
            if (child->property("isHighlighted").isValid()) rows.append(child);
            collect(child);
        }
    };
    REQUIRE(QTest::qWaitFor([&]() { rows.clear(); collect(files); return rows.size() == 2; }, 3000));
    int highlighted = 0;
    for (auto* row : rows)
    {
        if (row->property("isHighlighted").toBool())
        {
            ++highlighted;
            CHECK_FALSE(row->property("isSelected").toBool());
        }
    }
    CHECK(highlighted == 1);
}

TEST_CASE("A large staging tells how many parts the local engine reads it in", "[viewmodel][ai][digest]")
{
    PreviewRig rig;
    for (int f = 0; f < 8; ++f)
    {
        std::string text;
        for (int block = 0; block < 12; ++block)
        {
            for (int line = 0; line < 12; ++line) text += std::format("int value_{}_{}_{} = compute({}, {});\n", f, block, line, block, line);
            text += "\n\n\n\n\n\n\n\n"; // apart: one hunk per block
        }
        rig.write(std::format("src/part_{}.cpp", f), text);
    }
    rig.run({"add", "-A"});
    rig.settings.setAiEnabled(true);
    AiEvidencePreviewViewModel vm(*rig.git, rig.settings, nullptr);
    REQUIRE(vm.open(rig.path(), QStringLiteral("repo")));
    REQUIRE(waitIdle(vm));
    REQUIRE(vm.hasPack());
    CHECK(vm.localDigestParts() >= 2);
}
