#pragma once

#include "core/modules/settings/bl/settings_service.hpp"
#include "core/modules/settings/bo/app_settings.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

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

        // Appearance: theme is "dark" | "light"
        Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
        Q_PROPERTY(bool showRepositories READ showRepositories WRITE setShowRepositories
                       NOTIFY showRepositoriesChanged)
        Q_PROPERTY(bool showGroups READ showGroups WRITE setShowGroups NOTIFY showGroupsChanged)
        Q_PROPERTY(bool showWorkspaces READ showWorkspaces WRITE setShowWorkspaces NOTIFY showWorkspacesChanged)

        // Commits: "single_branch" | "cross_branch"
        Q_PROPERTY(QString multiSelectScope READ multiSelectScope WRITE setMultiSelectScope
                       NOTIFY multiSelectScopeChanged)

        Q_PROPERTY(bool multiDigitTabNumbers READ multiDigitTabNumbers WRITE setMultiDigitTabNumbers
                       NOTIFY multiDigitTabNumbersChanged)
        Q_PROPERTY(int tabNumberDelayMs READ tabNumberDelayMs WRITE setTabNumberDelayMs NOTIFY tabNumberDelayMsChanged)
        Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

    public:
        explicit SettingsViewModel(const gf::settings::bl::SettingsService& service, QObject* parent = nullptr);
        ~SettingsViewModel() override = default;

        [[nodiscard]] QString language() const;
        [[nodiscard]] QVariantList availableLanguages() const;
        [[nodiscard]] QString cloneDefaultParentFolder() const;
        [[nodiscard]] QString theme() const;
        [[nodiscard]] bool showRepositories() const noexcept { return m_settings.showRepositories; }
        [[nodiscard]] bool showGroups() const noexcept { return m_settings.showGroups; }
        [[nodiscard]] bool showWorkspaces() const noexcept { return m_settings.showWorkspaces; }
        [[nodiscard]] QString multiSelectScope() const;
        [[nodiscard]] bool multiDigitTabNumbers() const noexcept { return m_settings.multiDigitTabNumbers; }
        [[nodiscard]] int tabNumberDelayMs() const noexcept { return m_settings.tabNumberDelayMs; }
        [[nodiscard]] QString lastError() const { return m_lastError; }
        [[nodiscard]] const gf::settings::bo::AppSettings& settings() const noexcept { return m_settings; }

        /// Unknown language codes are ignored.
        void setLanguage(const QString& code);
        void setCloneDefaultParentFolder(const QString& folder);
        /// Unknown theme ids are ignored.
        void setTheme(const QString& themeId);
        void setShowRepositories(bool show);
        void setShowGroups(bool show);
        void setShowWorkspaces(bool show);
        /// Unknown modes are ignored.
        void setMultiSelectScope(const QString& mode);
        void setMultiDigitTabNumbers(bool enabled);
        void setTabNumberDelayMs(int ms);

    signals:
        void languageChanged(const QString& code);
        void cloneDefaultParentFolderChanged(const QString& folder);
        void themeChanged(const QString& themeId);
        void showRepositoriesChanged(bool show);
        void showGroupsChanged(bool show);
        void showWorkspacesChanged(bool show);
        void multiSelectScopeChanged(const QString& mode);
        void multiDigitTabNumbersChanged(bool enabled);
        void tabNumberDelayMsChanged(int ms);
        void lastErrorChanged(const QString& message);

    private:
        /// Applies a service result: on failure records the error and returns false.
        bool report(const std::expected<void, gf::settings::bl::SettingsServiceError>& result);
        void setHomeColumnVisible(gf::settings::bo::HomeColumn column, bool visible);

        const gf::settings::bl::SettingsService& m_service;
        gf::settings::bo::AppSettings m_settings;
        QString m_lastError;
    };
} // namespace gf::desktop
