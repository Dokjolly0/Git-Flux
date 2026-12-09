#include "desktop/viewmodels/changelog_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>

namespace gf::desktop
{
    ChangelogViewModel::ChangelogViewModel(plugins::bl::ChangelogService& changelogService, QObject* parent)
        : QObject(parent)
        , m_changelogService(changelogService)
    {
    }

    ChangelogViewModel::~ChangelogViewModel()
    {
        stopWorker();
    }

    void ChangelogViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_workerThread.joinable())
        {
            m_workerThread.request_stop();
            m_workerThread.join();
        }
    }

    void ChangelogViewModel::generateForRepository(const QString& repoPath, const QString& repoName)
    {
        stopWorker();

        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        m_isGenerating = true;
        m_errorMessage.clear();
        m_saveMessage.clear();
        m_missingBinaryError = false;
        m_report.reset();
        m_markdown.clear();
        m_elapsedMs = 0;
        m_providerVersion.clear();
        emit stateChanged();
        emit feedbackChanged();

        const auto fsRepoPath = qStringToPath(repoPath);
        plugins::bo::ChangelogOptions opts;
        opts.scope =
            plugins::bo::parseChangelogScope(m_scope.toStdString()).value_or(plugins::bo::ChangelogScope::Unreleased);
        opts.tagName = m_tagName.trimmed().toStdString();
        opts.stripHeader = m_stripHeader;

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<ChangelogViewModel> self(this);

        m_workerThread = std::jthread([this, self, fsRepoPath, opts, gen](std::stop_token stopToken)
        {
            auto result = m_changelogService.generateChangelog(fsRepoPath, opts, stopToken);

            QMetaObject::invokeMethod(
                self,
                [self, gen, result = std::move(result)]() mutable
                {
                    if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                    self->m_isGenerating = false;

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
                        return;
                    }

                    self->m_report = std::move(*result);
                    self->m_providerVersion = QString::fromStdString(self->m_report->providerVersion);
                    self->m_elapsedMs = self->m_report->elapsedMs;
                    self->m_markdown = QString::fromStdString(self->m_report->markdown);
                    emit self->stateChanged();
                },
                Qt::QueuedConnection);
        });
    }

    void ChangelogViewModel::refresh()
    {
        if (!m_repositoryPath.isEmpty())
        {
            generateForRepository(m_repositoryPath, m_repositoryName);
        }
    }

    void ChangelogViewModel::cancel()
    {
        if (!m_isGenerating) return;
        stopWorker();
        m_isGenerating = false;
        emit stateChanged();
    }

    void ChangelogViewModel::setScope(const QString& scope)
    {
        const auto parsed = plugins::bo::parseChangelogScope(scope.toStdString());
        if (!parsed) return;
        const QString canonical = QString::fromLatin1(
            plugins::bo::toCode(*parsed).data(), static_cast<qsizetype>(plugins::bo::toCode(*parsed).size()));
        if (m_scope == canonical) return;
        m_scope = canonical;
        emit optionsChanged();
        if (!m_repositoryPath.isEmpty()) refresh();
    }

    void ChangelogViewModel::setTagName(const QString& tagName)
    {
        if (m_tagName == tagName) return;
        m_tagName = tagName;
        emit optionsChanged();
    }

    void ChangelogViewModel::setStripHeader(const bool stripHeader)
    {
        if (m_stripHeader == stripHeader) return;
        m_stripHeader = stripHeader;
        emit optionsChanged();
        if (!m_repositoryPath.isEmpty()) refresh();
    }

    bool ChangelogViewModel::copyMarkdown() const
    {
        if (!m_report || m_markdown.isEmpty()) return false;
        return copyTextToClipboard(m_markdown);
    }

    bool ChangelogViewModel::saveToRepository(const QString& relativeFileName)
    {
        if (!m_report || m_repositoryPath.isEmpty()) return false;
        const auto written = plugins::bl::ChangelogService::writeToRepositoryFile(
            qStringToPath(m_repositoryPath), relativeFileName.toStdString(), m_report->markdown);
        if (!written)
        {
            m_errorMessage = translateCoreMessage(written.error().message);
            m_saveMessage.clear();
            emit stateChanged();
            emit feedbackChanged();
            return false;
        }
        m_errorMessage.clear();
        m_saveMessage = tr("Saved %1").arg(relativeFileName);
        emit stateChanged();
        emit feedbackChanged();
        return true;
    }
} // namespace gf::desktop
