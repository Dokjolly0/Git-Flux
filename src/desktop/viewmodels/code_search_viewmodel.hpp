#pragma once

#include "core/modules/plugins/bl/code_search_service.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>

namespace gf::desktop
{
    /// ViewModel driving CodeSearchModal.qml (ripgrep official plugin) supporting both
    /// active-repository search and multi-repository search across open workspace tabs.
    class CodeSearchViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool isSearching READ isSearching NOTIFY stateChanged)
        Q_PROPERTY(bool hasReport READ hasReport NOTIFY stateChanged)
        Q_PROPERTY(QString query READ query NOTIFY stateChanged)
        Q_PROPERTY(QString providerVersion READ providerVersion NOTIFY stateChanged)
        Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY stateChanged)
        Q_PROPERTY(int searchedRepositories READ searchedRepositories NOTIFY stateChanged)
        Q_PROPERTY(int matchedFiles READ matchedFiles NOTIFY stateChanged)
        Q_PROPERTY(int totalMatches READ totalMatches NOTIFY stateChanged)
        Q_PROPERTY(bool truncated READ truncated NOTIFY stateChanged)
        Q_PROPERTY(QVariantList matches READ matches NOTIFY stateChanged)
        Q_PROPERTY(bool caseSensitive READ caseSensitive NOTIFY optionsChanged)
        Q_PROPERTY(bool regex READ regex NOTIFY optionsChanged)
        Q_PROPERTY(bool wholeWord READ wholeWord NOTIFY optionsChanged)
        Q_PROPERTY(bool includeHidden READ includeHidden NOTIFY optionsChanged)
        Q_PROPERTY(QString globFilter READ globFilter NOTIFY optionsChanged)
        Q_PROPERTY(bool searchAllTabs READ searchAllTabs NOTIFY optionsChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)

    public:
        explicit CodeSearchViewModel(plugins::bl::CodeSearchService& codeSearchService, QObject* parent = nullptr);
        ~CodeSearchViewModel() override;

        [[nodiscard]] bool isSearching() const noexcept { return m_isSearching; }
        [[nodiscard]] bool hasReport() const noexcept { return m_report.has_value(); }
        [[nodiscard]] QString query() const { return m_query; }
        [[nodiscard]] QString providerVersion() const { return m_providerVersion; }
        [[nodiscard]] qint64 elapsedMs() const noexcept { return m_elapsedMs; }
        [[nodiscard]] int searchedRepositories() const noexcept { return m_searchedRepositories; }
        [[nodiscard]] int matchedFiles() const noexcept { return m_matchedFiles; }
        [[nodiscard]] int totalMatches() const noexcept { return m_totalMatches; }
        [[nodiscard]] bool truncated() const noexcept { return m_truncated; }
        [[nodiscard]] QVariantList matches() const { return m_matches; }
        [[nodiscard]] bool caseSensitive() const noexcept { return m_caseSensitive; }
        [[nodiscard]] bool regex() const noexcept { return m_regex; }
        [[nodiscard]] bool wholeWord() const noexcept { return m_wholeWord; }
        [[nodiscard]] bool includeHidden() const noexcept { return m_includeHidden; }
        [[nodiscard]] QString globFilter() const { return m_globFilter; }
        [[nodiscard]] bool searchAllTabs() const noexcept { return m_searchAllTabs; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] bool missingBinaryError() const noexcept { return m_missingBinaryError; }

        /// `targets` is a QVariantList of maps `{ "path": "...", "name": "..." }`.
        Q_INVOKABLE void search(const QString& query, const QVariantList& targets);
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void clearResults();
        Q_INVOKABLE void setCaseSensitive(bool enabled);
        Q_INVOKABLE void setRegex(bool enabled);
        Q_INVOKABLE void setWholeWord(bool enabled);
        Q_INVOKABLE void setIncludeHidden(bool enabled);
        Q_INVOKABLE void setGlobFilter(const QString& glob);
        Q_INVOKABLE void setSearchAllTabs(bool enabled);
        Q_INVOKABLE bool copyMatchLocation(int index) const;

    signals:
        void stateChanged();
        void optionsChanged();

    private:
        void stopWorker();

        plugins::bl::CodeSearchService& m_codeSearchService;

        bool m_isSearching = false;
        QString m_query;
        QString m_providerVersion;
        qint64 m_elapsedMs = 0;
        int m_searchedRepositories = 0;
        int m_matchedFiles = 0;
        int m_totalMatches = 0;
        bool m_truncated = false;
        QVariantList m_matches;
        bool m_caseSensitive = false;
        bool m_regex = false;
        bool m_wholeWord = false;
        bool m_includeHidden = false;
        QString m_globFilter;
        bool m_searchAllTabs = false;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::CodeSearchReport> m_report;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;
    };
} // namespace gf::desktop
