#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#ifndef Q_MOC_RUN
#include "core/modules/settings/bl/settings_service.hpp"
#include "core/modules/settings/bo/app_settings.hpp"
#else
namespace gf::settings::bl
{
    class SettingsService;
    struct SettingsServiceError;
}
namespace gf::settings::bo
{
    struct AppSettings;
    enum class HomeColumn;
}
namespace gf::layouts::bo
{
    struct DiffProfile;
}
namespace gf::ai::bo
{
    struct AiPreferences;
}
#endif

namespace gf::desktop
{
    /// Thin QML facade over SettingsService. All validation and persistence live in the core.
    class SettingsViewModel : public QObject
    {
        Q_OBJECT

        // General
        Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
        Q_PROPERTY(QVariantList availableLanguages READ availableLanguages CONSTANT)
        Q_PROPERTY(QString cloneDefaultParentFolder READ cloneDefaultParentFolder
                       WRITE setCloneDefaultParentFolder NOTIFY cloneDefaultParentFolderChanged)
        // At startup, reopen the tabs open at the last exit
        Q_PROPERTY(bool restoreLastSession READ restoreLastSession WRITE setRestoreLastSession
                       NOTIFY restoreLastSessionChanged)
        // Background auto-fetch: "off" | "active_repository" | "open_tabs" | "all_managed"
        Q_PROPERTY(QString autoFetchScope READ autoFetchScope WRITE setAutoFetchScope
                       NOTIFY autoFetchScopeChanged)
        // Background auto-fetch interval in minutes (clamped to [1, 1440])
        Q_PROPERTY(int autoFetchIntervalMinutes READ autoFetchIntervalMinutes WRITE setAutoFetchIntervalMinutes
                       NOTIFY autoFetchIntervalMinutesChanged)

        // Appearance: theme is "dark" | "light"
        Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
        Q_PROPERTY(bool showRepositories READ showRepositories WRITE setShowRepositories
                       NOTIFY showRepositoriesChanged)
        Q_PROPERTY(bool showGroups READ showGroups WRITE setShowGroups NOTIFY showGroupsChanged)
        Q_PROPERTY(bool showWorkspaces READ showWorkspaces WRITE setShowWorkspaces NOTIFY showWorkspacesChanged)

        // Commits: "single_branch" | "cross_branch"
        Q_PROPERTY(QString multiSelectScope READ multiSelectScope WRITE setMultiSelectScope
                       NOTIFY multiSelectScopeChanged)
        // Show the commit description (body) inline in the remaining space after the subject in the commit list
        Q_PROPERTY(bool showInlineCommitDescription READ showInlineCommitDescription
                       WRITE setShowInlineCommitDescription NOTIFY showInlineCommitDescriptionChanged)
        // Diff: max rendered lines before truncation; 0 = unlimited (always full file)
        Q_PROPERTY(int diffMaxLines READ diffMaxLines WRITE setDiffMaxLines NOTIFY diffMaxLinesChanged)
        // Diff defaults every diff opens with: view mode "inline" | "split" | "hunk"; context lines, -1 = whole file
        Q_PROPERTY(QString diffDefaultViewMode READ diffDefaultViewMode WRITE setDiffDefaultViewMode
                       NOTIFY diffDefaultViewModeChanged)
        Q_PROPERTY(int diffDefaultContextLines READ diffDefaultContextLines WRITE setDiffDefaultContextLines
                       NOTIFY diffDefaultContextLinesChanged)
        Q_PROPERTY(bool diffWrapCode READ diffWrapCode WRITE setDiffWrapCode NOTIFY diffWrapCodeChanged)
        Q_PROPERTY(bool diffWrapMarkdown READ diffWrapMarkdown WRITE setDiffWrapMarkdown NOTIFY diffWrapMarkdownChanged)
        Q_PROPERTY(bool diffMarkdownPreview READ diffMarkdownPreview WRITE setDiffMarkdownPreview
                       NOTIFY diffMarkdownPreviewChanged)
        Q_PROPERTY(bool diffSvgPreview READ diffSvgPreview WRITE setDiffSvgPreview NOTIFY diffSvgPreviewChanged)
        // On by default: looking up an avatar sends the author's e-mail address to the server of the repository's remote
        Q_PROPERTY(bool onlineAvatarLookup READ onlineAvatarLookup WRITE setOnlineAvatarLookup
                       NOTIFY onlineAvatarLookupChanged)
        // Custom avatar (local, works with online avatars off): the stored image as a file URL ("" = none)
        // and the e-mail addresses or patterns ('*' = any text) whose commits show it
        Q_PROPERTY(QString customAvatarUrl READ customAvatarUrl NOTIFY customAvatarChanged)
        Q_PROPERTY(QStringList customAvatarEmails READ customAvatarEmails WRITE setCustomAvatarEmails
                       NOTIFY customAvatarChanged)
        // "left" | "right": side of the sidebar (commit list + files) next to an open diff
        Q_PROPERTY(QString diffSidebarSide READ diffSidebarSide WRITE setDiffSidebarSide NOTIFY diffSidebarSideChanged)

        Q_PROPERTY(bool multiDigitTabNumbers READ multiDigitTabNumbers WRITE setMultiDigitTabNumbers
                       NOTIFY multiDigitTabNumbersChanged)
        Q_PROPERTY(int tabNumberDelayMs READ tabNumberDelayMs WRITE setTabNumberDelayMs NOTIFY tabNumberDelayMsChanged)
        // Integrated terminal (TerminalSettings): every property notifies terminalSettingsChanged.
        // "hidden" | "restore" | "open": whether the terminal is shown at startup
        Q_PROPERTY(QString terminalStartupMode READ terminalStartupMode WRITE setTerminalStartupMode
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(bool terminalOpenOnRepositoryOpen READ terminalOpenOnRepositoryOpen
                       WRITE setTerminalOpenOnRepositoryOpen NOTIFY terminalSettingsChanged)
        // Id of a detected shell; "" = the first one detected
        Q_PROPERTY(QString terminalDefaultShell READ terminalDefaultShell WRITE setTerminalDefaultShell
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(int terminalFontSize READ terminalFontSize WRITE setTerminalFontSize NOTIFY terminalSettingsChanged)
        Q_PROPERTY(bool terminalPagerEnabled READ terminalPagerEnabled WRITE setTerminalPagerEnabled
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(int terminalPagerThreshold READ terminalPagerThreshold WRITE setTerminalPagerThreshold
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(int terminalScrollbackLines READ terminalScrollbackLines WRITE setTerminalScrollbackLines
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(bool terminalInlineSuggestions READ terminalInlineSuggestions WRITE setTerminalInlineSuggestions
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(bool terminalSmartEnter READ terminalSmartEnter WRITE setTerminalSmartEnter
                       NOTIFY terminalSettingsChanged)
        Q_PROPERTY(bool terminalHistoryEnabled READ terminalHistoryEnabled WRITE setTerminalHistoryEnabled
                       NOTIFY terminalSettingsChanged)
        // 0 = unlimited
        Q_PROPERTY(int terminalHistoryMaxEntries READ terminalHistoryMaxEntries WRITE setTerminalHistoryMaxEntries
                       NOTIFY terminalSettingsChanged)
        // Limits of the numeric terminal settings: {fontSize, pagerThreshold, scrollbackLines, historyMaxEntries},
        // each a map {min, max, default}
        Q_PROPERTY(QVariantMap terminalLimits READ terminalLimits CONSTANT)
        // Keyboard shortcut customizations: command id -> stored keys (FluxShortcutCatalog's format). Edited
        // through the FluxShortcuts singleton, which validates the keys and follows this property.
        Q_PROPERTY(QVariantMap shortcutOverrides READ shortcutOverrides NOTIFY shortcutOverridesChanged)
        // AI assistance. Off by default: while off, no AI control, service, thread, process or network activity.
        Q_PROPERTY(bool aiEnabled READ aiEnabled WRITE setAiEnabled NOTIFY aiEnabledChanged)
        Q_PROPERTY(bool aiQuickGenerate READ aiQuickGenerate WRITE setAiQuickGenerate NOTIFY aiQuickGenerateChanged)
        // "send_with_confirmation" | "send_without_confirmation" | "local_only" | "disabled": mode of every
        // repository without an exception
        Q_PROPERTY(QString aiDefaultRepositoryMode READ aiDefaultRepositoryMode WRITE setAiDefaultRepositoryMode
                       NOTIFY aiPreferencesChanged)
        // Exceptions: repository id -> mode code
        Q_PROPERTY(QVariantMap aiRepositoryModes READ aiRepositoryModes NOTIFY aiPreferencesChanged)
        // "Send without confirmation": the default or an exception uses it, and whether the provider configured now
        // is the destination approved for it (else every send asks for confirmation again)
        Q_PROPERTY(bool aiUsesSendWithoutConfirmation READ aiUsesSendWithoutConfirmation NOTIFY aiPreferencesChanged)
        Q_PROPERTY(bool aiUnconfirmedDestinationActive READ aiUnconfirmedDestinationActive NOTIFY aiPreferencesChanged)
        // "Kind · host · model" of the configured provider, "" when it is not configured
        Q_PROPERTY(QString aiProviderDestination READ aiProviderDestination NOTIFY aiProviderChanged)
        // OpenAI compatible provider. The key itself never reaches QML: only whether one is saved for this URL.
        Q_PROPERTY(QString aiProviderKind READ aiProviderKind NOTIFY aiProviderChanged)
        Q_PROPERTY(QString aiProviderBaseUrl READ aiProviderBaseUrl NOTIFY aiProviderChanged)
        Q_PROPERTY(QString aiProviderModel READ aiProviderModel NOTIFY aiProviderChanged)
        Q_PROPERTY(bool aiProviderHasKey READ aiProviderHasKey NOTIFY aiProviderChanged)
        /// Managed local engine (task 7.5c): a custom gf_llm_worker ("" for the managed one) and the model id.
        Q_PROPERTY(QString aiLocalWorkerPath READ aiLocalWorkerPath NOTIFY aiLocalChanged)
        Q_PROPERTY(QString aiLocalModel READ aiLocalModel NOTIFY aiLocalChanged)
        /// "auto", "off" or "on" (task 7.9).
        Q_PROPERTY(QString aiLocalGpu READ aiLocalGpu NOTIFY aiLocalChanged)
        Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

    public:
        explicit SettingsViewModel(const gf::settings::bl::SettingsService& service, QObject* parent = nullptr);
        ~SettingsViewModel() override = default;

        [[nodiscard]] QString language() const;
        [[nodiscard]] QVariantList availableLanguages() const;
        [[nodiscard]] QString cloneDefaultParentFolder() const;
        [[nodiscard]] bool restoreLastSession() const noexcept { return m_settings.restoreLastSession; }
        [[nodiscard]] QString autoFetchScope() const;
        [[nodiscard]] int autoFetchIntervalMinutes() const noexcept { return m_settings.autoFetchIntervalMinutes; }
        [[nodiscard]] QString theme() const;
        [[nodiscard]] bool showRepositories() const noexcept { return m_settings.showRepositories; }
        [[nodiscard]] bool showGroups() const noexcept { return m_settings.showGroups; }
        [[nodiscard]] bool showWorkspaces() const noexcept { return m_settings.showWorkspaces; }
        [[nodiscard]] QString multiSelectScope() const;
        [[nodiscard]] bool showInlineCommitDescription() const noexcept { return m_settings.showInlineCommitDescription; }
        [[nodiscard]] int diffMaxLines() const noexcept { return m_settings.diffMaxLines; }
        [[nodiscard]] QString diffDefaultViewMode() const;
        [[nodiscard]] int diffDefaultContextLines() const noexcept { return m_settings.diffDefaultContextLines; }
        [[nodiscard]] bool diffWrapCode() const noexcept { return m_settings.diffWrapCode; }
        [[nodiscard]] bool diffWrapMarkdown() const noexcept { return m_settings.diffWrapMarkdown; }
        [[nodiscard]] bool diffMarkdownPreview() const noexcept { return m_settings.diffMarkdownPreview; }
        [[nodiscard]] bool diffSvgPreview() const noexcept { return m_settings.diffSvgPreview; }
        [[nodiscard]] bool onlineAvatarLookup() const noexcept { return m_settings.onlineAvatarLookup; }
        [[nodiscard]] QString customAvatarUrl() const;
        [[nodiscard]] QStringList customAvatarEmails() const;
        /// Folder the custom avatar image is copied to (default: <app data>/avatars); for tests.
        void setAvatarStorageDir(const QString& dir) { m_avatarStorageDir = dir; }
        [[nodiscard]] const gf::settings::bo::TerminalSettings& terminalSettings() const noexcept
        {
            return m_settings.terminal;
        }
        [[nodiscard]] QString terminalStartupMode() const;
        [[nodiscard]] bool terminalOpenOnRepositoryOpen() const noexcept { return m_settings.terminal.openOnRepositoryOpen; }
        [[nodiscard]] QString terminalDefaultShell() const;
        [[nodiscard]] int terminalFontSize() const noexcept { return m_settings.terminal.fontSize; }
        [[nodiscard]] bool terminalPagerEnabled() const noexcept { return m_settings.terminal.pagerEnabled; }
        [[nodiscard]] int terminalPagerThreshold() const noexcept { return m_settings.terminal.pagerThreshold; }
        [[nodiscard]] int terminalScrollbackLines() const noexcept { return m_settings.terminal.scrollbackLines; }
        [[nodiscard]] bool terminalInlineSuggestions() const noexcept { return m_settings.terminal.inlineSuggestions; }
        [[nodiscard]] bool terminalSmartEnter() const noexcept { return m_settings.terminal.smartEnter; }
        [[nodiscard]] bool terminalHistoryEnabled() const noexcept { return m_settings.terminal.historyEnabled; }
        [[nodiscard]] int terminalHistoryMaxEntries() const noexcept { return m_settings.terminal.historyMaxEntries; }
        [[nodiscard]] static QVariantMap terminalLimits();
        [[nodiscard]] QString diffSidebarSide() const
        {
            return m_settings.diffSidebarOnRight ? QStringLiteral("right") : QStringLiteral("left");
        }
        [[nodiscard]] bool multiDigitTabNumbers() const noexcept { return m_settings.multiDigitTabNumbers; }
        [[nodiscard]] int tabNumberDelayMs() const noexcept { return m_settings.tabNumberDelayMs; }
        [[nodiscard]] QVariantMap shortcutOverrides() const;
        [[nodiscard]] bool aiEnabled() const noexcept { return m_settings.ai.enabled; }
        [[nodiscard]] bool aiQuickGenerate() const noexcept { return m_settings.aiQuickGenerate; }
        [[nodiscard]] QString aiDefaultRepositoryMode() const;
        [[nodiscard]] QVariantMap aiRepositoryModes() const;
        [[nodiscard]] bool aiUsesSendWithoutConfirmation() const;
        [[nodiscard]] bool aiUnconfirmedDestinationActive() const;
        [[nodiscard]] QString aiProviderDestination() const;
        /// Input of ai::bl::AiAccessPolicy, the check every AI entry point asks before it starts.
        [[nodiscard]] const gf::ai::bo::AiPreferences& aiPreferences() const noexcept { return m_settings.ai; }
        [[nodiscard]] const gf::ai::bo::AiProviderSettings& aiProvider() const noexcept { return m_settings.aiProvider; }
        /// "openai_compatible", "openai", "gemini" or "anthropic".
        [[nodiscard]] QString aiProviderKind() const
        {
            return QString::fromUtf8(gf::ai::bo::providerKindId(m_settings.aiProvider.kind));
        }
        [[nodiscard]] QString aiProviderBaseUrl() const { return QString::fromStdString(m_settings.aiProvider.baseUrl); }
        [[nodiscard]] QString aiProviderModel() const { return QString::fromStdString(m_settings.aiProvider.model); }
        [[nodiscard]] bool aiProviderHasKey() const noexcept { return m_settings.aiProvider.hasKey(); }
        [[nodiscard]] const gf::ai::bo::LocalEngineSettings& aiLocal() const noexcept { return m_settings.aiLocal; }
        [[nodiscard]] QString aiLocalWorkerPath() const { return QString::fromStdString(m_settings.aiLocal.workerPath); }
        [[nodiscard]] QString aiLocalModel() const { return QString::fromStdString(m_settings.aiLocal.modelId); }
        [[nodiscard]] QString aiLocalGpu() const { return QString::fromLatin1(gf::ai::bo::gpuModeId(m_settings.aiLocal.gpu)); }
        [[nodiscard]] QString lastError() const { return m_lastError; }
        [[nodiscard]] const gf::settings::bo::AppSettings& settings() const noexcept { return m_settings; }
        /// Takes the diff fields set in `profile` after they were stored elsewhere (ISettingsStore::setMany):
        /// nothing is written, the change signals are emitted as the setters do.
        void adoptDiff(const gf::layouts::bo::DiffProfile& profile);

        /// Unknown language codes are ignored.
        void setLanguage(const QString& code);
        void setCloneDefaultParentFolder(const QString& folder);
        void setRestoreLastSession(bool enabled);
        /// Unknown scopes are ignored.
        void setAutoFetchScope(const QString& scope);
        void setAutoFetchIntervalMinutes(int minutes);
        /// Unknown theme ids are ignored.
        void setTheme(const QString& themeId);
        void setShowRepositories(bool show);
        void setShowGroups(bool show);
        void setShowWorkspaces(bool show);
        /// Unknown modes are ignored.
        void setMultiSelectScope(const QString& mode);
        void setShowInlineCommitDescription(bool enabled);
        void setDiffMaxLines(int lines);
        /// Unknown modes are ignored.
        void setDiffDefaultViewMode(const QString& mode);
        /// Negative values mean the whole file; others are clamped to [0, kMaxDiffContextLines].
        void setDiffDefaultContextLines(int lines);
        void setDiffWrapCode(bool enabled);
        void setDiffWrapMarkdown(bool enabled);
        void setDiffMarkdownPreview(bool enabled);
        void setDiffSvgPreview(bool enabled);
        void setOnlineAvatarLookup(bool enabled);
        void setCustomAvatarEmails(const QStringList& emails);
        /// Copies `localPath` (any image Qt reads) as the custom avatar: cropped to a square, 128 px.
        /// False, with lastError set, when the file is not a readable image or cannot be stored.
        Q_INVOKABLE bool setCustomAvatarImage(const QString& localPath);
        Q_INVOKABLE void clearCustomAvatarImage();
        /// Unknown modes are ignored.
        void setTerminalStartupMode(const QString& mode);
        void setTerminalOpenOnRepositoryOpen(bool enabled);
        void setTerminalDefaultShell(const QString& shellId);
        /// The numbers are clamped to their limits (see terminalLimits); 0 history entries means unlimited.
        void setTerminalFontSize(int size);
        void setTerminalPagerEnabled(bool enabled);
        void setTerminalPagerThreshold(int lines);
        void setTerminalScrollbackLines(int lines);
        void setTerminalInlineSuggestions(bool enabled);
        void setTerminalSmartEnter(bool enabled);
        void setTerminalHistoryEnabled(bool enabled);
        void setTerminalHistoryMaxEntries(int entries);
        /// Values other than "left" / "right" are ignored.
        void setDiffSidebarSide(const QString& side);
        void setMultiDigitTabNumbers(bool enabled);
        void setTabNumberDelayMs(int ms);

        /// Shortcut customizations; each returns false (and sets lastError) when the storage fails.
        Q_INVOKABLE bool setShortcutOverride(const QString& id, const QString& value);
        Q_INVOKABLE bool removeShortcutOverride(const QString& id);
        /// Replaces all customizations with `overrides` (id -> string value); an empty map resets everything.
        Q_INVOKABLE bool replaceShortcutOverrides(const QVariantMap& overrides);

        void setAiEnabled(bool enabled);
        void setAiQuickGenerate(bool enabled);
        /// Unknown modes are ignored, and so is "send_without_confirmation" without a configured provider.
        void setAiDefaultRepositoryMode(const QString& mode);
        /// Exception for one repository; an empty `mode` brings it back to the default mode. Returns false (and
        /// sets lastError on a storage failure) when the mode or the id is rejected. "send_without_confirmation"
        /// needs a configured provider, which becomes the approved destination; the dialog asks the user first.
        Q_INVOKABLE bool setAiRepositoryMode(const QString& repositoryId, const QString& mode);
        /// Approves the provider configured now for "Send without confirmation" (after a provider change).
        Q_INVOKABLE bool approveAiUnconfirmedDestination();
        /// Mode that applies to `repositoryId` ("" when AI is off), as AiAccessPolicy computes it.
        Q_INVOKABLE QString aiEffectiveMode(const QString& repositoryId) const;
        /// Checks `baseUrl` with EndpointPolicy and stores it with `model`: "" on success, else the translated
        /// reason. A key saved for another URL is removed.
        /// Empty `kindId` keeps the current kind. Returns "" or the message to show.
        Q_INVOKABLE QString setAiProviderEndpoint(const QString& baseUrl, const QString& model, const QString& kindId = {});
        /// A custom worker: an absolute path or file:// URL to an existing regular file (executable on POSIX), or
        /// "" for the managed worker. Returns an error text, empty on success.
        Q_INVOKABLE QString setAiLocalWorkerPath(const QString& pathOrUrl);
        /// A model id of the catalog, or "" for the recommended one.
        Q_INVOKABLE bool setAiLocalModel(const QString& modelId);
        /// "auto", "off" or "on"; false for another value.
        Q_INVOKABLE bool setAiLocalGpu(const QString& mode);
        /// Base URL proposed for a provider kind ("" for the compatible protocol).
        Q_INVOKABLE QString aiProviderDefaultBaseUrl(const QString& kindId) const
        {
            return QString::fromUtf8(gf::ai::bo::defaultBaseUrl(gf::ai::bo::providerKindFromId(kindId.toStdString())));
        }
        /// Stores an encrypted key (AiProviderViewModel encrypts it off the GUI thread) for the current URL.
        bool setAiProviderEncryptedKey(const std::string& encoded);
        Q_INVOKABLE bool removeAiProviderKey();

    signals:
        void languageChanged(const QString& code);
        void cloneDefaultParentFolderChanged(const QString& folder);
        void restoreLastSessionChanged(bool enabled);
        void autoFetchScopeChanged(const QString& scope);
        void autoFetchIntervalMinutesChanged(int minutes);
        void themeChanged(const QString& themeId);
        void showRepositoriesChanged(bool show);
        void showGroupsChanged(bool show);
        void showWorkspacesChanged(bool show);
        void multiSelectScopeChanged(const QString& mode);
        void showInlineCommitDescriptionChanged(bool enabled);
        void diffMaxLinesChanged(int lines);
        void diffDefaultViewModeChanged(const QString& mode);
        void diffDefaultContextLinesChanged(int lines);
        void diffWrapCodeChanged(bool enabled);
        void diffWrapMarkdownChanged(bool enabled);
        void diffMarkdownPreviewChanged(bool enabled);
        void diffSvgPreviewChanged(bool enabled);
        void onlineAvatarLookupChanged(bool enabled);
        void customAvatarChanged();
        void terminalSettingsChanged();
        void diffSidebarSideChanged(const QString& side);
        void multiDigitTabNumbersChanged(bool enabled);
        void tabNumberDelayMsChanged(int ms);
        void shortcutOverridesChanged();
        void aiEnabledChanged(bool enabled);
        void aiQuickGenerateChanged();
        void aiPreferencesChanged();
        void aiProviderChanged();
        void aiLocalChanged();
        void lastErrorChanged(const QString& message);

    private:
        /// Stores the approved destination for "Send without confirmation": the current provider when a mode uses it,
        /// none otherwise. False on a storage failure.
        bool syncAiUnconfirmedDestination(bool approveCurrent);
        /// Applies a service result: on failure records the error and returns false.
        bool report(const std::expected<void, gf::settings::bl::SettingsServiceError>& result);
        void setHomeColumnVisible(gf::settings::bo::HomeColumn column, bool visible);
        /// Applies `change` to a copy of the terminal settings and saves it when the result differs.
        template <typename Change>
        void updateTerminal(Change&& change);

        const gf::settings::bl::SettingsService& m_service;
        gf::settings::bo::AppSettings m_settings;
        QString m_lastError;
        QString m_avatarStorageDir;
        void setLastError(const QString& message);
    };
} // namespace gf::desktop
