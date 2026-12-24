#include <catch2/catch_test_macros.hpp>

#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/tokei_code_stats_adapter.hpp"
#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/i18n/language_manager.hpp"
#include "desktop/theme/theme_palette.hpp"
#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"
#include "desktop/viewmodels/ai_provider_viewmodel.hpp"
#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/viewmodels/local_engine_viewmodel.hpp"
#include "desktop/viewmodels/code_stats_viewmodel.hpp"
#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
#include "desktop/viewmodels/repository_list_model.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "support/fake_settings_store.hpp"
#include "support/qml_window_test_support.hpp"
#include "support/qt_test_app.hpp"

#include <QSignalSpy>
#include <QVariantList>

#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTest>
#include <QTranslator>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

using gf::desktop::AiEvidencePreviewViewModel;
using gf::desktop::AiProviderViewModel;
using gf::desktop::AppBootstrap;
using gf::desktop::LocalEngineViewModel;
using gf::desktop::SettingsViewModel;
using gf::settings::bo::AppLanguage;

namespace
{
    std::filesystem::path qmlViewsDir()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "desktop" / "ui" /
               "qml" / "views";
    }

    /// First item (pre-order) whose "text" property equals `text`: the control comes before its content.
    QQuickItem* findItemByText(QQuickItem* root, const QString& text)
    {
        if (!root)
        {
            return nullptr;
        }
        if (root->property("text").toString() == text)
        {
            return root;
        }
        for (QQuickItem* child : root->childItems())
        {
            if (auto* found = findItemByText(child, text))
            {
                return found;
            }
        }
        return nullptr;
    }

    QQuickItem* findItemByObjectName(QQuickItem* root, const QString& name)
    {
        if (!root)
        {
            return nullptr;
        }
        if (root->objectName() == name)
        {
            return root;
        }
        for (QQuickItem* child : root->childItems())
        {
            if (auto* found = findItemByObjectName(child, name))
            {
                return found;
            }
        }
        return nullptr;
    }

    struct SettingsUiFixture
    {
        struct QtAppGuard
        {
            QtAppGuard() { gf::tests::ensureQtApp(); }
        };

        QtAppGuard qtAppGuard;
        AppBootstrap bootstrap{":memory:"};
        std::unique_ptr<QQmlApplicationEngine> engine;
        QQuickWindow window;
        std::vector<QPointer<QQuickItem>> ownedPages;

        SettingsUiFixture()
        {
            QQuickStyle::setStyle(QStringLiteral("Basic"));
            bootstrap.initialize();
            engine = std::make_unique<QQmlApplicationEngine>();
            bootstrap.registerWithQml(*engine);
            window.resize(760, 480);
            window.show();
        }

        ~SettingsUiFixture()
        {
            window.hide();
            QCoreApplication::processEvents();
            for (auto& page : ownedPages)
            {
                if (page)
                {
                    page->setParentItem(nullptr);
                    delete page.data();
                }
            }
            ownedPages.clear();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
            engine.reset();
        }

        SettingsViewModel& vm() { return bootstrap.settingsViewModel(); }

        /// Creates a page/component with `settingsVm` set and shows it inside the test window.
        QQuickItem* createPage(const char* fileName)
        {
            const QString path = QString::fromStdString((qmlViewsDir() / fileName).string());
            QQmlComponent component(engine.get(), QUrl::fromLocalFile(path));
            INFO("QML errors for " << fileName << ": " << component.errorString().toStdString());
            REQUIRE(component.isReady());

            auto* object = component.createWithInitialProperties(
                {{QStringLiteral("settingsVm"), QVariant::fromValue(static_cast<QObject*>(&vm()))}});
            REQUIRE(object != nullptr);
            auto* item = qobject_cast<QQuickItem*>(object);
            REQUIRE(item != nullptr);
            item->setParentItem(window.contentItem());
            item->setWidth(700);
            item->setHeight(420);
            ownedPages.emplace_back(item);
            return item;
        }

        static void click(QQuickWindow& window, QQuickItem* item)
        {
            REQUIRE(item != nullptr);
            // Layouts are polished (and messages animate in) after the state change that showed the target:
            // aim only once its scene position is stable, or Qt 6.7 clicks where the item used to be.
            const auto centerOf = [item] { return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)); };
            QPointF center = centerOf();
            for (int stableFrames = 0, attempt = 0; stableFrames < 2 && attempt < 50; ++attempt)
            {
                QTest::qWait(16);
                const QPointF now = centerOf();
                stableFrames = (now == center) ? stableFrames + 1 : 0;
                center = now;
            }
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
        }
    };
} // namespace

TEST_CASE("SettingsModal loads with every settings page", "[unit][settings][qml]")
{
    SettingsUiFixture fx;
    const QString path = QString::fromStdString((qmlViewsDir() / "SettingsModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("settingsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.vm()))},
         {QStringLiteral("pluginsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.bootstrap.pluginsViewModel()))}}));
    REQUIRE(modal != nullptr);
    CHECK(modal->property("currentArea").toInt() == 0);
    CHECK(modal->property("areas").toList().size() == 7);
}

TEST_CASE("Settings Terminal page turns history saving off and changes the limit", "[unit][settings][qml]")
{
    SettingsUiFixture fx;
    auto* page = fx.createPage("SettingsTerminalPage.qml");
    // The whole page on screen: the controls are clicked where they really are
    fx.window.resize(760, 2000);
    page->setHeight(1950);
    auto& terminalVm = fx.bootstrap.terminalViewModel();
    CHECK(fx.vm().terminalHistoryEnabled());
    CHECK(terminalVm.historyPersistenceEnabled());

    auto* enabledCheck = gf::tests::findItemByName(page, QStringLiteral("terminalHistoryEnabledCheck"));
    REQUIRE(enabledCheck != nullptr);
    SettingsUiFixture::click(fx.window, enabledCheck);
    CHECK_FALSE(fx.vm().terminalHistoryEnabled());
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->terminal.historyEnabled);
    CHECK_FALSE(terminalVm.historyPersistenceEnabled());

    SettingsUiFixture::click(fx.window, enabledCheck);
    CHECK(terminalVm.historyPersistenceEnabled());

    auto* unlimited = findItemByText(page, QStringLiteral("Unlimited"));
    REQUIRE(unlimited != nullptr);
    SettingsUiFixture::click(fx.window, unlimited);
    CHECK(fx.vm().terminalHistoryMaxEntries() == 0);
    CHECK(fx.bootstrap.settingsService().loadAll()->terminal.historyMaxEntries == 0);
}

TEST_CASE("Settings Terminal page edits opening, shell, appearance and behaviour", "[unit][settings][qml][terminal]")
{
    SettingsUiFixture fx;
    auto* page = fx.createPage("SettingsTerminalPage.qml");
    // The whole page on screen: the controls are clicked where they really are
    fx.window.resize(760, 2000);
    page->setHeight(1950);
    auto& terminalVm = fx.bootstrap.terminalViewModel();
    const auto stored = [&fx] { return fx.bootstrap.settingsService().loadAll()->terminal; };

    // Opening
    auto* asLastTime = findItemByText(page, QStringLiteral("As last time"));
    REQUIRE(asLastTime != nullptr);
    SettingsUiFixture::click(fx.window, asLastTime);
    CHECK(fx.vm().terminalStartupMode() == QStringLiteral("restore"));
    CHECK(stored().startupMode == gf::settings::bo::TerminalStartupMode::Restore);

    auto* openOnRepo = gf::tests::findItemByName(page, QStringLiteral("terminalOpenOnRepositoryCheck"));
    REQUIRE(openOnRepo != nullptr);
    SettingsUiFixture::click(fx.window, openOnRepo);
    CHECK(stored().openOnRepositoryOpen);

    // Shell: "Automatic" first, then the shells detected here
    auto* shellControl = gf::tests::findItemByName(page, QStringLiteral("terminalDefaultShellControl"));
    REQUIRE(shellControl != nullptr);
    const auto shellOptions = shellControl->property("options").toList();
    REQUIRE(shellOptions.size() == terminalVm.availableShells().size() + 1);
    CHECK(shellOptions.front().toMap().value(QStringLiteral("value")).toString().isEmpty());

    // Numbers are clamped when editing ends and reach the terminal at once
    const auto commitField = [page](const char* name, const QString& text)
    {
        auto* field = gf::tests::findItemByName(page, QString::fromLatin1(name));
        REQUIRE(field != nullptr);
        field->setProperty("text", text);
        QMetaObject::invokeMethod(field, "editingFinished");
        return field;
    };
    auto* fontField = commitField("terminalFontSizeField", QStringLiteral("16"));
    CHECK(fx.vm().terminalFontSize() == 16);
    CHECK(terminalVm.fontSize() == 16);
    commitField("terminalFontSizeField", QStringLiteral("99"));
    CHECK(fx.vm().terminalFontSize() == gf::settings::bo::kMaxTerminalFontSize);
    CHECK(fontField->property("text").toString() == QString::number(gf::settings::bo::kMaxTerminalFontSize));
    commitField("terminalScrollbackField", QStringLiteral("20000"));
    CHECK(stored().scrollbackLines == 20000);
    CHECK(terminalVm.activeOutputModel()->maxLines() > 0);

    // Behaviour
    auto* pagerCheck = gf::tests::findItemByName(page, QStringLiteral("terminalPagerEnabledCheck"));
    REQUIRE(pagerCheck != nullptr);
    SettingsUiFixture::click(fx.window, pagerCheck);
    CHECK_FALSE(stored().pagerEnabled);
    commitField("terminalPagerThresholdField", QStringLiteral("100"));
    CHECK(stored().pagerThreshold == 100);

    auto* smartEnter = gf::tests::findItemByName(page, QStringLiteral("terminalSmartEnterCheck"));
    REQUIRE(smartEnter != nullptr);
    SettingsUiFixture::click(fx.window, smartEnter);
    CHECK_FALSE(stored().smartEnter);
    CHECK_FALSE(terminalVm.needsContinuation(QStringLiteral("echo \\")));

    auto* suggestions = gf::tests::findItemByName(page, QStringLiteral("terminalInlineSuggestionsCheck"));
    REQUIRE(suggestions != nullptr);
    SettingsUiFixture::click(fx.window, suggestions);
    CHECK_FALSE(stored().inlineSuggestions);
}

TEST_CASE("SettingsModal opens the Plugins page and renders distinct searchable cards", "[unit][settings][qml][plugins]")
{
    SettingsUiFixture fx;
    const QString path = QString::fromStdString((qmlViewsDir() / "SettingsModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("settingsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.vm()))},
         {QStringLiteral("pluginsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.bootstrap.pluginsViewModel()))},
         {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
    REQUIRE(modal != nullptr);

    QMetaObject::invokeMethod(modal.get(), "openArea", Q_ARG(QVariant, QStringLiteral("plugins")));
    CHECK(modal->property("currentArea").toInt() == 5);

    QQuickItem* searchField = nullptr;
    QQuickItem* searchBtn = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        searchField = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginsSearchField"));
        searchBtn = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginsSearchButton"));
        return searchField != nullptr && searchBtn != nullptr
            && gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginCard_tokei")) != nullptr
            && gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginCard_gitleaks")) != nullptr
            && gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginCard_git-cliff")) != nullptr
            && gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginCard_ripgrep")) != nullptr;
    }));

    // Live search filters down to matching card only
    searchField->setProperty("text", QStringLiteral("gitleaks"));
    REQUIRE(gf::tests::waitUntil([&]()
    {
        return gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginCard_gitleaks")) != nullptr
            && gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginCard_tokei")) == nullptr;
    }));

    // Clearing search restores all cards and Configure drawer expands on click
    searchField->setProperty("text", QStringLiteral(""));
    QQuickItem* configBtn = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        configBtn = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginConfigureBtn_tokei"));
        return configBtn != nullptr && configBtn->width() > 0 && configBtn->height() > 0;
    }));
    QTest::qWait(50);
    QQuickItem* drawer = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("pluginConfigDrawer_tokei"));
    REQUIRE(drawer != nullptr);
    CHECK_FALSE(drawer->isVisible());
    QMetaObject::invokeMethod(configBtn, "clicked");
    REQUIRE(gf::tests::waitUntil([&]() { return drawer->isVisible(); }));

    // Switching language at runtime refreshes PluginsViewModel so cached Core messages re-translate
    QSignalSpy pluginsSpy(&fx.bootstrap.pluginsViewModel(), SIGNAL(pluginsChanged()));
    fx.vm().setLanguage(QStringLiteral("it"));
    CHECK(pluginsSpy.count() >= 1);
    fx.vm().setLanguage(QStringLiteral("en"));
    CHECK(pluginsSpy.count() >= 2);
}

TEST_CASE("All official plugin modals load cleanly with their ViewModels", "[unit][plugins][qml]")
{
    SettingsUiFixture fx;

    auto verifyModal = [&](const char* fileName, const QString& vmProp, QObject* vmPtr)
    {
        const QString path = QString::fromStdString((qmlViewsDir() / fileName).string());
        QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
        INFO("QML errors for " << fileName << ": " << component.errorString().toStdString());
        REQUIRE(component.isReady());

        std::unique_ptr<QObject> modal(component.createWithInitialProperties(
            {{vmProp, QVariant::fromValue(vmPtr)},
             {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
        REQUIRE(modal != nullptr);
    };

    verifyModal("CodeStatsModal.qml", QStringLiteral("codeStatsVm"), &fx.bootstrap.codeStatsViewModel());
    verifyModal("SecretScanModal.qml", QStringLiteral("secretScanVm"), &fx.bootstrap.secretScanViewModel());
    verifyModal("CodeSearchModal.qml", QStringLiteral("codeSearchVm"), &fx.bootstrap.codeSearchViewModel());
    verifyModal("HistoryRewriteModal.qml", QStringLiteral("historyRewriteVm"),
                &fx.bootstrap.historyRewriteViewModel());

    // ChangelogModal uses a virtualized ListView (changelogListView) for large Markdown changelogs
    {
        const QString path = QString::fromStdString((qmlViewsDir() / "ChangelogModal.qml").string());
        QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
        INFO("QML errors for ChangelogModal.qml: " << component.errorString().toStdString());
        REQUIRE(component.isReady());
        std::unique_ptr<QObject> modal(component.createWithInitialProperties(
            {{QStringLiteral("changelogVm"), QVariant::fromValue(static_cast<QObject*>(&fx.bootstrap.changelogViewModel()))},
             {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
        REQUIRE(modal != nullptr);
        CHECK(modal->findChild<QQuickItem*>(QStringLiteral("changelogListView")) != nullptr);
    }
}

TEST_CASE("A settings page taller than the dialog scrolls inside it", "[unit][settings][qml]")
{
    // The Commits page outgrew the dialog: without a scrolling host its rows were squeezed together and
    // drawn past the dialog
    SettingsUiFixture fx;
    const QString path = QString::fromStdString((qmlViewsDir() / "SettingsModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("settingsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.vm()))},
         {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
    REQUIRE(modal != nullptr);
    QMetaObject::invokeMethod(modal.get(), "openArea", Q_ARG(QVariant, QStringLiteral("commits")));

    QQuickItem* flick = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        flick = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("settingsPageFlick"));
        return flick != nullptr && flick->height() > 0 && flick->property("contentHeight").toReal() > 0;
    }));
    QTest::qWait(100);
    CHECK(flick->clip());
    // The page keeps its natural height (no squeezed rows) and the rest is reached by scrolling
    CHECK(flick->property("contentHeight").toReal() > flick->height());
    CHECK(flick->property("interactive").toBool());
}

TEST_CASE("Settings General page changes and persists the language", "[unit][settings][qml][i18n]")
{
    SettingsUiFixture fx;
    auto* page = fx.createPage("SettingsGeneralPage.qml");
    REQUIRE(fx.bootstrap.languageManager() != nullptr);

    auto* italian = findItemByText(page, QStringLiteral("Italiano"));
    REQUIRE(italian != nullptr);
    CHECK(findItemByText(page, QStringLiteral("English")) != nullptr);

    SettingsUiFixture::click(fx.window, italian);

    CHECK(fx.vm().language() == QStringLiteral("it"));
    CHECK(fx.bootstrap.languageManager()->currentLanguage() == AppLanguage::Italian);
    CHECK(fx.bootstrap.settingsService().loadAll()->language == AppLanguage::Italian);

    SettingsUiFixture::click(fx.window, findItemByText(page, QStringLiteral("English")));
    CHECK(fx.vm().language() == QStringLiteral("en"));
    CHECK(fx.bootstrap.languageManager()->currentLanguage() == AppLanguage::English);
}

TEST_CASE("AI messages already on screen follow a language change", "[unit][settings][i18n][ai]")
{
    SettingsUiFixture fx;
    fx.vm().setAiEnabled(true);
    auto& engine = fx.bootstrap.localEngineViewModel();
    auto& provider = fx.bootstrap.aiProviderViewModel();
    auto& preview = fx.bootstrap.aiEvidenceViewModel();

    // One message per view model, produced in English: a model download that cannot write its folder (offline: it
    // fails before any request), a key removal, a refused preview. The bootstrap's AI root for ":memory:" is this one.
    const std::filesystem::path partial = std::filesystem::temp_directory_path() / "git-flux-ai-test" / "models" / ".partial";
    std::filesystem::remove_all(partial);
    std::filesystem::create_directories(partial.parent_path());
    std::ofstream(partial) << "not a folder";
    REQUIRE(engine.installModel());
    REQUIRE(QTest::qWaitFor([&engine] { return engine.installing().isEmpty(); }, 5000));
    std::filesystem::remove(partial);
    provider.removeKey();
    REQUIRE_FALSE(preview.open({}, QStringLiteral("repo")));
    const QString engineEn = engine.error();
    const QString providerEn = provider.statusText();
    const QString previewEn = preview.errorMessage();
    CHECK(engineEn == QStringLiteral("The file cannot be written to disk."));
    REQUIRE_FALSE(providerEn.isEmpty());
    CHECK(previewEn == QStringLiteral("AI assistance is turned off for this repository."));

    // The test binary does not embed the catalog: load the compiled one, as the bootstrap does from resources
    QTranslator italian;
    REQUIRE(italian.load(QStringLiteral(GF_TEST_TRANSLATIONS_DIR "/git_flux_it.qm")));
    QCoreApplication::installTranslator(&italian);

    QSignalSpy engineChanged(&engine, &LocalEngineViewModel::changed);
    QSignalSpy providerChanged(&provider, &AiProviderViewModel::stateChanged);
    QSignalSpy previewChanged(&preview, &AiEvidencePreviewViewModel::stateChanged);
    fx.vm().setLanguage(QStringLiteral("it"));
    REQUIRE(fx.bootstrap.languageManager()->currentLanguage() == AppLanguage::Italian);

    // Bindings are told, and the same messages now read in Italian
    CHECK(engineChanged.count() >= 1);
    CHECK(providerChanged.count() >= 1);
    CHECK(previewChanged.count() >= 1);
    CHECK(engine.error() ==
          QStringLiteral("Non è possibile scrivere il file su disco."));
    CHECK(provider.statusText() != providerEn);
    CHECK_FALSE(provider.statusText().isEmpty());
    CHECK(preview.errorMessage() == QStringLiteral("L'assistenza AI è disattivata per questo repository."));

    QCoreApplication::removeTranslator(&italian);
    fx.vm().setLanguage(QStringLiteral("en"));
    CHECK(engine.error() == engineEn);
    CHECK(provider.statusText() == providerEn);
    CHECK(preview.errorMessage() == previewEn);
}

TEST_CASE("Settings Appearance page toggles Home columns and keeps one visible", "[unit][settings][qml]")
{
    SettingsUiFixture fx;
    auto* page = fx.createPage("SettingsAppearancePage.qml");

    auto* groups = findItemByText(page, QStringLiteral("Groups"));
    auto* repositories = findItemByText(page, QStringLiteral("Repositories"));
    auto* workspaces = findItemByText(page, QStringLiteral("Workspaces"));
    REQUIRE(groups != nullptr);
    REQUIRE(repositories != nullptr);
    REQUIRE(workspaces != nullptr);
    CHECK(groups->property("checked").toBool());

    SettingsUiFixture::click(fx.window, groups);
    CHECK_FALSE(fx.vm().showGroups());
    CHECK_FALSE(groups->property("checked").toBool());
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->showGroups);

    SettingsUiFixture::click(fx.window, repositories);
    CHECK_FALSE(fx.vm().showRepositories());

    // The last visible column cannot be hidden: the checkbox snaps back.
    SettingsUiFixture::click(fx.window, workspaces);
    CHECK(fx.vm().showWorkspaces());
    CHECK(workspaces->property("checked").toBool());
    CHECK_FALSE(fx.vm().lastError().isEmpty());

    // Changes made elsewhere (e.g. from the Home top bar) are reflected in the page.
    fx.vm().setShowGroups(true);
    CHECK(groups->property("checked").toBool());
}

TEST_CASE("Settings Commits page selects the multi-commit selection scope", "[unit][settings][qml]")
{
    SettingsUiFixture fx;
    auto* page = fx.createPage("SettingsCommitsPage.qml");
    auto* single = findItemByText(page, QStringLiteral("Single branch"));
    auto* cross = findItemByText(page, QStringLiteral("Cross-branch"));
    REQUIRE(single != nullptr);
    REQUIRE(cross != nullptr);

    // The current value is visibly marked as selected.
    CHECK(single->property("selected").toBool());
    CHECK_FALSE(cross->property("selected").toBool());

    SettingsUiFixture::click(fx.window, cross);
    CHECK(fx.vm().multiSelectScope() == QStringLiteral("cross_branch"));
    CHECK(cross->property("selected").toBool());
    CHECK_FALSE(single->property("selected").toBool());
    CHECK(fx.bootstrap.workspaceSessionViewModel().branchManager()->allowCrossBranchMultiSelect());

    SettingsUiFixture::click(fx.window, single);
    CHECK(fx.vm().multiSelectScope() == QStringLiteral("single_branch"));
    CHECK(single->property("selected").toBool());
    CHECK_FALSE(fx.bootstrap.workspaceSessionViewModel().branchManager()->allowCrossBranchMultiSelect());
}

TEST_CASE("Settings Commits page toggles inline commit description", "[unit][settings][qml][commits]")
{
    SettingsUiFixture fx;
    fx.window.resize(760, 800);
    auto* page = fx.createPage("SettingsCommitsPage.qml");
    page->setHeight(760);

    auto* check = findItemByObjectName(page, QStringLiteral("showInlineCommitDescriptionCheck"));
    REQUIRE(check != nullptr);
    CHECK_FALSE(check->property("checked").toBool());
    CHECK_FALSE(fx.vm().showInlineCommitDescription());

    SettingsUiFixture::click(fx.window, check);
    CHECK(fx.vm().showInlineCommitDescription());
    CHECK(fx.bootstrap.settingsService().loadAll()->showInlineCommitDescription);

    SettingsUiFixture::click(fx.window, check);
    CHECK_FALSE(fx.vm().showInlineCommitDescription());
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->showInlineCommitDescription);
}

TEST_CASE("Settings Commits page edits the custom avatar e-mail addresses", "[unit][settings][qml][avatar]")
{
    SettingsUiFixture fx;
    fx.window.resize(760, 1400);
    auto* page = fx.createPage("SettingsCommitsPage.qml");
    page->setHeight(1350);

    auto* field = findItemByObjectName(page, QStringLiteral("customAvatarEmailsField"));
    auto* remove = findItemByObjectName(page, QStringLiteral("customAvatarRemoveButton"));
    REQUIRE(field != nullptr);
    REQUIRE(remove != nullptr);
    REQUIRE(findItemByObjectName(page, QStringLiteral("customAvatarChooseButton")) != nullptr);
    CHECK_FALSE(remove->isVisible()); // no image chosen yet

    // The setting shows in the field
    fx.vm().setCustomAvatarEmails({QStringLiteral("me@example.com"), QStringLiteral("*@company.com")});
    CHECK(field->property("text").toString() == QStringLiteral("me@example.com, *@company.com"));

    // Commas, semicolons and spaces all separate the addresses
    field->setProperty("text", QStringLiteral("Me@Work.com; *[bot]*  other@example.com,"));
    QMetaObject::invokeMethod(field, "editingFinished");
    CHECK(fx.vm().customAvatarEmails() == QStringList{QStringLiteral("me@work.com"), QStringLiteral("*[bot]*"),
                                                      QStringLiteral("other@example.com")});
}

TEST_CASE("Settings Commits page sets the diff defaults used by every diff viewer", "[unit][settings][qml]")
{
    SettingsUiFixture fx;
    fx.window.resize(760, 1400);
    auto* page = fx.createPage("SettingsCommitsPage.qml");
    page->setHeight(1350);
    QTest::qWait(50);

    auto& session = fx.bootstrap.workspaceSessionViewModel();
    CHECK(session.diffViewer()->viewMode() == QStringLiteral("split"));
    CHECK(session.commitDiffViewer()->contextLines() == 10);

    SettingsUiFixture::click(fx.window, findItemByText(page, QStringLiteral("Hunk")));
    CHECK(fx.vm().diffDefaultViewMode() == QStringLiteral("hunk"));
    CHECK(session.diffViewer()->viewMode() == QStringLiteral("hunk"));
    CHECK(session.commitDiffViewer()->viewMode() == QStringLiteral("hunk"));

    SettingsUiFixture::click(fx.window, findItemByText(page, QStringLiteral("25")));
    CHECK(fx.vm().diffDefaultContextLines() == 25);
    CHECK(session.commitDiffViewer()->defaultContextLines() == 25);
    CHECK(session.commitDiffViewer()->contextLines() == 25);

    // Custom value
    auto* customField = findItemByObjectName(page, QStringLiteral("diffDefaultContextCustomField"));
    REQUIRE(customField != nullptr);
    CHECK_FALSE(customField->isVisible());
    auto* control = findItemByObjectName(page, QStringLiteral("diffDefaultContextControl"));
    REQUIRE(control != nullptr);
    SettingsUiFixture::click(fx.window, findItemByText(control, QStringLiteral("Custom")));
    CHECK(customField->isVisible());
    customField->setProperty("text", QStringLiteral("7"));
    QMetaObject::invokeMethod(page, "applyCustomContext");
    CHECK(fx.vm().diffDefaultContextLines() == 7);
    CHECK(session.diffViewer()->contextLines() == 7);

    SettingsUiFixture::click(fx.window, findItemByObjectName(page, QStringLiteral("diffWrapCodeCheck")));
    CHECK(fx.vm().diffWrapCode());
    CHECK(session.diffViewer()->defaultWrapCode());

    CHECK(fx.vm().diffSidebarSide() == QStringLiteral("left"));
    auto* sideControl = findItemByObjectName(page, QStringLiteral("diffSidebarSideControl"));
    REQUIRE(sideControl != nullptr);
    SettingsUiFixture::click(fx.window, findItemByText(sideControl, QStringLiteral("Right")));
    CHECK(fx.vm().diffSidebarSide() == QStringLiteral("right"));
}

TEST_CASE("Settings Appearance page switches the color theme", "[unit][settings][qml][appearance]")
{
    SettingsUiFixture fx;
    auto& themeManager = fx.bootstrap.themeManager();
    REQUIRE(themeManager.activeThemeId() == QStringLiteral("dark"));

    auto* page = fx.createPage("SettingsAppearancePage.qml");
    auto* dark = findItemByText(page, QStringLiteral("Dark"));
    auto* light = findItemByText(page, QStringLiteral("Light"));
    REQUIRE(dark != nullptr);
    REQUIRE(light != nullptr);
    CHECK(dark->property("selected").toBool());

    SettingsUiFixture::click(fx.window, light);
    CHECK(fx.vm().theme() == QStringLiteral("light"));
    CHECK(light->property("selected").toBool());
    CHECK_FALSE(dark->property("selected").toBool());
    CHECK(themeManager.activeThemeId() == QStringLiteral("light"));
    CHECK_FALSE(themeManager.isDark());
    CHECK(fx.bootstrap.settingsService().loadAll()->theme == gf::settings::bo::AppTheme::Light);

    SettingsUiFixture::click(fx.window, dark);
    CHECK(themeManager.activeThemeId() == QStringLiteral("dark"));
}

TEST_CASE("The settings modal is global and bound to the real SettingsViewModel", "[unit][settings][qml]")
{
    SettingsUiFixture fx;

    const QString path = QString::fromStdString((qmlViewsDir().parent_path() / "main.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);

    auto* modal = window->findChild<QObject*>(QStringLiteral("settingsModal"));
    REQUIRE(modal != nullptr);
    CHECK(modal->property("settingsVm").value<QObject*>() == &fx.vm());
    // The AI page gets the real view models: a binding named like the modal's own property once read itself (null)
    CHECK(modal->property("aiProviderVm").value<QObject*>() == &fx.bootstrap.aiProviderViewModel());
    CHECK(modal->property("localEngineVm").value<QObject*>() == &fx.bootstrap.localEngineViewModel());
    CHECK_FALSE(modal->property("visible").toBool());

    // The Home hub no longer owns a modal of its own.
    auto* dialogs = window->findChild<QObject*>(QStringLiteral("hubDialogs"));
    REQUIRE(dialogs != nullptr);
    CHECK(dialogs->findChild<QObject*>(QStringLiteral("settingsModal")) == nullptr);

    // WorkspaceSessionView is loaded lazily on first session open, not while on the Home.
    CHECK(window->findChild<QObject*>(QStringLiteral("sessionSettingsButton")) == nullptr);
    window->setProperty("currentView", QStringLiteral("session"));

    // The session tab bar exposes a settings button that opens the same modal.
    auto* sessionButton = window->findChild<QObject*>(QStringLiteral("sessionSettingsButton"));
    REQUIRE(sessionButton != nullptr);
    QMetaObject::invokeMethod(sessionButton, "clicked");
    CHECK(modal->property("visible").toBool());
}

TEST_CASE("Settings Shortcuts page turns on multi-digit tab numbers and sets the wait", "[unit][settings][qml]")
{
    SettingsUiFixture fx;
    // The mode sits with the tab shortcuts, no longer in General
    auto* general = fx.createPage("SettingsGeneralPage.qml");
    CHECK(findItemByObjectName(general, QStringLiteral("multiDigitTabNumbersCheck")) == nullptr);
    delete general;

    fx.window.resize(760, 620);
    auto* page = fx.createPage("SettingsShortcutsPage.qml");
    page->setHeight(600);
    QTest::qWait(30);

    // Filter first so the tab-numbers row stays within the visible viewport on compact CI screens (e.g. 1024x768)
    auto* search = findItemByObjectName(page, QStringLiteral("shortcutSearchField"));
    REQUIRE(search != nullptr);
    search->setProperty("text", QStringLiteral("multi-digit"));
    QTest::qWait(30);
    CHECK(page->property("groups").toList().size() == 1);

    auto* check = findItemByObjectName(page, QStringLiteral("multiDigitTabNumbersCheck"));
    auto* delay = findItemByObjectName(page, QStringLiteral("tabNumberDelaySelector"));
    REQUIRE(check != nullptr);
    REQUIRE(delay != nullptr);
    CHECK_FALSE(check->property("checked").toBool());
    CHECK_FALSE(delay->isVisible()); // the wait only matters once the mode is on

    SettingsUiFixture::click(fx.window, check);
    CHECK(fx.vm().multiDigitTabNumbers());
    CHECK(fx.bootstrap.workspaceSessionViewModel().multiDigitTabNumbers());
    QTest::qWait(30);
    REQUIRE(delay->isVisible());

    auto* ms800 = findItemByText(delay, QStringLiteral("800 ms"));
    REQUIRE(ms800 != nullptr);
    SettingsUiFixture::click(fx.window, ms800);
    CHECK(fx.vm().tabNumberDelayMs() == 800);
    CHECK(fx.bootstrap.settingsService().loadAll()->tabNumberDelayMs == 800);

    // The description names the current keys, customizations included
    auto* catalog = fx.engine->singletonInstance<QObject*>(qmlTypeId("GitFlux.Native", 1, 0, "FluxShortcuts"));
    REQUIRE(catalog != nullptr);
    const QString ctrl1 = QKeySequence(QStringLiteral("Ctrl+1")).toString(QKeySequence::NativeText);
    CHECK(page->property("tabNumbersDescription").toString().contains(ctrl1));
    QString error;
    QMetaObject::invokeMethod(catalog, "setKeys", Q_RETURN_ARG(QString, error), Q_ARG(QString, "tabs.goTo1"),
                              Q_ARG(QStringList, QStringList{QStringLiteral("Alt+1")}));
    REQUIRE(error.isEmpty());
    const QString description = page->property("tabNumbersDescription").toString();
    CHECK(description.contains(QKeySequence(QStringLiteral("Alt+1")).toString(QKeySequence::NativeText)));
    CHECK_FALSE(description.contains(ctrl1));
}

namespace
{
    QVariantMap storedShortcuts(SettingsUiFixture& fx)
    {
        return fx.vm().shortcutOverrides();
    }

    QStringList currentKeys(QObject* catalog, const QString& id)
    {
        QStringList keys;
        QMetaObject::invokeMethod(catalog, "editableKeys", Q_RETURN_ARG(QStringList, keys), Q_ARG(QString, id));
        return keys;
    }
} // namespace

TEST_CASE("Settings Shortcuts page records keys and moves a key used by another command",
          "[unit][settings][qml][shortcuts]")
{
    SettingsUiFixture fx;
    fx.window.resize(760, 620);
    auto* page = fx.createPage("SettingsShortcutsPage.qml");
    page->setHeight(600);
    fx.window.requestActivate();
    REQUIRE(QTest::qWaitForWindowExposed(&fx.window));
    QTest::qWait(50);

    // Narrow to "close all" so the target row is always well inside compact CI screens (e.g. 1024x768)
    auto* search = findItemByObjectName(page, QStringLiteral("shortcutSearchField"));
    REQUIRE(search != nullptr);
    search->setProperty("text", QStringLiteral("close all"));
    QTest::qWait(30);

    auto* catalog = fx.engine->singletonInstance<QObject*>(qmlTypeId("GitFlux.Native", 1, 0, "FluxShortcuts"));
    REQUIRE(catalog != nullptr);
    const QString closeAll = QStringLiteral("tabs.closeAll");

    // "+" starts a recording; modifiers alone do not end it, the first real key does
    SettingsUiFixture::click(fx.window, findItemByObjectName(page, QStringLiteral("addKeyButton_tabs.closeAll")));
    QQuickItem* recorder = nullptr;
    REQUIRE(QTest::qWaitFor([&] {
        recorder = findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll"));
        return recorder != nullptr && recorder->hasActiveFocus();
    }, 1000));
    CHECK(recorder->hasActiveFocus());
    QTest::keyPress(&fx.window, Qt::Key_Control, Qt::ControlModifier);
    CHECK(recorder->property("heldModifiers").toString().size() > 0);
    QTest::keyRelease(&fx.window, Qt::Key_Control, Qt::NoModifier);
    QTest::keyClick(&fx.window, Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
    REQUIRE(QTest::qWaitFor([&] { return findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll")) == nullptr; }, 1000));
    CHECK(currentKeys(catalog, closeAll) == QStringList({QStringLiteral("Ctrl+Shift+W"), QStringLiteral("Ctrl+Alt+K")}));
    CHECK(storedShortcuts(fx).value(closeAll).toString() == QStringLiteral(R"(["Ctrl+Shift+W","Ctrl+Alt+K"])"));
    CHECK(fx.bootstrap.settingsService().loadAll()->shortcutOverrides.contains("tabs.closeAll"));
    CHECK(findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll")) == nullptr);

    // A key without Ctrl / Alt / Meta is refused and the recording goes on; Esc cancels it
    SettingsUiFixture::click(fx.window, findItemByObjectName(page, QStringLiteral("addKeyButton_tabs.closeAll")));
    REQUIRE(QTest::qWaitFor([&] {
        auto* rec = findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll"));
        return rec != nullptr && rec->hasActiveFocus();
    }, 1000));
    QTest::keyClick(&fx.window, Qt::Key_J);
    REQUIRE(QTest::qWaitFor([&] { return page->property("messageIsError").toBool(); }, 1000));
    CHECK(page->property("messageIsError").toBool());
    REQUIRE(findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll")) != nullptr);
    QTest::keyClick(&fx.window, Qt::Key_Escape);
    REQUIRE(QTest::qWaitFor([&] { return findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll")) == nullptr; }, 1000));
    CHECK(findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll")) == nullptr);
    CHECK(currentKeys(catalog, closeAll).size() == 2);

    // Ctrl+W belongs to "Close the active tab": the page asks, Replace moves the key
    SettingsUiFixture::click(fx.window, findItemByObjectName(page, QStringLiteral("addKeyButton_tabs.closeAll")));
    REQUIRE(QTest::qWaitFor([&] {
        auto* rec = findItemByObjectName(page, QStringLiteral("keyRecorder_tabs.closeAll"));
        return rec != nullptr && rec->hasActiveFocus();
    }, 1000));
    QTest::keyClick(&fx.window, Qt::Key_W, Qt::ControlModifier);
    REQUIRE(QTest::qWaitFor([&] { return page->property("pendingConflict").toMap().value(QStringLiteral("id")).toString() == closeAll; }, 1000));
    CHECK(page->property("pendingConflict").toMap().value(QStringLiteral("id")).toString() == closeAll);
    CHECK(currentKeys(catalog, closeAll).size() == 2);
    auto* replace = findItemByObjectName(page, QStringLiteral("replaceConflictButton_tabs.closeAll"));
    REQUIRE(replace != nullptr);
    REQUIRE(replace->isVisible());
    SettingsUiFixture::click(fx.window, replace);
    REQUIRE(QTest::qWaitFor([&] { return currentKeys(catalog, closeAll).contains(QStringLiteral("Ctrl+W")); }, 1000));
    CHECK(currentKeys(catalog, closeAll).contains(QStringLiteral("Ctrl+W")));
    CHECK(currentKeys(catalog, QStringLiteral("tabs.closeActive")).isEmpty());

    // Back to the defaults for one command; the other customization (no key for closeActive) stays
    auto* resetAll = findItemByObjectName(page, QStringLiteral("shortcutResetAllButton"));
    REQUIRE(resetAll != nullptr);
    CHECK(resetAll->isEnabled());
    SettingsUiFixture::click(fx.window, findItemByObjectName(page, QStringLiteral("resetKeysButton_tabs.closeAll")));
    REQUIRE(QTest::qWaitFor([&] { return currentKeys(catalog, closeAll) == QStringList{QStringLiteral("Ctrl+Shift+W")}; }, 1000));
    CHECK(currentKeys(catalog, closeAll) == QStringList{QStringLiteral("Ctrl+Shift+W")});
    CHECK(storedShortcuts(fx).keys() == QStringList{QStringLiteral("tabs.closeActive")});

    // "Reset all" asks first; confirming resets everything and closes the dialog
    auto* resetDialog = page->findChild<QObject*>(QStringLiteral("resetAllShortcutsDialog"));
    REQUIRE(resetDialog != nullptr);
    QSignalSpy cancelledSpy(resetDialog, SIGNAL(cancelled()));
    SettingsUiFixture::click(fx.window, resetAll);
    REQUIRE(gf::tests::waitUntil([&] { return resetDialog->property("opened").toBool(); }, 2000));
    auto* confirm = findItemByObjectName(fx.window.contentItem(), QStringLiteral("confirmDialogConfirmButton"));
    REQUIRE(confirm != nullptr);
    SettingsUiFixture::click(fx.window, confirm);
    CHECK(gf::tests::waitUntil([&] { return !resetDialog->property("visible").toBool(); }, 2000));
    CHECK(cancelledSpy.isEmpty());
    CHECK(storedShortcuts(fx).isEmpty());
    CHECK_FALSE(resetAll->isEnabled());
}

TEST_CASE("The shortcut cheat sheet lists the keys and leads to their settings", "[unit][settings][qml][shortcuts]")
{
    SettingsUiFixture fx;

    const QString path = QString::fromStdString((qmlViewsDir().parent_path() / "main.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);

    auto* sheet = window->findChild<QObject*>(QStringLiteral("shortcutCheatSheet"));
    auto* modal = window->findChild<QObject*>(QStringLiteral("settingsModal"));
    REQUIRE(sheet != nullptr);
    REQUIRE(modal != nullptr);
    CHECK(sheet->property("groups").toList().size() == 4);

    QMetaObject::invokeMethod(sheet, "open");
    CHECK(sheet->property("visible").toBool());
    QMetaObject::invokeMethod(sheet, "customizeRequested");
    CHECK_FALSE(sheet->property("visible").toBool());
    CHECK(modal->property("visible").toBool());
    CHECK(modal->property("currentArea").toInt() == 4); // shortcuts
}

TEST_CASE("HistoryRewriteModal picks paths from the history and opens the review", "[unit][plugins][qml][history]")
{
    SettingsUiFixture fx;
    fx.window.resize(1280, 860);

    const auto repo = std::filesystem::temp_directory_path() / "gf_history_modal_qml_test";
    std::filesystem::remove_all(repo);
    std::filesystem::create_directories(repo / "logs");
    std::ofstream(repo / "logs" / "a.log") << "a\n";
    std::ofstream(repo / "logs" / "b.log") << "b\n";
    std::ofstream(repo / "secret.env") << "TOKEN=1\n";
    std::ofstream(repo / "README.md") << "readme\n";
    const std::string git = "git -C \"" + repo.string() + "\" -c user.name=T -c user.email=t@x -c commit.gpgsign=false ";
    REQUIRE(std::system((git + "init -q -b main").c_str()) == 0);
    REQUIRE(std::system((git + "add -A").c_str()) == 0);
    REQUIRE(std::system((git + "commit -q -m one").c_str()) == 0);

    auto& vm = fx.bootstrap.historyRewriteViewModel();
    const QString path = QString::fromStdString((qmlViewsDir() / "HistoryRewriteModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO(component.errorString().toStdString());
    REQUIRE(component.isReady());
    // In the workspace the modal lives in a Loader, a 0x0 item: it must still be centred in the window.
    QQuickItem loaderLike(fx.window.contentItem());
    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("historyRewriteVm"), QVariant::fromValue(static_cast<QObject*>(&vm))},
         {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(&loaderLike))}}));
    REQUIRE(modal != nullptr);

    QMetaObject::invokeMethod(modal.get(), "openForRepository", Q_ARG(QVariant, QString::fromStdString(repo.string())),
                              Q_ARG(QVariant, QStringLiteral("gf_history_modal_qml_test")));
    // The inventory is read on open.
    REQUIRE(gf::tests::waitUntil([&]() { return vm.hasInventory() && !vm.isBusy(); }, 10000));

    const double dialogWidth = modal->property("width").toDouble();
    const double dialogHeight = modal->property("height").toDouble();
    CHECK(dialogWidth == 1080.0);
    CHECK(dialogHeight == 720.0);
    auto* popupItem = qvariant_cast<QQuickItem*>(modal->property("contentItem"));
    REQUIRE(popupItem != nullptr);
    const QPointF topLeft = popupItem->parentItem()->mapToScene(QPointF(0, 0));
    CHECK(std::abs(topLeft.x() - (fx.window.width() - dialogWidth) / 2) < 2.0);
    CHECK(std::abs(topLeft.y() - (fx.window.height() - dialogHeight) / 2) < 2.0);

    QQuickItem* list = nullptr;
    QQuickItem* row = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        list = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("historyPathList"));
        if (list == nullptr || !list->isVisible()) return false;
        QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, 0));
        return row != nullptr && row->width() > 0;
    }));
    CHECK(list->property("count").toInt() == 5); // logs/, logs/a.log, logs/b.log, README.md, secret.env (case-insensitive)

    // Clicking the "logs" folder puts it in the plan.
    const QPointF center = row->mapToScene(QPointF(row->width() / 2, row->height() / 2));
    QTest::mouseClick(&fx.window, Qt::LeftButton, {}, center.toPoint());
    REQUIRE(gf::tests::waitUntil([&]() { return vm.hasPlan(); }));
    CHECK(vm.planState().value(QStringLiteral("paths")).toStringList() == QStringList{QStringLiteral("logs/")});
    auto* nav = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("historyRewriteNav_files"));
    REQUIRE(nav != nullptr);
    // The badge counts files, not entries: the folder holds two.
    CHECK(nav->property("badgeText").toString() == QStringLiteral("2"));

    // In the tree, a double click opens a folder and leaves the selection as it was.
    vm.pathModel()->setViewMode(QStringLiteral("tree"));
    REQUIRE(gf::tests::waitUntil([&]()
    {
        QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, 0));
        return row != nullptr && list->property("count").toInt() == 3;
    }));
    QTest::mouseDClick(&fx.window, Qt::LeftButton, {}, row->mapToScene(QPointF(row->width() / 2, row->height() / 2)).toPoint());
    REQUIRE(gf::tests::waitUntil([&]() { return list->property("count").toInt() == 5; }));
    CHECK(vm.planState().value(QStringLiteral("paths")).toStringList() == QStringList{QStringLiteral("logs/")});
    CHECK(vm.pathModel()->selectedPaths() == QStringList{QStringLiteral("logs/")});

    // Review runs the preflight checks.
    auto* next = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("historyRewriteNextButton"));
    REQUIRE(next != nullptr);
    QMetaObject::invokeMethod(next, "clicked");
    REQUIRE(gf::tests::waitUntil([&]() { return vm.page() == QStringLiteral("review") && vm.hasPreflight(); }, 10000));
    CHECK(vm.canRewrite());

    modal.reset();
    std::filesystem::remove_all(repo);
}

TEST_CASE("HistoryRewriteModal filters paths, applies presets and picks large files", "[unit][plugins][qml][history]")
{
    SettingsUiFixture fx;
    fx.window.resize(1280, 860);

    const auto repo = std::filesystem::temp_directory_path() / "gf_history_modal_filters_qml_test";
    std::filesystem::remove_all(repo);
    std::filesystem::create_directories(repo / "app" / "__pycache__");
    std::ofstream(repo / "app" / "main.py") << "print()\n";
    std::ofstream(repo / "app" / "__pycache__" / "main.pyc") << "x\n";
    {
        std::ofstream big(repo / "big.bin", std::ios::binary);
        for (int i = 0; i < 20000; ++i) big << static_cast<char>((i * 7919) % 251) << static_cast<char>(i % 13);
    }
    std::ofstream(repo / "README.md") << "readme\n";
    const std::string git = "git -C \"" + repo.string() + "\" -c user.name=T -c user.email=t@x -c commit.gpgsign=false ";
    REQUIRE(std::system((git + "init -q -b main").c_str()) == 0);
    REQUIRE(std::system((git + "add -A").c_str()) == 0);
    REQUIRE(std::system((git + "commit -q -m one").c_str()) == 0);
    REQUIRE(std::system((git + "rm -q -r app/__pycache__ big.bin").c_str()) == 0);
    REQUIRE(std::system((git + "commit -q -m two").c_str()) == 0);

    auto& vm = fx.bootstrap.historyRewriteViewModel();
    const QString path = QString::fromStdString((qmlViewsDir() / "HistoryRewriteModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO(component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("historyRewriteVm"), QVariant::fromValue(static_cast<QObject*>(&vm))},
         {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
    REQUIRE(modal != nullptr);
    QMetaObject::invokeMethod(modal.get(), "openForRepository", Q_ARG(QVariant, QString::fromStdString(repo.string())),
                              Q_ARG(QVariant, QStringLiteral("gf_history_modal_filters_qml_test")));
    REQUIRE(gf::tests::waitUntil([&]() { return vm.hasInventory() && !vm.isBusy(); }, 10000));
    auto* content = fx.window.contentItem();
    const auto find = [content](const char* name) { return gf::tests::findItemByName(content, QString::fromUtf8(name)); };
    const auto click = [](QQuickItem* item) { QMetaObject::invokeMethod(item, "clicked"); };

    // A folder still in HEAD tells how many of its files are gone.
    auto* paths = vm.pathModel();
    paths->setViewMode(QStringLiteral("tree"));
    QQuickItem* info = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        info = find("historyPathFolderInfo");
        return info != nullptr && info->isVisible();
    }));
    CHECK(info->property("text").toString().startsWith(QStringLiteral("2 files, 1 deleted")));

    // Only what is gone from HEAD, then select all of it: the plan follows.
    paths->setStatusFilter(QStringLiteral("historyOnly"));
    auto* shown = find("historyPathVisibleCount");
    REQUIRE(shown != nullptr);
    REQUIRE(gf::tests::waitUntil([&]() { return shown->isVisible(); }));
    CHECK(shown->property("text").toString() == QStringLiteral("2 of 4 files shown"));
    auto* selectShown = find("historyPathSelectVisible");
    REQUIRE(selectShown != nullptr);
    click(selectShown);
    CHECK(vm.planState().value(QStringLiteral("paths")).toStringList()
          == QStringList({QStringLiteral("app/__pycache__/"), QStringLiteral("big.bin")}));
    auto* clearFilters = find("historyPathClearFilters");
    REQUIRE(clearFilters != nullptr);
    CHECK(clearFilters->isVisible());
    click(clearFilters);
    CHECK_FALSE(paths->filtersActive());
    paths->clearSelection();
    QMetaObject::invokeMethod(modal.get(), "applyFiles");
    CHECK_FALSE(vm.hasPlan());

    // Presets: the popup counts what they match; Add puts it in the plan.
    auto* presetsButton = find("historyRewritePresetsButton");
    REQUIRE(presetsButton != nullptr);
    click(presetsButton);
    auto* addPython = static_cast<QQuickItem*>(nullptr);
    REQUIRE(gf::tests::waitUntil([&]()
    {
        addPython = find("historyPresetAdd_python");
        return addPython != nullptr && addPython->isEnabled();
    }));
    click(addPython);
    CHECK(vm.planState().value(QStringLiteral("paths")).toStringList() == QStringList{QStringLiteral("app/__pycache__/")});
    // The popup stays open to add more presets; Escape closes it, not the modal.
    auto* presetsPopup = modal->findChild<QObject*>(QStringLiteral("historyPresetsPopup"));
    REQUIRE(presetsPopup != nullptr);
    QTest::keyClick(&fx.window, Qt::Key_Escape);
    // Closed once its exit transition is over: until then it still takes the clicks.
    REQUIRE(gf::tests::waitUntil([&]() { return !presetsPopup->property("visible").toBool(); }));
    CHECK(modal->property("visible").toBool());
    paths->clearSelection();
    QMetaObject::invokeMethod(modal.get(), "applyFiles");

    // Large files: a checked file joins the selection of Files and Folders; the size limit is its own choice.
    modal->setProperty("section", QStringLiteral("large"));
    vm.largeFileModel()->setMinBlobBytes(1000);
    auto* largePicker = find("historyRewriteLargePicker");
    REQUIRE(largePicker != nullptr);
    QQuickItem* largeList = nullptr;
    QQuickItem* largeRow = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        largeList = gf::tests::findItemByName(largePicker, QStringLiteral("historyPathList"));
        if (largeList == nullptr || !largeList->isVisible()) return false;
        QMetaObject::invokeMethod(largeList, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, largeRow), Q_ARG(int, 0));
        return largeRow != nullptr && largeRow->width() > 0;
    }));
    // The section has just been switched: click once the layout has settled.
    QPointF lastPosition(-1, -1);
    REQUIRE(gf::tests::waitUntil([&]()
    {
        const QPointF position = largeRow->mapToScene(QPointF(0, 0));
        const bool settled = position == lastPosition;
        lastPosition = position;
        if (!settled) QTest::qWait(50);
        return settled;
    }));
    QTest::mouseClick(&fx.window, Qt::LeftButton, {}, largeRow->mapToScene(QPointF(largeRow->width() / 2, largeRow->height() / 2)).toPoint());
    REQUIRE(gf::tests::waitUntil([&]() { return vm.hasPlan(); }));
    CHECK(vm.planState().value(QStringLiteral("paths")).toStringList() == QStringList{QStringLiteral("big.bin")});
    CHECK_FALSE(vm.planState().contains(QStringLiteral("stripBytes")));

    auto* sizeField = find("historyRewriteSizeField");
    auto* stripCheck = find("historyRewriteStripCheck");
    REQUIRE(sizeField != nullptr);
    REQUIRE(stripCheck != nullptr);
    sizeField->setProperty("text", QStringLiteral("1K"));
    REQUIRE(gf::tests::waitUntil([&]() { return stripCheck->isEnabled(); }));
    QTest::mouseClick(&fx.window, Qt::LeftButton, {}, stripCheck->mapToScene(QPointF(10, stripCheck->height() / 2)).toPoint());
    REQUIRE(gf::tests::waitUntil([&]() { return vm.planState().value(QStringLiteral("stripBytes")).toLongLong() == 1024; }));
    QTest::mouseClick(&fx.window, Qt::LeftButton, {}, stripCheck->mapToScene(QPointF(10, stripCheck->height() / 2)).toPoint());
    REQUIRE(gf::tests::waitUntil([&]() { return !vm.planState().contains(QStringLiteral("stripBytes")); }));

    modal.reset();
    std::filesystem::remove_all(repo);
}

namespace
{
    /// Answers every Tokei run with the same report.
    class TokeiReportRunner final : public gf::plugins::ports::IExternalProcessRunner
    {
    public:
        std::expected<gf::plugins::ports::ExternalProcessResult, gf::plugins::ports::ExternalProcessError>
        run(const gf::plugins::ports::ExternalProcessRequest& request, std::stop_token) override
        {
            if (request.arguments.size() == 1 && request.arguments[0] == "--version")
            {
                return gf::plugins::ports::ExternalProcessResult{0, "tokei 13.0.0\n", "", 1};
            }
            return gf::plugins::ports::ExternalProcessResult{0, R"({
                "C++": {"blanks": 1, "code": 90, "comments": 9, "reports": [
                    {"name": "./src/a.cpp", "stats": {"blanks": 1, "code": 60, "comments": 6, "blobs": {}}},
                    {"name": "./src/b.cpp", "stats": {"blanks": 0, "code": 30, "comments": 3, "blobs": {}}}]},
                "QML": {"blanks": 0, "code": 10, "comments": 0, "reports": [
                    {"name": "./ui/Main.qml", "stats": {"blanks": 0, "code": 10, "comments": 0, "blobs": {}}}]}
            })", "", 5};
        }

        std::optional<std::filesystem::path> findExecutableInPath(std::string_view) const override
        {
            return std::nullopt;
        }
    };
} // namespace

TEST_CASE("CodeStatsModal switches views and edits the repository's exclusions", "[unit][plugins][qml][codestats]")
{
    using namespace gf::plugins;
    SettingsUiFixture fx;
    fx.window.resize(1280, 860);

    const auto root = std::filesystem::temp_directory_path() / "gf_code_stats_modal_qml_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "repo");
    std::ofstream(root / "tokei") << "bin";

    bl::OfficialPluginCatalog catalog;
    gf::tests::FakeSettingsStore store;
    TokeiReportRunner runner;
    bl::PluginManagerService manager(catalog, store, runner, bo::PlatformTarget::LinuxX64);
    REQUIRE(manager.recordManagedInstall(bo::kTokeiPluginId, "13.0.0", root / "tokei").has_value());
    bl::TokeiCodeStatsAdapter adapter(runner);
    bl::CodeStatsService service(manager, {&adapter});
    gf::desktop::CodeStatsViewModel vm(service);

    const QString path = QString::fromStdString((qmlViewsDir() / "CodeStatsModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO(component.errorString().toStdString());
    REQUIRE(component.isReady());
    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("codeStatsVm"), QVariant::fromValue(static_cast<QObject*>(&vm))},
         {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
    REQUIRE(modal != nullptr);

    QMetaObject::invokeMethod(modal.get(), "openForRepository",
                              Q_ARG(QVariant, QString::fromStdString((root / "repo").string())),
                              Q_ARG(QVariant, QStringLiteral("Repo")));
    REQUIRE(gf::tests::waitUntil([&]() { return vm.hasReport() && !vm.isAnalyzing(); }, 5000));

    QQuickItem* languages = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        languages = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsLanguageList"));
        return languages != nullptr && languages->isVisible() && languages->property("count").toInt() == 2;
    }));
    auto* banner = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsExclusionBanner"));
    REQUIRE(banner != nullptr);
    CHECK(banner->isVisible());

    // The folder view lists the top folders; the language list hides.
    vm.setViewMode(QStringLiteral("folders"));
    QQuickItem* pathList = nullptr;
    REQUIRE(gf::tests::waitUntil([&]()
    {
        pathList = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsPathList"));
        return pathList != nullptr && pathList->isVisible() && pathList->property("count").toInt() == 2;
    }));
    CHECK_FALSE(languages->isVisible());

    // The exclusions panel adds a pattern of the repository, shown as a chip.
    auto* manage = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsManageExclusions"));
    REQUIRE(manage != nullptr);
    QMetaObject::invokeMethod(manage, "clicked");
    auto* panel = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsExclusionsPanel"));
    REQUIRE(panel != nullptr);
    REQUIRE(gf::tests::waitUntil([&]() { return modal->property("exclusionsOpen").toBool() && panel->isVisible(); }));

    auto* field = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsPatternField"));
    auto* add = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsAddPattern"));
    REQUIRE(field != nullptr);
    REQUIRE(add != nullptr);
    field->setProperty("text", QStringLiteral("/ui/"));
    QMetaObject::invokeMethod(add, "clicked");
    CHECK(vm.repositoryExcludePatterns() == QStringList{QStringLiteral("/ui/")});
    CHECK(field->property("text").toString().isEmpty());

    auto* chips = gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("codeStatsPatternChipRepeater"));
    REQUIRE(chips != nullptr);
    REQUIRE(gf::tests::waitUntil([&]() { return chips->property("count").toInt() == 1; }));

    auto* exclusionsButton = findItemByObjectName(modal->property("footer").value<QQuickItem*>(),
                                                  QStringLiteral("codeStatsExclusionsButton"));
    REQUIRE(exclusionsButton != nullptr);
    CHECK(exclusionsButton->property("text").toString().contains(QStringLiteral("1")));

    // The change runs Tokei again after the pause and the report stays on screen meanwhile.
    REQUIRE(gf::tests::waitUntil([&]() { return !vm.reanalysisPending() && !vm.isAnalyzing(); }, 5000));
    CHECK(vm.hasReport());

    modal.reset();
    std::filesystem::remove_all(root);
}

TEST_CASE("SettingsModal shows the AI area only while AI is enabled", "[unit][settings][qml][ai]")
{
    SettingsUiFixture fx;
    REQUIRE_FALSE(fx.vm().aiEnabled());
    const QString path = QString::fromStdString((qmlViewsDir() / "SettingsModal.qml").string());
    QQmlComponent component(fx.engine.get(), QUrl::fromLocalFile(path));
    INFO("QML errors: " << component.errorString().toStdString());
    REQUIRE(component.isReady());

    std::unique_ptr<QObject> modal(component.createWithInitialProperties(
        {{QStringLiteral("settingsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.vm()))},
         {QStringLiteral("pluginsVm"), QVariant::fromValue(static_cast<QObject*>(&fx.bootstrap.pluginsViewModel()))},
         {QStringLiteral("parent"), QVariant::fromValue(static_cast<QObject*>(fx.window.contentItem()))}}));
    REQUIRE(modal != nullptr);

    const auto areaIds = [&modal]
    {
        QStringList ids;
        for (const auto& area : modal->property("areas").toList())
        {
            ids << area.toMap().value(QStringLiteral("id")).toString();
        }
        return ids;
    };
    const auto aiPageShown = [&fx]
    {
        return gf::tests::findItemByName(fx.window.contentItem(), QStringLiteral("aiDefaultModeControl")) != nullptr;
    };

    // Off: no area, and asking for it directly opens nothing AI-related
    CHECK_FALSE(areaIds().contains(QStringLiteral("ai")));
    QMetaObject::invokeMethod(modal.get(), "openArea", Q_ARG(QVariant, QStringLiteral("ai")));
    CHECK(modal->property("currentArea").toInt() == 0);
    QTest::qWait(50);
    CHECK_FALSE(aiPageShown());

    // On: the area is appended last, so the other areas keep their index
    fx.vm().setAiEnabled(true);
    REQUIRE(areaIds().size() == 8);
    CHECK(areaIds().last() == QStringLiteral("ai"));
    QMetaObject::invokeMethod(modal.get(), "openArea", Q_ARG(QVariant, QStringLiteral("ai")));
    CHECK(modal->property("currentArea").toInt() == 7);
    REQUIRE(gf::tests::waitUntil(aiPageShown));

    // Off again while the AI page is shown: back to General, the AI page is destroyed
    fx.vm().setAiEnabled(false);
    CHECK_FALSE(areaIds().contains(QStringLiteral("ai")));
    CHECK(modal->property("currentArea").toInt() == 0);
    REQUIRE(gf::tests::waitUntil([&] { return !aiPageShown(); }));
}

TEST_CASE("Settings General page turns the AI features on and off", "[unit][settings][qml][ai]")
{
    SettingsUiFixture fx;
    fx.window.resize(760, 800);
    auto* page = fx.createPage("SettingsGeneralPage.qml");
    page->setHeight(760);
    auto* check = findItemByObjectName(page, QStringLiteral("aiEnabledCheck"));
    REQUIRE(check != nullptr);
    CHECK_FALSE(check->property("checked").toBool());

    SettingsUiFixture::click(fx.window, check);
    CHECK(fx.vm().aiEnabled());
    CHECK(fx.bootstrap.settingsService().loadAll()->ai.enabled);

    SettingsUiFixture::click(fx.window, check);
    CHECK_FALSE(fx.vm().aiEnabled());
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->ai.enabled);
}

namespace
{
    void selectAiOption(QQuickWindow& window, QQuickItem* combo, const QString& value)
    {
        REQUIRE(combo != nullptr);
        SettingsUiFixture::click(window, combo);
        auto* choice = findItemByObjectName(window.contentItem(), combo->objectName() + "_" + value);
        REQUIRE(choice != nullptr);
        REQUIRE(gf::tests::waitUntil([&] { return choice->isVisible(); }));
        SettingsUiFixture::click(window, choice);
        REQUIRE(gf::tests::waitUntil([&] { return !choice->isVisible(); }));
    }
}

TEST_CASE("Settings AI page opens on General and links to the engine tabs", "[unit][settings][qml][ai]")
{
    SettingsUiFixture fx;
    fx.vm().setAiEnabled(true);
    auto* page = fx.createPage("SettingsAiPage.qml");
    page->setWidth(530);
    auto* tabs = findItemByObjectName(page, QStringLiteral("aiSettingsTabs"));
    auto* check = findItemByObjectName(page, QStringLiteral("aiQuickGenerateCheck"));
    auto* localLink = findItemByObjectName(page, QStringLiteral("aiSettingsLink_local"));
    auto* providerLink = findItemByObjectName(page, QStringLiteral("aiSettingsLink_provider"));
    auto* provider = findItemByObjectName(page, QStringLiteral("aiProviderSettings"));
    auto* repository = findItemByObjectName(page, QStringLiteral("aiRepositoriesSettings"));
    REQUIRE(tabs != nullptr);
    REQUIRE(check != nullptr);
    REQUIRE(provider != nullptr);
    REQUIRE(repository != nullptr);
    CHECK(tabs->property("currentValue").toString() == QStringLiteral("general"));
    CHECK(check->isVisible());
    CHECK(check->property("checked").toBool());
    CHECK_FALSE(provider->isVisible());
    CHECK_FALSE(repository->isVisible());

    SettingsUiFixture::click(fx.window, check);
    CHECK_FALSE(fx.vm().aiQuickGenerate());
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->aiQuickGenerate);

    SettingsUiFixture::click(fx.window, providerLink);
    CHECK(tabs->property("currentValue").toString() == QStringLiteral("provider"));
    CHECK(provider->isVisible());
    CHECK_FALSE(check->isVisible());
    SettingsUiFixture::click(fx.window, findItemByText(tabs, QStringLiteral("Repository")));
    CHECK(repository->isVisible());
    CHECK_FALSE(provider->isVisible());
    SettingsUiFixture::click(fx.window, findItemByText(tabs, QStringLiteral("General")));
    CHECK(check->isVisible());
    SettingsUiFixture::click(fx.window, localLink);
    CHECK(tabs->property("currentValue").toString() == QStringLiteral("local"));
}

TEST_CASE("Settings AI page sets the default mode and the repository exceptions", "[unit][settings][qml][ai]")
{
    SettingsUiFixture fx;
    fx.vm().setAiEnabled(true);

    gf::desktop::RepositoryListModel repositories;
    gf::repositories::bo::Repository repo;
    repo.id = gf::repositories::bo::RepositoryId("repo_18c4_00ab");
    repo.displayName = "GitFlux";
    repo.localPath = "/projects/GitFlux";
    repositories.setRepositories({repo});

    auto* page = fx.createPage("SettingsAiPage.qml");
    page->setProperty("repositoriesModel", QVariant::fromValue(static_cast<QObject*>(&repositories)));
    page->setProperty("currentTab", QStringLiteral("repositories"));

    auto* defaultControl = findItemByObjectName(page, QStringLiteral("aiDefaultModeControl"));
    REQUIRE(defaultControl != nullptr);
    CHECK(defaultControl->property("currentValue").toString() == QStringLiteral("send_with_confirmation"));
    selectAiOption(fx.window, defaultControl, QStringLiteral("local_only"));
    CHECK(fx.vm().aiDefaultRepositoryMode() == QStringLiteral("local_only"));
    CHECK(fx.bootstrap.settingsService().loadAll()->ai.defaultRepositoryMode
          == gf::ai::bo::AiRepositoryMode::LocalOnly);

    QQuickItem* row = nullptr;
    REQUIRE(gf::tests::waitUntil([&]
    {
        row = findItemByObjectName(page, QStringLiteral("aiRepositoryRow_repo_18c4_00ab"));
        return row != nullptr;
    }));
    auto* exception = findItemByObjectName(row, QStringLiteral("aiRepositoryMode_repo_18c4_00ab"));
    selectAiOption(fx.window, exception, QStringLiteral("disabled"));
    CHECK(fx.vm().aiEffectiveMode(QStringLiteral("repo_18c4_00ab")) == QStringLiteral("disabled"));
    CHECK(fx.bootstrap.settingsService().loadAll()->ai.repositoryModes.at("repo_18c4_00ab")
          == gf::ai::bo::AiRepositoryMode::Disabled);

    selectAiOption(fx.window, exception, {});
    CHECK(fx.vm().aiRepositoryModes().isEmpty());
    CHECK(fx.vm().aiEffectiveMode(QStringLiteral("repo_18c4_00ab")) == QStringLiteral("local_only"));

    REQUIRE(fx.vm().setAiProviderEndpoint(QStringLiteral("http://localhost:11434/v1"), QStringLiteral("test")).isEmpty());
    selectAiOption(fx.window, defaultControl, QStringLiteral("send_without_confirmation"));
    auto* dialog = page->findChild<QObject*>(QStringLiteral("aiUnconfirmedDialog"));
    REQUIRE(dialog != nullptr);
    CHECK(dialog->property("visible").toBool());
    CHECK(defaultControl->property("currentValue").toString() == QStringLiteral("local_only"));
    auto* confirm = dialog->findChild<QQuickItem*>(QStringLiteral("confirmDialogConfirmButton"));
    SettingsUiFixture::click(fx.window, confirm);
    REQUIRE(gf::tests::waitUntil([&] { return fx.vm().aiUnconfirmedDestinationActive(); }));
    CHECK(defaultControl->property("currentValue").toString() == QStringLiteral("send_without_confirmation"));
}

TEST_CASE("Settings AI page stores the provider endpoint and refuses unsafe URLs", "[unit][settings][qml][ai]")
{
    SettingsUiFixture fx;
    fx.vm().setAiEnabled(true);
    fx.window.resize(760, 1400);
    auto* page = fx.createPage("SettingsAiPage.qml");
    page->setHeight(1350);
    page->setProperty("currentTab", QStringLiteral("provider"));

    auto* url = findItemByObjectName(page, QStringLiteral("aiProviderBaseUrl"));
    auto* model = findItemByObjectName(page, QStringLiteral("aiProviderModel"));
    auto* save = findItemByObjectName(page, QStringLiteral("aiProviderSaveEndpoint"));
    auto* error = findItemByObjectName(page, QStringLiteral("aiProviderEndpointError"));
    auto* saveKey = findItemByObjectName(page, QStringLiteral("aiProviderSaveKey"));
    auto* test = findItemByObjectName(page, QStringLiteral("aiProviderTest"));
    REQUIRE(url != nullptr);
    REQUIRE(model != nullptr);
    REQUIRE(save != nullptr);
    REQUIRE(error != nullptr);
    REQUIRE(saveKey != nullptr);
    REQUIRE(test != nullptr);
    CHECK_FALSE(save->isEnabled());
    CHECK_FALSE(test->isEnabled());
    CHECK_FALSE(saveKey->isEnabled());

    url->setProperty("text", QStringLiteral("http://10.0.0.2:11434/v1"));
    model->setProperty("text", QStringLiteral("qwen3:4b"));
    REQUIRE(save->isEnabled());
    SettingsUiFixture::click(fx.window, save);
    CHECK(error->property("text").toString().startsWith(QStringLiteral("Use https://")));
    CHECK(fx.vm().aiProviderBaseUrl().isEmpty());

    url->setProperty("text", QStringLiteral("http://localhost:11434/v1"));
    SettingsUiFixture::click(fx.window, save);
    CHECK(error->property("text").toString().isEmpty());
    CHECK(fx.vm().aiProviderBaseUrl() == QStringLiteral("http://localhost:11434/v1"));
    CHECK(fx.bootstrap.settingsService().loadAll()->aiProvider.model == "qwen3:4b");
    CHECK_FALSE(save->isEnabled());
    CHECK_FALSE(test->isEnabled()); // no AiProviderViewModel on this page: nothing could be sent
}

TEST_CASE("Settings AI page switches provider kind and proposes the provider's URL", "[unit][settings][qml][ai]")
{
    SettingsUiFixture fx;
    fx.vm().setAiEnabled(true);
    fx.window.resize(760, 1400);
    auto* page = fx.createPage("SettingsAiPage.qml");
    page->setHeight(1350);
    page->setProperty("currentTab", QStringLiteral("provider"));

    auto* kind = findItemByObjectName(page, QStringLiteral("aiProviderKind"));
    auto* url = findItemByObjectName(page, QStringLiteral("aiProviderBaseUrl"));
    auto* model = findItemByObjectName(page, QStringLiteral("aiProviderModel"));
    auto* save = findItemByObjectName(page, QStringLiteral("aiProviderSaveEndpoint"));
    auto* intro = findItemByObjectName(page, QStringLiteral("aiProviderIntro"));
    REQUIRE(kind != nullptr);
    REQUIRE(url != nullptr);
    REQUIRE(model != nullptr);
    REQUIRE(save != nullptr);
    REQUIRE(intro != nullptr);
    CHECK(kind->property("currentValue").toString() == QStringLiteral("openai_compatible"));

    selectAiOption(fx.window, kind, QStringLiteral("anthropic"));
    CHECK(kind->property("currentValue").toString() == QStringLiteral("anthropic"));
    CHECK(url->property("text").toString() == QStringLiteral("https://api.anthropic.com/v1"));
    CHECK(intro->property("text").toString().contains(QStringLiteral("/messages")));
    CHECK(fx.vm().aiProviderKind() == QStringLiteral("openai_compatible")); // nothing stored before Save

    // The proposed URL follows the kind until the user types one
    selectAiOption(fx.window, kind, QStringLiteral("gemini"));
    CHECK(url->property("text").toString() == QStringLiteral("https://generativelanguage.googleapis.com/v1beta"));
    url->setProperty("text", QStringLiteral("https://proxy.example.com/gemini"));
    selectAiOption(fx.window, kind, QStringLiteral("openai"));
    CHECK(url->property("text").toString() == QStringLiteral("https://proxy.example.com/gemini"));
    url->setProperty("text", QStringLiteral("https://api.openai.com/v1"));

    model->setProperty("text", QStringLiteral("model-test"));
    REQUIRE(save->isEnabled());
    SettingsUiFixture::click(fx.window, save);
    CHECK(fx.vm().aiProviderKind() == QStringLiteral("openai"));
    const auto stored = fx.bootstrap.settingsService().loadAll()->aiProvider;
    CHECK(stored.kind == gf::ai::bo::ProviderKind::OpenAi);
    CHECK(stored.baseUrl == "https://api.openai.com/v1");
    CHECK_FALSE(save->isEnabled());
}

TEST_CASE("Settings AI page shows the local engine and takes a custom worker", "[unit][settings][qml][ai][local]")
{
    SettingsUiFixture fx;
    fx.vm().setAiEnabled(true);
    std::filesystem::remove_all(std::filesystem::temp_directory_path() / "git-flux-ai-test");
    fx.window.resize(760, 2000);
    auto* page = fx.createPage("SettingsAiPage.qml");
    page->setHeight(1950);
    page->setProperty("currentTab", QStringLiteral("local"));
    auto& engine = fx.bootstrap.localEngineViewModel();
    page->setProperty("localEngineVm", QVariant::fromValue(static_cast<QObject*>(&engine)));
    engine.refresh();

    auto* workerStatus = findItemByObjectName(page, QStringLiteral("aiLocalWorkerStatus"));
    auto* modelStatus = findItemByObjectName(page, QStringLiteral("aiLocalModelStatus"));
    auto* installWorker = findItemByObjectName(page, QStringLiteral("aiLocalInstallWorker"));
    auto* downloadModel = findItemByObjectName(page, QStringLiteral("aiLocalInstallModel"));
    auto* resetWorker = findItemByObjectName(page, QStringLiteral("aiLocalResetWorker"));
    REQUIRE(workerStatus != nullptr);
    REQUIRE(modelStatus != nullptr);
    REQUIRE(installWorker != nullptr);
    REQUIRE(downloadModel != nullptr);
    REQUIRE(resetWorker != nullptr);

    CHECK(modelStatus->property("text").toString().startsWith(QStringLiteral("Model: not installed. Qwen3")));
    CHECK(modelStatus->property("text").toString().contains(QStringLiteral("Apache-2.0")));
    CHECK(downloadModel->isVisible());
    CHECK(installWorker->isVisible() == engine.managedWorkerAvailable());
    CHECK_FALSE(resetWorker->isVisible());

#ifndef _WIN32
    const std::filesystem::path worker = std::filesystem::temp_directory_path() / "git-flux-ai-test-worker";
    std::ofstream(worker) << "#!/bin/sh\n";
    std::filesystem::permissions(worker, std::filesystem::perms::owner_all);
    REQUIRE(fx.vm().setAiLocalWorkerPath(QUrl::fromLocalFile(QString::fromStdString(worker.string())).toString()).isEmpty());
    CHECK(workerStatus->property("text").toString().contains(QString::fromStdString(worker.string())));
    REQUIRE(resetWorker->isVisible());
    SettingsUiFixture::click(fx.window, resetWorker);
    CHECK(fx.vm().aiLocalWorkerPath().isEmpty());
    CHECK(fx.bootstrap.settingsService().loadAll()->aiLocal.workerPath.empty());
    std::filesystem::remove(worker);

    // An earlier release (task 7.9): still used, with an update offered when the catalog has a package here
    const auto older = std::filesystem::temp_directory_path() / "git-flux-ai-test" / "engine" / "0"; // older than any catalog version
    std::filesystem::create_directories(older);
    std::ofstream(older / "gf_llm_worker") << "#!/bin/sh\n";
    engine.refresh();
    CHECK(engine.workerState() == QStringLiteral("outdated"));
    CHECK(engine.workerPath() == QString::fromStdString((older / "gf_llm_worker").string()));
    CHECK(workerStatus->property("text").toString().startsWith(QStringLiteral("Engine: an update is available.")));
    CHECK(installWorker->isVisible() == engine.managedWorkerAvailable());
    CHECK(installWorker->property("text").toString() == QStringLiteral("Update engine"));
    std::filesystem::remove_all(older.parent_path());
    engine.refresh();
    CHECK(engine.workerState() == QStringLiteral("missing"));
    CHECK(installWorker->property("text").toString() == QStringLiteral("Install engine"));
#endif

    // Acceleration (task 7.9): saved, and the status follows the mode and the last run
    auto* gpuControl = findItemByObjectName(page, QStringLiteral("aiLocalGpuControl"));
    auto* gpuStatus = findItemByObjectName(page, QStringLiteral("aiLocalGpuStatus"));
    REQUIRE(gpuControl != nullptr);
    REQUIRE(gpuStatus != nullptr);
    CHECK(gpuControl->property("currentValue").toString() == QStringLiteral("auto"));
    CHECK(gpuStatus->property("text").toString().startsWith(QStringLiteral("Uses a dedicated GPU")));
    CHECK_FALSE(gpuStatus->property("text").toString().contains(QStringLiteral("Last run")));
    CHECK_FALSE(fx.vm().setAiLocalGpu(QStringLiteral("cuda")));
    REQUIRE(fx.vm().setAiLocalGpu(QStringLiteral("off")));
    CHECK(fx.bootstrap.settingsService().loadAll()->aiLocal.gpu == gf::ai::bo::LocalGpuMode::Off);
    CHECK(gpuControl->property("currentValue").toString() == QStringLiteral("off"));
    CHECK(gpuStatus->property("text").toString().startsWith(QStringLiteral("The model always runs on the processor.")));
    {
        const auto state = engine.deviceState();
        const std::scoped_lock lock(state->mutex);
        state->lastDevice = "NVIDIA GeForce RTX 4070 Laptop GPU";
    }
    engine.noteDeviceUsed();
    CHECK(gpuStatus->property("text").toString().endsWith(QStringLiteral("Last run: GPU NVIDIA GeForce RTX 4070 Laptop GPU.")));
    REQUIRE(fx.vm().setAiLocalGpu(QStringLiteral("auto")));
    CHECK_FALSE(fx.bootstrap.settingsService().loadAll()->aiLocal.gpu != gf::ai::bo::LocalGpuMode::Auto);
    {
        const auto state = engine.deviceState();
        const std::scoped_lock lock(state->mutex);
        state->gpuFailed = true;
    }
    engine.noteDeviceUsed();
    CHECK(gpuStatus->property("text").toString().startsWith(QStringLiteral("The GPU failed in this session")));
    // A new choice gives the GPU another chance
    REQUIRE(fx.vm().setAiLocalGpu(QStringLiteral("on")));
    CHECK_FALSE(engine.gpuFailed());
    CHECK(gpuStatus->property("text").toString().startsWith(QStringLiteral("The model always runs on the GPU")));

    const auto model = [page](const QString& id) {
        return findItemByObjectName(page, QStringLiteral("aiLocalModel_") + id);
    };
    const QString small = QStringLiteral("qwen3-1.7b-q8_0");
    const QString medium = QStringLiteral("qwen3-4b-q8_0");
    auto* modelAdvice = findItemByObjectName(page, QStringLiteral("aiLocalModelAdvice"));
    REQUIRE(modelAdvice != nullptr);
    REQUIRE(model(small) != nullptr);
    REQUIRE(model(medium) != nullptr);
    CHECK(model(small)->isVisible());
    CHECK(model(small)->property("selected").toBool());
    CHECK_FALSE(model(small)->property("recommended").toBool()); // no probe answered
    CHECK_FALSE(model(medium)->property("selected").toBool());
    CHECK(modelAdvice->property("text").toString().startsWith(QStringLiteral("Runs on any computer")));
    CHECK(modelAdvice->property("text").toString().contains(QStringLiteral("Qwen3 4B")));
    CHECK_FALSE(engine.chooseModel(QStringLiteral("qwen3-70b")));

    SettingsUiFixture::click(fx.window, model(medium));
    REQUIRE(fx.bootstrap.settingsService().loadAll()->aiLocal.modelId == "qwen3-4b-q8_0");
    REQUIRE(model(medium) != nullptr);
    CHECK(model(medium)->property("selected").toBool());
    CHECK(modelAdvice->property("text").toString().startsWith(QStringLiteral("Writes clearly better messages")));
    CHECK(modelStatus->property("text").toString().startsWith(QStringLiteral("Model: not installed. Qwen3 4B")));
    SettingsUiFixture::click(fx.window, model(small));
    CHECK(fx.bootstrap.settingsService().loadAll()->aiLocal.modelId.empty());
}

TEST_CASE("Settings General page configures auto-fetch scope, presets and custom interval",
          "[unit][settings][qml][autofetch]")
{
    SettingsUiFixture fx;
    auto* page = fx.createPage("SettingsGeneralPage.qml");
    fx.window.resize(760, 1400);
    page->setHeight(1350);

    auto* scopeControl = gf::tests::findItemByName(page, QStringLiteral("autoFetchScopeControl"));
    auto* intervalControl = gf::tests::findItemByName(page, QStringLiteral("autoFetchIntervalControl"));
    auto* customField = gf::tests::findItemByName(page, QStringLiteral("autoFetchCustomIntervalField"));
    auto* applyButton = gf::tests::findItemByName(page, QStringLiteral("autoFetchCustomIntervalApplyButton"));
    REQUIRE(scopeControl != nullptr);
    REQUIRE(intervalControl != nullptr);
    REQUIRE(customField != nullptr);
    REQUIRE(applyButton != nullptr);

    // Default: off -> interval controls are hidden
    CHECK(fx.vm().autoFetchScope() == QStringLiteral("off"));
    CHECK_FALSE(intervalControl->isVisible());

    // Select "Active repository"
    auto* activeRepoBtn = findItemByText(scopeControl, QStringLiteral("Active repository"));
    REQUIRE(activeRepoBtn != nullptr);
    SettingsUiFixture::click(fx.window, activeRepoBtn);
    CHECK(fx.vm().autoFetchScope() == QStringLiteral("active_repository"));
    CHECK(intervalControl->isVisible());
    CHECK_FALSE(customField->isVisible());

    // Select a preset ("15 min")
    auto* preset15 = findItemByText(intervalControl, QStringLiteral("15 min"));
    REQUIRE(preset15 != nullptr);
    SettingsUiFixture::click(fx.window, preset15);
    CHECK(fx.vm().autoFetchIntervalMinutes() == 15);
    CHECK(fx.bootstrap.settingsService().loadAll()->autoFetchIntervalMinutes == 15);

    // Select "Custom" and enter a custom interval (23 minutes)
    auto* customBtn = findItemByText(intervalControl, QStringLiteral("Custom"));
    REQUIRE(customBtn != nullptr);
    SettingsUiFixture::click(fx.window, customBtn);
    CHECK(customField->isVisible());

    customField->setProperty("text", QStringLiteral("23"));
    SettingsUiFixture::click(fx.window, applyButton);
    CHECK(fx.vm().autoFetchIntervalMinutes() == 23);
    CHECK(fx.bootstrap.settingsService().loadAll()->autoFetchIntervalMinutes == 23);
    CHECK(intervalControl->property("currentValue").toString() == QStringLiteral("custom"));
    CHECK(customField->isVisible());

    // Out-of-range custom value is clamped to 1440
    customField->setProperty("text", QStringLiteral("9999"));
    SettingsUiFixture::click(fx.window, applyButton);
    CHECK(fx.vm().autoFetchIntervalMinutes() == 1440);
    CHECK(customField->property("text").toString() == QStringLiteral("1440"));

    // Select "All managed", then turn "Off" again
    auto* allManagedBtn = findItemByText(scopeControl, QStringLiteral("All managed"));
    REQUIRE(allManagedBtn != nullptr);
    SettingsUiFixture::click(fx.window, allManagedBtn);
    CHECK(fx.vm().autoFetchScope() == QStringLiteral("all_managed"));
    CHECK(fx.bootstrap.settingsService().loadAll()->autoFetchScope == gf::settings::bo::AutoFetchScope::AllManaged);

    auto* offBtn = findItemByText(scopeControl, QStringLiteral("Off"));
    REQUIRE(offBtn != nullptr);
    SettingsUiFixture::click(fx.window, offBtn);
    CHECK(fx.vm().autoFetchScope() == QStringLiteral("off"));
    CHECK_FALSE(intervalControl->isVisible());
}
