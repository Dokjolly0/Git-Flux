#include "desktop/viewmodels/code_search_viewmodel.hpp"
#include "core/modules/plugins/bl/plugin_settings_codec.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>
#include <QVariantMap>

#include <algorithm>

namespace gf::desktop
{
    namespace
    {
        /// Splits a UTF-8 line into (prefix, matchText, suffix) using ripgrep's byte offset & length,
        /// clamping safely if a byte range exceeds line length.
        void splitMatchHighlight(const std::string& lineUtf8,
                                 const std::size_t startByte,
                                 const std::size_t lengthBytes,
                                 QString& prefixOut,
                                 QString& matchOut,
                                 QString& suffixOut)
        {
            const std::size_t clampedStart = std::min(startByte, lineUtf8.size());
            const std::size_t clampedEnd = std::min(clampedStart + lengthBytes, lineUtf8.size());
            prefixOut = QString::fromUtf8(lineUtf8.data(), static_cast<qsizetype>(clampedStart));
            matchOut = QString::fromUtf8(lineUtf8.data() + clampedStart,
                                         static_cast<qsizetype>(clampedEnd - clampedStart));
            suffixOut = QString::fromUtf8(lineUtf8.data() + clampedEnd,
                                          static_cast<qsizetype>(lineUtf8.size() - clampedEnd));
        }
    } // namespace

    CodeSearchViewModel::CodeSearchViewModel(plugins::bl::CodeSearchService& codeSearchService, QObject* parent)
        : QObject(parent)
        , m_codeSearchService(codeSearchService)
    {
    }

    CodeSearchViewModel::~CodeSearchViewModel()
    {
        stopWorker();
    }

    void CodeSearchViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_workerThread.joinable())
        {
            m_workerThread.request_stop();
            m_workerThread.join();
        }
    }

    void CodeSearchViewModel::clearResults()
    {
        stopWorker();
        m_isSearching = false;
        m_report.reset();
        m_matches.clear();
        m_totalMatches = 0;
        m_matchedFiles = 0;
        m_searchedRepositories = 0;
        m_truncated = false;
        m_elapsedMs = 0;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        emit stateChanged();
    }

    void CodeSearchViewModel::search(const QString& query, const QVariantList& targets)
    {
        stopWorker();

        const QString trimmed = query.trimmed();
        m_query = query;
        if (trimmed.isEmpty())
        {
            clearResults();
            return;
        }

        std::vector<plugins::bo::CodeSearchTarget> searchTargets;
        searchTargets.reserve(static_cast<std::size_t>(targets.size()));
        for (const QVariant& item : targets)
        {
            const QVariantMap map = item.toMap();
            const QString pathStr = map.value(QStringLiteral("path")).toString();
            const QString nameStr = map.value(QStringLiteral("name")).toString();
            if (!pathStr.isEmpty())
            {
                searchTargets.push_back(plugins::bo::CodeSearchTarget{
                    .repositoryPath = qStringToPath(pathStr),
                    .repositoryName = nameStr.toStdString()
                });
            }
        }

        if (searchTargets.empty())
        {
            m_isSearching = false;
            m_errorMessage = tr("No open repository available to search.");
            m_missingBinaryError = false;
            emit stateChanged();
            return;
        }

        m_isSearching = true;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_report.reset();
        m_matches.clear();
        m_totalMatches = 0;
        m_matchedFiles = 0;
        m_searchedRepositories = 0;
        m_truncated = false;
        m_elapsedMs = 0;
        emit stateChanged();

        plugins::bo::CodeSearchOptions opts;
        opts.query = query.toStdString();
        opts.caseSensitive = m_caseSensitive;
        opts.regex = m_regex;
        opts.wholeWord = m_wholeWord;
        opts.includeHidden = m_includeHidden;
        opts.globFilters = plugins::bl::PluginSettingsCodec::parseExcludePatterns(m_globFilter.toStdString());
        opts.maxResults = 0; // use plugin's persisted maxResults default (500)

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<CodeSearchViewModel> self(this);

        m_workerThread = std::jthread([this, self, searchTargets = std::move(searchTargets), opts, gen](
                                          std::stop_token stopToken)
        {
            auto result = m_codeSearchService.searchRepositories(searchTargets, opts, stopToken);

            QMetaObject::invokeMethod(
                self,
                [self, gen, result = std::move(result)]() mutable
                {
                    if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                    self->m_isSearching = false;

                    if (!result)
                    {
                        if (result.error().code == plugins::bo::PluginErrorCode::Cancelled)
                        {
                            self->m_errorMessage.clear();
                        }
                        else
                        {
                            self->m_errorMessage = translateCoreMessage(result.error().message);
                            self->m_missingBinaryError =
                                result.error().code == plugins::bo::PluginErrorCode::BinaryNotFound
                                || result.error().code == plugins::bo::PluginErrorCode::PluginDisabled;
                        }
                        emit self->stateChanged();
                        ui_utils::trimHeap();
                        return;
                    }

                    self->m_report = std::move(*result);
                    self->m_providerVersion = QString::fromStdString(self->m_report->providerVersion);
                    self->m_elapsedMs = self->m_report->elapsedMs;
                    self->m_searchedRepositories = static_cast<int>(self->m_report->searchedRepositories);
                    self->m_matchedFiles = static_cast<int>(self->m_report->matchedFiles);
                    self->m_totalMatches = static_cast<int>(self->m_report->matches.size());
                    self->m_truncated = self->m_report->truncated;

                    QVariantList rows;
                    rows.reserve(static_cast<qsizetype>(self->m_report->matches.size()));
                    for (const auto& m : self->m_report->matches)
                    {
                        QString prefix;
                        QString matchText;
                        QString suffix;
                        splitMatchHighlight(m.lineText, m.matchStart, m.matchLength, prefix, matchText, suffix);

                        QVariantMap row;
                        row[QStringLiteral("repositoryName")] = QString::fromStdString(m.repositoryName);
                        row[QStringLiteral("filePath")] = QString::fromStdString(m.filePath);
                        row[QStringLiteral("lineNumber")] = static_cast<qint64>(m.lineNumber);
                        row[QStringLiteral("column")] = static_cast<qint64>(m.column);
                        row[QStringLiteral("lineText")] = QString::fromStdString(m.lineText);
                        row[QStringLiteral("prefix")] = prefix;
                        row[QStringLiteral("matchText")] = matchText;
                        row[QStringLiteral("suffix")] = suffix;
                        rows.append(std::move(row));
                    }
                    self->m_matches = std::move(rows);
                    emit self->stateChanged();
                    ui_utils::trimHeap();
                },
                Qt::QueuedConnection);
        });
    }

    void CodeSearchViewModel::cancel()
    {
        if (!m_isSearching) return;
        stopWorker();
        m_isSearching = false;
        emit stateChanged();
        ui_utils::trimHeap();
    }

    void CodeSearchViewModel::setCaseSensitive(const bool enabled)
    {
        if (m_caseSensitive == enabled) return;
        m_caseSensitive = enabled;
        emit optionsChanged();
    }

    void CodeSearchViewModel::setRegex(const bool enabled)
    {
        if (m_regex == enabled) return;
        m_regex = enabled;
        emit optionsChanged();
    }

    void CodeSearchViewModel::setWholeWord(const bool enabled)
    {
        if (m_wholeWord == enabled) return;
        m_wholeWord = enabled;
        emit optionsChanged();
    }

    void CodeSearchViewModel::setIncludeHidden(const bool enabled)
    {
        if (m_includeHidden == enabled) return;
        m_includeHidden = enabled;
        emit optionsChanged();
    }

    void CodeSearchViewModel::setGlobFilter(const QString& glob)
    {
        if (m_globFilter == glob) return;
        m_globFilter = glob;
        emit optionsChanged();
    }

    void CodeSearchViewModel::setSearchAllTabs(const bool enabled)
    {
        if (m_searchAllTabs == enabled) return;
        m_searchAllTabs = enabled;
        emit optionsChanged();
    }

    bool CodeSearchViewModel::copyMatchLocation(const int index) const
    {
        if (index < 0 || index >= m_matches.size()) return false;
        const QVariantMap row = m_matches.at(index).toMap();
        const QString loc = QStringLiteral("%1:%2:%3")
                                .arg(row.value(QStringLiteral("filePath")).toString())
                                .arg(row.value(QStringLiteral("lineNumber")).toLongLong())
                                .arg(row.value(QStringLiteral("column")).toLongLong());
        return copyTextToClipboard(loc);
    }
} // namespace gf::desktop
