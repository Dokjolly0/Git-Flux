#pragma once

#include "core/modules/plugins/bl/changelog_service.hpp"

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>

namespace gf::desktop
{
    /// ViewModel driving ChangelogModal.qml (git-cliff official plugin).
    class ChangelogViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool isGenerating READ isGenerating NOTIFY stateChanged)
        Q_PROPERTY(bool hasReport READ hasReport NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryPath READ repositoryPath NOTIFY stateChanged)
        Q_PROPERTY(QString repositoryName READ repositoryName NOTIFY stateChanged)
        Q_PROPERTY(QString providerVersion READ providerVersion NOTIFY stateChanged)
        Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY stateChanged)
        Q_PROPERTY(QString scope READ scope NOTIFY optionsChanged)
        Q_PROPERTY(QString tagName READ tagName NOTIFY optionsChanged)
        Q_PROPERTY(bool stripHeader READ stripHeader NOTIFY optionsChanged)
        Q_PROPERTY(QString markdown READ markdown NOTIFY stateChanged)
        Q_PROPERTY(QStringList markdownChunks READ markdownChunks NOTIFY stateChanged)
        Q_PROPERTY(QString saveMessage READ saveMessage NOTIFY feedbackChanged)
        Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
        Q_PROPERTY(bool missingBinaryError READ missingBinaryError NOTIFY stateChanged)

    public:
        explicit ChangelogViewModel(plugins::bl::ChangelogService& changelogService, QObject* parent = nullptr);
        ~ChangelogViewModel() override;

        [[nodiscard]] bool isGenerating() const noexcept { return m_isGenerating; }
        [[nodiscard]] bool hasReport() const noexcept { return m_report.has_value(); }
        [[nodiscard]] QString repositoryPath() const { return m_repositoryPath; }
        [[nodiscard]] QString repositoryName() const { return m_repositoryName; }
        [[nodiscard]] QString providerVersion() const { return m_providerVersion; }
        [[nodiscard]] qint64 elapsedMs() const noexcept { return m_elapsedMs; }
        [[nodiscard]] QString scope() const { return m_scope; }
        [[nodiscard]] QString tagName() const { return m_tagName; }
        [[nodiscard]] bool stripHeader() const noexcept { return m_stripHeader; }
        [[nodiscard]] QString markdown() const { return m_markdown; }
        [[nodiscard]] QStringList markdownChunks() const { return m_markdownChunks; }
        [[nodiscard]] QString saveMessage() const { return m_saveMessage; }
        [[nodiscard]] QString errorMessage() const { return m_errorMessage; }
        [[nodiscard]] bool missingBinaryError() const noexcept { return m_missingBinaryError; }

        Q_INVOKABLE void generateForRepository(const QString& repoPath, const QString& repoName);
        Q_INVOKABLE void refresh();
        Q_INVOKABLE void cancel();
        Q_INVOKABLE void setScope(const QString& scope);
        Q_INVOKABLE void setTagName(const QString& tagName);
        Q_INVOKABLE void setStripHeader(bool stripHeader);
        Q_INVOKABLE bool copyMarkdown() const;
        Q_INVOKABLE bool saveToRepository(const QString& relativeFileName = QStringLiteral("CHANGELOG.md"));

        /// Splits large Markdown into small, Markdown-safe chunks so QML ListView virtualizes rendering
        /// and never hits Qt Quick's per-TextEdit glyph-node vertex / height limits.
        [[nodiscard]] static QStringList chunkMarkdown(const QString& markdown);

    signals:
        void stateChanged();
        void optionsChanged();
        void feedbackChanged();

    private:
        void stopWorker();

        plugins::bl::ChangelogService& m_changelogService;

        bool m_isGenerating = false;
        QString m_repositoryPath;
        QString m_repositoryName;
        QString m_providerVersion;
        qint64 m_elapsedMs = 0;
        QString m_scope = QStringLiteral("unreleased");
        QString m_tagName;
        bool m_stripHeader = false;
        QString m_markdown;
        QStringList m_markdownChunks;
        QString m_saveMessage;
        QString m_errorMessage;
        bool m_missingBinaryError = false;

        std::optional<plugins::bo::ChangelogReport> m_report;

        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_workerThread;
    };
} // namespace gf::desktop
