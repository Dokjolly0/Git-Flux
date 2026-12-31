#include "desktop/bootstrap/app_bootstrap.hpp"
#include "desktop/viewmodels/terminal_startup.hpp"
#include "desktop/services/qt_path.hpp"

#include "desktop/qml/context_action_registry.hpp"
#include "desktop/qml/flux_shortcut_catalog.hpp"
#include "desktop/qml/native_qml_types.hpp"
#include "desktop/theme/flux_icon_provider.hpp"
#include "desktop/services/diff_image_provider.hpp"
#include "desktop/services/legacy_settings_importer.hpp"
#include "infrastructure/persistence/sqlite/migrations/schema_migrator.hpp"
#include "infrastructure/git/git_discovery.hpp"

#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QStandardPaths>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QSettings>
#include <QDebug>
#include <stdexcept>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
        QString resolveMonospaceFontFamily()
        {
            const QStringList candidates = {
                QStringLiteral("Cascadia Mono"),
                QStringLiteral("Cascadia Code"),
                QStringLiteral("JetBrains Mono"),
                QStringLiteral("Fira Code"),
                QStringLiteral("Consolas"),
                QStringLiteral("SF Mono"),
                QStringLiteral("Menlo"),
                QStringLiteral("DejaVu Sans Mono"),
                QStringLiteral("Liberation Mono")
            };
            for (const QString& family : candidates)
            {
                if (QFontDatabase::hasFamily(family))
                {
                    return family;
                }
            }
            return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
        }
    } // namespace
    AppBootstrap::AppBootstrap(const std::filesystem::path& databasePath)
        : m_dbPath(databasePath)
    {
    }

    AppBootstrap::~AppBootstrap()
    {
        // Changes are saved a moment after they happen: write what is still pending before the services go
        if (m_workspaceSessionVm)
        {
            m_workspaceSessionVm->flushSessionState();
        }
        if (m_sessionLayoutVm)
        {
            m_sessionLayoutVm->flush();
        }

        // Explicit teardown order (members would otherwise go in reverse declaration order, which destroys
        // the vault, the watcher service and the git executor while view models still have work running):
        // 1. stop the event sources, so no thread calls into what is destroyed next
        if (m_watcherService)
        {
            m_watcherService->setBatchCallback(nullptr);
            m_watcherService->stopAutoFlush();
        }
        if (m_watcherPort)
        {
            m_watcherPort->setEventCallback(nullptr);
            m_watcherPort->stop();
        }
        // 2. the view models, whose destructors wait for their workers (clone, fetch/pull/push with the
        //    HTTPS credential loader that reads m_cryptoVault, token derivation...).
        //    Destroy m_autoFetchService, m_workspaceSessionVm and m_homeHubVm before m_gitProfilesVm because
        //    their httpsCredentialResolver lambdas capture m_gitProfilesVm.get().
        m_autoFetchService.reset();
        m_sessionLayoutVm.reset();
        m_batchOperationsVm.reset();
        m_historyRewriteVm.reset();
        m_codeSearchVm.reset();
        m_changelogVm.reset();
        m_aiExplainVm.reset();
        m_aiEvidenceVm.reset();
        m_localEngineVm.reset();
        m_aiProviderVm.reset();
        m_secretScanVm.reset();
        m_codeStatsVm.reset();
        m_pluginsVm.reset();
        m_workspaceSessionVm.reset();
        m_terminalVm.reset();
        m_quickOpenVm.reset();
        m_homeHubVm.reset();
        m_gitProfilesVm.reset();
        m_settingsVm.reset();
        if (ContextActionRegistry::shared() == m_contextActions.get()) ContextActionRegistry::setShared(nullptr);
        // 3. the rest (services, vault, stores) in reverse declaration order
    }

    void AppBootstrap::initialize()
    {
        if (m_dbPath == ":memory:")
        {
            auto connResult = infra::persistence::sqlite::SqliteConnection::openInMemory();
            if (!connResult)
            {
                throw std::runtime_error(
                    "Unable to open the in-memory SQLite database: " + connResult.error().message);
            }
            m_connection = std::make_unique<infra::persistence::sqlite::SqliteConnection>(std::move(*connResult));
        }
        else
        {
            if (!m_dbPath.parent_path().empty())
            {
                std::filesystem::create_directories(m_dbPath.parent_path());
            }
            auto connResult = infra::persistence::sqlite::SqliteConnection::open(m_dbPath);
            if (!connResult)
            {
                throw std::runtime_error("Unable to open the SQLite database on disk: " + connResult.error().message);
            }
            m_connection = std::make_unique<infra::persistence::sqlite::SqliteConnection>(std::move(*connResult));
        }

        auto migrationResult = infra::persistence::sqlite::SchemaMigrator::migrateToLatest(*m_connection);
        if (!migrationResult)
        {
            throw std::runtime_error(
                "Unable to run the database migrations: " + migrationResult.error().message);
        }

        m_repoStore = std::make_unique<infra::persistence::repositories::SqliteRepositoryStore>(*m_connection);
        m_groupStore = std::make_unique<infra::persistence::groups::SqliteGroupStore>(*m_connection);
        m_workspaceStore = std::make_unique<infra::persistence::workspaces::SqliteWorkspaceStore>(*m_connection);
        m_settingsStore = std::make_unique<infra::persistence::settings::SqliteSettingsStore>(*m_connection);
        m_terminalHistoryStore =
            std::make_unique<infra::persistence::terminal::SqliteTerminalHistoryStore>(*m_connection);

        m_repoService = std::make_unique<repositories::bl::RepositoryService>(*m_repoStore);
        m_groupService = std::make_unique<groups::bl::GroupService>(*m_groupStore, *m_repoStore);
        m_workspaceService = std::make_unique<workspaces::bl::WorkspaceService>(
            *m_workspaceStore, *m_groupStore, *m_repoStore);
        m_settingsService = std::make_unique<settings::bl::SettingsService>(*m_settingsStore);
        prepareSettings();
        m_settingsVm = std::make_unique<SettingsViewModel>(*m_settingsService);
        m_sessionStateService = std::make_unique<session::bl::SessionStateService>(*m_settingsStore);
        m_sessionLayoutVm = std::make_unique<SessionLayoutViewModel>(m_sessionStateService.get());

        auto gitDiscovery = infra::git::GitDiscovery::discover();
        std::filesystem::path gitExe = gitDiscovery
                                           ? (gitDiscovery->directBinaryPath.empty()
                                                  ? gitDiscovery->discoveredInPath
                                                  : gitDiscovery->directBinaryPath)
                                           : "git";

        m_gitExecutablePath = gitExe;
        m_gitExecutor = std::make_unique<infra::git::NativeGitCommandExecutor>(gitExe);
        m_gitOps = std::make_unique<infra::git::NativeRepositoryGitOps>(*m_gitExecutor);
        m_terminalProcessRunner = std::make_unique<infra::terminal::NativeTerminalProcessRunner>(gitExe);
        m_gitCatalogService = std::make_unique<terminal::bl::GitCatalogService>(m_gitExecutor.get());

        m_workingTreeService = std::make_unique<git::bl::GitWorkingTreeService>(*m_gitOps);
        m_stagingService = std::make_unique<git::bl::GitStagingService>(*m_gitOps);
        m_diffService = std::make_unique<git::bl::GitDiffService>(*m_gitOps);
        m_branchService = std::make_unique<git::bl::GitBranchService>(*m_gitOps);
        m_historyService = std::make_unique<git::bl::GitHistoryService>(*m_gitOps);
        m_remoteMergeService = std::make_unique<git::bl::GitRemoteMergeService>(*m_gitOps);
        m_cloneService = std::make_unique<git::bl::GitCloneService>(*m_gitOps, *m_repoService);
        m_stashService = std::make_unique<git::bl::GitStashService>(*m_gitOps);
        m_rebaseService = std::make_unique<git::bl::GitRebaseService>(*m_gitOps);
        m_conflictService = std::make_unique<git::bl::GitConflictService>(*m_gitOps);

        m_watcherPort = std::make_unique<infra::watcher::NativePollingFsWatcher>();
        m_watcherPort->start();

        m_watcherService = std::make_unique<git::bl::GitRepositoryWatcherService>(*m_watcherPort);
        m_watcherService->startAutoFlush();

        m_taskRunner = std::make_unique<tasks::bl::BackgroundTaskRunner>(4);
        m_batchCoordinator = std::make_unique<git::bl::MultiRepoBatchCoordinator>(
            *m_groupService, *m_workspaceService,
            *m_remoteMergeService, *m_taskRunner
        );

        m_homeHubVm = std::make_unique<HomeHubViewModel>(*m_repoService, *m_groupService, *m_workspaceService,
                                                         m_cloneService.get());
        m_quickOpenVm = std::make_unique<QuickOpenViewModel>(*m_groupService, *m_repoService);
        m_terminalVm = std::make_unique<TerminalSessionViewModel>(
            m_terminalProcessRunner.get(),
            m_gitCatalogService.get(),
            m_gitExecutor.get(),
            m_terminalHistoryStore.get()
        );
        m_terminalVm->applySettings(m_settingsVm->terminalSettings());
        QObject::connect(m_settingsVm.get(), &SettingsViewModel::terminalSettingsChanged, m_terminalVm.get(),
                         [vm = m_terminalVm.get(), settings = m_settingsVm.get()]
                         {
                             vm->applySettings(settings->terminalSettings());
                         });
        setUpTerminalStartup(*m_terminalVm, *m_sessionLayoutVm, m_settingsVm->terminalSettings().startupMode);
        m_terminalVm->warmUpCatalog();
        m_workspaceSessionVm = std::make_unique<WorkspaceSessionViewModel>(
            *m_repoService,
            *m_workspaceService,
            *m_workingTreeService,
            *m_stagingService,
            *m_diffService,
            *m_branchService,
            *m_historyService,
            *m_remoteMergeService,
            *m_stashService,
            *m_rebaseService,
            *m_conflictService,
            m_watcherService.get()
        );
        m_contextActions = std::make_unique<ContextActionRegistry>();
        m_contextActions->setStore(m_settingsStore.get());
        ContextActionRegistry::setShared(m_contextActions.get());
        m_workspaceSessionVm->layoutCoordinator()->setRegistry(m_contextActions.get());
        m_workspaceSessionVm->layoutCoordinator()->setStore(m_settingsStore.get());
        m_workspaceSessionVm->setGroupService(m_groupService.get());
        m_workspaceSessionVm->setTerminalViewModel(m_terminalVm.get());
        QObject::connect(m_homeHubVm.get(), &HomeHubViewModel::groupsChanged,
                         m_workspaceSessionVm.get(), &WorkspaceSessionViewModel::refreshTabGroups);
        QObject::connect(m_homeHubVm.get(), &HomeHubViewModel::workspacesChanged,
                         m_workspaceSessionVm.get(), &WorkspaceSessionViewModel::refreshTabGroups);
        m_batchOperationsVm = std::make_unique<BatchOperationsViewModel>(*m_batchCoordinator);

        m_profileStore = std::make_unique<infra::persistence::profiles::SqliteProfileStore>(*m_connection);
        m_cryptoVault = std::make_unique<infra::security::CryptoVault>();
        m_credentialDetector = std::make_unique<infra::git::credentials::SystemCredentialDetector>();
        m_nam = std::make_unique<QNetworkAccessManager>();
        m_gitApiClient = std::make_unique<services::GitProviderApiClient>(m_nam.get());
        m_sshProbe = std::make_unique<services::SshConnectionProbe>();
        m_gitProfilesVm = std::make_unique<viewmodels::GitProfilesViewModel>(
            *m_profileStore, *m_cryptoVault, *m_credentialDetector, m_gitApiClient.get(), nullptr, m_sshProbe.get()
        );
        m_gitProfilesVm->initialize();
        m_homeHubVm->setSettingsViewModel(m_settingsVm.get());
        m_workspaceSessionVm->setSettingsViewModel(m_settingsVm.get());
        m_workspaceSessionVm->setSessionStateService(m_sessionStateService.get());
        m_homeHubVm->setHttpsCredentialResolver([vm = m_gitProfilesVm.get()](const QString& url)
        {
            return vm->httpsCredentialLoader(url);
        });
        m_workspaceSessionVm->branchManager()->setHttpsCredentialResolver(
            [vm = m_gitProfilesVm.get()](const QString& url) { return vm->httpsCredentialLoader(url); });
        {
            // Commit avatars come from the server of the repository's remote, with its saved token
            auto* branchManager = m_workspaceSessionVm->branchManager();
            auto* profilesVm = m_gitProfilesVm.get();
            const auto applyAvatarResolver = [branchManager, profilesVm]()
            {
                branchManager->setAvatarSourceResolver(
                    [profilesVm](const QString& url) { return profilesVm->avatarSourceFor(url); });
            };
            applyAvatarResolver();
            QObject::connect(profilesVm, &viewmodels::GitProfilesViewModel::profilesChanged, branchManager,
                             applyAvatarResolver);

            // The avatar of the user's own accounts, for their commits without a remote or not pushed yet
            m_accountAvatarService = std::make_unique<services::AccountAvatarService>(m_nam.get(), m_gitExecutablePath);
            auto* accounts = m_accountAvatarService.get();
            accounts->setAccounts(profilesVm->accountAvatarSources());
            accounts->setEnabled(m_settingsVm->onlineAvatarLookup());
            QObject::connect(profilesVm, &viewmodels::GitProfilesViewModel::profilesChanged, accounts,
                             [accounts, profilesVm]() { accounts->setAccounts(profilesVm->accountAvatarSources()); });
            QObject::connect(m_settingsVm.get(), &SettingsViewModel::onlineAvatarLookupChanged, accounts,
                             &services::AccountAvatarService::setEnabled);
            QObject::connect(accounts, &services::AccountAvatarService::avatarsChanged, branchManager,
                             [branchManager]() { branchManager->commitHistory()->refreshAvatars(); });
        }
        {
            // Background auto-fetch scheduler: silent Low-priority fetches respecting scope, interval and focus
            m_autoFetchService = std::make_unique<services::AutoFetchService>(*m_remoteMergeService, *m_taskRunner);
            auto* autoFetch = m_autoFetchService.get();
            auto* sessionVm = m_workspaceSessionVm.get();
            auto* repoService = m_repoService.get();
            auto* profilesVm = m_gitProfilesVm.get();
            auto* settingsVm = m_settingsVm.get();

            autoFetch->setActiveRepositoryProvider([sessionVm]() -> std::optional<std::filesystem::path>
            {
                const QString path = sessionVm->activeRepoPath();
                if (path.isEmpty()) return std::nullopt;
                return qStringToPath(path);
            });
            autoFetch->setOpenTabsProvider([sessionVm]()
            {
                return sessionVm->openTabPaths();
            });
            autoFetch->setManagedRepositoriesProvider([repoService]()
            {
                std::vector<std::filesystem::path> paths;
                if (const auto all = repoService->getAllRepositories(); all)
                {
                    paths.reserve(all->size());
                    for (const auto& repo : *all)
                    {
                        if (repo.pathStatus == repositories::bo::RepositoryPathStatus::Valid && !repo.localPath.empty())
                        {
                            paths.push_back(repo.localPath);
                        }
                    }
                }
                return paths;
            });
            autoFetch->setHttpsCredentialSnapshotProvider([profilesVm]()
            {
                return profilesVm->httpsCredentialResolverSnapshot();
            });

            const auto applyAutoFetchSettings = [autoFetch, settingsVm](const bool isStartup)
            {
                autoFetch->applySettings(settingsVm->settings().autoFetchScope,
                                         settingsVm->autoFetchIntervalMinutes(),
                                         isStartup);
            };
            applyAutoFetchSettings(true);

            QObject::connect(settingsVm, &SettingsViewModel::autoFetchScopeChanged, autoFetch,
                             [applyAutoFetchSettings](const QString&) { applyAutoFetchSettings(false); });
            QObject::connect(settingsVm, &SettingsViewModel::autoFetchIntervalMinutesChanged, autoFetch,
                             [applyAutoFetchSettings](int) { applyAutoFetchSettings(false); });
            QObject::connect(sessionVm, &WorkspaceSessionViewModel::activeTabChanged, autoFetch,
                             [autoFetch, sessionVm]()
                             {
                                 autoFetch->onActiveRepositoryChanged(sessionVm->activeRepoPath());
                             });
            QObject::connect(sessionVm->branchManager(), &BranchManagerViewModel::remoteSynced, autoFetch,
                             &services::AutoFetchService::recordManualFetch);
            if (auto* guiApp = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
            {
                autoFetch->onApplicationActiveChanged(guiApp->applicationState() == Qt::ApplicationActive);
                QObject::connect(guiApp, &QGuiApplication::applicationStateChanged, autoFetch,
                                 [autoFetch](const Qt::ApplicationState state)
                                 {
                                     autoFetch->onApplicationActiveChanged(state == Qt::ApplicationActive);
                                 });
            }
        }
        linkMultiSelectScope();
        m_themeManager = std::make_unique<ThemeManager>();
        linkTheme();
        m_clipboardBridge = std::make_unique<ClipboardBridge>();

        // Plugins subsystem (v1: Official curated plugins + Tokei code statistics)
        const std::filesystem::path pluginsRoot =
            (m_dbPath == ":memory:" || m_dbPath.parent_path().empty())
                ? (std::filesystem::temp_directory_path() / "git-flux-plugins-test")
                : (m_dbPath.parent_path() / "plugins");
        m_pluginCatalog = std::make_unique<plugins::bl::OfficialPluginCatalog>();
        m_externalProcessRunner = std::make_unique<infra::process::NativeExternalProcessRunner>();
        m_pythonRuntimeResolver = std::make_unique<plugins::bl::PythonRuntimeResolver>(*m_externalProcessRunner);
        m_pluginManagerService = std::make_unique<plugins::bl::PluginManagerService>(
            *m_pluginCatalog, *m_settingsStore, *m_externalProcessRunner, plugins::bo::currentPlatformTarget(),
            m_pythonRuntimeResolver.get());
        m_tokeiAdapter = std::make_unique<plugins::bl::TokeiCodeStatsAdapter>(*m_externalProcessRunner);
        m_codeStatsService = std::make_unique<plugins::bl::CodeStatsService>(
            *m_pluginManagerService, std::vector<const plugins::ports::ICodeStatsProvider*>{m_tokeiAdapter.get()});
        m_gitleaksAdapter = std::make_unique<plugins::bl::GitleaksSecretScannerAdapter>(*m_externalProcessRunner);
        m_secretScanService = std::make_unique<plugins::bl::SecretScanService>(
            *m_pluginManagerService,
            std::vector<const plugins::ports::ISecretScannerProvider*>{m_gitleaksAdapter.get()});
        m_gitCliffAdapter = std::make_unique<plugins::bl::GitCliffAdapter>(*m_externalProcessRunner);
        m_changelogService = std::make_unique<plugins::bl::ChangelogService>(
            *m_pluginManagerService,
            std::vector<const plugins::ports::IChangelogGeneratorProvider*>{m_gitCliffAdapter.get()});
        m_ripgrepAdapter = std::make_unique<plugins::bl::RipgrepCodeSearchAdapter>(*m_externalProcessRunner);
        m_codeSearchService = std::make_unique<plugins::bl::CodeSearchService>(
            *m_pluginManagerService,
            std::vector<const plugins::ports::ICodeSearchProvider*>{m_ripgrepAdapter.get()});
        m_gitFilterRepoAdapter = std::make_unique<plugins::bl::GitFilterRepoAdapter>(*m_externalProcessRunner);
        m_historyRewriteService = std::make_unique<plugins::bl::HistoryRewriteService>(
            *m_pluginManagerService,
            std::vector<const plugins::ports::IHistoryRewriterProvider*>{m_gitFilterRepoAdapter.get()},
            m_gitExecutor.get(),
            plugins::bl::HistoryRewriteServiceConfig{
                .gitExecutableDirectory = m_gitExecutablePath.has_parent_path() ? m_gitExecutablePath.parent_path()
                                                                                : std::filesystem::path{},
                .defaultBackupRoot = pluginsRoot.parent_path() / "backups" / "history-rewrite",
            });
        m_pluginInstaller = std::make_unique<services::PluginPrebuiltInstaller>(
            pluginsRoot, *m_externalProcessRunner);
        m_pluginsVm = std::make_unique<PluginsViewModel>(*m_pluginManagerService, *m_pluginInstaller);
        m_codeStatsVm = std::make_unique<CodeStatsViewModel>(*m_codeStatsService);
        // A change to the files of an open repository drops its cached code statistics.
        QObject::connect(m_workspaceSessionVm.get(), &WorkspaceSessionViewModel::repositoryFilesChanged,
                         m_codeStatsVm.get(), &CodeStatsViewModel::onRepositoryFilesChanged);
        m_secretScanVm = std::make_unique<SecretScanViewModel>(*m_secretScanService);
        // AI preview (task 7.2c): runs git only when the user opens it, and only if AiAccessPolicy allows it
        m_aiTransport = std::make_unique<QtHttpTransport>();
        m_aiEvidenceVm = std::make_unique<AiEvidencePreviewViewModel>(*m_gitExecutor, *m_settingsVm, m_secretScanService.get(),
                                                                      m_aiTransport.get(), m_cryptoVault.get());
        // "Explain selection" (task 7b.2): a second instance, so a selection never shares state with the commit box
        m_aiExplainVm = std::make_unique<AiEvidencePreviewViewModel>(*m_gitExecutor, *m_settingsVm, m_secretScanService.get(),
                                                                     m_aiTransport.get(), m_cryptoVault.get());
        m_aiProviderVm = std::make_unique<AiProviderViewModel>(*m_settingsVm, *m_cryptoVault, *m_aiTransport);
        // Next to plugins/: <appdata>/ai/{engine,models}
        const std::filesystem::path aiRoot = (m_dbPath == ":memory:" || m_dbPath.parent_path().empty())
            ? (std::filesystem::temp_directory_path() / "git-flux-ai-test")
            : (m_dbPath.parent_path() / "ai");
        m_localEngineInstaller = std::make_unique<services::LocalEngineInstaller>(aiRoot, *m_externalProcessRunner);
        m_localEngineRunner = std::make_unique<services::QtLocalEngineRunner>();
        m_localEngineVm = std::make_unique<LocalEngineViewModel>(*m_settingsVm, *m_localEngineInstaller);
        m_localEngineVm->setRunner(m_localEngineRunner.get());
        m_aiEvidenceVm->setLocalEngine(m_localEngineVm.get(), m_localEngineRunner.get());
        m_aiExplainVm->setLocalEngine(m_localEngineVm.get(), m_localEngineRunner.get());
        m_changelogVm = std::make_unique<ChangelogViewModel>(*m_changelogService);
        m_codeSearchVm = std::make_unique<CodeSearchViewModel>(*m_codeSearchService);
        m_historyRewriteVm = std::make_unique<HistoryRewriteViewModel>(*m_historyRewriteService);
        m_historyRewriteVm->setHttpsCredentialResolver(
            [vm = m_gitProfilesVm.get()](const QString& url) { return vm->httpsCredentialLoader(url); });
        m_secretScanVm->setHistoryCleanupHandler(
            [vm = m_historyRewriteVm.get()](const QString& repoPath, const QString& repoName, const QString& filePath,
                                            const std::string& rawSecret)
            {
                return vm->planFromSecretFinding(repoPath, repoName, filePath, rawSecret);
            });
    }

    void AppBootstrap::registerWithQml(QQmlApplicationEngine& engine)
    {
        // C++ helpers of the views (import GitFlux.Native), icon font and two-color icon renderer
        registerNativeQmlTypes();
        FluxIconProvider::install(engine);

        qmlRegisterUncreatableType<RepositoryListModel>("GitFlux.Desktop", 1, 0, "RepositoryListModel",
                                                        "Model provided by HomeHubViewModel");
        qmlRegisterUncreatableType<GroupListModel>("GitFlux.Desktop", 1, 0, "GroupListModel",
                                                   "Model provided by HomeHubViewModel");
        qmlRegisterUncreatableType<WorkspaceListModel>("GitFlux.Desktop", 1, 0, "WorkspaceListModel",
                                                       "Model provided by HomeHubViewModel");
        qmlRegisterUncreatableType<DiffLineListModel>("GitFlux.Desktop", 1, 0, "DiffLineListModel",
                                                      "Model provided by DiffViewModel");
        qmlRegisterUncreatableType<BranchListModel>("GitFlux.Desktop", 1, 0, "BranchListModel",
                                                    "Model provided by BranchManagerViewModel");
        qmlRegisterUncreatableType<CommitHistoryListModel>("GitFlux.Desktop", 1, 0, "CommitHistoryListModel",
                                                           "Model provided by BranchManagerViewModel");
        qmlRegisterUncreatableType<HistoryPathListModel>("GitFlux.Desktop", 1, 0, "HistoryPathListModel",
                                                         "Model provided by HistoryRewriteViewModel");

        qmlRegisterUncreatableType<HomeHubViewModel>("GitFlux.Desktop", 1, 0, "HomeHubViewModel",
                                                     "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<QuickOpenViewModel>("GitFlux.Desktop", 1, 0, "QuickOpenViewModel",
                                                       "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<WorkingTreeViewModel>("GitFlux.Desktop", 1, 0, "WorkingTreeViewModel",
                                                         "ViewModel managed by WorkspaceSessionViewModel");
        qmlRegisterUncreatableType<CommitBoxViewModel>("GitFlux.Desktop", 1, 0, "CommitBoxViewModel",
                                                       "ViewModel managed by WorkspaceSessionViewModel");
        qmlRegisterUncreatableType<DiffViewModel>("GitFlux.Desktop", 1, 0, "DiffViewModel",
                                                  "ViewModel managed by WorkspaceSessionViewModel");
        qmlRegisterUncreatableType<BranchManagerViewModel>("GitFlux.Desktop", 1, 0, "BranchManagerViewModel",
                                                           "ViewModel managed by WorkspaceSessionViewModel");
        qmlRegisterUncreatableType<StashListModel>("GitFlux.Desktop", 1, 0, "StashListModel",
                                                   "Model provided by StashManagerViewModel");
        qmlRegisterUncreatableType<ConflictHunkListModel>("GitFlux.Desktop", 1, 0, "ConflictHunkListModel",
                                                          "Model provided by ConflictResolverViewModel");
        qmlRegisterUncreatableType<StashManagerViewModel>("GitFlux.Desktop", 1, 0, "StashManagerViewModel",
                                                          "ViewModel managed by WorkspaceSessionViewModel");
        qmlRegisterUncreatableType<ConflictResolverViewModel>("GitFlux.Desktop", 1, 0, "ConflictResolverViewModel",
                                                              "ViewModel managed by WorkspaceSessionViewModel");
        qmlRegisterUncreatableType<WorkspaceSessionViewModel>("GitFlux.Desktop", 1, 0, "WorkspaceSessionViewModel",
                                                              "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<TerminalSessionViewModel>("GitFlux.Desktop", 1, 0, "TerminalSessionViewModel",
                                                             "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<TerminalOutputListModel>("GitFlux.Desktop", 1, 0, "TerminalOutputListModel",
                                                            "Model provided by TerminalSessionViewModel");
        qmlRegisterUncreatableType<TerminalCompletionListModel>("GitFlux.Desktop", 1, 0, "TerminalCompletionListModel",
                                                                "Model provided by TerminalSessionViewModel");
        qmlRegisterUncreatableType<BatchOperationsViewModel>("GitFlux.Desktop", 1, 0, "BatchOperationsViewModel",
                                                             "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<viewmodels::RemoteRepoListModel>("GitFlux.Desktop", 1, 0, "RemoteRepoListModel",
                                                                    "Model provided by GitProfilesViewModel");
        qmlRegisterUncreatableType<viewmodels::GitProfilesViewModel>("GitFlux.Desktop", 1, 0, "GitProfilesViewModel",
                                                                     "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<ThemeManager>("GitFlux.Desktop", 1, 0, "ThemeManager",
                                                 "Theme manager managed by bootstrap");
        qmlRegisterUncreatableType<SettingsViewModel>("GitFlux.Desktop", 1, 0, "SettingsViewModel",
                                                      "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<PluginsViewModel>("GitFlux.Desktop", 1, 0, "PluginsViewModel",
                                                     "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<CodeStatsViewModel>("GitFlux.Desktop", 1, 0, "CodeStatsViewModel",
                                                       "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<SecretScanViewModel>("GitFlux.Desktop", 1, 0, "SecretScanViewModel",
                                                        "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<ChangelogViewModel>("GitFlux.Desktop", 1, 0, "ChangelogViewModel",
                                                       "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<HistoryRewriteViewModel>("GitFlux.Desktop", 1, 0, "HistoryRewriteViewModel",
                                                            "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<CodeSearchViewModel>("GitFlux.Desktop", 1, 0, "CodeSearchViewModel",
                                                        "ViewModel managed by bootstrap");
        qmlRegisterUncreatableType<SessionLayoutViewModel>("GitFlux.Desktop", 1, 0, "SessionLayoutViewModel",
                                                           "ViewModel managed by bootstrap");

        // Install the translator before any QML is loaded, then follow runtime language changes.
        m_languageManager = std::make_unique<LanguageManager>(&engine);
        m_languageManager->apply(settings::bo::parseLanguage(m_settingsVm->language().toStdString())
                                     .value_or(settings::bo::kDefaultLanguage));
        // PluginsViewModel builds its initial list during initialize() before the translator is installed;
        // refresh once now so cached Core summaries and diagnostics appear in the active language.
        m_pluginsVm->refresh();
        QObject::connect(m_settingsVm.get(), &SettingsViewModel::languageChanged, m_languageManager.get(),
                         [manager = m_languageManager.get(),
                          pluginsVm = m_pluginsVm.get(),
                          codeStatsVm = m_codeStatsVm.get(),
                          aiEvidenceVm = m_aiEvidenceVm.get(),
                          aiExplainVm = m_aiExplainVm.get(),
                          aiProviderVm = m_aiProviderVm.get(),
                          localEngineVm = m_localEngineVm.get()](const QString& code)
                         {
                             if (const auto language = settings::bo::parseLanguage(code.toStdString()))
                             {
                                 manager->apply(*language);
                                 pluginsVm->refresh();
                                 codeStatsVm->retranslate();
                                 // Messages already on screen (errors, statuses) follow the new language
                                 aiEvidenceVm->retranslate();
                                 aiExplainVm->retranslate();
                                 aiProviderVm->retranslate();
                                 localEngineVm->retranslate();
                             }
                         });

        auto* rootCtx = engine.rootContext();
        engine.addImageProvider(QStringLiteral("diffpreview"), new DiffImageProvider());
        rootCtx->setContextProperty(QStringLiteral("homeHubVm"), m_homeHubVm.get());
        rootCtx->setContextProperty(QStringLiteral("quickOpenVm"), m_quickOpenVm.get());
        rootCtx->setContextProperty(QStringLiteral("workspaceSessionVm"), m_workspaceSessionVm.get());
        rootCtx->setContextProperty(QStringLiteral("terminalSessionVm"), m_terminalVm.get());
        rootCtx->setContextProperty(QStringLiteral("batchOperationsVm"), m_batchOperationsVm.get());
        rootCtx->setContextProperty(QStringLiteral("gitProfilesVm"), m_gitProfilesVm.get());
        rootCtx->setContextProperty(QStringLiteral("settingsVm"), m_settingsVm.get());
        rootCtx->setContextProperty(QStringLiteral("pluginsVm"), m_pluginsVm.get());
        rootCtx->setContextProperty(QStringLiteral("codeStatsVm"), m_codeStatsVm.get());
        rootCtx->setContextProperty(QStringLiteral("secretScanVm"), m_secretScanVm.get());
        rootCtx->setContextProperty(QStringLiteral("aiEvidenceVm"), m_aiEvidenceVm.get());
        rootCtx->setContextProperty(QStringLiteral("aiExplainVm"), m_aiExplainVm.get());
        rootCtx->setContextProperty(QStringLiteral("aiProviderVm"), m_aiProviderVm.get());
        rootCtx->setContextProperty(QStringLiteral("localEngineVm"), m_localEngineVm.get());
        rootCtx->setContextProperty(QStringLiteral("changelogVm"), m_changelogVm.get());
        rootCtx->setContextProperty(QStringLiteral("codeSearchVm"), m_codeSearchVm.get());
        rootCtx->setContextProperty(QStringLiteral("historyRewriteVm"), m_historyRewriteVm.get());
        rootCtx->setContextProperty(QStringLiteral("sessionLayoutVm"), m_sessionLayoutVm.get());
        rootCtx->setContextProperty(QStringLiteral("gfTheme"), m_themeManager.get());
        rootCtx->setContextProperty(QStringLiteral("gfClipboard"), m_clipboardBridge.get());
        rootCtx->setContextProperty(QStringLiteral("gfMonoFont"), resolveMonospaceFontFamily());

        // ContextActions is m_contextActions (ContextActionRegistry::shared), already linked to the store.

        // Keyboard shortcuts follow the user's customizations, stored with the other settings. Linked before any
        // QML is loaded so the first bindings already see them.
        // Looked up by type id: the (uri, typeName) overload of singletonInstance needs Qt 6.5, while the
        // Ubuntu 24.04 packages used in CI ship Qt 6.4.
        const int shortcutsTypeId = qmlTypeId("GitFlux.Native", 1, 0, "FluxShortcuts");
        if (auto* shortcuts = engine.singletonInstance<FluxShortcutCatalog*>(shortcutsTypeId))
        {
            shortcuts->setSettingsViewModel(m_settingsVm.get());
        }
    }

    HomeHubViewModel& AppBootstrap::homeHubViewModel() noexcept
    {
        return *m_homeHubVm;
    }

    WorkspaceSessionViewModel& AppBootstrap::workspaceSessionViewModel() noexcept
    {
        return *m_workspaceSessionVm;
    }

    ThemeManager& AppBootstrap::themeManager() noexcept
    {
        return *m_themeManager;
    }

    void AppBootstrap::prepareSettings()
    {
        // The in-memory database is only used by tests: never touch the real user QSettings or
        // depend on the system locale there.
        if (m_dbPath == ":memory:")
        {
            return;
        }
        importLegacySettings();
        ensureLanguageConfigured();
    }

    void AppBootstrap::ensureLanguageConfigured()
    {
        const auto configured = m_settingsService->isLanguageConfigured();
        if (configured && !*configured)
        {
            // First run: follow the system language and store it so later runs are stable.
            (void)m_settingsService->setLanguage(LanguageManager::detectSystemLanguage());
        }
    }

    void AppBootstrap::importLegacySettings()
    {
        QSettings legacy;
        if (const auto res = LegacySettingsImporter::run(legacy, *m_settingsService); !res)
        {
            qWarning().noquote() << "Legacy settings import failed:" << QString::fromStdString(res.error().message);
        }
    }

    void AppBootstrap::linkTheme()
    {
        // The persisted theme is applied before any QML is loaded, then followed at runtime.
        auto* manager = m_themeManager.get();
        manager->setActiveThemeId(m_settingsVm->theme());
        QObject::connect(m_settingsVm.get(), &SettingsViewModel::themeChanged, manager,
                         [manager](const QString& themeId) { manager->setActiveThemeId(themeId); });
    }

    void AppBootstrap::linkMultiSelectScope()
    {
        // The preference decides whether the history graph allows selecting commits of other branches.
        auto* branchManager = m_workspaceSessionVm->branchManager();
        const auto apply = [branchManager](const QString& scope)
        {
            branchManager->setAllowCrossBranchMultiSelect(scope == QLatin1String("cross_branch"));
        };
        apply(m_settingsVm->multiSelectScope());
        QObject::connect(m_settingsVm.get(), &SettingsViewModel::multiSelectScopeChanged, branchManager, apply);
    }

    SettingsViewModel& AppBootstrap::settingsViewModel() noexcept
    {
        return *m_settingsVm;
    }

    TerminalSessionViewModel& AppBootstrap::terminalViewModel() noexcept
    {
        return *m_terminalVm;
    }

    PluginsViewModel& AppBootstrap::pluginsViewModel() noexcept
    {
        return *m_pluginsVm;
    }

    CodeStatsViewModel& AppBootstrap::codeStatsViewModel() noexcept
    {
        return *m_codeStatsVm;
    }

    SecretScanViewModel& AppBootstrap::secretScanViewModel() noexcept
    {
        return *m_secretScanVm;
    }

    ChangelogViewModel& AppBootstrap::changelogViewModel() noexcept
    {
        return *m_changelogVm;
    }

    CodeSearchViewModel& AppBootstrap::codeSearchViewModel() noexcept
    {
        return *m_codeSearchVm;
    }

    HistoryRewriteViewModel& AppBootstrap::historyRewriteViewModel() noexcept
    {
        return *m_historyRewriteVm;
    }

    settings::bl::SettingsService& AppBootstrap::settingsService() noexcept
    {
        return *m_settingsService;
    }

    repositories::bl::RepositoryService& AppBootstrap::repositoryService() noexcept
    {
        return *m_repoService;
    }

    groups::bl::GroupService& AppBootstrap::groupService() noexcept
    {
        return *m_groupService;
    }

    workspaces::bl::WorkspaceService& AppBootstrap::workspaceService() noexcept
    {
        return *m_workspaceService;
    }

    std::filesystem::path AppBootstrap::defaultDatabasePath()
    {
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!appData.isEmpty())
        {
            const QDir dir(appData);
            auto targetPath = qStringToPath(dir.absolutePath()) / "gitflux.db";
            std::error_code ec;
            if (std::filesystem::exists(targetPath, ec) && std::filesystem::file_size(targetPath, ec) > 0)
            {
                return targetPath;
            }

            // Automatic discovery and migration of existing database across folder name variations
            const QString home = QDir::homePath();
            const std::vector<std::filesystem::path> candidates = {
                qStringToPath(home) / ".local/share/GitFlux/GitFlux/gitflux.db",
                qStringToPath(home) / ".local/share/GitFlux/git_flux/gitflux.db",
                qStringToPath(home) / ".local/share/GitFlux/gitflux.db"
            };
            for (const auto& candidate : candidates)
            {
                if (candidate != targetPath && std::filesystem::exists(candidate, ec) && std::filesystem::file_size(
                    candidate, ec) > 0)
                {
                    std::filesystem::create_directories(targetPath.parent_path(), ec);
                    std::filesystem::copy_file(candidate, targetPath, std::filesystem::copy_options::overwrite_existing,
                                               ec);
                    if (!ec)
                    {
                        return targetPath;
                    }
                    return candidate;
                }
            }
            return targetPath;
        }
        return std::filesystem::path("gitflux.db");
    }
} // namespace gf::desktop
