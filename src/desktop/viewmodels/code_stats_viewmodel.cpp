#include "desktop/viewmodels/code_stats_viewmodel.hpp"
#include "core/modules/plugins/bl/tokei_json_parser.hpp"
#include "core/shared/accent_palette.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include <QMetaObject>
#include <QPointer>
#include <QVariantMap>

#include <array>

namespace gf::desktop
{
    namespace
    {
        constexpr std::array<const char*, 12> kLanguagePalette = {
            "#3B82F6", "#10B981", "#F59E0B", "#EC4899", "#8B5CF6", "#06B6D4",
            "#EF4444", "#84CC16", "#F97316", "#6366F1", "#14B8A6", "#A855F7"
        };

        [[nodiscard]] std::size_t fnv1aHash(const std::string& text) noexcept
        {
            std::size_t h = 2166136261u;
            for (const unsigned char ch : text)
            {
                h ^= ch;
                h *= 16777619u;
            }
            return h;
        }
    } // namespace

    CodeStatsViewModel::CodeStatsViewModel(plugins::bl::CodeStatsService& codeStatsService, QObject* parent)
        : QObject(parent)
        , m_codeStatsService(codeStatsService)
    {
    }

    CodeStatsViewModel::~CodeStatsViewModel()
    {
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

    QString CodeStatsViewModel::colorForLanguage(const std::string& languageName)
    {
        // Well-known GitHub-inspired hues for common languages, deterministic palette fallback otherwise.
        if (languageName == "C++" || languageName == "C++ Header") return QStringLiteral("#F34B7D");
        if (languageName == "C" || languageName == "C Header") return QStringLiteral("#64748B");
        if (languageName == "Rust") return QStringLiteral("#DEA584");
        if (languageName == "QML") return QStringLiteral("#41CD52");
        if (languageName == "Python") return QStringLiteral("#3572A5");
        if (languageName == "JavaScript") return QStringLiteral("#F1E05A");
        if (languageName == "TypeScript") return QStringLiteral("#3178C6");
        if (languageName == "CMake") return QStringLiteral("#DA3434");
        if (languageName == "Markdown") return QStringLiteral("#083FA1");
        if (languageName == "JSON") return QStringLiteral("#29A3A3");
        if (languageName == "YAML") return QStringLiteral("#CB171E");
        if (languageName == "Shell" || languageName == "BASH") return QStringLiteral("#89E051");
        if (languageName == "Go") return QStringLiteral("#00ADD8");
        if (languageName == "Java") return QStringLiteral("#B07219");
        if (languageName == "C#") return QStringLiteral("#178600");
        if (languageName == "HTML") return QStringLiteral("#E34C26");
        if (languageName == "CSS") return QStringLiteral("#563D7C");
        return QString::fromLatin1(kLanguagePalette[fnv1aHash(languageName) % kLanguagePalette.size()]);
    }

    void CodeStatsViewModel::analyzeRepository(const QString& repoPath, const QString& repoName)
    {
        stopWorker();

        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        m_isAnalyzing = true;
        m_errorMessage.clear();
        m_missingBinaryError = false;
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
        emit stateChanged();
        emit viewDataChanged();

        const auto fsRepoPath = qStringToPath(repoPath);
        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<CodeStatsViewModel> self(this);

        m_workerThread = std::jthread([this, self, fsRepoPath, gen](std::stop_token stopToken)
        {
            auto result = m_codeStatsService.analyzeRepository(fsRepoPath, std::nullopt, stopToken);

            QMetaObject::invokeMethod(
                self,
                [self, gen, result = std::move(result)]() mutable
                {
                    if (!self || self->m_generation.load(std::memory_order_acquire) != gen)
                    {
                        return;
                    }
                    self->m_isAnalyzing = false;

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
                    self->m_totalFiles = static_cast<qint64>(self->m_report->totalFiles);
                    self->m_totalLines = static_cast<qint64>(self->m_report->totalLines);
                    self->m_totalCode = static_cast<qint64>(self->m_report->totalCode);
                    self->m_totalComments = static_cast<qint64>(self->m_report->totalComments);
                    self->m_totalBlanks = static_cast<qint64>(self->m_report->totalBlanks);
                    self->rebuildViewLists();
                    emit self->stateChanged();
                    ui_utils::trimHeap();
                },
                Qt::QueuedConnection);
        });
    }

    void CodeStatsViewModel::refresh()
    {
        if (!m_repositoryPath.isEmpty())
        {
            analyzeRepository(m_repositoryPath, m_repositoryName);
        }
    }

    void CodeStatsViewModel::cancel()
    {
        if (!m_isAnalyzing) return;
        stopWorker();
        m_isAnalyzing = false;
        emit stateChanged();
        ui_utils::trimHeap();
    }

    void CodeStatsViewModel::setSortBy(const QString& sortBy)
    {
        const auto parsed = plugins::bo::parseCodeStatsSortBy(sortBy.toStdString());
        if (!parsed) return;
        const QString canonical = QString::fromLatin1(
            plugins::bo::toCode(*parsed).data(), static_cast<qsizetype>(plugins::bo::toCode(*parsed).size()));
        if (m_sortBy == canonical) return;
        m_sortBy = canonical;
        rebuildViewLists();
    }

    void CodeStatsViewModel::setFilterText(const QString& text)
    {
        if (m_filterText == text) return;
        m_filterText = text;
        rebuildViewLists();
    }

    void CodeStatsViewModel::rebuildViewLists()
    {
        m_languages.clear();
        m_chartSegments.clear();

        if (!m_report)
        {
            emit viewDataChanged();
            return;
        }

        const auto sortBy =
            plugins::bo::parseCodeStatsSortBy(m_sortBy.toStdString()).value_or(plugins::bo::CodeStatsSortBy::Code);
        plugins::bl::TokeiJsonParser::sortLanguages(*m_report, sortBy);

        // Build horizontal distribution chart from top 7 languages by code share (unfiltered).
        auto byShare = m_report->languages;
        plugins::bo::CodeStatsReport tmpReport;
        tmpReport.languages = std::move(byShare);
        plugins::bl::TokeiJsonParser::sortLanguages(tmpReport, plugins::bo::CodeStatsSortBy::Code);

        constexpr std::size_t kMaxSegments = 7;
        double otherShare = 0.0;
        std::uint64_t otherCode = 0;
        for (std::size_t i = 0; i < tmpReport.languages.size(); ++i)
        {
            const auto& lang = tmpReport.languages[i];
            if (lang.codeSharePercent <= 0.0) continue;
            if (i < kMaxSegments && lang.codeSharePercent >= 1.0)
            {
                QVariantMap seg;
                seg[QStringLiteral("language")] = QString::fromStdString(lang.language);
                seg[QStringLiteral("sharePercent")] = lang.codeSharePercent;
                seg[QStringLiteral("code")] = static_cast<qint64>(lang.code);
                seg[QStringLiteral("color")] = colorForLanguage(lang.language);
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
            row[QStringLiteral("sharePercent")] = lang.codeSharePercent;
            row[QStringLiteral("color")] = colorForLanguage(lang.language);
            m_languages.append(std::move(row));
        }

        emit viewDataChanged();
    }

    bool CodeStatsViewModel::copySummaryAsMarkdown() const
    {
        if (!m_report) return false;
        const std::string md =
            plugins::bl::CodeStatsService::formatReportAsMarkdown(*m_report, m_repositoryName.toStdString());
        return copyTextToClipboard(QString::fromStdString(md));
    }

    void CodeStatsViewModel::retranslate()
    {
        if (m_report.has_value())
        {
            rebuildViewLists();
        }
    }
} // namespace gf::desktop
