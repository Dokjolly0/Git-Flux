#include "desktop/viewmodels/plugins_viewmodel.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>
#include <QVariantMap>

namespace gf::desktop
{
    namespace
    {
        using plugins::bl::PluginSettingsCodec;
        using plugins::bo::BinaryResolutionMode;
        using plugins::bo::CodeStatsSortBy;
        using plugins::bo::PluginCapability;
        using plugins::bo::PluginState;
        using plugins::ports::PluginInstallProgress;
        using plugins::ports::PluginInstallStage;
    } // namespace

    PluginsViewModel::PluginsViewModel(plugins::bl::PluginManagerService& managerService,
                                       plugins::ports::IPluginInstaller& installer,
                                       QObject* parent)
        : QObject(parent)
        , m_managerService(managerService)
        , m_installer(installer)
    {
        refresh();
    }

    PluginsViewModel::~PluginsViewModel()
    {
        if (m_installThread.joinable())
        {
            m_installThread.request_stop();
            m_installThread.join();
        }
    }

    QString PluginsViewModel::formatStageText(const PluginInstallStage stage)
    {
        switch (stage)
        {
        case PluginInstallStage::Downloading: return tr("Downloading verified binary...");
        case PluginInstallStage::VerifyingChecksum: return tr("Verifying SHA-256 checksum...");
        case PluginInstallStage::Extracting: return tr("Extracting binary...");
        case PluginInstallStage::Finalizing: return tr("Finalizing installation...");
        }
        return tr("Installing...");
    }

    void PluginsViewModel::setFeedback(const QString& error, const QString& success)
    {
        if (m_lastError != error || m_lastSuccessMessage != success)
        {
            m_lastError = error;
            m_lastSuccessMessage = success;
            emit feedbackChanged();
        }
    }

    void PluginsViewModel::clearFeedback()
    {
        setFeedback({}, {});
    }

    void PluginsViewModel::applyStates(const std::vector<PluginState>& states)
    {
        QVariantList list;
        list.reserve(static_cast<qsizetype>(states.size()));
        bool hasCodeStats = false;
        bool hasSecretScanner = false;
        bool hasChangelog = false;
        bool hasCodeSearch = false;
        bool hasHistoryRewriter = false;

        for (const auto& s : states)
        {
            if (s.config.enabled && s.isReady())
            {
                switch (s.descriptor.capability)
                {
                case PluginCapability::CodeStats: hasCodeStats = true; break;
                case PluginCapability::SecretScanner: hasSecretScanner = true; break;
                case PluginCapability::ChangelogGenerator: hasChangelog = true; break;
                case PluginCapability::CodeSearch: hasCodeSearch = true; break;
                case PluginCapability::HistoryRewriter: hasHistoryRewriter = true; break;
                }
            }

            QVariantMap item;
            item[QStringLiteral("id")] = QString::fromStdString(s.descriptor.id);
            item[QStringLiteral("displayName")] = QString::fromStdString(s.descriptor.displayName);
            item[QStringLiteral("summary")] = translateCoreMessage(s.descriptor.summary);
            item[QStringLiteral("homepageUrl")] = QString::fromStdString(s.descriptor.homepageUrl);
            item[QStringLiteral("license")] = QString::fromStdString(s.descriptor.license);
            item[QStringLiteral("origin")] = QString::fromLatin1(
                plugins::bo::toCode(s.descriptor.origin).data(),
                static_cast<qsizetype>(plugins::bo::toCode(s.descriptor.origin).size()));
            item[QStringLiteral("capability")] = QString::fromLatin1(
                plugins::bo::toCode(s.descriptor.capability).data(),
                static_cast<qsizetype>(plugins::bo::toCode(s.descriptor.capability).size()));
            item[QStringLiteral("executableBaseName")] = QString::fromStdString(s.descriptor.executableBaseName);
            item[QStringLiteral("latestVersion")] = QString::fromStdString(s.descriptor.latestVersion);
            item[QStringLiteral("enabled")] = s.config.enabled;
            item[QStringLiteral("binaryMode")] = QString::fromLatin1(
                plugins::bo::toCode(s.config.binaryMode).data(),
                static_cast<qsizetype>(plugins::bo::toCode(s.config.binaryMode).size()));
            item[QStringLiteral("customBinaryPath")] = QString::fromStdString(s.config.customBinaryPath);
            item[QStringLiteral("managedVersion")] = QString::fromStdString(s.config.managedVersion);
            item[QStringLiteral("hasManagedInstall")] = !s.config.managedBinaryPath.empty();
            item[QStringLiteral("resolvedBinaryPath")] = pathToQString(s.resolvedBinaryPath);
            item[QStringLiteral("detectedSystemPath")] = pathToQString(s.detectedSystemPath);
            item[QStringLiteral("detectedVersion")] = QString::fromStdString(s.detectedVersion);
            item[QStringLiteral("status")] = QString::fromLatin1(
                plugins::bo::toCode(s.status).data(),
                static_cast<qsizetype>(plugins::bo::toCode(s.status).size()));
            item[QStringLiteral("isReady")] = s.isReady();
            item[QStringLiteral("hasPrebuilt")] = s.hasPrebuiltForCurrentPlatform;
            item[QStringLiteral("lastError")] = translateCoreMessage(s.lastError);
            item[QStringLiteral("runtime")] = QString::fromLatin1(
                plugins::bo::toCode(s.descriptor.runtime).data(),
                static_cast<qsizetype>(plugins::bo::toCode(s.descriptor.runtime).size()));
            item[QStringLiteral("minRuntimeVersion")] = QString::fromStdString(s.descriptor.minRuntimeVersion);
            item[QStringLiteral("runtimeInterpreterPath")] = pathToQString(s.runtimeInterpreterPath);
            item[QStringLiteral("runtimeVersion")] = QString::fromStdString(s.runtimeVersion);
            {
                const auto it = s.config.options.find(plugins::bl::PluginManagerService::kInterpreterPathOption);
                item[QStringLiteral("interpreterPath")] =
                    it != s.config.options.end() ? QString::fromStdString(it->second) : QString();
            }

            if (s.descriptor.id == plugins::bo::kTokeiPluginId)
            {
                const auto opts = PluginSettingsCodec::extractCodeStatsOptions(s.config);
                item[QStringLiteral("excludePatterns")] =
                    QString::fromStdString(PluginSettingsCodec::formatExcludePatterns(opts.excludePatterns));
                item[QStringLiteral("includeHidden")] = opts.includeHidden;
                item[QStringLiteral("sortBy")] = QString::fromLatin1(
                    plugins::bo::toCode(opts.sortBy).data(),
                    static_cast<qsizetype>(plugins::bo::toCode(opts.sortBy).size()));
            }
            else if (s.descriptor.id == plugins::bo::kGitleaksPluginId)
            {
                const auto opts = PluginSettingsCodec::extractSecretScanOptions(s.config);
                item[QStringLiteral("defaultScope")] = QString::fromLatin1(
                    plugins::bo::toCode(opts.scope).data(),
                    static_cast<qsizetype>(plugins::bo::toCode(opts.scope).size()));
                item[QStringLiteral("redactSecrets")] = opts.redactSecrets;
            }
            else if (s.descriptor.id == plugins::bo::kGitCliffPluginId)
            {
                const auto opts = PluginSettingsCodec::extractChangelogOptions(s.config);
                item[QStringLiteral("defaultScope")] = QString::fromLatin1(
                    plugins::bo::toCode(opts.scope).data(),
                    static_cast<qsizetype>(plugins::bo::toCode(opts.scope).size()));
                item[QStringLiteral("stripHeader")] = opts.stripHeader;
            }
            else if (s.descriptor.id == plugins::bo::kGitFilterRepoPluginId)
            {
                const auto opts = PluginSettingsCodec::extractHistoryRewriteOptions(s.config);
                item[QStringLiteral("backupDirectory")] = QString::fromStdString(opts.backupDirectory);
                item[QStringLiteral("keepBackups")] = opts.keepBackups;
            }
            else if (s.descriptor.id == plugins::bo::kRipgrepPluginId)
            {
                const auto opts = PluginSettingsCodec::extractCodeSearchOptions(s.config);
                item[QStringLiteral("defaultGlobs")] =
                    QString::fromStdString(PluginSettingsCodec::formatExcludePatterns(opts.globFilters));
                item[QStringLiteral("includeHidden")] = opts.includeHidden;
                item[QStringLiteral("maxResults")] = static_cast<int>(opts.maxResults);
            }
            list.append(std::move(item));
        }

        m_plugins = std::move(list);
        m_hasEnabledCodeStatsPlugin = hasCodeStats;
        m_hasEnabledSecretScannerPlugin = hasSecretScanner;
        m_hasEnabledChangelogPlugin = hasChangelog;
        m_hasEnabledCodeSearchPlugin = hasCodeSearch;
        m_hasEnabledHistoryRewriterPlugin = hasHistoryRewriter;
        emit pluginsChanged();
    }

    void PluginsViewModel::refresh()
    {
        auto listed = m_managerService.listPlugins();
        if (!listed)
        {
            setFeedback(translateCoreMessage(listed.error().message), {});
            return;
        }
        applyStates(*listed);
    }

    void PluginsViewModel::installPlugin(const QString& pluginId)
    {
        if (!m_busyPluginId.isEmpty())
        {
            return;
        }

        const std::string idUtf8 = pluginId.toStdString();
        auto stateRes = m_managerService.getPluginState(idUtf8);
        if (!stateRes)
        {
            setFeedback(translateCoreMessage(stateRes.error().message), {});
            return;
        }

        const auto asset = stateRes->descriptor.findAssetFor(m_managerService.platformTarget());
        if (!asset)
        {
            setFeedback(tr("No precompiled binary is available for this platform. Use System PATH or Custom path instead."),
                        {});
            return;
        }

        if (m_installThread.joinable())
        {
            m_installThread.join();
        }

        clearFeedback();
        m_busyPluginId = pluginId;
        m_installProgress = -1.0;
        m_installStageText = formatStageText(PluginInstallStage::Downloading);
        emit installStateChanged();

        const auto descriptor = stateRes->descriptor;
        const auto releaseAsset = *asset;
        QPointer<PluginsViewModel> self(this);

        m_installThread = std::jthread([this, self, descriptor, releaseAsset, pluginId](std::stop_token stopToken)
        {
            auto onProgress = [self](const PluginInstallProgress& prog)
            {
                if (!self) return;
                const double ratio = (prog.stage == PluginInstallStage::Downloading && prog.bytesTotal > 0)
                                         ? static_cast<double>(prog.bytesReceived)
                                             / static_cast<double>(prog.bytesTotal)
                                         : -1.0;
                const QString stageText = formatStageText(prog.stage);
                QMetaObject::invokeMethod(
                    self,
                    [self, ratio, stageText]()
                    {
                        if (!self) return;
                        self->m_installProgress = ratio;
                        self->m_installStageText = stageText;
                        emit self->installStateChanged();
                    },
                    Qt::QueuedConnection);
            };

            auto installRes = m_installer.installPrebuilt(descriptor, releaseAsset, onProgress, stopToken);

            QMetaObject::invokeMethod(
                self,
                [self, pluginId, descriptor, installRes = std::move(installRes)]() mutable
                {
                    if (!self) return;
                    self->m_busyPluginId.clear();
                    self->m_installProgress = 0.0;
                    self->m_installStageText.clear();
                    emit self->installStateChanged();

                    if (!installRes)
                    {
                        if (installRes.error().code == plugins::bo::PluginErrorCode::Cancelled)
                        {
                            self->setFeedback({}, tr("Plugin installation cancelled."));
                        }
                        else
                        {
                            self->setFeedback(translateCoreMessage(installRes.error().message), {});
                        }
                        self->refresh();
                        return;
                    }

                    auto recorded = self->m_managerService.recordManagedInstall(
                        descriptor.id, installRes->version, installRes->installedBinaryPath, true);
                    if (!recorded)
                    {
                        self->setFeedback(translateCoreMessage(recorded.error().message), {});
                    }
                    else
                    {
                        self->setFeedback(
                            {},
                            tr("%1 %2 installed and verified.")
                                .arg(QString::fromStdString(descriptor.displayName),
                                     QString::fromStdString(installRes->version)));
                    }
                    self->refresh();
                },
                Qt::QueuedConnection);
        });
    }

    void PluginsViewModel::cancelInstall()
    {
        if (m_installThread.joinable())
        {
            m_installThread.request_stop();
        }
    }

    void PluginsViewModel::uninstallPlugin(const QString& pluginId)
    {
        if (!m_busyPluginId.isEmpty()) return;

        const std::string idUtf8 = pluginId.toStdString();
        auto removed = m_installer.uninstallManaged(idUtf8);
        if (!removed)
        {
            setFeedback(translateCoreMessage(removed.error().message), {});
            return;
        }
        auto cleared = m_managerService.clearManagedInstall(idUtf8);
        if (!cleared)
        {
            setFeedback(translateCoreMessage(cleared.error().message), {});
            return;
        }
        setFeedback({}, tr("Managed plugin binary removed."));
        refresh();
    }

    void PluginsViewModel::setPluginEnabled(const QString& pluginId, const bool enabled)
    {
        auto res = m_managerService.setEnabled(pluginId.toStdString(), enabled);
        if (!res)
        {
            setFeedback(translateCoreMessage(res.error().message), {});
        }
        else
        {
            clearFeedback();
        }
        refresh();
    }

    void PluginsViewModel::setBinaryMode(const QString& pluginId, const QString& mode)
    {
        const auto parsed = plugins::bo::parseBinaryResolutionMode(mode.toStdString());
        if (!parsed) return;

        auto res = m_managerService.setBinaryMode(pluginId.toStdString(), *parsed);
        if (!res)
        {
            setFeedback(translateCoreMessage(res.error().message), {});
        }
        else
        {
            clearFeedback();
        }
        refresh();
    }

    void PluginsViewModel::setCustomBinaryPath(const QString& pluginId, const QString& path)
    {
        auto res = m_managerService.setCustomBinaryPath(pluginId.toStdString(), path.toStdString());
        if (!res)
        {
            setFeedback(translateCoreMessage(res.error().message), {});
        }
        else
        {
            clearFeedback();
        }
        refresh();
    }

    void PluginsViewModel::setTokeiOptions(const QString& excludePatterns,
                                           const bool includeHidden,
                                           const QString& sortBy)
    {
        const std::string normalizedPatterns =
            PluginSettingsCodec::formatExcludePatterns(PluginSettingsCodec::parseExcludePatterns(excludePatterns.toStdString()));
        const auto parsedSort = plugins::bo::parseCodeStatsSortBy(sortBy.toStdString()).value_or(CodeStatsSortBy::Code);

        auto r1 = m_managerService.setPluginOption(
            plugins::bo::kTokeiPluginId, plugins::bl::option_keys::kTokeiExcludePatterns, normalizedPatterns);
        auto r2 = m_managerService.setPluginOption(
            plugins::bo::kTokeiPluginId, plugins::bl::option_keys::kTokeiIncludeHidden,
            includeHidden ? "true" : "false");
        auto r3 = m_managerService.setPluginOption(
            plugins::bo::kTokeiPluginId, plugins::bl::option_keys::kTokeiSortBy, plugins::bo::toCode(parsedSort));

        if (!r1) setFeedback(translateCoreMessage(r1.error().message), {});
        else if (!r2) setFeedback(translateCoreMessage(r2.error().message), {});
        else if (!r3) setFeedback(translateCoreMessage(r3.error().message), {});
        else clearFeedback();

        refresh();
    }

    void PluginsViewModel::setGitleaksOptions(const QString& defaultScope, const bool redactSecrets)
    {
        const auto parsedScope =
            plugins::bo::parseSecretScanScope(defaultScope.toStdString()).value_or(plugins::bo::SecretScanScope::WorkingTree);

        auto r1 = m_managerService.setPluginOption(
            plugins::bo::kGitleaksPluginId, plugins::bl::option_keys::kGitleaksDefaultScope,
            plugins::bo::toCode(parsedScope));
        auto r2 = m_managerService.setPluginOption(
            plugins::bo::kGitleaksPluginId, plugins::bl::option_keys::kGitleaksRedactSecrets,
            redactSecrets ? "true" : "false");

        if (!r1) setFeedback(translateCoreMessage(r1.error().message), {});
        else if (!r2) setFeedback(translateCoreMessage(r2.error().message), {});
        else clearFeedback();

        refresh();
    }

    void PluginsViewModel::setGitCliffOptions(const QString& defaultScope, const bool stripHeader)
    {
        const auto parsedScope =
            plugins::bo::parseChangelogScope(defaultScope.toStdString()).value_or(plugins::bo::ChangelogScope::Unreleased);

        auto r1 = m_managerService.setPluginOption(
            plugins::bo::kGitCliffPluginId, plugins::bl::option_keys::kGitCliffDefaultScope,
            plugins::bo::toCode(parsedScope));
        auto r2 = m_managerService.setPluginOption(
            plugins::bo::kGitCliffPluginId, plugins::bl::option_keys::kGitCliffStripHeader,
            stripHeader ? "true" : "false");

        if (!r1) setFeedback(translateCoreMessage(r1.error().message), {});
        else if (!r2) setFeedback(translateCoreMessage(r2.error().message), {});
        else clearFeedback();

        refresh();
    }

    void PluginsViewModel::setInterpreterPath(const QString& pluginId, const QString& path)
    {
        const std::string trimmed = path.trimmed().toStdString();
        if (!trimmed.empty() && !qStringToPath(path.trimmed()).is_absolute())
        {
            setFeedback(tr("The interpreter path must be absolute."), {});
            return;
        }
        auto res = m_managerService.setPluginOption(
            pluginId.toStdString(), plugins::bl::PluginManagerService::kInterpreterPathOption, trimmed);
        if (!res) setFeedback(translateCoreMessage(res.error().message), {});
        else clearFeedback();
        refresh();
    }

    void PluginsViewModel::setHistoryRewriteOptions(const QString& backupDirectory, const int keepBackups)
    {
        const QString dir = backupDirectory.trimmed();
        if (!dir.isEmpty() && !qStringToPath(dir).is_absolute())
        {
            setFeedback(tr("The backup folder must be an absolute path."), {});
            return;
        }
        auto r1 = m_managerService.setPluginOption(plugins::bo::kGitFilterRepoPluginId,
                                                   plugins::bl::option_keys::kFilterRepoBackupDirectory, dir.toStdString());
        auto r2 = m_managerService.setPluginOption(plugins::bo::kGitFilterRepoPluginId,
                                                   plugins::bl::option_keys::kFilterRepoKeepBackups,
                                                   std::to_string(std::clamp(keepBackups, 0, 100)));
        if (!r1) setFeedback(translateCoreMessage(r1.error().message), {});
        else if (!r2) setFeedback(translateCoreMessage(r2.error().message), {});
        else clearFeedback();
        refresh();
    }

    void PluginsViewModel::setRipgrepOptions(const QString& defaultGlobs,
                                             const bool includeHidden,
                                             const int maxResults)
    {
        const std::string normalizedGlobs =
            PluginSettingsCodec::formatExcludePatterns(PluginSettingsCodec::parseExcludePatterns(defaultGlobs.toStdString()));
        const int clampedMax = std::clamp(maxResults, 50, 5000);

        auto r1 = m_managerService.setPluginOption(
            plugins::bo::kRipgrepPluginId, plugins::bl::option_keys::kRipgrepDefaultGlobs, normalizedGlobs);
        auto r2 = m_managerService.setPluginOption(
            plugins::bo::kRipgrepPluginId, plugins::bl::option_keys::kRipgrepIncludeHidden,
            includeHidden ? "true" : "false");
        auto r3 = m_managerService.setPluginOption(
            plugins::bo::kRipgrepPluginId, plugins::bl::option_keys::kRipgrepMaxResults,
            std::to_string(clampedMax));

        if (!r1) setFeedback(translateCoreMessage(r1.error().message), {});
        else if (!r2) setFeedback(translateCoreMessage(r2.error().message), {});
        else if (!r3) setFeedback(translateCoreMessage(r3.error().message), {});
        else clearFeedback();

        refresh();
    }
} // namespace gf::desktop
