#pragma once

#include "infrastructure/persistence/sqlite/connection/sqlite_connection.hpp"
#include "infrastructure/persistence/repositories/sqlite_repository_store.hpp"
#include "infrastructure/persistence/groups/sqlite_group_store.hpp"
#include "infrastructure/persistence/workspaces/sqlite_workspace_store.hpp"
#include "infrastructure/persistence/settings/sqlite_settings_store.hpp"
#include "desktop/qml/context_action_registry.hpp"
#include "infrastructure/persistence/terminal/sqlite_terminal_history_store.hpp"
#include "core/modules/repositories/bl/repository_service.hpp"
#include "core/modules/groups/bl/group_service.hpp"
#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "core/modules/settings/bl/settings_service.hpp"
#include "core/modules/session/bl/session_state_service.hpp"
#include "core/modules/git/bl/git_working_tree_service.hpp"
#include "core/modules/git/bl/git_staging_service.hpp"
#include "core/modules/git/bl/git_diff_service.hpp"
#include "core/modules/git/bl/git_branch_service.hpp"
#include "core/modules/git/bl/git_history_service.hpp"
#include "core/modules/git/bl/git_remote_merge_service.hpp"
#include "core/modules/git/bl/git_clone_service.hpp"
#include "core/modules/git/bl/git_stash_service.hpp"
#include "core/modules/git/bl/git_rebase_service.hpp"
#include "core/modules/git/bl/git_conflict_service.hpp"
#include "core/modules/git/bl/git_repository_watcher_service.hpp"
#include "core/modules/git/bl/multi_repo_batch_coordinator.hpp"
#include "core/modules/tasks/bl/background_task_runner.hpp"
#include "core/modules/terminal/bl/git_catalog_service.hpp"
#include "core/modules/plugins/bl/official_plugin_catalog.hpp"
#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/bl/tokei_code_stats_adapter.hpp"
#include "core/modules/plugins/bl/code_stats_service.hpp"
#include "core/modules/plugins/bl/gitleaks_secret_scanner_adapter.hpp"
#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/modules/plugins/bl/git_filter_repo_adapter.hpp"
#include "core/modules/plugins/bl/history_rewrite_service.hpp"
#include "core/modules/plugins/bl/secret_scan_service.hpp"
#include "core/modules/plugins/bl/git_cliff_adapter.hpp"
#include "core/modules/plugins/bl/changelog_service.hpp"
#include "core/modules/plugins/bl/ripgrep_code_search_adapter.hpp"
#include "core/modules/plugins/bl/code_search_service.hpp"
#include "infrastructure/watcher/native_polling_fs_watcher.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/git/native/native_repository_git_ops.hpp"
#include "infrastructure/process/native_external_process_runner.hpp"
#include "infrastructure/terminal/native_terminal_process_runner.hpp"
#include "desktop/viewmodels/batch_operations_viewmodel.hpp"
#include "desktop/viewmodels/changelog_viewmodel.hpp"
#include "desktop/viewmodels/code_search_viewmodel.hpp"
#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
#include "desktop/viewmodels/code_stats_viewmodel.hpp"
#include "desktop/viewmodels/home_hub_viewmodel.hpp"
#include "desktop/viewmodels/plugins_viewmodel.hpp"
#include "desktop/viewmodels/quick_open_viewmodel.hpp"
#include "desktop/services/qt_http_transport.hpp"
#include "desktop/viewmodels/ai_evidence_preview_viewmodel.hpp"
#include "desktop/viewmodels/ai_provider_viewmodel.hpp"
#include "desktop/viewmodels/local_engine_viewmodel.hpp"
#include "desktop/services/local_engine_installer.hpp"
#include "desktop/services/qt_local_engine_runner.hpp"
#include "desktop/viewmodels/secret_scan_viewmodel.hpp"
#include "desktop/i18n/language_manager.hpp"
#include "desktop/viewmodels/session_layout_viewmodel.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "desktop/viewmodels/terminal_session_viewmodel.hpp"
#include "desktop/viewmodels/workspace_session_viewmodel.hpp"
#include "desktop/viewmodels/git_profiles_viewmodel.hpp"
#include "desktop/theme/theme_palette.hpp"
#include "infrastructure/persistence/profiles/sqlite_profile_store.hpp"
#include "infrastructure/security/crypto_vault.hpp"
#include "infrastructure/git/credentials/system_credential_detector.hpp"
#include "desktop/services/git_provider_api_client.hpp"
#include "desktop/services/account_avatar_service.hpp"
#include "desktop/services/auto_fetch_service.hpp"
#include "desktop/services/plugin_prebuilt_installer.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"

#include <filesystem>
#include <memory>

class QQmlApplicationEngine;

namespace gf::desktop
{
    class AppBootstrap
    {
    public:
        explicit AppBootstrap(const std::filesystem::path& databasePath);
        /// Saves the open tabs and the layout for the next startup.
        ~AppBootstrap();

        AppBootstrap(const AppBootstrap&) = delete;
        AppBootstrap& operator=(const AppBootstrap&) = delete;
        AppBootstrap(AppBootstrap&&) = default;
        AppBootstrap& operator=(AppBootstrap&&) = default;

        void initialize();
        void registerWithQml(QQmlApplicationEngine& engine);

        [[nodiscard]] HomeHubViewModel& homeHubViewModel() noexcept;
        [[nodiscard]] WorkspaceSessionViewModel& workspaceSessionViewModel() noexcept;
        [[nodiscard]] ThemeManager& themeManager() noexcept;
        [[nodiscard]] SettingsViewModel& settingsViewModel() noexcept;
        [[nodiscard]] TerminalSessionViewModel& terminalViewModel() noexcept;
        [[nodiscard]] LocalEngineViewModel& localEngineViewModel() noexcept { return *m_localEngineVm; }
        [[nodiscard]] AiEvidencePreviewViewModel& aiEvidenceViewModel() noexcept { return *m_aiEvidenceVm; }
        [[nodiscard]] AiEvidencePreviewViewModel& aiExplainViewModel() noexcept { return *m_aiExplainVm; }
        [[nodiscard]] AiProviderViewModel& aiProviderViewModel() noexcept { return *m_aiProviderVm; }
        [[nodiscard]] PluginsViewModel& pluginsViewModel() noexcept;
        [[nodiscard]] CodeStatsViewModel& codeStatsViewModel() noexcept;
        [[nodiscard]] SecretScanViewModel& secretScanViewModel() noexcept;
        [[nodiscard]] ChangelogViewModel& changelogViewModel() noexcept;
        [[nodiscard]] CodeSearchViewModel& codeSearchViewModel() noexcept;
        [[nodiscard]] HistoryRewriteViewModel& historyRewriteViewModel() noexcept;
        /// Available after registerWithQml().
        [[nodiscard]] LanguageManager* languageManager() noexcept { return m_languageManager.get(); }
        [[nodiscard]] settings::bl::SettingsService& settingsService() noexcept;
        [[nodiscard]] repositories::bl::RepositoryService& repositoryService() noexcept;
        [[nodiscard]] groups::bl::GroupService& groupService() noexcept;
        [[nodiscard]] workspaces::bl::WorkspaceService& workspaceService() noexcept;

        static std::filesystem::path defaultDatabasePath();

    private:
        void prepareSettings();
        void importLegacySettings();
        void ensureLanguageConfigured();
        void linkMultiSelectScope();
        void linkTheme();

        std::filesystem::path m_dbPath;
        /// Git executable used by GitFlux (its directory leads the PATH of plugins that run git themselves).
        std::filesystem::path m_gitExecutablePath;
        std::unique_ptr<infra::persistence::sqlite::SqliteConnection> m_connection;
        std::unique_ptr<infra::persistence::repositories::SqliteRepositoryStore> m_repoStore;
        std::unique_ptr<infra::persistence::groups::SqliteGroupStore> m_groupStore;
        std::unique_ptr<infra::persistence::workspaces::SqliteWorkspaceStore> m_workspaceStore;
        std::unique_ptr<infra::persistence::settings::SqliteSettingsStore> m_settingsStore;
        // Shared with QML as the ContextActions singleton: menus and the toolbar profile of the layouts.
        std::unique_ptr<ContextActionRegistry> m_contextActions;
        std::unique_ptr<infra::persistence::terminal::SqliteTerminalHistoryStore> m_terminalHistoryStore;

        std::unique_ptr<repositories::bl::RepositoryService> m_repoService;
        std::unique_ptr<groups::bl::GroupService> m_groupService;
        std::unique_ptr<workspaces::bl::WorkspaceService> m_workspaceService;
        std::unique_ptr<settings::bl::SettingsService> m_settingsService;
        std::unique_ptr<session::bl::SessionStateService> m_sessionStateService;

        std::unique_ptr<infra::git::NativeGitCommandExecutor> m_gitExecutor;
        std::unique_ptr<infra::git::NativeRepositoryGitOps> m_gitOps;
        std::unique_ptr<infra::terminal::NativeTerminalProcessRunner> m_terminalProcessRunner;
        std::unique_ptr<terminal::bl::GitCatalogService> m_gitCatalogService;

        std::unique_ptr<git::bl::GitWorkingTreeService> m_workingTreeService;
        std::unique_ptr<git::bl::GitStagingService> m_stagingService;
        std::unique_ptr<git::bl::GitDiffService> m_diffService;
        std::unique_ptr<git::bl::GitBranchService> m_branchService;
        std::unique_ptr<git::bl::GitHistoryService> m_historyService;
        std::unique_ptr<git::bl::GitRemoteMergeService> m_remoteMergeService;
        std::unique_ptr<git::bl::GitCloneService> m_cloneService;
        std::unique_ptr<git::bl::GitStashService> m_stashService;
        std::unique_ptr<git::bl::GitRebaseService> m_rebaseService;
        std::unique_ptr<git::bl::GitConflictService> m_conflictService;

        std::unique_ptr<infra::watcher::NativePollingFsWatcher> m_watcherPort;
        std::unique_ptr<git::bl::GitRepositoryWatcherService> m_watcherService;
        std::unique_ptr<tasks::bl::BackgroundTaskRunner> m_taskRunner;
        std::unique_ptr<git::bl::MultiRepoBatchCoordinator> m_batchCoordinator;

        std::unique_ptr<HomeHubViewModel> m_homeHubVm;
        std::unique_ptr<QuickOpenViewModel> m_quickOpenVm;
        std::unique_ptr<TerminalSessionViewModel> m_terminalVm;
        std::unique_ptr<WorkspaceSessionViewModel> m_workspaceSessionVm;
        std::unique_ptr<BatchOperationsViewModel> m_batchOperationsVm;
        std::unique_ptr<SettingsViewModel> m_settingsVm;
        std::unique_ptr<SessionLayoutViewModel> m_sessionLayoutVm;
        std::unique_ptr<LanguageManager> m_languageManager;

        std::unique_ptr<infra::persistence::profiles::SqliteProfileStore> m_profileStore;
        std::unique_ptr<infra::security::CryptoVault> m_cryptoVault;
        // AI providers' HTTP (task 7.3): used only when the user sends or tests a connection
        std::unique_ptr<QtHttpTransport> m_aiTransport;
        std::unique_ptr<infra::git::credentials::SystemCredentialDetector> m_credentialDetector;
        std::unique_ptr<QNetworkAccessManager> m_nam;
        std::unique_ptr<services::GitProviderApiClient> m_gitApiClient;
        std::unique_ptr<services::SshConnectionProbe> m_sshProbe;
        std::unique_ptr<services::AccountAvatarService> m_accountAvatarService;
        std::unique_ptr<services::AutoFetchService> m_autoFetchService;
        std::unique_ptr<viewmodels::GitProfilesViewModel> m_gitProfilesVm;
        std::unique_ptr<ThemeManager> m_themeManager;
        std::unique_ptr<ClipboardBridge> m_clipboardBridge;

        std::unique_ptr<plugins::bl::OfficialPluginCatalog> m_pluginCatalog;
        std::unique_ptr<infra::process::NativeExternalProcessRunner> m_externalProcessRunner;
        std::unique_ptr<plugins::bl::PythonRuntimeResolver> m_pythonRuntimeResolver;
        std::unique_ptr<plugins::bl::PluginManagerService> m_pluginManagerService;
        std::unique_ptr<plugins::bl::TokeiCodeStatsAdapter> m_tokeiAdapter;
        std::unique_ptr<plugins::bl::CodeStatsService> m_codeStatsService;
        std::unique_ptr<plugins::bl::GitleaksSecretScannerAdapter> m_gitleaksAdapter;
        std::unique_ptr<plugins::bl::SecretScanService> m_secretScanService;
        std::unique_ptr<plugins::bl::GitCliffAdapter> m_gitCliffAdapter;
        std::unique_ptr<plugins::bl::ChangelogService> m_changelogService;
        std::unique_ptr<plugins::bl::RipgrepCodeSearchAdapter> m_ripgrepAdapter;
        std::unique_ptr<plugins::bl::CodeSearchService> m_codeSearchService;
        std::unique_ptr<plugins::bl::GitFilterRepoAdapter> m_gitFilterRepoAdapter;
        std::unique_ptr<plugins::bl::HistoryRewriteService> m_historyRewriteService;
        std::unique_ptr<services::PluginPrebuiltInstaller> m_pluginInstaller;
        std::unique_ptr<PluginsViewModel> m_pluginsVm;
        std::unique_ptr<CodeStatsViewModel> m_codeStatsVm;
        std::unique_ptr<SecretScanViewModel> m_secretScanVm;
        std::unique_ptr<AiEvidencePreviewViewModel> m_aiEvidenceVm;
        std::unique_ptr<AiEvidencePreviewViewModel> m_aiExplainVm;
        std::unique_ptr<AiProviderViewModel> m_aiProviderVm;
        // Managed local engine (task 7.5c): installs only on request, runs one worker per generation
        std::unique_ptr<services::LocalEngineInstaller> m_localEngineInstaller;
        std::unique_ptr<services::QtLocalEngineRunner> m_localEngineRunner;
        std::unique_ptr<LocalEngineViewModel> m_localEngineVm;
        std::unique_ptr<ChangelogViewModel> m_changelogVm;
        std::unique_ptr<CodeSearchViewModel> m_codeSearchVm;
        std::unique_ptr<HistoryRewriteViewModel> m_historyRewriteVm;
    };
} // namespace gf::desktop
