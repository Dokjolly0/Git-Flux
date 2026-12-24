#include "desktop/viewmodels/settings_viewmodel.hpp"

#include "core/modules/ai/bl/endpoint_policy.hpp"
#include "core/modules/ai/bl/provider_protocol.hpp"
#include "core/modules/ai/bl/local_engine_catalog.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/i18n/core_message_translator.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"

#include <QVariantMap>
#include <QUrl>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QStandardPaths>

#include <algorithm>
#include <filesystem>

namespace gf::desktop
{
    namespace bo = gf::settings::bo;

    namespace
    {
        [[nodiscard]] QString fromCode(const std::string_view code)
        {
            return QString::fromUtf8(code.data(), static_cast<qsizetype>(code.size()));
        }

        /// Language names are shown in their own language and are intentionally not translated.
        [[nodiscard]] QString nativeName(const bo::AppLanguage language)
        {
            switch (language)
            {
            case bo::AppLanguage::English: return QStringLiteral("English");
            case bo::AppLanguage::Italian: return QStringLiteral("Italiano");
            }
            return {};
        }
    } // namespace

    SettingsViewModel::SettingsViewModel(const gf::settings::bl::SettingsService& service, QObject* parent)
        : QObject(parent),
          m_service(service)
    {
        if (auto loaded = m_service.loadAll())
        {
            m_settings = *loaded;
        }
        else
        {
            m_lastError = QString::fromStdString(loaded.error().message);
        }
    }

    QString SettingsViewModel::language() const
    {
        return fromCode(bo::toCode(m_settings.language));
    }

    QVariantList SettingsViewModel::availableLanguages() const
    {
        QVariantList list;
        for (const auto language : bo::kSupportedLanguages)
        {
            list.push_back(QVariantMap{
                {QStringLiteral("code"), fromCode(bo::toCode(language))},
                {QStringLiteral("name"), nativeName(language)},
            });
        }
        return list;
    }

    QString SettingsViewModel::cloneDefaultParentFolder() const
    {
        return QString::fromStdString(m_settings.cloneDefaultParentFolder);
    }

    QString SettingsViewModel::autoFetchScope() const
    {
        return fromCode(bo::toCode(m_settings.autoFetchScope));
    }

    QString SettingsViewModel::theme() const
    {
        return fromCode(bo::toCode(m_settings.theme));
    }

    QString SettingsViewModel::multiSelectScope() const
    {
        return fromCode(bo::toCode(m_settings.multiSelectScope));
    }

    QString SettingsViewModel::diffDefaultViewMode() const
    {
        return fromCode(bo::toCode(m_settings.diffDefaultViewMode));
    }

    bool SettingsViewModel::report(const std::expected<void, gf::settings::bl::SettingsServiceError>& result)
    {
        const QString message = result ? QString() : QString::fromStdString(result.error().message);
        if (message != m_lastError)
        {
            m_lastError = message;
            emit lastErrorChanged(m_lastError);
        }
        return result.has_value();
    }

    void SettingsViewModel::setLanguage(const QString& code)
    {
        const auto parsed = bo::parseLanguage(code.toStdString());
        if (!parsed || *parsed == m_settings.language) return;
        if (!report(m_service.setLanguage(*parsed))) return;
        m_settings.language = *parsed;
        emit languageChanged(language());
    }

    void SettingsViewModel::setCloneDefaultParentFolder(const QString& folder)
    {
        const std::string value = folder.trimmed().toStdString();
        if (value == m_settings.cloneDefaultParentFolder) return;
        if (!report(m_service.setCloneDefaultParentFolder(value))) return;
        m_settings.cloneDefaultParentFolder = value;
        emit cloneDefaultParentFolderChanged(cloneDefaultParentFolder());
    }

    void SettingsViewModel::setRestoreLastSession(const bool enabled)
    {
        if (enabled == m_settings.restoreLastSession) return;
        if (!report(m_service.setRestoreLastSession(enabled))) return;
        m_settings.restoreLastSession = enabled;
        emit restoreLastSessionChanged(enabled);
    }

    void SettingsViewModel::setAutoFetchScope(const QString& scope)
    {
        const auto parsed = bo::parseAutoFetchScope(scope.trimmed().toLower().toStdString());
        if (!parsed || *parsed == m_settings.autoFetchScope) return;
        if (!report(m_service.setAutoFetchScope(*parsed))) return;
        m_settings.autoFetchScope = *parsed;
        emit autoFetchScopeChanged(autoFetchScope());
    }

    void SettingsViewModel::setAutoFetchIntervalMinutes(const int minutes)
    {
        const int clamped = bo::clampAutoFetchIntervalMinutes(minutes);
        if (clamped == m_settings.autoFetchIntervalMinutes) return;
        if (!report(m_service.setAutoFetchIntervalMinutes(clamped))) return;
        m_settings.autoFetchIntervalMinutes = clamped;
        emit autoFetchIntervalMinutesChanged(clamped);
    }

    void SettingsViewModel::setTheme(const QString& themeId)
    {
        const auto parsed = bo::parseTheme(themeId.trimmed().toLower().toStdString());
        if (!parsed || *parsed == m_settings.theme) return;
        if (!report(m_service.setTheme(*parsed))) return;
        m_settings.theme = *parsed;
        emit themeChanged(theme());
    }

    void SettingsViewModel::setMultiSelectScope(const QString& mode)
    {
        const auto parsed = bo::parseMultiSelectScope(mode.toStdString());
        if (!parsed || *parsed == m_settings.multiSelectScope) return;
        if (!report(m_service.setMultiSelectScope(*parsed))) return;
        m_settings.multiSelectScope = *parsed;
        emit multiSelectScopeChanged(multiSelectScope());
    }

    void SettingsViewModel::setShowInlineCommitDescription(const bool enabled)
    {
        if (enabled == m_settings.showInlineCommitDescription) return;
        if (!report(m_service.setShowInlineCommitDescription(enabled))) return;
        m_settings.showInlineCommitDescription = enabled;
        emit showInlineCommitDescriptionChanged(enabled);
    }

    void SettingsViewModel::setDiffMaxLines(const int lines)
    {
        const int clamped = bo::clampDiffMaxLines(lines);
        if (clamped == m_settings.diffMaxLines) return;
        if (!report(m_service.setDiffMaxLines(clamped))) return;
        m_settings.diffMaxLines = clamped;
        emit diffMaxLinesChanged(clamped);
    }

    void SettingsViewModel::setDiffDefaultViewMode(const QString& mode)
    {
        const auto parsed = bo::parseDiffViewMode(mode.trimmed().toLower().toStdString());
        if (!parsed || *parsed == m_settings.diffDefaultViewMode) return;
        if (!report(m_service.setDiffDefaultViewMode(*parsed))) return;
        m_settings.diffDefaultViewMode = *parsed;
        emit diffDefaultViewModeChanged(diffDefaultViewMode());
    }

    void SettingsViewModel::setDiffDefaultContextLines(const int lines)
    {
        const int clamped = bo::clampDiffContextLines(lines);
        if (clamped == m_settings.diffDefaultContextLines) return;
        if (!report(m_service.setDiffDefaultContextLines(clamped))) return;
        m_settings.diffDefaultContextLines = clamped;
        emit diffDefaultContextLinesChanged(clamped);
    }

    void SettingsViewModel::setDiffWrapCode(const bool enabled)
    {
        if (enabled == m_settings.diffWrapCode) return;
        if (!report(m_service.setDiffWrapCode(enabled))) return;
        m_settings.diffWrapCode = enabled;
        emit diffWrapCodeChanged(enabled);
    }

    void SettingsViewModel::setDiffWrapMarkdown(const bool enabled)
    {
        if (enabled == m_settings.diffWrapMarkdown) return;
        if (!report(m_service.setDiffWrapMarkdown(enabled))) return;
        m_settings.diffWrapMarkdown = enabled;
        emit diffWrapMarkdownChanged(enabled);
    }

    void SettingsViewModel::setDiffMarkdownPreview(const bool enabled)
    {
        if (enabled == m_settings.diffMarkdownPreview) return;
        if (!report(m_service.setDiffMarkdownPreview(enabled))) return;
        m_settings.diffMarkdownPreview = enabled;
        emit diffMarkdownPreviewChanged(enabled);
    }

    void SettingsViewModel::setDiffSvgPreview(const bool enabled)
    {
        if (enabled == m_settings.diffSvgPreview) return;
        if (!report(m_service.setDiffSvgPreview(enabled))) return;
        m_settings.diffSvgPreview = enabled;
        emit diffSvgPreviewChanged(enabled);
    }

    void SettingsViewModel::setOnlineAvatarLookup(const bool enabled)
    {
        if (enabled == m_settings.onlineAvatarLookup) return;
        if (!report(m_service.setOnlineAvatarLookup(enabled))) return;
        m_settings.onlineAvatarLookup = enabled;
        emit onlineAvatarLookupChanged(enabled);
    }

    QString SettingsViewModel::customAvatarUrl() const
    {
        const QString path = QString::fromStdString(m_settings.customAvatarPath);
        return path.isEmpty() || !QFileInfo::exists(path) ? QString() : QUrl::fromLocalFile(path).toString();
    }

    QStringList SettingsViewModel::customAvatarEmails() const
    {
        QStringList list;
        for (const auto& email : m_settings.customAvatarEmails) list.append(QString::fromStdString(email));
        return list;
    }

    void SettingsViewModel::setCustomAvatarEmails(const QStringList& emails)
    {
        std::vector<std::string> values;
        for (const QString& email : emails) values.push_back(email.toStdString());
        values = gf::settings::bl::SettingsService::normalizeAvatarEmails(values);
        if (values == m_settings.customAvatarEmails) return;
        if (!report(m_service.setCustomAvatarEmails(values))) return;
        m_settings.customAvatarEmails = std::move(values);
        emit customAvatarChanged();
    }

    void SettingsViewModel::setLastError(const QString& message)
    {
        if (message == m_lastError) return;
        m_lastError = message;
        emit lastErrorChanged(m_lastError);
    }

    bool SettingsViewModel::setCustomAvatarImage(const QString& localPath)
    {
        QImageReader reader(localPath);
        reader.setAutoTransform(true);
        const QImage source = reader.read();
        if (source.isNull())
        {
            setLastError(QCoreApplication::translate("SettingsViewModel", "The file is not an image that can be read: %1")
                             .arg(localPath));
            return false;
        }

        // Centered square, 128 px: what the avatar badges show (64 px at 2x)
        const int side = std::min(source.width(), source.height());
        const QImage square = source.copy((source.width() - side) / 2, (source.height() - side) / 2, side, side)
                                  .scaled(128, 128, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

        const QString dir = m_avatarStorageDir.isEmpty()
                                ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
                                    QStringLiteral("/avatars")
                                : m_avatarStorageDir;
        // A new name each time: the views cache images by URL
        const QString target = QDir(dir).filePath(
            QStringLiteral("custom-%1.png").arg(QDateTime::currentMSecsSinceEpoch()));
        if (!QDir().mkpath(dir) || !square.save(target, "PNG"))
        {
            setLastError(QCoreApplication::translate("SettingsViewModel", "Cannot save the avatar image in %1").arg(dir));
            return false;
        }

        const QString previous = QString::fromStdString(m_settings.customAvatarPath);
        if (!report(m_service.setCustomAvatarPath(target.toStdString())))
        {
            QFile::remove(target);
            return false;
        }
        m_settings.customAvatarPath = target.toStdString();
        if (!previous.isEmpty() && QFileInfo(previous).absolutePath() == QFileInfo(target).absolutePath())
        {
            QFile::remove(previous);
        }
        emit customAvatarChanged();
        return true;
    }

    void SettingsViewModel::clearCustomAvatarImage()
    {
        const QString previous = QString::fromStdString(m_settings.customAvatarPath);
        if (previous.isEmpty()) return;
        if (!report(m_service.setCustomAvatarPath({}))) return;
        m_settings.customAvatarPath.clear();
        // Only files this view model stored (custom-*.png) are deleted
        if (QFileInfo(previous).fileName().startsWith(QLatin1String("custom-")))
        {
            QFile::remove(previous);
        }
        emit customAvatarChanged();
    }

    template <typename Change>
    void SettingsViewModel::updateTerminal(Change&& change)
    {
        bo::TerminalSettings next = m_settings.terminal;
        change(next);
        next = next.normalized();
        if (next == m_settings.terminal) return;
        if (!report(m_service.setTerminal(next))) return;
        m_settings.terminal = std::move(next);
        emit terminalSettingsChanged();
    }

    QString SettingsViewModel::terminalStartupMode() const
    {
        return QString::fromUtf8(bo::toCode(m_settings.terminal.startupMode));
    }

    QString SettingsViewModel::terminalDefaultShell() const
    {
        return QString::fromStdString(m_settings.terminal.defaultShell);
    }

    QVariantMap SettingsViewModel::terminalLimits()
    {
        const auto limits = [](const int min, const int max, const int def)
        {
            return QVariantMap{{QStringLiteral("min"), min}, {QStringLiteral("max"), max},
                               {QStringLiteral("default"), def}};
        };
        return {
            {QStringLiteral("fontSize"),
             limits(bo::kMinTerminalFontSize, bo::kMaxTerminalFontSize, bo::kDefaultTerminalFontSize)},
            {QStringLiteral("pagerThreshold"),
             limits(bo::kMinTerminalPagerThreshold, bo::kMaxTerminalPagerThreshold,
                    bo::kDefaultTerminalPagerThreshold)},
            {QStringLiteral("scrollbackLines"),
             limits(bo::kMinTerminalScrollbackLines, bo::kMaxTerminalScrollbackLines,
                    bo::kDefaultTerminalScrollbackLines)},
            {QStringLiteral("historyMaxEntries"),
             limits(bo::kMinTerminalHistoryMaxEntries, bo::kMaxTerminalHistoryMaxEntries,
                    bo::kDefaultTerminalHistoryMaxEntries)},
        };
    }

    void SettingsViewModel::setTerminalStartupMode(const QString& mode)
    {
        const auto parsed = bo::parseTerminalStartupMode(mode.toStdString());
        if (!parsed) return;
        updateTerminal([&](bo::TerminalSettings& t) { t.startupMode = *parsed; });
    }

    void SettingsViewModel::setTerminalOpenOnRepositoryOpen(const bool enabled)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.openOnRepositoryOpen = enabled; });
    }

    void SettingsViewModel::setTerminalDefaultShell(const QString& shellId)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.defaultShell = shellId.trimmed().toStdString(); });
    }

    void SettingsViewModel::setTerminalFontSize(const int size)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.fontSize = size; });
    }

    void SettingsViewModel::setTerminalPagerEnabled(const bool enabled)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.pagerEnabled = enabled; });
    }

    void SettingsViewModel::setTerminalPagerThreshold(const int lines)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.pagerThreshold = lines; });
    }

    void SettingsViewModel::setTerminalScrollbackLines(const int lines)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.scrollbackLines = lines; });
    }

    void SettingsViewModel::setTerminalInlineSuggestions(const bool enabled)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.inlineSuggestions = enabled; });
    }

    void SettingsViewModel::setTerminalSmartEnter(const bool enabled)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.smartEnter = enabled; });
    }

    void SettingsViewModel::setTerminalHistoryEnabled(const bool enabled)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.historyEnabled = enabled; });
    }

    void SettingsViewModel::setTerminalHistoryMaxEntries(const int entries)
    {
        updateTerminal([&](bo::TerminalSettings& t) { t.historyMaxEntries = entries; });
    }

    void SettingsViewModel::adoptDiff(const layouts::bo::DiffProfile& profile)
    {
        const auto before = m_settings;
        layouts::bo::applyToSettings(profile, m_settings);
        if (before.diffDefaultViewMode != m_settings.diffDefaultViewMode)
            emit diffDefaultViewModeChanged(diffDefaultViewMode());
        if (before.diffDefaultContextLines != m_settings.diffDefaultContextLines)
            emit diffDefaultContextLinesChanged(m_settings.diffDefaultContextLines);
        if (before.diffWrapCode != m_settings.diffWrapCode) emit diffWrapCodeChanged(m_settings.diffWrapCode);
        if (before.diffWrapMarkdown != m_settings.diffWrapMarkdown)
            emit diffWrapMarkdownChanged(m_settings.diffWrapMarkdown);
        if (before.diffMarkdownPreview != m_settings.diffMarkdownPreview)
            emit diffMarkdownPreviewChanged(m_settings.diffMarkdownPreview);
        if (before.diffSvgPreview != m_settings.diffSvgPreview) emit diffSvgPreviewChanged(m_settings.diffSvgPreview);
        if (before.diffSidebarOnRight != m_settings.diffSidebarOnRight) emit diffSidebarSideChanged(diffSidebarSide());
    }

    void SettingsViewModel::setDiffSidebarSide(const QString& side)
    {
        const QString normalized = side.trimmed().toLower();
        if (normalized != QStringLiteral("left") && normalized != QStringLiteral("right")) return;
        const bool onRight = normalized == QStringLiteral("right");
        if (onRight == m_settings.diffSidebarOnRight) return;
        if (!report(m_service.setDiffSidebarOnRight(onRight))) return;
        m_settings.diffSidebarOnRight = onRight;
        emit diffSidebarSideChanged(diffSidebarSide());
    }

    void SettingsViewModel::setMultiDigitTabNumbers(const bool enabled)
    {
        if (enabled == m_settings.multiDigitTabNumbers) return;
        if (!report(m_service.setMultiDigitTabNumbers(enabled))) return;
        m_settings.multiDigitTabNumbers = enabled;
        emit multiDigitTabNumbersChanged(enabled);
    }

    void SettingsViewModel::setTabNumberDelayMs(const int ms)
    {
        const int clamped = bo::clampTabNumberDelayMs(ms);
        if (clamped == m_settings.tabNumberDelayMs) return;
        if (!report(m_service.setTabNumberDelayMs(clamped))) return;
        m_settings.tabNumberDelayMs = clamped;
        emit tabNumberDelayMsChanged(clamped);
    }

    QVariantMap SettingsViewModel::shortcutOverrides() const
    {
        QVariantMap map;
        for (const auto& [id, value] : m_settings.shortcutOverrides)
        {
            map.insert(QString::fromStdString(id), QString::fromStdString(value));
        }
        return map;
    }

    bool SettingsViewModel::setShortcutOverride(const QString& id, const QString& value)
    {
        const std::string key = id.toStdString();
        const std::string text = value.toStdString();
        if (const auto it = m_settings.shortcutOverrides.find(key);
            it != m_settings.shortcutOverrides.end() && it->second == text)
        {
            return true;
        }
        if (!report(m_service.setShortcutOverride(key, text))) return false;
        m_settings.shortcutOverrides[key] = text;
        emit shortcutOverridesChanged();
        return true;
    }

    bool SettingsViewModel::removeShortcutOverride(const QString& id)
    {
        const std::string key = id.toStdString();
        if (!m_settings.shortcutOverrides.contains(key)) return true;
        if (!report(m_service.removeShortcutOverride(key))) return false;
        m_settings.shortcutOverrides.erase(key);
        emit shortcutOverridesChanged();
        return true;
    }

    bool SettingsViewModel::replaceShortcutOverrides(const QVariantMap& overrides)
    {
        std::map<std::string, std::string> next;
        for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
        {
            next.emplace(it.key().toStdString(), it.value().toString().toStdString());
        }
        if (next == m_settings.shortcutOverrides) return true;
        const bool ok = report(m_service.replaceShortcutOverrides(next));
        // A storage failure can leave the store half-written: reload what is actually there
        if (ok)
        {
            m_settings.shortcutOverrides = std::move(next);
        }
        else if (const auto loaded = m_service.loadAll())
        {
            m_settings.shortcutOverrides = loaded->shortcutOverrides;
        }
        emit shortcutOverridesChanged();
        return ok;
    }

    QString SettingsViewModel::aiDefaultRepositoryMode() const
    {
        return fromCode(gf::ai::bo::toCode(m_settings.ai.defaultRepositoryMode));
    }

    QVariantMap SettingsViewModel::aiRepositoryModes() const
    {
        QVariantMap map;
        for (const auto& [id, mode] : m_settings.ai.repositoryModes)
        {
            map.insert(QString::fromStdString(id), fromCode(gf::ai::bo::toCode(mode)));
        }
        return map;
    }

    bool SettingsViewModel::aiUsesSendWithoutConfirmation() const
    {
        constexpr auto without = gf::ai::bo::AiRepositoryMode::SendWithoutConfirmation;
        if (m_settings.ai.defaultRepositoryMode == without) return true;
        return std::ranges::any_of(m_settings.ai.repositoryModes, [](const auto& entry) { return entry.second == without; });
    }

    bool SettingsViewModel::aiUnconfirmedDestinationActive() const
    {
        const std::string key = gf::ai::bl::AiAccessPolicy::destinationKey(m_settings.aiProvider);
        return !key.empty() && key == m_settings.ai.unconfirmedDestination;
    }

    QString SettingsViewModel::aiProviderDestination() const
    {
        const auto& provider = m_settings.aiProvider;
        if (gf::ai::bl::AiAccessPolicy::destinationKey(provider).empty()) return {};
        QString kind;
        switch (provider.kind)
        {
        case gf::ai::bo::ProviderKind::OpenAi: kind = QStringLiteral("OpenAI"); break;
        case gf::ai::bo::ProviderKind::Gemini: kind = QStringLiteral("Gemini"); break;
        case gf::ai::bo::ProviderKind::Anthropic: kind = QStringLiteral("Anthropic"); break;
        case gf::ai::bo::ProviderKind::OpenAiCompatible: kind = tr("OpenAI compatible"); break;
        }
        const auto endpoint = gf::ai::bl::EndpointPolicy::parse(provider.baseUrl);
        const QString host = endpoint ? QString::fromStdString(endpoint->authority()) : QString::fromStdString(provider.baseUrl);
        return QStringLiteral("%1 · %2 · %3").arg(kind, host, QString::fromStdString(provider.model));
    }

    bool SettingsViewModel::syncAiUnconfirmedDestination(const bool approveCurrent)
    {
        std::string next = m_settings.ai.unconfirmedDestination;
        if (!aiUsesSendWithoutConfirmation()) next.clear();
        else if (approveCurrent) next = gf::ai::bl::AiAccessPolicy::destinationKey(m_settings.aiProvider);
        if (next == m_settings.ai.unconfirmedDestination) return true;
        if (!report(m_service.setAiUnconfirmedDestination(next))) return false;
        m_settings.ai.unconfirmedDestination = std::move(next);
        return true;
    }

    bool SettingsViewModel::approveAiUnconfirmedDestination()
    {
        if (gf::ai::bl::AiAccessPolicy::destinationKey(m_settings.aiProvider).empty() || !aiUsesSendWithoutConfirmation())
        {
            return false;
        }
        if (!syncAiUnconfirmedDestination(true)) return false;
        emit aiPreferencesChanged();
        return true;
    }

    void SettingsViewModel::setAiEnabled(const bool enabled)
    {
        if (enabled == m_settings.ai.enabled) return;
        if (!report(m_service.setAiEnabled(enabled)))
        {
            emit aiEnabledChanged(m_settings.ai.enabled); // resync the bound checkbox
            return;
        }
        m_settings.ai.enabled = enabled;
        emit aiEnabledChanged(enabled);
    }

    void SettingsViewModel::setAiQuickGenerate(const bool enabled)
    {
        if (enabled == m_settings.aiQuickGenerate) return;
        if (report(m_service.setAiQuickGenerate(enabled))) m_settings.aiQuickGenerate = enabled;
        emit aiQuickGenerateChanged();
    }

    void SettingsViewModel::setAiDefaultRepositoryMode(const QString& mode)
    {
        const auto parsed = gf::ai::bo::parseRepositoryMode(mode.toStdString());
        if (!parsed || *parsed == m_settings.ai.defaultRepositoryMode) return;
        const bool without = *parsed == gf::ai::bo::AiRepositoryMode::SendWithoutConfirmation;
        if (without && gf::ai::bl::AiAccessPolicy::destinationKey(m_settings.aiProvider).empty())
        {
            emit aiPreferencesChanged(); // resync the bound control
            return;
        }
        if (!report(m_service.setAiDefaultRepositoryMode(*parsed))) return;
        m_settings.ai.defaultRepositoryMode = *parsed;
        syncAiUnconfirmedDestination(without);
        emit aiPreferencesChanged();
    }

    bool SettingsViewModel::setAiRepositoryMode(const QString& repositoryId, const QString& mode)
    {
        const std::string id = repositoryId.toStdString();
        auto& modes = m_settings.ai.repositoryModes;
        if (mode.isEmpty())
        {
            if (!modes.contains(id)) return true;
            if (!report(m_service.removeAiRepositoryMode(id))) return false;
            modes.erase(id);
            syncAiUnconfirmedDestination(false);
            emit aiPreferencesChanged();
            return true;
        }
        const auto parsed = gf::ai::bo::parseRepositoryMode(mode.toStdString());
        if (!parsed) return false;
        if (const auto it = modes.find(id); it != modes.end() && it->second == *parsed) return true;
        const bool without = *parsed == gf::ai::bo::AiRepositoryMode::SendWithoutConfirmation;
        if (without && gf::ai::bl::AiAccessPolicy::destinationKey(m_settings.aiProvider).empty())
        {
            emit aiPreferencesChanged();
            return false;
        }
        if (!report(m_service.setAiRepositoryMode(id, *parsed))) return false;
        modes[id] = *parsed;
        syncAiUnconfirmedDestination(without);
        emit aiPreferencesChanged();
        return true;
    }

    QString SettingsViewModel::aiEffectiveMode(const QString& repositoryId) const
    {
        const auto mode = gf::ai::bl::AiAccessPolicy::effectiveMode(m_settings.ai, repositoryId.toStdString());
        return mode ? fromCode(gf::ai::bo::toCode(*mode)) : QString();
    }

    QString SettingsViewModel::setAiProviderEndpoint(const QString& baseUrl, const QString& model, const QString& kindId)
    {
        const auto kind = kindId.isEmpty() ? m_settings.aiProvider.kind : gf::ai::bo::providerKindFromId(kindId.toStdString());
        const std::string url = baseUrl.trimmed().toStdString();
        const std::string name = model.trimmed().toStdString();
        if (!name.empty())
        {
            if (const auto checked = gf::ai::bl::ProviderProtocol::checkModel(kind, name); !checked)
            {
                return tr("This model id cannot be used: only letters, digits, '.', '_' and '-' are accepted.");
            }
        }
        if (!url.empty())
        {
            if (const auto parsed = gf::ai::bl::EndpointPolicy::parse(url); !parsed)
            {
                return parsed.error().kind == gf::ai::bo::ProviderError::Kind::InsecureEndpoint
                    ? tr("Use https://. Plain http:// is accepted only on this computer (localhost, 127.0.0.1, [::1]).")
                    : tr("This is not a valid endpoint URL: %1").arg(translateCoreMessage(parsed.error().detail));
            }
        }
        if (kind == m_settings.aiProvider.kind && url == m_settings.aiProvider.baseUrl && name == m_settings.aiProvider.model)
        {
            return {};
        }
        if (!report(m_service.setAiProviderEndpoint(url, name, kind))) return m_lastError;
        if (url != m_settings.aiProvider.keyDestination)
        {
            m_settings.aiProvider.encryptedKey.clear();
            m_settings.aiProvider.keyDestination.clear();
        }
        m_settings.aiProvider.kind = kind;
        m_settings.aiProvider.baseUrl = url;
        m_settings.aiProvider.model = name;
        emit aiProviderChanged();
        emit aiPreferencesChanged(); // another destination suspends "Send without confirmation" until approved
        return {};
    }

    QString SettingsViewModel::setAiLocalWorkerPath(const QString& pathOrUrl)
    {
        QString text = pathOrUrl.trimmed();
        if (text.startsWith(QStringLiteral("file:"))) text = QUrl(text).toLocalFile();
        std::string path;
        if (!text.isEmpty())
        {
            // Native separators: a file:// URL gives C:/... on Windows, a typed path C:\...
            auto file = gf::core::utf8ToPath(text.toStdString()).make_preferred();
            std::error_code ec;
            if (!file.is_absolute() || !std::filesystem::is_regular_file(file, ec))
            {
                return tr("Choose the gf_llm_worker executable file.");
            }
#ifndef _WIN32
            const auto perms = std::filesystem::status(file, ec).permissions();
            if ((perms & std::filesystem::perms::owner_exec) == std::filesystem::perms::none)
            {
                return tr("This file is not executable.");
            }
#endif
            path = gf::core::pathToUtf8(file);
        }
        if (path == m_settings.aiLocal.workerPath) return {};
        if (!report(m_service.setAiLocalWorkerPath(path))) return m_lastError;
        m_settings.aiLocal.workerPath = path;
        emit aiLocalChanged();
        return {};
    }

    bool SettingsViewModel::setAiLocalModel(const QString& modelId)
    {
        const std::string id = modelId.trimmed().toStdString();
        if (!id.empty() && !gf::ai::bl::LocalEngineCatalog::findModel(id)) return false;
        if (id == m_settings.aiLocal.modelId) return true;
        if (!report(m_service.setAiLocalModel(id))) return false;
        m_settings.aiLocal.modelId = id;
        emit aiLocalChanged();
        return true;
    }

    bool SettingsViewModel::setAiLocalGpu(const QString& mode)
    {
        using gf::ai::bo::LocalGpuMode;
        LocalGpuMode value = LocalGpuMode::Auto;
        if (mode == QStringLiteral("off")) value = LocalGpuMode::Off;
        else if (mode == QStringLiteral("on")) value = LocalGpuMode::On;
        else if (mode != QStringLiteral("auto")) return false;
        if (value == m_settings.aiLocal.gpu) return true;
        if (!report(m_service.setAiLocalGpu(value))) return false;
        m_settings.aiLocal.gpu = value;
        emit aiLocalChanged();
        return true;
    }

    bool SettingsViewModel::setAiProviderEncryptedKey(const std::string& encoded)
    {
        if (m_settings.aiProvider.baseUrl.empty()) return false;
        if (!report(m_service.setAiProviderKey(encoded, m_settings.aiProvider.baseUrl))) return false;
        m_settings.aiProvider.encryptedKey = encoded;
        m_settings.aiProvider.keyDestination = m_settings.aiProvider.baseUrl;
        emit aiProviderChanged();
        return true;
    }

    bool SettingsViewModel::removeAiProviderKey()
    {
        if (m_settings.aiProvider.encryptedKey.empty() && m_settings.aiProvider.keyDestination.empty()) return true;
        if (!report(m_service.removeAiProviderKey())) return false;
        m_settings.aiProvider.encryptedKey.clear();
        m_settings.aiProvider.keyDestination.clear();
        emit aiProviderChanged();
        return true;
    }

    void SettingsViewModel::setShowRepositories(const bool show)
    {
        setHomeColumnVisible(bo::HomeColumn::Repositories, show);
    }

    void SettingsViewModel::setShowGroups(const bool show)
    {
        setHomeColumnVisible(bo::HomeColumn::Groups, show);
    }

    void SettingsViewModel::setShowWorkspaces(const bool show)
    {
        setHomeColumnVisible(bo::HomeColumn::Workspaces, show);
    }

    void SettingsViewModel::setHomeColumnVisible(const bo::HomeColumn column, const bool visible)
    {
        bool* flag = nullptr;
        switch (column)
        {
        case bo::HomeColumn::Repositories: flag = &m_settings.showRepositories; break;
        case bo::HomeColumn::Groups: flag = &m_settings.showGroups; break;
        case bo::HomeColumn::Workspaces: flag = &m_settings.showWorkspaces; break;
        }

        const auto notify = [this, column](const bool value)
        {
            switch (column)
            {
            case bo::HomeColumn::Repositories: emit showRepositoriesChanged(value); break;
            case bo::HomeColumn::Groups: emit showGroupsChanged(value); break;
            case bo::HomeColumn::Workspaces: emit showWorkspacesChanged(value); break;
            }
        };

        if (*flag == visible) return;
        if (!report(m_service.setHomeColumnVisible(column, visible)))
        {
            notify(*flag); // rejected (e.g. last visible column): resync bound controls
            return;
        }
        *flag = visible;
        notify(visible);
    }
} // namespace gf::desktop
