#include "desktop/viewmodels/changelog_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] bool isHeadingLine(const QStringView line) noexcept
        {
            if (line.isEmpty() || line.front() != QLatin1Char('#')) return false;
            qsizetype hashes = 0;
            while (hashes < line.size() && hashes < 6 && line.at(hashes) == QLatin1Char('#'))
            {
                ++hashes;
            }
            return hashes > 0 && hashes < line.size() && line.at(hashes) == QLatin1Char(' ');
        }

        [[nodiscard]] QChar fenceChar(const QStringView line) noexcept
        {
            const QStringView trimmed = line.trimmed();
            if (trimmed.size() < 3) return {};
            const QChar ch = trimmed.front();
            if ((ch == QLatin1Char('`') || ch == QLatin1Char('~')) && trimmed.at(1) == ch && trimmed.at(2) == ch)
            {
                return ch;
            }
            return {};
        }

        [[nodiscard]] bool isIndentedContinuation(const QStringView line) noexcept
        {
            return !line.isEmpty() && (line.front() == QLatin1Char(' ') || line.front() == QLatin1Char('\t'));
        }
    } // namespace

    QStringList ChangelogViewModel::chunkMarkdown(const QString& markdown)
    {
        QStringList chunks;
        if (markdown.trimmed().isEmpty())
        {
            return chunks;
        }

        // Keep each delegate well below Qt Quick's per-TextEdit glyph-node limits (16-bit indices / 32k px)
        // while breaking naturally at headings, blank lines, and top-level list items.
        constexpr int kSoftLines = 18;
        constexpr int kMaxLines = 36;
        constexpr int kHardLines = 120;
        constexpr qsizetype kSoftChars = 1800;
        constexpr qsizetype kMaxChars = 3500;
        constexpr qsizetype kHardChars = 8000;

        QString current;
        current.reserve(kMaxChars + 256);
        int currentLines = 0;
        QChar activeFence{};

        auto flush = [&]()
        {
            while (current.endsWith(QLatin1Char('\n')))
            {
                current.chop(1);
            }
            while (current.startsWith(QLatin1Char('\n')))
            {
                current.remove(0, 1);
            }
            if (!current.trimmed().isEmpty())
            {
                chunks.append(current);
            }
            current.clear();
            currentLines = 0;
        };

        qsizetype pos = 0;
        const qsizetype len = markdown.size();
        while (pos <= len)
        {
            qsizetype nl = markdown.indexOf(QLatin1Char('\n'), pos);
            if (nl < 0) nl = len;
            QStringView line = QStringView(markdown).sliced(pos, nl - pos);
            if (!line.isEmpty() && line.back() == QLatin1Char('\r'))
            {
                line.chop(1);
            }

            const QChar fence = fenceChar(line);
            const bool insideFenceBefore = !activeFence.isNull();

            if (!insideFenceBefore && currentLines > 0)
            {
                const bool isBlank = line.trimmed().isEmpty();
                const bool isHeading = isHeadingLine(line);
                const bool overSoft = (currentLines >= kSoftLines) || (current.size() >= kSoftChars);
                const bool overMax = (currentLines >= kMaxLines) || (current.size() >= kMaxChars);
                const bool overHard = (currentLines >= kHardLines) || (current.size() >= kHardChars);

                if (isHeading)
                {
                    flush();
                }
                else if (isBlank && overSoft)
                {
                    flush();
                    pos = nl + 1;
                    if (nl == len) break;
                    continue;
                }
                else if (overHard || (overMax && !isIndentedContinuation(line)))
                {
                    flush();
                }
            }
            else if (insideFenceBefore && ((currentLines >= kHardLines) || (current.size() >= kHardChars)))
            {
                // Safety valve for unusually huge fenced code blocks.
                if (!current.isEmpty()) current.append(QLatin1Char('\n'));
                current.append(QString(3, activeFence));
                flush();
                current.append(QString(3, activeFence));
                currentLines = 1;
            }

            if (!current.isEmpty())
            {
                current.append(QLatin1Char('\n'));
            }
            current.append(line);
            ++currentLines;

            if (!fence.isNull())
            {
                if (activeFence.isNull()) activeFence = fence;
                else if (activeFence == fence) activeFence = QChar{};
            }

            if (nl == len) break;
            pos = nl + 1;
        }

        flush();
        return chunks;
    }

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
        m_markdownChunks.clear();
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
            QString markdownQStr;
            QStringList chunks;
            if (result)
            {
                markdownQStr = QString::fromStdString(result->markdown);
                chunks = chunkMarkdown(markdownQStr);
            }

            QMetaObject::invokeMethod(
                self,
                [self, gen, result = std::move(result), markdownQStr = std::move(markdownQStr),
                 chunks = std::move(chunks)]() mutable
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
                        ui_utils::trimHeap();
                        return;
                    }

                    self->m_report = std::move(*result);
                    self->m_providerVersion = QString::fromStdString(self->m_report->providerVersion);
                    self->m_elapsedMs = self->m_report->elapsedMs;
                    self->m_markdown = std::move(markdownQStr);
                    self->m_markdownChunks = std::move(chunks);
                    emit self->stateChanged();
                    ui_utils::trimHeap();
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
        ui_utils::trimHeap();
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
