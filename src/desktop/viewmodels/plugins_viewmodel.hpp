#pragma once

#include "core/modules/plugins/bl/plugin_manager_service.hpp"
#include "core/modules/plugins/ports/plugin_installer.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <thread>

namespace gf::desktop
{
    /// QML facade for Settings > Plugins: manages official plugins, installation/uninstallation
    /// of prebuilt binaries, binary resolution mode, and plugin-specific options.
    class PluginsViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(QVariantList plugins READ plugins NOTIFY pluginsChanged)
        Q_PROPERTY(bool hasEnabledCodeStatsPlugin READ hasEnabledCodeStatsPlugin NOTIFY pluginsChanged)
        Q_PROPERTY(bool hasEnabledSecretScannerPlugin READ hasEnabledSecretScannerPlugin NOTIFY pluginsChanged)
        Q_PROPERTY(bool hasEnabledChangelogPlugin READ hasEnabledChangelogPlugin NOTIFY pluginsChanged)
        Q_PROPERTY(bool hasEnabledCodeSearchPlugin READ hasEnabledCodeSearchPlugin NOTIFY pluginsChanged)
        Q_PROPERTY(bool hasEnabledHistoryRewriterPlugin READ hasEnabledHistoryRewriterPlugin NOTIFY pluginsChanged)
        Q_PROPERTY(bool hasAnyEnabledPlugin READ hasAnyEnabledPlugin NOTIFY pluginsChanged)
        Q_PROPERTY(QString busyPluginId READ busyPluginId NOTIFY installStateChanged)
        Q_PROPERTY(bool isInstalling READ isInstalling NOTIFY installStateChanged)
        Q_PROPERTY(double installProgress READ installProgress NOTIFY installStateChanged)
        Q_PROPERTY(QString installStageText READ installStageText NOTIFY installStateChanged)
        Q_PROPERTY(QString lastError READ lastError NOTIFY feedbackChanged)
        Q_PROPERTY(QString lastSuccessMessage READ lastSuccessMessage NOTIFY feedbackChanged)

    public:
        PluginsViewModel(plugins::bl::PluginManagerService& managerService,
                         plugins::ports::IPluginInstaller& installer,
                         QObject* parent = nullptr);
        ~PluginsViewModel() override;

        [[nodiscard]] QVariantList plugins() const { return m_plugins; }
        [[nodiscard]] bool hasEnabledCodeStatsPlugin() const noexcept { return m_hasEnabledCodeStatsPlugin; }
        [[nodiscard]] bool hasEnabledSecretScannerPlugin() const noexcept { return m_hasEnabledSecretScannerPlugin; }
        [[nodiscard]] bool hasEnabledChangelogPlugin() const noexcept { return m_hasEnabledChangelogPlugin; }
        [[nodiscard]] bool hasEnabledCodeSearchPlugin() const noexcept { return m_hasEnabledCodeSearchPlugin; }
        [[nodiscard]] bool hasEnabledHistoryRewriterPlugin() const noexcept { return m_hasEnabledHistoryRewriterPlugin; }
        [[nodiscard]] bool hasAnyEnabledPlugin() const noexcept
        {
            return m_hasEnabledCodeStatsPlugin || m_hasEnabledSecretScannerPlugin
                || m_hasEnabledChangelogPlugin || m_hasEnabledCodeSearchPlugin || m_hasEnabledHistoryRewriterPlugin;
        }
        [[nodiscard]] QString busyPluginId() const { return m_busyPluginId; }
        [[nodiscard]] bool isInstalling() const noexcept { return !m_busyPluginId.isEmpty(); }
        [[nodiscard]] double installProgress() const noexcept { return m_installProgress; }
        [[nodiscard]] QString installStageText() const { return m_installStageText; }
        [[nodiscard]] QString lastError() const { return m_lastError; }
        [[nodiscard]] QString lastSuccessMessage() const { return m_lastSuccessMessage; }

        Q_INVOKABLE void refresh();
        Q_INVOKABLE void installPlugin(const QString& pluginId);
        Q_INVOKABLE void cancelInstall();
        Q_INVOKABLE void uninstallPlugin(const QString& pluginId);
        Q_INVOKABLE void setPluginEnabled(const QString& pluginId, bool enabled);
        Q_INVOKABLE void setBinaryMode(const QString& pluginId, const QString& mode);
        Q_INVOKABLE void setCustomBinaryPath(const QString& pluginId, const QString& path);
        Q_INVOKABLE void setTokeiOptions(const QString& excludePatterns,
                                         bool includeHidden,
                                         const QString& sortBy);
        Q_INVOKABLE void setGitleaksOptions(const QString& defaultScope, bool redactSecrets);
        Q_INVOKABLE void setGitCliffOptions(const QString& defaultScope, bool stripHeader);
        /// Interpreter used by a script plugin (empty = look it up in PATH).
        Q_INVOKABLE void setInterpreterPath(const QString& pluginId, const QString& path);
        /// git-filter-repo: backup folder (absolute, empty = default) and backups kept per repository (0 = all).
        Q_INVOKABLE void setHistoryRewriteOptions(const QString& backupDirectory, int keepBackups);
        Q_INVOKABLE void setRipgrepOptions(const QString& defaultGlobs, bool includeHidden, int maxResults);
        Q_INVOKABLE void clearFeedback();

    signals:
        void pluginsChanged();
        void installStateChanged();
        void feedbackChanged();

    private:
        void applyStates(const std::vector<plugins::bo::PluginState>& states);
        void setFeedback(const QString& error, const QString& success);
        [[nodiscard]] static QString formatStageText(plugins::ports::PluginInstallStage stage);

        plugins::bl::PluginManagerService& m_managerService;
        plugins::ports::IPluginInstaller& m_installer;

        QVariantList m_plugins;
        bool m_hasEnabledCodeStatsPlugin = false;
        bool m_hasEnabledSecretScannerPlugin = false;
        bool m_hasEnabledChangelogPlugin = false;
        bool m_hasEnabledCodeSearchPlugin = false;
        bool m_hasEnabledHistoryRewriterPlugin = false;
        QString m_busyPluginId;
        double m_installProgress = 0.0;
        QString m_installStageText;
        QString m_lastError;
        QString m_lastSuccessMessage;

        std::jthread m_installThread;
    };
} // namespace gf::desktop
