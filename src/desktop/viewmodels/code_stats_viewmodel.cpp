#include "desktop/viewmodels/code_stats_viewmodel.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "core/modules/plugins/bl/tokei_json_parser.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"
#include "desktop/viewmodels/code_stats_language_colors.hpp"

#include <QDateTime>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QSaveFile>
#include <QVariantMap>

#include <algorithm>

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] QStringList toQStringList(const std::vector<std::string>& values)
        {
            QStringList list;
            list.reserve(static_cast<qsizetype>(values.size()));
            for (const auto& value : values) list.append(QString::fromStdString(value));
            return list;
        }

        [[nodiscard]] bool containsPattern(const std::vector<std::string>& patterns, const std::string_view pattern)
        {
            return std::ranges::find(patterns, pattern) != patterns.end();
        }

        [[nodiscard]] bool isStorablePattern(const QString& pattern)
        {
            if (pattern.isEmpty()) return false;
            return std::ranges::none_of(pattern, [](const QChar ch) { return ch.unicode() < 0x20u; });
        }

        [[nodiscard]] QString extensionFor(const QString& format)
        {
            if (format == QLatin1String("csv")) return QStringLiteral("csv");
            if (format == QLatin1String("json")) return QStringLiteral("json");
            return QStringLiteral("md");
        }
    } // namespace

    CodeStatsViewModel::CodeStatsViewModel(plugins::bl::CodeStatsService& codeStatsService, QObject* parent)
        : QObject(parent)
        , m_codeStatsService(codeStatsService)
    {
        m_reanalyzeTimer.setSingleShot(true);
        m_reanalyzeTimer.setInterval(kReanalyzeDelayMs);
        connect(&m_reanalyzeTimer, &QTimer::timeout, this, [this]() { startAnalysis(true); });
    }

    CodeStatsViewModel::~CodeStatsViewModel()
    {
        m_reanalyzeTimer.stop();
        stopWorker();
    }

    void CodeStatsViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_workerThread.joinable())
        {
            m_workerThread.request_stop();
            m_workerThread.join();
        }
    }

    // --- Analysis ----------------------------------------------------------------------------------------------

    void CodeStatsViewModel::clearReportState()
    {
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_fromCache = false;
        m_outdated = false;
        m_report.reset();
        m_languages.clear();
        m_chartSegments.clear();
        m_totalFiles = 0;
        m_totalLines = 0;
        m_totalCode = 0;
        m_totalComments = 0;
        m_totalBlanks = 0;
        m_elapsedMs = 0;
        m_providerVersion.clear();
        m_pathModel.clear();
    }

    void CodeStatsViewModel::analyzeRepository(const QString& repoPath, const QString& repoName)
    {
        m_reanalyzeTimer.stop();
        stopWorker();

        if (m_repositoryPath != repoPath) m_languageFilter.clear();
        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        clearReportState();
        loadSettings();
        emit stateChanged();
        emit viewDataChanged();

        startAnalysis(true);
    }

    void CodeStatsViewModel::refresh()
    {
        if (m_repositoryPath.isEmpty()) return;
        m_reanalyzeTimer.stop();
        loadSettings();
        startAnalysis(false);
    }

    void CodeStatsViewModel::cancel()
    {
        m_reanalyzeTimer.stop();
        if (!m_isAnalyzing) return;
        stopWorker();
        m_isAnalyzing = false;
        emit stateChanged();
        ui_utils::trimHeap();
    }

    std::string CodeStatsViewModel::repositoryKey() const
    {
        return plugins::bl::PluginSettingsCodec::normalizeRepositoryKey(qStringToPath(m_repositoryPath));
    }

    std::string CodeStatsViewModel::fingerprintOf(const plugins::bo::CodeStatsOptions& options)
    {
        std::string text;
        for (const auto* list : {&options.excludePatterns, &options.repositoryExcludePatterns})
        {
            for (const auto& pattern : *list)
            {
                text.append(pattern);
                text.push_back('\x1f');
            }
            text.push_back('\x1e');
        }
        text.push_back(options.includeHidden ? 'h' : '-');
        text.push_back(options.respectIgnoreFiles ? 'i' : '-');
        text.push_back(options.respectVcsIgnore ? 'v' : '-');
        return text;
    }

    void CodeStatsViewModel::startAnalysis(const bool useCache)
    {
        if (m_repositoryPath.isEmpty()) return;
        stopWorker();

        const auto fsRepoPath = qStringToPath(m_repositoryPath);
        const plugins::bo::CodeStatsOptions options = m_codeStatsService.loadOptionsFor(fsRepoPath);
        std::string repoKey = repositoryKey();
        std::string cacheKey = repoKey + '\x1d' + fingerprintOf(options);
        const std::uint64_t changesAtStart = changeCount(repoKey);

        if (useCache)
        {
            if (const auto it = m_cache.find(cacheKey); it != m_cache.end())
            {
                if (QDateTime::currentMSecsSinceEpoch() - it->second.storedAtMs < kCacheTtlMs)
                {
                    it->second.lastUse = ++m_cacheClock;
                    m_isAnalyzing = false;
                    showReport(it->second.report, true);
                    return;
                }
                m_cache.erase(it);
            }
        }

        m_isAnalyzing = true;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        emit stateChanged();

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<CodeStatsViewModel> self(this);

        m_workerThread = std::jthread(
            [this, self, fsRepoPath, options, gen, repoKey = std::move(repoKey), cacheKey = std::move(cacheKey),
             changesAtStart](std::stop_token stopToken)
        {
            auto result = m_codeStatsService.analyzeRepository(fsRepoPath, options, stopToken);

            QMetaObject::invokeMethod(
                self,
                [self, gen, repoKey, cacheKey, changesAtStart, result = std::move(result)]() mutable
                {
                    if (!self || self->m_generation.load(std::memory_order_acquire) != gen)
                    {
                        return;
                    }
                    self->m_isAnalyzing = false;

                    if (!result)
                    {
                        if (result.error().code != plugins::bo::PluginErrorCode::Cancelled)
                        {
                            self->clearReportState();
                            self->m_errorMessage = translateCoreMessage(result.error().message);
                            self->m_missingBinaryError =
                                result.error().code == plugins::bo::PluginErrorCode::BinaryNotFound
                                || result.error().code == plugins::bo::PluginErrorCode::PluginDisabled;
                            emit self->viewDataChanged();
                        }
                        emit self->stateChanged();
                        ui_utils::trimHeap();
                        return;
                    }

                    // Files changed while Tokei ran: the report may miss them, so it is not kept.
                    const bool outdated = self->changeCount(repoKey) != changesAtStart;
                    if (!outdated) self->storeInCache(cacheKey, *result);
                    self->showReport(std::move(*result), false, outdated);
                    ui_utils::trimHeap();
                },
                Qt::QueuedConnection);
        });
    }

    void CodeStatsViewModel::storeInCache(const std::string& cacheKey, const plugins::bo::CodeStatsReport& report)
    {
        while (m_cache.size() >= kMaxCachedReports && !m_cache.contains(cacheKey))
        {
            const auto oldest = std::ranges::min_element(m_cache, {}, [](const auto& entry)
            {
                return entry.second.lastUse;
            });
            m_cache.erase(oldest);
        }
        m_cache[cacheKey] = CacheEntry{
            .report = report,
            .storedAtMs = QDateTime::currentMSecsSinceEpoch(),
            .lastUse = ++m_cacheClock
        };
    }

    void CodeStatsViewModel::showReport(plugins::bo::CodeStatsReport report, const bool fromCache, const bool outdated)
    {
        m_report = std::move(report);
        plugins::bl::TokeiJsonParser::applyEmbedded(*m_report, m_includeEmbedded);
        m_fromCache = fromCache;
        m_outdated = outdated;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_providerVersion = QString::fromStdString(m_report->providerVersion);
        m_elapsedMs = m_report->elapsedMs;
        m_pathModel.setReport(*m_report, m_includeEmbedded);
        rebuildViewLists();
        emit stateChanged();
    }

    // --- Changes on disk -----------------------------------------------------------------------------------------

    std::uint64_t CodeStatsViewModel::changeCount(const std::string& repoKey) const
    {
        const auto it = m_changeCounts.find(repoKey);
        return it != m_changeCounts.end() ? it->second : 0;
    }

    bool CodeStatsViewModel::changesTouchWorkingTree(const QString& repoPath, const QStringList& changedPaths)
    {
        if (changedPaths.isEmpty()) return true;
        const std::string repoKey = plugins::bl::PluginSettingsCodec::normalizeRepositoryKey(qStringToPath(repoPath));
        for (const QString& changed : changedPaths)
        {
            const std::string key = plugins::bl::PluginSettingsCodec::normalizeRepositoryKey(qStringToPath(changed));
            if (key.size() <= repoKey.size() || !key.starts_with(repoKey) || key[repoKey.size()] != '/') continue;

            // Any ".git" component: the repository's own folder, or a submodule's or nested repository's.
            const std::string_view relative = std::string_view(key).substr(repoKey.size() + 1);
            bool insideGit = false;
            std::size_t start = 0;
            while (start <= relative.size())
            {
                const std::size_t end = std::min(relative.find('/', start), relative.size());
                if (relative.substr(start, end - start) == ".git")
                {
                    insideGit = true;
                    break;
                }
                start = end + 1;
            }
            if (!insideGit) return true;
        }
        return false;
    }

    void CodeStatsViewModel::onRepositoryFilesChanged(const QString& repoPath, const QStringList& changedPaths)
    {
        if (repoPath.isEmpty() || !changesTouchWorkingTree(repoPath, changedPaths)) return;

        const std::string repoKey = plugins::bl::PluginSettingsCodec::normalizeRepositoryKey(qStringToPath(repoPath));
        ++m_changeCounts[repoKey];
        const std::string prefix = repoKey + '\x1d';
        std::erase_if(m_cache, [&prefix](const auto& entry) { return entry.first.starts_with(prefix); });

        if (m_report && !m_outdated && !m_repositoryPath.isEmpty() && repositoryKey() == repoKey)
        {
            m_outdated = true;
            emit stateChanged();
        }
    }

    // --- View ----------------------------------------------------------------------------------------------------

    bool CodeStatsViewModel::hasEmbeddedCode() const noexcept
    {
        return m_report && !m_report->embeddedLanguages.empty();
    }

    QStringList CodeStatsViewModel::inaccurateLanguages() const
    {
        QStringList names;
        if (!m_report) return names;
        for (const auto& lang : m_report->ownLanguages)
        {
            if (lang.inaccurate) names.append(QString::fromStdString(lang.language));
        }
        return names;
    }

    void CodeStatsViewModel::setSortBy(const QString& sortBy)
    {
        const auto parsed = plugins::bo::parseCodeStatsSortBy(sortBy.toStdString());
        if (!parsed) return;
        const auto code = plugins::bo::toCode(*parsed);
        const QString canonical = QString::fromLatin1(code.data(), static_cast<qsizetype>(code.size()));
        if (m_sortBy == canonical) return;
        m_sortBy = canonical;
        m_pathModel.setSortBy(*parsed);
        rebuildViewLists();
    }

    void CodeStatsViewModel::setFilterText(const QString& text)
    {
        if (m_filterText == text) return;
        m_filterText = text;
        m_pathModel.setFilterText(text);
        rebuildViewLists();
    }

    void CodeStatsViewModel::setViewMode(const QString& mode)
    {
        if (mode != QLatin1String("languages") && mode != QLatin1String("folders") && mode != QLatin1String("files"))
        {
            return;
        }
        if (m_viewMode == mode) return;
        m_viewMode = mode;
        if (mode != QLatin1String("languages")) m_pathModel.setMode(mode);
        emit viewDataChanged();
    }

    void CodeStatsViewModel::setLanguageFilter(const QString& language)
    {
        if (m_languageFilter == language) return;
        m_languageFilter = language;
        m_pathModel.setLanguageFilter(language);
        emit viewDataChanged();
    }

    void CodeStatsViewModel::showLanguageFiles(const QString& language)
    {
        setLanguageFilter(language);
        setViewMode(QStringLiteral("files"));
    }

    void CodeStatsViewModel::setIncludeEmbedded(const bool include)
    {
        if (m_includeEmbedded == include) return;
        m_includeEmbedded = include;
        if (m_report)
        {
            plugins::bl::TokeiJsonParser::applyEmbedded(*m_report, include);
            m_pathModel.setReport(*m_report, include);
        }
        rebuildViewLists();
    }

    void CodeStatsViewModel::rebuildViewLists()
    {
        m_languages.clear();
        m_chartSegments.clear();

        if (!m_report)
        {
            m_totalFiles = 0;
            m_totalLines = 0;
            m_totalCode = 0;
            m_totalComments = 0;
            m_totalBlanks = 0;
            emit viewDataChanged();
            return;
        }

        m_totalFiles = static_cast<qint64>(m_report->totalFiles);
        m_totalLines = static_cast<qint64>(m_report->totalLines);
        m_totalCode = static_cast<qint64>(m_report->totalCode);
        m_totalComments = static_cast<qint64>(m_report->totalComments);
        m_totalBlanks = static_cast<qint64>(m_report->totalBlanks);

        // Horizontal distribution chart from the top 7 languages by code share (unfiltered).
        plugins::bo::CodeStatsReport byShare;
        byShare.languages = m_report->languages;
        plugins::bl::TokeiJsonParser::sortLanguages(byShare, plugins::bo::CodeStatsSortBy::Code);

        const auto sortBy =
            plugins::bo::parseCodeStatsSortBy(m_sortBy.toStdString()).value_or(plugins::bo::CodeStatsSortBy::Code);
        plugins::bl::TokeiJsonParser::sortLanguages(*m_report, sortBy);

        constexpr std::size_t kMaxSegments = 7;
        double otherShare = 0.0;
        std::uint64_t otherCode = 0;
        for (std::size_t i = 0; i < byShare.languages.size(); ++i)
        {
            const auto& lang = byShare.languages[i];
            if (lang.codeSharePercent <= 0.0) continue;
            if (i < kMaxSegments && lang.codeSharePercent >= 1.0)
            {
                QVariantMap seg;
                seg[QStringLiteral("language")] = QString::fromStdString(lang.language);
                seg[QStringLiteral("sharePercent")] = lang.codeSharePercent;
                seg[QStringLiteral("code")] = static_cast<qint64>(lang.code);
                seg[QStringLiteral("color")] = codeStatsLanguageColor(lang.language);
                m_chartSegments.append(std::move(seg));
            }
            else
            {
                otherShare += lang.codeSharePercent;
                otherCode += lang.code;
            }
        }
        if (otherShare > 0.05)
        {
            QVariantMap other;
            other[QStringLiteral("language")] = tr("Other");
            other[QStringLiteral("sharePercent")] = otherShare;
            other[QStringLiteral("code")] = static_cast<qint64>(otherCode);
            other[QStringLiteral("color")] = QStringLiteral("#64748B");
            m_chartSegments.append(std::move(other));
        }

        const QString filterLower = m_filterText.trimmed().toLower();
        for (const auto& lang : m_report->languages)
        {
            const QString name = QString::fromStdString(lang.language);
            if (!filterLower.isEmpty() && !name.toLower().contains(filterLower))
            {
                continue;
            }
            QVariantMap row;
            row[QStringLiteral("language")] = name;
            row[QStringLiteral("files")] = static_cast<qint64>(lang.files);
            row[QStringLiteral("lines")] = static_cast<qint64>(lang.lines);
            row[QStringLiteral("code")] = static_cast<qint64>(lang.code);
            row[QStringLiteral("comments")] = static_cast<qint64>(lang.comments);
            row[QStringLiteral("blanks")] = static_cast<qint64>(lang.blanks);
            row[QStringLiteral("embeddedCode")] = static_cast<qint64>(lang.embeddedCode);
            row[QStringLiteral("inaccurate")] = lang.inaccurate;
            row[QStringLiteral("sharePercent")] = lang.codeSharePercent;
            row[QStringLiteral("color")] = codeStatsLanguageColor(lang.language);
            m_languages.append(std::move(row));
        }

        emit viewDataChanged();
    }

    // --- Exclusions ----------------------------------------------------------------------------------------------

    void CodeStatsViewModel::loadSettings()
    {
        m_globalOptions = m_codeStatsService.loadGlobalOptions();
        m_repositorySettings = m_repositoryPath.isEmpty()
                                   ? plugins::bo::RepositoryCodeStatsSettings{}
                                   : m_codeStatsService.loadRepositorySettings(qStringToPath(m_repositoryPath));
        m_settingsError.clear();
        emit settingsChanged();
    }

    void CodeStatsViewModel::storeRepositorySettings(plugins::bo::RepositoryCodeStatsSettings settings)
    {
        if (m_repositoryPath.isEmpty() || settings == m_repositorySettings) return;
        if (auto saved = m_codeStatsService.saveRepositorySettings(qStringToPath(m_repositoryPath), settings); !saved)
        {
            m_settingsError = translateCoreMessage(saved.error().message);
            emit settingsChanged();
            return;
        }
        m_repositorySettings = std::move(settings);
        m_settingsError.clear();
        emit settingsChanged();
        m_reanalyzeTimer.start();
    }

    QStringList CodeStatsViewModel::repositoryExcludePatterns() const
    {
        return toQStringList(m_repositorySettings.excludePatterns);
    }

    QStringList CodeStatsViewModel::globalExcludePatterns() const
    {
        return toQStringList(m_globalOptions.excludePatterns);
    }

    int CodeStatsViewModel::activeExclusionCount() const
    {
        std::vector<std::string> merged;
        for (const auto* list : {&m_globalOptions.excludePatterns, &m_repositorySettings.excludePatterns})
        {
            for (const auto& pattern : *list)
            {
                if (!containsPattern(merged, pattern)) merged.push_back(pattern);
            }
        }
        return static_cast<int>(merged.size());
    }

    QString CodeStatsViewModel::presetDisplayName(const plugins::bo::CodeStatsExclusionPreset& preset)
    {
        if (preset.id == "build-output") return tr("Build output");
        if (preset.id == "dependencies") return tr("Dependencies");
        if (preset.id == "generated") return tr("Minified and generated files");
        if (preset.id == "lockfiles") return tr("Lockfiles");
        return QString::fromStdString(preset.name);
    }

    QVariantList CodeStatsViewModel::exclusionPresets() const
    {
        QVariantList presets;
        for (const auto& preset : plugins::bl::CodeStatsService::builtInExclusionPresets())
        {
            QVariantMap item;
            item[QStringLiteral("id")] = QString::fromStdString(preset.id);
            item[QStringLiteral("name")] = presetDisplayName(preset);
            item[QStringLiteral("patterns")] = toQStringList(preset.patterns);
            item[QStringLiteral("active")] = std::ranges::all_of(preset.patterns, [this](const std::string& pattern)
            {
                return containsPattern(m_repositorySettings.excludePatterns, pattern);
            });
            presets.append(std::move(item));
        }
        return presets;
    }

    bool CodeStatsViewModel::addExcludePattern(const QString& pattern)
    {
        const QString trimmed = pattern.trimmed();
        if (!isStorablePattern(trimmed)) return false;
        const std::string text = trimmed.toStdString();
        if (containsPattern(m_repositorySettings.excludePatterns, text)) return false;
        auto settings = m_repositorySettings;
        settings.excludePatterns.push_back(text);
        storeRepositorySettings(std::move(settings));
        return m_settingsError.isEmpty();
    }

    void CodeStatsViewModel::removeExcludePattern(const QString& pattern)
    {
        auto settings = m_repositorySettings;
        const auto removed = std::erase(settings.excludePatterns, pattern.toStdString());
        if (removed == 0) return;
        storeRepositorySettings(std::move(settings));
    }

    void CodeStatsViewModel::togglePreset(const QString& presetId)
    {
        const auto& presets = plugins::bl::CodeStatsService::builtInExclusionPresets();
        const auto preset = std::ranges::find(presets, presetId.toStdString(), &plugins::bo::CodeStatsExclusionPreset::id);
        if (preset == presets.end()) return;

        auto settings = m_repositorySettings;
        const bool active = std::ranges::all_of(preset->patterns, [&settings](const std::string& pattern)
        {
            return containsPattern(settings.excludePatterns, pattern);
        });
        for (const auto& pattern : preset->patterns)
        {
            if (active) std::erase(settings.excludePatterns, pattern);
            else if (!containsPattern(settings.excludePatterns, pattern)) settings.excludePatterns.push_back(pattern);
        }
        storeRepositorySettings(std::move(settings));
    }

    QString CodeStatsViewModel::patternForPath(const QString& relativePath, const bool isDirectory)
    {
        QString path = relativePath.trimmed();
        path.replace(QLatin1Char('\\'), QLatin1Char('/'));
        while (path.startsWith(QLatin1String("./"))) path.remove(0, 2);
        while (path.startsWith(QLatin1Char('/'))) path.remove(0, 1);
        while (path.endsWith(QLatin1Char('/'))) path.chop(1);
        if (path.isEmpty()) return {};

        QString pattern = QStringLiteral("/");
        pattern.reserve(path.size() + 4);
        for (const QChar ch : path)
        {
            if (ch == QLatin1Char('*') || ch == QLatin1Char('?') || ch == QLatin1Char('[') || ch == QLatin1Char(']')
                || ch == QLatin1Char('\\'))
            {
                pattern.append(QLatin1Char('\\'));
            }
            pattern.append(ch);
        }
        if (isDirectory) pattern.append(QLatin1Char('/'));
        return pattern;
    }

    bool CodeStatsViewModel::excludePath(const QString& relativePath, const bool isDirectory)
    {
        const QString pattern = patternForPath(relativePath, isDirectory);
        if (pattern.isEmpty()) return false;
        return addExcludePattern(pattern);
    }

    void CodeStatsViewModel::setRespectIgnoreFiles(const bool respect)
    {
        auto settings = m_repositorySettings;
        settings.respectIgnoreFiles = respect;
        storeRepositorySettings(std::move(settings));
    }

    void CodeStatsViewModel::setRespectVcsIgnore(const bool respect)
    {
        auto settings = m_repositorySettings;
        settings.respectVcsIgnore = respect;
        storeRepositorySettings(std::move(settings));
    }

    // --- Export --------------------------------------------------------------------------------------------------

    QString CodeStatsViewModel::exportText(const QString& format, const bool withFiles) const
    {
        if (!m_report) return {};
        const std::string name = m_repositoryName.toStdString();
        if (format == QLatin1String("csv"))
        {
            return QString::fromStdString(plugins::bl::CodeStatsService::formatReportAsCsv(*m_report));
        }
        if (format == QLatin1String("json"))
        {
            return QString::fromStdString(plugins::bl::CodeStatsService::formatReportAsJson(*m_report, name, withFiles));
        }
        return QString::fromStdString(plugins::bl::CodeStatsService::formatReportAsMarkdown(*m_report, name));
    }

    bool CodeStatsViewModel::copySummaryAsMarkdown() const
    {
        if (!m_report) return false;
        return copyTextToClipboard(exportText(QStringLiteral("markdown"), false));
    }

    bool CodeStatsViewModel::copySummaryAsCsv() const
    {
        if (!m_report) return false;
        return copyTextToClipboard(exportText(QStringLiteral("csv"), false));
    }

    bool CodeStatsViewModel::copySummaryAsJson() const
    {
        if (!m_report) return false;
        return copyTextToClipboard(exportText(QStringLiteral("json"), false));
    }

    bool CodeStatsViewModel::saveExport(const QUrl& fileUrl, const QString& format) const
    {
        if (!m_report) return false;
        const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
        if (path.isEmpty()) return false;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return false;
        const QByteArray bytes = exportText(format, true).toUtf8();
        if (file.write(bytes) != bytes.size())
        {
            file.cancelWriting();
            return false;
        }
        return file.commit();
    }

    QString CodeStatsViewModel::suggestedExportFileName(const QString& format) const
    {
        QString base = m_repositoryName.trimmed();
        if (base.isEmpty()) base = QFileInfo(m_repositoryPath).fileName();
        if (base.isEmpty()) base = QStringLiteral("repository");
        static const QString kForbidden = QStringLiteral("\\/:*?\"<>|");
        for (QChar& ch : base)
        {
            if (kForbidden.contains(ch) || ch.unicode() < 0x20u) ch = QLatin1Char('_');
        }
        return base + QStringLiteral("-code-stats.") + extensionFor(format);
    }

    void CodeStatsViewModel::retranslate()
    {
        if (m_report.has_value())
        {
            rebuildViewLists();
        }
        emit settingsChanged();
    }
} // namespace gf::desktop
