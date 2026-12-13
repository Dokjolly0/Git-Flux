#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include "core/modules/plugins/bl/history_rewrite_plan.hpp"

#include <QDateTime>
#include <QDir>
#include <QLocale>
#include <QRegularExpression>

#include <type_traits>

namespace gf::desktop
{
    HistoryRewriteViewModel::HistoryRewriteViewModel(plugins::bl::HistoryRewriteService& service, QObject* parent)
        : QObject(parent)
        , m_service(service)
    {
        m_elapsedTimer.setInterval(250);
        connect(&m_elapsedTimer, &QTimer::timeout, this, [this]()
        {
            if (!isBusy())
            {
                m_elapsedTimer.stop();
                return;
            }
            m_liveElapsedMs = m_taskClock.elapsed();
            emit progressChanged();
        });
    }

    HistoryRewriteViewModel::~HistoryRewriteViewModel()
    {
        m_elapsedTimer.stop();
        stopWorker();
    }

    void HistoryRewriteViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_workerThread.joinable())
        {
            m_workerThread.request_stop();
            m_workerThread.join();
        }
    }

    template <typename Result>
    void HistoryRewriteViewModel::runTask(
        const QString& task,
        const QString& initialMessage,
        std::function<Result(std::stop_token, plugins::bo::HistoryRewriteProgressCallback)> work,
        std::function<void(Result&&)> done)
    {
        stopWorker();
        m_busyTask = task;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        m_progressMessage = initialMessage;
        m_liveElapsedMs = 0;
        m_taskClock.start();
        m_elapsedTimer.start();
        emit stateChanged();
        emit progressChanged();

        const std::uint64_t gen = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<HistoryRewriteViewModel> self(this);

        m_workerThread = std::jthread(
            [self, gen, work = std::move(work), done = std::move(done)](std::stop_token stopToken) mutable
            {
                auto onProgress = [self, gen](const plugins::bo::HistoryRewriteProgress& progress)
                {
                    const QString msg = translateCoreMessage(progress.message);
                    QMetaObject::invokeMethod(
                        self,
                        [self, gen, msg]()
                        {
                            if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                            if (self->m_progressMessage != msg)
                            {
                                self->m_progressMessage = msg;
                                self->m_liveElapsedMs = self->m_taskClock.elapsed();
                                emit self->progressChanged();
                            }
                        },
                        Qt::QueuedConnection);
                };

                Result result = work(stopToken, std::move(onProgress));

                QMetaObject::invokeMethod(
                    self,
                    [self, gen, done = std::move(done), result = std::move(result)]() mutable
                    {
                        if (!self || self->m_generation.load(std::memory_order_acquire) != gen) return;
                        self->finishTask();
                        done(std::move(result));
                        emit self->stateChanged();
                        emit self->progressChanged();
                        ui_utils::trimHeap();
                    },
                    Qt::QueuedConnection);
            });
    }

    void HistoryRewriteViewModel::finishTask()
    {
        m_elapsedTimer.stop();
        m_liveElapsedMs = m_taskClock.isValid() ? m_taskClock.elapsed() : 0;
        m_busyTask.clear();
        m_progressMessage.clear();
    }

    void HistoryRewriteViewModel::setError(const plugins::bo::PluginError& error)
    {
        if (error.code == plugins::bo::PluginErrorCode::Cancelled)
        {
            m_errorMessage.clear();
            return;
        }
        m_errorMessage = translateCoreMessage(error.message);
        m_missingBinaryError = error.code == plugins::bo::PluginErrorCode::BinaryNotFound
            || error.code == plugins::bo::PluginErrorCode::PluginDisabled;
    }

    void HistoryRewriteViewModel::prepareRepository(const QString& repoPath, const QString& repoName)
    {
        if (isBusy() && m_repositoryPath == repoPath) return;
        const bool changed = m_repositoryPath != repoPath;
        if (changed)
        {
            stopWorker();
            m_elapsedTimer.stop();
            m_busyTask.clear();
            m_analysis.reset();
            m_analysisSummary.clear();
            m_analysisRows.clear();
            m_analysisFilter.clear();
            m_errorMessage.clear();
            m_missingBinaryError = false;
            m_page = QStringLiteral("analysis");
            m_plan = {};
            m_planError.clear();
            m_preflight.reset();
            m_outcome.reset();
            m_rewriteSummary.clear();
            m_pushResults.clear();
            m_backups.clear();
        }
        m_repositoryPath = repoPath;
        m_repositoryName = repoName;
        emit stateChanged();
        emit progressChanged();
        emit analysisChanged();
        emit planChanged();
        emit reviewChanged();
        emit rewriteChanged();
        emit backupsChanged();
    }

    void HistoryRewriteViewModel::analyze()
    {
        if (m_repositoryPath.isEmpty() || isBusy()) return;
        const auto repo = qStringToPath(m_repositoryPath);
        using Result = std::expected<plugins::bo::RepoAnalysisReport, plugins::bo::PluginError>;
        runTask<Result>(
            QStringLiteral("analyze"), tr("Analyzing repository history..."),
            [this, repo](std::stop_token stop, plugins::bo::HistoryRewriteProgressCallback progress)
            {
                return m_service.analyze(repo, stop, std::move(progress));
            },
            [this](Result&& result)
            {
                if (!result)
                {
                    setError(result.error());
                    return;
                }
                m_analysis = std::move(*result);
                QVariantMap summary;
                summary[QStringLiteral("commitCount")] = static_cast<qint64>(m_analysis->commitCount);
                summary[QStringLiteral("fileCount")] = static_cast<qint64>(m_analysis->fileCount);
                summary[QStringLiteral("directoryCount")] = static_cast<qint64>(m_analysis->directoryCount);
                summary[QStringLiteral("extensionCount")] = static_cast<qint64>(m_analysis->extensionCount);
                summary[QStringLiteral("packedText")] = formatBytes(m_analysis->totalPackedBytes);
                summary[QStringLiteral("unpackedText")] = formatBytes(m_analysis->totalUnpackedBytes);
                summary[QStringLiteral("deletedCount")] = static_cast<qint64>(m_analysis->deletedPaths.size());
                std::uint64_t deletedBytes = 0;
                for (const auto& d : m_analysis->deletedPaths) deletedBytes += d.packedBytes;
                summary[QStringLiteral("deletedPackedText")] = formatBytes(deletedBytes);
                summary[QStringLiteral("truncated")] = m_analysis->truncated;
                summary[QStringLiteral("providerVersion")] = QString::fromStdString(m_analysis->providerVersion);
                summary[QStringLiteral("elapsedMs")] = static_cast<qint64>(m_analysis->elapsedMs);
                m_analysisSummary = std::move(summary);
                rebuildAnalysisRows();
            });
    }

    void HistoryRewriteViewModel::cancel()
    {
        if (m_busyTask == QStringLiteral("analyze") || m_busyTask == QStringLiteral("preflight"))
        {
            stopWorker();
            finishTask();
            emit stateChanged();
            emit progressChanged();
            return;
        }
        if (m_busyTask == QStringLiteral("rewrite") || m_busyTask == QStringLiteral("push"))
        {
            // The worker finishes on its own: a cancelled rewrite restores the backup first, and its result
            // (and the refresh of the repository) must still arrive.
            if (m_workerThread.joinable()) m_workerThread.request_stop();
            if (m_busyTask == QStringLiteral("rewrite"))
            {
                m_progressMessage = tr("Cancelling: restoring the repository from the backup...");
                emit progressChanged();
            }
        }
    }

    void HistoryRewriteViewModel::clearError()
    {
        if (m_errorMessage.isEmpty()) return;
        m_errorMessage.clear();
        m_missingBinaryError = false;
        emit stateChanged();
    }

    void HistoryRewriteViewModel::setAnalysisView(const QString& view)
    {
        static const QStringList kViews{QStringLiteral("paths"), QStringLiteral("deleted"),
                                        QStringLiteral("directories"), QStringLiteral("extensions"),
                                        QStringLiteral("blobs")};
        if (!kViews.contains(view) || m_analysisView == view) return;
        m_analysisView = view;
        rebuildAnalysisRows();
    }

    void HistoryRewriteViewModel::setAnalysisFilter(const QString& text)
    {
        if (m_analysisFilter == text) return;
        m_analysisFilter = text;
        rebuildAnalysisRows();
    }

    QString HistoryRewriteViewModel::formatBytes(const std::uint64_t bytes)
    {
        return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeTraditionalFormat);
    }

    void HistoryRewriteViewModel::rebuildAnalysisRows()
    {
        m_analysisRows.clear();
        if (m_analysis)
        {
            const QString filter = m_analysisFilter.trimmed().toLower();
            const auto matches = [&filter](const QString& text)
            {
                return filter.isEmpty() || text.toLower().contains(filter);
            };

            if (m_analysisView == QStringLiteral("blobs"))
            {
                for (const auto& b : m_analysis->blobs)
                {
                    QStringList paths;
                    for (const auto& p : b.paths) paths << QString::fromStdString(p);
                    const QString name = paths.join(QStringLiteral(", "));
                    if (!matches(name) && !matches(QString::fromStdString(b.objectId))) continue;
                    QVariantMap row;
                    row[QStringLiteral("name")] = name;
                    row[QStringLiteral("paths")] = paths;
                    row[QStringLiteral("objectId")] = QString::fromStdString(b.objectId);
                    row[QStringLiteral("packedBytes")] = static_cast<qint64>(b.packedBytes);
                    row[QStringLiteral("packedText")] = formatBytes(b.packedBytes);
                    row[QStringLiteral("unpackedText")] = formatBytes(b.unpackedBytes);
                    row[QStringLiteral("deletedOn")] = QString();
                    m_analysisRows.append(std::move(row));
                }
            }
            else
            {
                const std::vector<plugins::bo::AnalysisSizeEntry>* rows = &m_analysis->paths;
                if (m_analysisView == QStringLiteral("deleted")) rows = &m_analysis->deletedPaths;
                else if (m_analysisView == QStringLiteral("directories")) rows = &m_analysis->directories;
                else if (m_analysisView == QStringLiteral("extensions")) rows = &m_analysis->extensions;
                for (const auto& r : *rows)
                {
                    const QString name = QString::fromStdString(r.name);
                    if (!matches(name)) continue;
                    QVariantMap row;
                    row[QStringLiteral("name")] = name;
                    row[QStringLiteral("paths")] = QStringList{name};
                    row[QStringLiteral("objectId")] = QString();
                    row[QStringLiteral("packedBytes")] = static_cast<qint64>(r.packedBytes);
                    row[QStringLiteral("packedText")] = formatBytes(r.packedBytes);
                    row[QStringLiteral("unpackedText")] = formatBytes(r.unpackedBytes);
                    row[QStringLiteral("deletedOn")] = QString::fromStdString(r.deletedOn);
                    m_analysisRows.append(std::move(row));
                }
            }
        }
        emit analysisChanged();
    }

    bool HistoryRewriteViewModel::copyAnalysisAsMarkdown() const
    {
        if (!m_analysis) return false;
        const std::string md =
            plugins::bl::HistoryRewriteService::formatAnalysisAsMarkdown(*m_analysis, m_repositoryName.toStdString());
        return copyTextToClipboard(QString::fromStdString(md));
    }

    // ============================================================================================
    // Wizard: plan, review, rewrite, push, backups
    // ============================================================================================

    namespace
    {
        [[nodiscard]] QStringList nonEmptyLines(const QString& text)
        {
            QStringList lines;
            for (const QString& line : text.split(QLatin1Char('\n')))
            {
                QString t = line;
                if (t.endsWith(QLatin1Char('\r'))) t.chop(1);
                if (!t.trimmed().isEmpty()) lines << t;
            }
            return lines;
        }

        /// Shows a secret without revealing it: "su•••••3" (length kept vague).
        [[nodiscard]] QString maskSecret(const QString& secret)
        {
            if (secret.size() <= 4) return QStringLiteral("••••");
            return secret.left(2) + QStringLiteral("•••••") + secret.right(1);
        }

        [[nodiscard]] QString shortId(const std::string& id) { return QString::fromStdString(id.substr(0, 10)); }
    } // namespace

    std::optional<std::uint64_t> HistoryRewriteViewModel::parseSizeText(const QString& text)
    {
        static const QRegularExpression kSize(QStringLiteral(R"(^\s*(\d+(?:[.,]\d+)?)\s*([kmgt]?)(?:i?b)?\s*$)"),
                                              QRegularExpression::CaseInsensitiveOption);
        const auto match = kSize.match(text);
        if (!match.hasMatch()) return std::nullopt;
        QString number = match.captured(1);
        number.replace(QLatin1Char(','), QLatin1Char('.'));
        bool ok = false;
        const double value = number.toDouble(&ok);
        if (!ok) return std::nullopt;
        double multiplier = 1.0;
        const QString unit = match.captured(2).toLower();
        switch (unit.isEmpty() ? char16_t{0} : unit.at(0).unicode())
        {
        case 'k': multiplier = 1024.0; break;
        case 'm': multiplier = 1024.0 * 1024.0; break;
        case 'g': multiplier = 1024.0 * 1024.0 * 1024.0; break;
        case 't': multiplier = 1024.0 * 1024.0 * 1024.0 * 1024.0; break;
        default: break;
        }
        const double bytes = value * multiplier;
        if (bytes < 1.0 || bytes > 1099511627776.0) return std::nullopt;
        return static_cast<std::uint64_t>(bytes);
    }

    void HistoryRewriteViewModel::setPlanError(const QString& message)
    {
        m_planError = message;
        emit planChanged();
    }

    bool HistoryRewriteViewModel::commitPlan(plugins::bo::RewritePlan candidate)
    {
        if (auto valid = plugins::bl::HistoryRewritePlanBuilder::validate(candidate); !valid)
        {
            setPlanError(translateCoreMessage(valid.error().message));
            return false;
        }
        m_plan = std::move(candidate);
        m_planError.clear();
        // A different plan needs a fresh review.
        m_preflight.reset();
        emit planChanged();
        emit reviewChanged();
        return true;
    }

    QVariantList HistoryRewriteViewModel::planOperations() const
    {
        QVariantList list;
        int index = 0;
        for (const auto& operation : m_plan.operations)
        {
            QVariantMap item;
            item[QStringLiteral("index")] = index++;
            QStringList details;
            std::visit(
                [&](const auto& op)
                {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, plugins::bo::RemovePaths> || std::is_same_v<T, plugins::bo::KeepOnlyPaths>)
                    {
                        const bool keep = std::is_same_v<T, plugins::bo::KeepOnlyPaths>;
                        item[QStringLiteral("kind")] = keep ? QStringLiteral("keep") : QStringLiteral("remove");
                        item[QStringLiteral("title")] = keep ? tr("Keep only these paths") : tr("Remove these paths");
                        for (const auto& p : op.patterns)
                        {
                            const QString path = QString::fromStdString(p.pattern);
                            details << (p.kind == plugins::bo::PathMatchKind::Glob ? tr("%1 (pattern)").arg(path) : path);
                        }
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::StripBlobsBiggerThan>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("strip");
                        item[QStringLiteral("title")] = tr("Remove files bigger than %1").arg(formatBytes(op.bytes));
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::ReplaceText>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("replace");
                        item[QStringLiteral("title")] = tr("Replace text in every file");
                        for (const auto& r : op.replacements)
                        {
                            const QString replacement = r.replacement.empty()
                                ? QString::fromLatin1(plugins::bo::kDefaultTextReplacement)
                                : QString::fromStdString(r.replacement);
                            details << tr("%1 → %2").arg(maskSecret(QString::fromStdString(r.literal)), replacement);
                        }
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::ReplaceMessageText>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("messages");
                        item[QStringLiteral("title")] = tr("Replace text in commit messages");
                        for (const auto& r : op.replacements)
                        {
                            const QString replacement = r.replacement.empty()
                                ? QString::fromLatin1(plugins::bo::kDefaultTextReplacement)
                                : QString::fromStdString(r.replacement);
                            details << tr("%1 → %2").arg(maskSecret(QString::fromStdString(r.literal)), replacement);
                        }
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::RewriteIdentities>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("identities");
                        item[QStringLiteral("title")] = tr("Rewrite author identities");
                        for (const auto& m : op.mappings)
                        {
                            QString from = QString::fromStdString(m.oldEmail);
                            if (!m.oldName.empty()) from = QString::fromStdString(m.oldName) + QStringLiteral(" <") + from + QLatin1Char('>');
                            QStringList to;
                            if (!m.newName.empty()) to << QString::fromStdString(m.newName);
                            if (!m.newEmail.empty()) to << QLatin1Char('<') + QString::fromStdString(m.newEmail) + QLatin1Char('>');
                            details << tr("%1 → %2").arg(from, to.join(QLatin1Char(' ')));
                        }
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::ExtractSubdirectory>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("extract");
                        item[QStringLiteral("title")] = tr("Keep only folder %1, as the new root").arg(QString::fromStdString(op.directory));
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::MoveToSubdirectory>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("nest");
                        item[QStringLiteral("title")] = tr("Move everything into folder %1").arg(QString::fromStdString(op.directory));
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::RenameTags>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("tags");
                        item[QStringLiteral("title")] = tr("Rename tags %1… to %2…")
                                                            .arg(QString::fromStdString(op.oldPrefix), QString::fromStdString(op.newPrefix));
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::RenamePath>)
                    {
                        item[QStringLiteral("kind")] = QStringLiteral("rename");
                        item[QStringLiteral("title")] = tr("Move a path");
                        const QString to = op.to.empty() ? tr("(repository root)") : QString::fromStdString(op.to);
                        details << tr("%1 → %2").arg(QString::fromStdString(op.from), to);
                    }
                },
                operation);
            item[QStringLiteral("details")] = details;
            item[QStringLiteral("count")] = details.size();
            list.append(std::move(item));
        }
        return list;
    }

    bool HistoryRewriteViewModel::addPathsOperation(const bool keepOnly, const QString& lines, const bool glob)
    {
        const QStringList entries = nonEmptyLines(lines);
        if (entries.isEmpty())
        {
            setPlanError(tr("Enter at least one path."));
            return false;
        }
        auto candidate = m_plan;
        std::vector<plugins::bo::PathPattern>* target = nullptr;
        for (auto& operation : candidate.operations)
        {
            if (auto* remove = std::get_if<plugins::bo::RemovePaths>(&operation))
            {
                if (keepOnly)
                {
                    setPlanError(tr("A plan either removes paths or keeps only some paths, not both."));
                    return false;
                }
                target = &remove->patterns;
            }
            else if (auto* keep = std::get_if<plugins::bo::KeepOnlyPaths>(&operation))
            {
                if (!keepOnly)
                {
                    setPlanError(tr("A plan either removes paths or keeps only some paths, not both."));
                    return false;
                }
                target = &keep->patterns;
            }
        }
        if (target == nullptr)
        {
            if (keepOnly) candidate.operations.insert(candidate.operations.begin(), plugins::bo::KeepOnlyPaths{});
            else candidate.operations.insert(candidate.operations.begin(), plugins::bo::RemovePaths{});
            target = keepOnly ? &std::get<plugins::bo::KeepOnlyPaths>(candidate.operations.front()).patterns
                              : &std::get<plugins::bo::RemovePaths>(candidate.operations.front()).patterns;
        }
        for (const QString& entry : entries)
        {
            plugins::bo::PathPattern pattern{glob ? plugins::bo::PathMatchKind::Glob : plugins::bo::PathMatchKind::Literal,
                                             entry.trimmed().toStdString()};
            if (std::ranges::find(*target, pattern) == target->end()) target->push_back(std::move(pattern));
        }
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::setStripBlobsBiggerThan(const QString& sizeText)
    {
        const auto bytes = parseSizeText(sizeText);
        if (!bytes)
        {
            setPlanError(tr("Enter a size such as 10M, 500K or 1G."));
            return false;
        }
        auto candidate = m_plan;
        bool replaced = false;
        for (auto& operation : candidate.operations)
        {
            if (auto* strip = std::get_if<plugins::bo::StripBlobsBiggerThan>(&operation))
            {
                strip->bytes = *bytes;
                replaced = true;
            }
        }
        if (!replaced) candidate.operations.push_back(plugins::bo::StripBlobsBiggerThan{*bytes});
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::addReplaceText(const QString& lines, const QString& replacement)
    {
        const QStringList entries = nonEmptyLines(lines);
        if (entries.isEmpty())
        {
            setPlanError(tr("Enter at least one text to replace."));
            return false;
        }
        auto candidate = m_plan;
        plugins::bo::ReplaceText* target = nullptr;
        for (auto& operation : candidate.operations)
        {
            if (auto* replace = std::get_if<plugins::bo::ReplaceText>(&operation)) target = replace;
        }
        if (target == nullptr)
        {
            candidate.operations.push_back(plugins::bo::ReplaceText{});
            target = &std::get<plugins::bo::ReplaceText>(candidate.operations.back());
        }
        const std::string with = replacement.toStdString();
        for (const QString& entry : entries)
        {
            // Secrets are matched exactly: surrounding spaces are kept.
            plugins::bo::TextReplacement r{entry.toStdString(), with};
            const auto same = std::ranges::find_if(target->replacements, [&r](const auto& e) { return e.literal == r.literal; });
            if (same != target->replacements.end()) same->replacement = r.replacement;
            else target->replacements.push_back(std::move(r));
        }
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::addRenamePath(const QString& from, const QString& to)
    {
        auto candidate = m_plan;
        candidate.operations.push_back(plugins::bo::RenamePath{from.trimmed().toStdString(), to.trimmed().toStdString()});
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::addIdentityMapping(const QString& oldName, const QString& oldEmail,
                                                     const QString& newName, const QString& newEmail)
    {
        auto candidate = m_plan;
        plugins::bo::RewriteIdentities* target = nullptr;
        for (auto& operation : candidate.operations)
        {
            if (auto* ids = std::get_if<plugins::bo::RewriteIdentities>(&operation)) target = ids;
        }
        if (target == nullptr)
        {
            candidate.operations.push_back(plugins::bo::RewriteIdentities{});
            target = &std::get<plugins::bo::RewriteIdentities>(candidate.operations.back());
        }
        plugins::bo::IdentityMapping mapping{oldName.trimmed().toStdString(), oldEmail.trimmed().toStdString(),
                                             newName.trimmed().toStdString(), newEmail.trimmed().toStdString()};
        std::erase_if(target->mappings, [&mapping](const auto& m)
        {
            return m.oldEmail == mapping.oldEmail && m.oldName == mapping.oldName;
        });
        target->mappings.push_back(std::move(mapping));
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::addMessageReplacement(const QString& lines, const QString& replacement)
    {
        const QStringList entries = nonEmptyLines(lines);
        if (entries.isEmpty())
        {
            setPlanError(tr("Enter at least one text to replace."));
            return false;
        }
        auto candidate = m_plan;
        plugins::bo::ReplaceMessageText* target = nullptr;
        for (auto& operation : candidate.operations)
        {
            if (auto* replace = std::get_if<plugins::bo::ReplaceMessageText>(&operation)) target = replace;
        }
        if (target == nullptr)
        {
            candidate.operations.push_back(plugins::bo::ReplaceMessageText{});
            target = &std::get<plugins::bo::ReplaceMessageText>(candidate.operations.back());
        }
        const std::string with = replacement.toStdString();
        for (const QString& entry : entries)
        {
            plugins::bo::TextReplacement r{entry.toStdString(), with};
            const auto same = std::ranges::find_if(target->replacements, [&r](const auto& e) { return e.literal == r.literal; });
            if (same != target->replacements.end()) same->replacement = r.replacement;
            else target->replacements.push_back(std::move(r));
        }
        return commitPlan(std::move(candidate));
    }

    namespace
    {
        /// Replaces the single operation of type T in `plan`, or appends it.
        template <typename T>
        void setSingle(plugins::bo::RewritePlan& plan, T value)
        {
            for (auto& operation : plan.operations)
            {
                if (auto* existing = std::get_if<T>(&operation))
                {
                    *existing = std::move(value);
                    return;
                }
            }
            plan.operations.push_back(std::move(value));
        }
    } // namespace

    bool HistoryRewriteViewModel::setExtractSubdirectory(const QString& directory)
    {
        auto candidate = m_plan;
        setSingle(candidate, plugins::bo::ExtractSubdirectory{directory.trimmed().toStdString()});
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::setMoveToSubdirectory(const QString& directory)
    {
        auto candidate = m_plan;
        setSingle(candidate, plugins::bo::MoveToSubdirectory{directory.trimmed().toStdString()});
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::setTagRename(const QString& oldPrefix, const QString& newPrefix)
    {
        auto candidate = m_plan;
        setSingle(candidate, plugins::bo::RenameTags{oldPrefix.trimmed().toStdString(), newPrefix.trimmed().toStdString()});
        return commitPlan(std::move(candidate));
    }

    bool HistoryRewriteViewModel::addAnalysisRowToPlan(const int row)
    {
        if (row < 0 || row >= m_analysisRows.size()) return false;
        const QVariantMap item = m_analysisRows.at(row).toMap();
        const QString name = item.value(QStringLiteral("name")).toString();
        if (m_analysisView == QStringLiteral("extensions"))
        {
            if (!name.startsWith(QLatin1Char('.')) || name.contains(QLatin1Char('/')))
            {
                setPlanError(tr("Files without an extension cannot be selected by extension."));
                return false;
            }
            return addPathsOperation(false, QStringLiteral("*") + name, true);
        }
        if (m_analysisView == QStringLiteral("directories"))
        {
            if (name.isEmpty()) return false;
            return addPathsOperation(false, name.endsWith(QLatin1Char('/')) ? name : name + QLatin1Char('/'), false);
        }
        return addPathsOperation(false, item.value(QStringLiteral("paths")).toStringList().join(QLatin1Char('\n')), false);
    }

    void HistoryRewriteViewModel::removePlanOperation(const int index)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_plan.operations.size()) return;
        m_plan.operations.erase(m_plan.operations.begin() + index);
        m_planError.clear();
        m_preflight.reset();
        emit planChanged();
        emit reviewChanged();
    }

    void HistoryRewriteViewModel::clearPlan()
    {
        m_plan = {};
        m_planError.clear();
        m_preflight.reset();
        emit planChanged();
        emit reviewChanged();
    }

    void HistoryRewriteViewModel::setPage(const QString& page)
    {
        static const QStringList kPages{QStringLiteral("analysis"), QStringLiteral("plan"), QStringLiteral("review"),
                                        QStringLiteral("done"), QStringLiteral("backups")};
        if (isBusy() || !kPages.contains(page) || m_page == page) return;
        if (page == QStringLiteral("review") && !hasPlan()) return;
        if (page == QStringLiteral("done") && !m_outcome) return;
        m_page = page;
        m_errorMessage.clear();
        emit stateChanged();
        if (page == QStringLiteral("review")) runPreflight();
        else if (page == QStringLiteral("backups")) refreshBackups();
    }

    QVariantList HistoryRewriteViewModel::preflightBlockers() const
    {
        QVariantList list;
        if (!m_preflight) return list;
        for (const auto& issue : m_preflight->blockers)
        {
            QVariantMap item;
            item[QStringLiteral("code")] = QString::fromLatin1(plugins::bo::toCode(issue.code).data());
            item[QStringLiteral("message")] = translateCoreMessage(issue.message);
            item[QStringLiteral("detail")] = QString::fromStdString(issue.detail);
            list.append(std::move(item));
        }
        return list;
    }

    QVariantList HistoryRewriteViewModel::preflightWarnings() const
    {
        QVariantList list;
        if (!m_preflight) return list;
        for (const auto& issue : m_preflight->warnings)
        {
            QVariantMap item;
            item[QStringLiteral("code")] = QString::fromLatin1(plugins::bo::toCode(issue.code).data());
            item[QStringLiteral("message")] = translateCoreMessage(issue.message);
            item[QStringLiteral("detail")] = QString::fromStdString(issue.detail);
            list.append(std::move(item));
        }
        return list;
    }

    QString HistoryRewriteViewModel::backupRootPath() const
    {
        return QDir::toNativeSeparators(pathToQString(m_service.backupRoot()));
    }

    void HistoryRewriteViewModel::runPreflight()
    {
        if (m_repositoryPath.isEmpty() || isBusy()) return;
        const auto repo = qStringToPath(m_repositoryPath);
        using Result = std::expected<plugins::bo::RewritePreflight, plugins::bo::PluginError>;
        m_preflight.reset();
        emit reviewChanged();
        runTask<Result>(
            QStringLiteral("preflight"), tr("Checking the repository..."),
            [this, repo](std::stop_token stop, plugins::bo::HistoryRewriteProgressCallback)
            {
                return m_service.preflight(repo, stop);
            },
            [this](Result&& result)
            {
                if (!result) setError(result.error());
                else m_preflight = std::move(*result);
                emit reviewChanged();
            });
    }

    bool HistoryRewriteViewModel::confirmationMatches(const QString& typed)
    {
        if (typed.trimmed() == m_repositoryName.trimmed() && !m_repositoryName.trimmed().isEmpty()) return true;
        m_errorMessage = tr("Type the repository name exactly to confirm.");
        m_missingBinaryError = false;
        emit stateChanged();
        return false;
    }

    void HistoryRewriteViewModel::rewrite(const QString& typedConfirmation)
    {
        if (m_repositoryPath.isEmpty() || isBusy() || !canRewrite()) return;
        if (!confirmationMatches(typedConfirmation)) return;
        const auto repo = qStringToPath(m_repositoryPath);
        const auto plan = m_plan;
        using Result = std::expected<plugins::bo::RewriteOutcome, plugins::bo::PluginError>;
        runTask<Result>(
            QStringLiteral("rewrite"), tr("Preparing the rewrite..."),
            [this, repo, plan](std::stop_token stop, plugins::bo::HistoryRewriteProgressCallback progress)
            {
                return m_service.rewrite(repo, plan, stop, std::move(progress));
            },
            [this](Result&& result)
            {
                // Rewritten, or restored after a failure: either way the refs were touched.
                emit repositoryRewritten();
                if (!result)
                {
                    if (result.error().code == plugins::bo::PluginErrorCode::Cancelled)
                    {
                        m_errorMessage = translateCoreMessage(result.error().message);
                    }
                    else
                    {
                        setError(result.error());
                    }
                    m_preflight.reset();
                    emit reviewChanged();
                    return;
                }
                m_outcome = std::move(*result);
                m_pushResults.clear();
                QVariantMap summary;
                summary[QStringLiteral("commitsSeen")] = static_cast<qint64>(m_outcome->run.commitsSeen);
                summary[QStringLiteral("commitsRewritten")] = static_cast<qint64>(m_outcome->run.commitsRewritten);
                summary[QStringLiteral("commitsRemoved")] = static_cast<qint64>(m_outcome->run.commitsRemoved);
                summary[QStringLiteral("changedRefs")] = static_cast<qint64>(m_outcome->run.changedRefs.size());
                summary[QStringLiteral("elapsedMs")] = static_cast<qint64>(m_outcome->run.elapsedMs);
                summary[QStringLiteral("backupPath")] = QDir::toNativeSeparators(pathToQString(m_outcome->backup.bundlePath));
                summary[QStringLiteral("backupSizeText")] = formatBytes(m_outcome->backup.bundleBytes);
                QStringList restored;
                for (const auto& r : m_outcome->restoredRemotes) restored << QString::fromStdString(r);
                summary[QStringLiteral("restoredRemotes")] = restored;
                summary[QStringLiteral("prunedBackups")] = static_cast<qint64>(m_outcome->prunedBackups);
                summary[QStringLiteral("hasSecrets")] = std::ranges::any_of(m_plan.operations, [](const auto& op)
                {
                    return std::holds_alternative<plugins::bo::ReplaceText>(op);
                });
                m_rewriteSummary = std::move(summary);
                // The analysis and the review describe the old history.
                m_analysis.reset();
                m_analysisSummary.clear();
                m_analysisRows.clear();
                m_preflight.reset();
                m_plan = {};
                m_page = QStringLiteral("done");
                emit analysisChanged();
                emit planChanged();
                emit reviewChanged();
                emit rewriteChanged();
            });
    }

    QStringList HistoryRewriteViewModel::pushRemotes() const
    {
        QStringList list;
        if (!m_outcome) return list;
        for (const auto& r : m_outcome->before.remoteNames()) list << QString::fromStdString(r);
        return list;
    }

    QString HistoryRewriteViewModel::defaultPushRemote() const
    {
        if (!m_outcome) return {};
        const auto& before = m_outcome->before;
        constexpr std::string_view kHeads = "refs/heads/";
        if (before.headRef.starts_with(kHeads))
        {
            const auto branch = before.headRef.substr(kHeads.size());
            for (const auto& u : before.upstreams)
            {
                if (u.branch == branch) return QString::fromStdString(u.remote);
            }
        }
        const auto remotes = pushRemotes();
        if (remotes.contains(QStringLiteral("origin"))) return QStringLiteral("origin");
        return remotes.isEmpty() ? QString() : remotes.front();
    }

    QVariantList HistoryRewriteViewModel::pushBranches() const
    {
        QVariantList list;
        if (!m_outcome) return list;
        constexpr std::string_view kHeads = "refs/heads/";
        for (const auto& ref : m_outcome->after.refs)
        {
            if (!ref.name.starts_with(kHeads)) continue;
            const std::string branch = ref.name.substr(kHeads.size());
            const bool changed = std::ranges::find(m_outcome->run.changedRefs, ref.name) != m_outcome->run.changedRefs.end();
            QVariantMap item;
            item[QStringLiteral("name")] = QString::fromStdString(branch);
            item[QStringLiteral("changed")] = changed;
            QVariantMap tracked;
            for (const auto& remote : m_outcome->before.remoteNames())
            {
                const auto old = m_outcome->before.refObjectId("refs/remotes/" + remote + "/" + branch);
                tracked[QString::fromStdString(remote)] = old.empty() ? QString() : shortId(old);
            }
            item[QStringLiteral("remoteValues")] = tracked;
            list.append(std::move(item));
        }
        return list;
    }

    void HistoryRewriteViewModel::forcePush(const QString& remote, const QStringList& branches)
    {
        if (!m_outcome || isBusy() || m_repositoryPath.isEmpty()) return;
        if (branches.isEmpty())
        {
            m_errorMessage = tr("Choose at least one branch to push.");
            emit stateChanged();
            return;
        }
        plugins::bl::ForcePushRequest request;
        request.remote = remote.toStdString();
        for (const QString& b : branches) request.branches.push_back(b.toStdString());
        request.before = m_outcome->before;
        if (m_httpsCredentialResolver)
        {
            QString url;
            for (const auto& [key, value] : request.before.remoteConfig)
            {
                if (key == "remote." + request.remote + ".pushurl") url = QString::fromStdString(value);
                else if (url.isEmpty() && key == "remote." + request.remote + ".url") url = QString::fromStdString(value);
            }
            if (!url.isEmpty()) request.httpsCredential = m_httpsCredentialResolver(url);
        }
        const auto repo = qStringToPath(m_repositoryPath);
        using Result = std::expected<std::vector<plugins::bl::ForcePushRefResult>, plugins::bo::PluginError>;
        runTask<Result>(
            QStringLiteral("push"), tr("Force-pushing the rewritten branches..."),
            [this, repo, request = std::move(request)](std::stop_token stop, plugins::bo::HistoryRewriteProgressCallback)
            {
                return m_service.forcePush(repo, request, stop);
            },
            [this](Result&& result)
            {
                emit repositoryRewritten();
                if (!result)
                {
                    setError(result.error());
                    return;
                }
                m_pushResults.clear();
                for (const auto& r : *result)
                {
                    QVariantMap item;
                    item[QStringLiteral("branch")] = QString::fromStdString(r.branch);
                    item[QStringLiteral("pushed")] = r.pushed;
                    item[QStringLiteral("summary")] = QString::fromStdString(r.summary);
                    m_pushResults.append(std::move(item));
                }
                emit rewriteChanged();
            });
    }

    QVariantList HistoryRewriteViewModel::backups() const
    {
        QVariantList list;
        int index = 0;
        for (const auto& b : m_backups)
        {
            QVariantMap item;
            item[QStringLiteral("index")] = index++;
            item[QStringLiteral("createdText")] =
                QLocale().toString(QDateTime::fromMSecsSinceEpoch(b.createdAtUnixMs), QLocale::ShortFormat);
            item[QStringLiteral("sizeText")] = formatBytes(b.bundleBytes);
            item[QStringLiteral("headCommit")] = shortId(b.headCommit);
            QStringList plan;
            for (const auto& line : b.planSummary) plan << translateCoreMessage(line);
            item[QStringLiteral("plan")] = plan;
            item[QStringLiteral("path")] = QDir::toNativeSeparators(pathToQString(b.directory));
            list.append(std::move(item));
        }
        return list;
    }

    void HistoryRewriteViewModel::refreshBackups()
    {
        if (m_repositoryPath.isEmpty()) return;
        m_backups = m_service.listBackups(qStringToPath(m_repositoryPath));
        emit backupsChanged();
    }

    void HistoryRewriteViewModel::restoreBackup(const int index, const QString& typedConfirmation)
    {
        if (isBusy() || index < 0 || static_cast<std::size_t>(index) >= m_backups.size()) return;
        if (!confirmationMatches(typedConfirmation)) return;
        const auto repo = qStringToPath(m_repositoryPath);
        const auto backup = m_backups[static_cast<std::size_t>(index)];
        using Result = std::expected<void, plugins::bo::PluginError>;
        runTask<Result>(
            QStringLiteral("restore"), tr("Restoring the repository from the backup..."),
            [this, repo, backup](std::stop_token, plugins::bo::HistoryRewriteProgressCallback)
            {
                // A restore is never interrupted half-way.
                return m_service.restoreBackup(repo, backup, {});
            },
            [this](Result&& result)
            {
                emit repositoryRewritten();
                if (!result)
                {
                    setError(result.error());
                    return;
                }
                m_outcome.reset();
                m_rewriteSummary.clear();
                m_pushResults.clear();
                m_analysis.reset();
                m_analysisSummary.clear();
                m_analysisRows.clear();
                m_rewriteSummary[QStringLiteral("restored")] = true;
                emit analysisChanged();
                emit rewriteChanged();
            });
    }

    bool HistoryRewriteViewModel::copyBackupPath(const int index) const
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_backups.size()) return false;
        return copyTextToClipboard(QDir::toNativeSeparators(pathToQString(m_backups[static_cast<std::size_t>(index)].directory)));
    }

    bool HistoryRewriteViewModel::planFromSecretFinding(const QString& repoPath, const QString& repoName,
                                                        const QString& filePath, const std::string& rawSecret)
    {
        if (isBusy() && m_repositoryPath != repoPath) return false;
        prepareRepository(repoPath, repoName);
        if (isBusy()) return false;
        bool ok = false;
        if (!rawSecret.empty())
        {
            auto candidate = m_plan;
            plugins::bo::ReplaceText* target = nullptr;
            for (auto& operation : candidate.operations)
            {
                if (auto* replace = std::get_if<plugins::bo::ReplaceText>(&operation)) target = replace;
            }
            if (target == nullptr)
            {
                candidate.operations.push_back(plugins::bo::ReplaceText{});
                target = &std::get<plugins::bo::ReplaceText>(candidate.operations.back());
            }
            if (std::ranges::none_of(target->replacements, [&rawSecret](const auto& r) { return r.literal == rawSecret; }))
            {
                target->replacements.push_back({rawSecret, {}});
            }
            ok = commitPlan(std::move(candidate));
        }
        else
        {
            ok = addPathsOperation(false, filePath, false);
        }
        m_page = QStringLiteral("plan");
        m_errorMessage.clear();
        emit stateChanged();
        return ok;
    }
} // namespace gf::desktop
