#include "desktop/viewmodels/history_rewrite_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/qml/ui_utils.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/qt_path.hpp"

#include "core/modules/plugins/bl/gitignore_matcher.hpp"
#include "core/modules/plugins/bl/history_cleanup_presets.hpp"
#include "core/modules/plugins/bl/history_rewrite_plan.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QUuid>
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
        m_pickModel.setSelectionMode(QStringLiteral("single"));
        // The large-file list picks into the same selection as the file picker (removal of every version).
        m_largeFileModel.setViewMode(QStringLiteral("flat"));
        m_largeFileModel.setSortMode(QStringLiteral("blob"));
        m_largeFileModel.shareSelectionWith(&m_pathModel);
        // The preset filter can be turned off from the filter bar.
        connect(&m_pathModel, &HistoryPathListModel::viewChanged, this, [this]()
        {
            if (m_shownPreset >= 0 && m_pathModel.presetFilter().isEmpty())
            {
                m_shownPreset = -1;
                emit presetsChanged();
            }
        });
        reloadPresets();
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
            resetInventory();
            m_errorMessage.clear();
            m_missingBinaryError = false;
            m_page = QStringLiteral("plan");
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
        emit inventoryChanged();
        emit planChanged();
        emit reviewChanged();
        emit rewriteChanged();
        emit backupsChanged();
    }

    void HistoryRewriteViewModel::resetInventory()
    {
        m_inventory.reset();
        m_pathModel.clear();
        m_pickModel.clear();
        m_largeFileModel.clear();
        reloadPresets();
    }

    void HistoryRewriteViewModel::loadInventory()
    {
        if (m_repositoryPath.isEmpty() || isBusy()) return;
        const auto repo = qStringToPath(m_repositoryPath);
        using Result = std::expected<plugins::bo::HistoryInventory, plugins::bo::PluginError>;
        runTask<Result>(
            QStringLiteral("inventory"), tr("Reading the repository history..."),
            [this, repo](std::stop_token stop, plugins::bo::HistoryRewriteProgressCallback)
            {
                return m_service.inventory(repo, stop);
            },
            [this](Result&& result)
            {
                if (!result)
                {
                    setError(result.error());
                    return;
                }
                m_inventory = std::move(*result);
                m_pathModel.setInventory(m_inventory->paths);
                m_pickModel.setInventory(m_inventory->paths);
                m_largeFileModel.setInventory(m_inventory->paths);
                syncPathSelectionFromPlan();
                reloadPresets();
                emit inventoryChanged();
                // The badges count the files of the folders in the plan, which only the inventory knows.
                emit planChanged();
            });
    }

    QVariantMap HistoryRewriteViewModel::inventorySummary() const
    {
        QVariantMap summary;
        if (!m_inventory) return summary;
        qint64 files = 0;
        qint64 deleted = 0;
        std::uint64_t bytes = 0;
        for (const auto& p : m_inventory->paths)
        {
            if (p.isDirectory) continue;
            ++files;
            if (!p.inHead) ++deleted;
            bytes += p.diskBytes;
        }
        summary[QStringLiteral("fileCount")] = files;
        summary[QStringLiteral("deletedCount")] = deleted;
        summary[QStringLiteral("sizeText")] = formatBytes(bytes);
        summary[QStringLiteral("identityCount")] = static_cast<qint64>(m_inventory->identities.size());
        summary[QStringLiteral("tagCount")] = static_cast<qint64>(m_inventory->tags.size());
        summary[QStringLiteral("truncated")] = m_inventory->truncated;
        return summary;
    }

    QVariantList HistoryRewriteViewModel::identities() const
    {
        QVariantList list;
        if (!m_inventory) return list;
        for (const auto& id : m_inventory->identities)
        {
            QVariantMap item;
            item[QStringLiteral("name")] = QString::fromStdString(id.name);
            item[QStringLiteral("email")] = QString::fromStdString(id.email);
            item[QStringLiteral("commits")] = static_cast<qint64>(id.commits);
            list.append(std::move(item));
        }
        return list;
    }

    QStringList HistoryRewriteViewModel::tags() const
    {
        QStringList list;
        if (!m_inventory) return list;
        for (const auto& t : m_inventory->tags) list << QString::fromStdString(t);
        return list;
    }

    void HistoryRewriteViewModel::cancel()
    {
        if (m_busyTask == QStringLiteral("inventory") || m_busyTask == QStringLiteral("preflight"))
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

    QString HistoryRewriteViewModel::formatBytes(const std::uint64_t bytes)
    {
        return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeTraditionalFormat);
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

    qint64 HistoryRewriteViewModel::sizeTextToBytes(const QString& text) const
    {
        const auto bytes = parseSizeText(text);
        return bytes ? static_cast<qint64>(*bytes) : -1;
    }

    QVariantList HistoryRewriteViewModel::previewTagRename(const QString& oldPrefix, const QString& newPrefix) const
    {
        QVariantList list;
        const QString from = oldPrefix.trimmed();
        const QString to = newPrefix.trimmed();
        for (const QString& tag : tags())
        {
            QVariantMap row;
            row[QStringLiteral("name")] = tag;
            const bool matches = (!from.isEmpty() || !to.isEmpty()) && tag.startsWith(from);
            row[QStringLiteral("renamed")] = matches ? to + tag.mid(from.size()) : QString();
            list.append(std::move(row));
        }
        return list;
    }

    void HistoryRewriteViewModel::setPlanError(const QString& message)
    {
        m_planError = message;
        emit planChanged();
    }

    bool HistoryRewriteViewModel::commitPlan(plugins::bo::RewritePlan candidate)
    {
        // An empty plan is "nothing to do yet", not an error.
        if (auto valid = plugins::bl::HistoryRewritePlanBuilder::validate(candidate);
            !candidate.operations.empty() && !valid)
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

    namespace
    {
        [[nodiscard]] QString kindOf(const plugins::bo::RewriteOperation& operation)
        {
            return std::visit(
                [](const auto& op) -> QString
                {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, plugins::bo::RemovePaths>) return QStringLiteral("remove");
                    else if constexpr (std::is_same_v<T, plugins::bo::KeepOnlyPaths>) return QStringLiteral("keep");
                    else if constexpr (std::is_same_v<T, plugins::bo::StripBlobsBiggerThan>) return QStringLiteral("strip");
                    else if constexpr (std::is_same_v<T, plugins::bo::ReplaceText>) return QStringLiteral("replace");
                    else if constexpr (std::is_same_v<T, plugins::bo::ReplaceMessageText>) return QStringLiteral("messages");
                    else if constexpr (std::is_same_v<T, plugins::bo::RewriteIdentities>) return QStringLiteral("identities");
                    else if constexpr (std::is_same_v<T, plugins::bo::ExtractSubdirectory>) return QStringLiteral("extract");
                    else if constexpr (std::is_same_v<T, plugins::bo::MoveToSubdirectory>) return QStringLiteral("nest");
                    else if constexpr (std::is_same_v<T, plugins::bo::RenameTags>) return QStringLiteral("tags");
                    else return QStringLiteral("rename");
                },
                operation);
        }

        [[nodiscard]] QVariantList replacementRows(const std::vector<plugins::bo::TextReplacement>& replacements)
        {
            QVariantList rows;
            for (const auto& r : replacements)
            {
                QVariantMap row;
                row[QStringLiteral("text")] = maskSecret(QString::fromStdString(r.literal));
                row[QStringLiteral("replacement")] = r.replacement.empty()
                    ? QString::fromLatin1(plugins::bo::kDefaultTextReplacement)
                    : QString::fromStdString(r.replacement);
                rows.append(std::move(row));
            }
            return rows;
        }
    } // namespace

    QVariantMap HistoryRewriteViewModel::planState() const
    {
        QVariantMap state;
        QStringList paths;
        QStringList patterns;
        QString pathMode;
        QVariantList replace;
        QVariantList messages;
        QVariantList identities;
        QVariantList renames;
        for (const auto& operation : m_plan.operations)
        {
            std::visit(
                [&](const auto& op)
                {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, plugins::bo::RemovePaths> || std::is_same_v<T, plugins::bo::KeepOnlyPaths>)
                    {
                        pathMode = std::is_same_v<T, plugins::bo::KeepOnlyPaths> ? QStringLiteral("keep") : QStringLiteral("remove");
                        for (const auto& p : op.patterns)
                        {
                            (p.kind == plugins::bo::PathMatchKind::Glob ? patterns : paths) << QString::fromStdString(p.pattern);
                        }
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::StripBlobsBiggerThan>)
                    {
                        state[QStringLiteral("stripBytes")] = static_cast<qint64>(op.bytes);
                        state[QStringLiteral("stripText")] = formatBytes(op.bytes);
                        // What the size field shows: a form parseSizeText reads back ("10M", "1536K", "100").
                        QString input = QString::number(op.bytes);
                        for (const auto& [unit, factor] : {std::pair{'G', 1ULL << 30}, std::pair{'M', 1ULL << 20}, std::pair{'K', 1ULL << 10}})
                        {
                            if (op.bytes >= factor && op.bytes % factor == 0)
                            {
                                input = QString::number(op.bytes / factor) + QLatin1Char(unit);
                                break;
                            }
                        }
                        state[QStringLiteral("stripInput")] = input;
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::ReplaceText>) replace = replacementRows(op.replacements);
                    else if constexpr (std::is_same_v<T, plugins::bo::ReplaceMessageText>) messages = replacementRows(op.replacements);
                    else if constexpr (std::is_same_v<T, plugins::bo::RewriteIdentities>)
                    {
                        for (const auto& m : op.mappings)
                        {
                            QVariantMap row;
                            row[QStringLiteral("oldName")] = QString::fromStdString(m.oldName);
                            row[QStringLiteral("oldEmail")] = QString::fromStdString(m.oldEmail);
                            row[QStringLiteral("newName")] = QString::fromStdString(m.newName);
                            row[QStringLiteral("newEmail")] = QString::fromStdString(m.newEmail);
                            identities.append(std::move(row));
                        }
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::ExtractSubdirectory>)
                        state[QStringLiteral("extract")] = QString::fromStdString(op.directory);
                    else if constexpr (std::is_same_v<T, plugins::bo::MoveToSubdirectory>)
                        state[QStringLiteral("nest")] = QString::fromStdString(op.directory);
                    else if constexpr (std::is_same_v<T, plugins::bo::RenameTags>)
                    {
                        state[QStringLiteral("tagOld")] = QString::fromStdString(op.oldPrefix);
                        state[QStringLiteral("tagNew")] = QString::fromStdString(op.newPrefix);
                    }
                    else if constexpr (std::is_same_v<T, plugins::bo::RenamePath>)
                    {
                        QVariantMap row;
                        row[QStringLiteral("from")] = QString::fromStdString(op.from);
                        row[QStringLiteral("to")] = QString::fromStdString(op.to);
                        renames.append(std::move(row));
                    }
                },
                operation);
        }
        state[QStringLiteral("pathMode")] = pathMode;
        state[QStringLiteral("paths")] = paths;
        state[QStringLiteral("patterns")] = patterns;
        state[QStringLiteral("replace")] = replace;
        state[QStringLiteral("messages")] = messages;
        state[QStringLiteral("identities")] = identities;
        state[QStringLiteral("renames")] = renames;

        // Badges of the sections.
        QVariantMap counts;
        // Files, not entries: a folder counts its content. A pattern counts once (what it matches is not known here).
        int fileCount = 0;
        for (const QString& path : paths) fileCount += m_pathModel.fileCountOf(path);
        counts[QStringLiteral("files")] = fileCount + static_cast<int>(patterns.size());
        counts[QStringLiteral("large")] = state.contains(QStringLiteral("stripBytes")) ? 1 : 0;
        counts[QStringLiteral("text")] = static_cast<int>(replace.size());
        counts[QStringLiteral("messages")] = static_cast<int>(messages.size());
        counts[QStringLiteral("authors")] = static_cast<int>(identities.size());
        counts[QStringLiteral("structure")] = static_cast<int>(renames.size()) + (state.contains(QStringLiteral("extract")) ? 1 : 0)
            + (state.contains(QStringLiteral("nest")) ? 1 : 0);
        counts[QStringLiteral("tags")] = state.contains(QStringLiteral("tagOld")) ? 1 : 0;
        state[QStringLiteral("counts")] = counts;
        return state;
    }

    void HistoryRewriteViewModel::syncPathSelectionFromPlan()
    {
        QStringList literals;
        for (const auto& operation : m_plan.operations)
        {
            const std::vector<plugins::bo::PathPattern>* patterns = nullptr;
            if (const auto* remove = std::get_if<plugins::bo::RemovePaths>(&operation)) patterns = &remove->patterns;
            else if (const auto* keep = std::get_if<plugins::bo::KeepOnlyPaths>(&operation)) patterns = &keep->patterns;
            if (patterns == nullptr) continue;
            for (const auto& p : *patterns)
            {
                if (p.kind == plugins::bo::PathMatchKind::Literal) literals << QString::fromStdString(p.pattern);
            }
        }
        m_pathModel.selectPaths(literals);
    }

    bool HistoryRewriteViewModel::applyPathSelection(const bool keepOnly, const QString& patternLines)
    {
        std::vector<plugins::bo::PathPattern> patterns;
        // Literal paths the picker does not know (a truncated inventory) stay in the plan.
        for (const auto& operation : m_plan.operations)
        {
            const std::vector<plugins::bo::PathPattern>* current = nullptr;
            if (const auto* remove = std::get_if<plugins::bo::RemovePaths>(&operation)) current = &remove->patterns;
            else if (const auto* keep = std::get_if<plugins::bo::KeepOnlyPaths>(&operation)) current = &keep->patterns;
            if (current == nullptr) continue;
            for (const auto& p : *current)
            {
                if (p.kind == plugins::bo::PathMatchKind::Literal && !m_pathModel.contains(QString::fromStdString(p.pattern)))
                    patterns.push_back(p);
            }
        }
        for (const QString& path : m_pathModel.selectedPaths())
        {
            patterns.push_back({plugins::bo::PathMatchKind::Literal, path.toStdString()});
        }
        for (const QString& line : nonEmptyLines(patternLines))
        {
            plugins::bo::PathPattern pattern{plugins::bo::PathMatchKind::Glob, line.trimmed().toStdString()};
            if (std::ranges::find(patterns, pattern) == patterns.end()) patterns.push_back(std::move(pattern));
        }

        auto candidate = m_plan;
        std::size_t position = 0;
        for (std::size_t i = 0; i < candidate.operations.size(); ++i)
        {
            const auto kind = kindOf(candidate.operations[i]);
            if (kind == QStringLiteral("remove") || kind == QStringLiteral("keep"))
            {
                position = i;
                candidate.operations.erase(candidate.operations.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        if (!patterns.empty())
        {
            plugins::bo::RewriteOperation operation = keepOnly
                ? plugins::bo::RewriteOperation{plugins::bo::KeepOnlyPaths{std::move(patterns)}}
                : plugins::bo::RewriteOperation{plugins::bo::RemovePaths{std::move(patterns)}};
            candidate.operations.insert(candidate.operations.begin() + static_cast<std::ptrdiff_t>(position), std::move(operation));
        }
        if (commitPlan(std::move(candidate))) return true;
        // Refused (e.g. together with "extract folder"): the picker goes back to what the plan holds.
        syncPathSelectionFromPlan();
        return false;
    }

    bool HistoryRewriteViewModel::setLargeFileLimit(const QString& sizeText)
    {
        if (sizeText.trimmed().isEmpty())
        {
            removeOperationKind(QStringLiteral("strip"));
            return true;
        }
        return setStripBlobsBiggerThan(sizeText);
    }

    void HistoryRewriteViewModel::removeReplaceText(const int index)
    {
        auto candidate = m_plan;
        for (auto it = candidate.operations.begin(); it != candidate.operations.end(); ++it)
        {
            auto* replace = std::get_if<plugins::bo::ReplaceText>(&*it);
            if (replace == nullptr || index < 0 || static_cast<std::size_t>(index) >= replace->replacements.size()) continue;
            replace->replacements.erase(replace->replacements.begin() + index);
            if (replace->replacements.empty()) candidate.operations.erase(it);
            commitPlan(std::move(candidate));
            return;
        }
    }

    void HistoryRewriteViewModel::removeMessageReplacement(const int index)
    {
        auto candidate = m_plan;
        for (auto it = candidate.operations.begin(); it != candidate.operations.end(); ++it)
        {
            auto* replace = std::get_if<plugins::bo::ReplaceMessageText>(&*it);
            if (replace == nullptr || index < 0 || static_cast<std::size_t>(index) >= replace->replacements.size()) continue;
            replace->replacements.erase(replace->replacements.begin() + index);
            if (replace->replacements.empty()) candidate.operations.erase(it);
            commitPlan(std::move(candidate));
            return;
        }
    }

    void HistoryRewriteViewModel::removeIdentityMapping(const int index)
    {
        auto candidate = m_plan;
        for (auto it = candidate.operations.begin(); it != candidate.operations.end(); ++it)
        {
            auto* ids = std::get_if<plugins::bo::RewriteIdentities>(&*it);
            if (ids == nullptr || index < 0 || static_cast<std::size_t>(index) >= ids->mappings.size()) continue;
            ids->mappings.erase(ids->mappings.begin() + index);
            if (ids->mappings.empty()) candidate.operations.erase(it);
            commitPlan(std::move(candidate));
            return;
        }
    }

    void HistoryRewriteViewModel::removeRenamePath(const int index)
    {
        int seen = 0;
        for (std::size_t i = 0; i < m_plan.operations.size(); ++i)
        {
            if (!std::holds_alternative<plugins::bo::RenamePath>(m_plan.operations[i])) continue;
            if (seen++ == index)
            {
                removePlanOperation(static_cast<int>(i));
                return;
            }
        }
    }

    void HistoryRewriteViewModel::removeOperationKind(const QString& kind)
    {
        auto candidate = m_plan;
        std::erase_if(candidate.operations, [&kind](const auto& op) { return kindOf(op) == kind; });
        if (candidate.operations.size() == m_plan.operations.size()) return;
        commitPlan(std::move(candidate));
        if (kind == QStringLiteral("remove") || kind == QStringLiteral("keep")) syncPathSelectionFromPlan();
    }

    void HistoryRewriteViewModel::removePlanOperation(const int index)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_plan.operations.size()) return;
        m_plan.operations.erase(m_plan.operations.begin() + index);
        m_planError.clear();
        m_preflight.reset();
        syncPathSelectionFromPlan();
        emit planChanged();
        emit reviewChanged();
    }

    void HistoryRewriteViewModel::clearPlan()
    {
        m_plan = {};
        m_planError.clear();
        m_preflight.reset();
        syncPathSelectionFromPlan();
        emit planChanged();
        emit reviewChanged();
    }

    void HistoryRewriteViewModel::setPage(const QString& page)
    {
        static const QStringList kPages{QStringLiteral("plan"), QStringLiteral("review"), QStringLiteral("done"),
                                        QStringLiteral("backups")};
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
                // The inventory and the review describe the old history.
                m_preflight.reset();
                m_plan = {};
                resetInventory();
                m_page = QStringLiteral("done");
                emit inventoryChanged();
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
                resetInventory();
                m_rewriteSummary[QStringLiteral("restored")] = true;
                emit inventoryChanged();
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
        syncPathSelectionFromPlan();
        m_page = QStringLiteral("plan");
        m_errorMessage.clear();
        emit stateChanged();
        return ok;
    }
    // --- Cleanup presets -----------------------------------------------------------------------------------

    namespace
    {
        constexpr std::string_view kGitignorePresetId = "repository-gitignore";

        /// `text` with the glob characters escaped, to stand for itself in a rule.
        [[nodiscard]] std::string escapeGlob(const std::string_view text)
        {
            std::string out;
            for (const char c : text)
            {
                if (c == '*' || c == '?' || c == '[' || c == '\\') out.push_back('\\');
                out.push_back(c);
            }
            return out;
        }

        /// The rules of a .gitignore in `directory`, rewritten to apply from the root of the repository.
        void appendRootRelativeRules(const plugins::bo::HistoryGitignore& file, std::vector<plugins::bo::CleanupPresetRule>& out)
        {
            plugins::bl::GitignoreMatcher parsed;
            parsed.addLines(file.text);
            for (const auto& rule : parsed.rules())
            {
                std::string pattern;
                if (file.directory.empty()) pattern = (rule.anchored ? "/" : "") + rule.pattern;
                else pattern = escapeGlob(file.directory) + (rule.anchored ? "/" : "/**/") + rule.pattern;
                if (rule.directoryOnly) pattern.push_back('/');
                // A rule starting with '#' or '!' must not read as a comment or a negation.
                if (!pattern.empty() && (pattern.front() == '#' || pattern.front() == '!')) pattern.insert(pattern.begin(), '\\');
                if (rule.negated) pattern.insert(pattern.begin(), '!');
                out.push_back({std::move(pattern), false});
            }
        }

        [[nodiscard]] QString builtInPresetName(const plugins::bo::CleanupPreset& preset)
        {
            static const QHash<QString, const char*> names{
                {QStringLiteral("dotnet"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", ".NET / Visual Studio")},
                {QStringLiteral("node"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "Node.js / JavaScript")},
                {QStringLiteral("java"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "Java / Kotlin (Gradle, Maven)")},
                {QStringLiteral("cpp"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "C / C++ / CMake")},
                {QStringLiteral("os"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "System files (macOS, Windows)")},
                {QStringLiteral("editors"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "Editor and IDE settings")},
                {QStringLiteral("logs"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "Logs and temporary files")},
                {QStringLiteral("secrets"), QT_TRANSLATE_NOOP("gf::desktop::HistoryRewriteViewModel", "Secrets and local environment")},
            };
            const auto it = names.constFind(QString::fromStdString(preset.id));
            if (it == names.constEnd()) return QString::fromStdString(preset.name);
            return QCoreApplication::translate("gf::desktop::HistoryRewriteViewModel", it.value());
        }

        [[nodiscard]] std::vector<plugins::bo::CleanupPresetRule> rulesFromText(const QString& text, const bool review)
        {
            std::vector<plugins::bo::CleanupPresetRule> rules;
            for (const QString& line : text.split(QLatin1Char('\n')))
            {
                const QString trimmed = line.trimmed();
                if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) continue;
                rules.push_back({trimmed.toStdString(), review});
            }
            return rules;
        }
    } // namespace

    void HistoryRewriteViewModel::reloadPresets()
    {
        m_presets.clear();
        m_presetMatches.clear();
        if (m_inventory && !m_inventory->gitignores.empty())
        {
            plugins::bo::CleanupPreset gitignore{.id = std::string(kGitignorePresetId),
                                                 .name = tr("This repository's .gitignore").toStdString(),
                                                 .fileTypes = {}, .rules = {}, .builtIn = true};
            for (const auto& file : m_inventory->gitignores) appendRootRelativeRules(file, gitignore.rules);
            if (!gitignore.rules.empty()) m_presets.push_back(std::move(gitignore));
        }
        for (auto& preset : m_service.cleanupPresets()) m_presets.push_back(std::move(preset));
        if (m_shownPreset >= 0)
        {
            m_shownPreset = -1;
            m_pathModel.clearPresetFilter();
        }
        emit presetsChanged();
    }

    bool HistoryRewriteViewModel::presetMatchesReady() const noexcept
    {
        return m_inventory.has_value() && m_presetMatches.size() == m_presets.size();
    }

    void HistoryRewriteViewModel::refreshPresetMatches()
    {
        if (!m_inventory || presetMatchesReady()) return;
        m_presetMatches.clear();
        m_presetMatches.reserve(m_presets.size());
        for (const auto& preset : m_presets)
        {
            m_presetMatches.push_back(m_pathModel.matchPreset(plugins::bl::cleanupPresetMatcher(preset)));
        }
        emit presetsChanged();
    }

    QVariantList HistoryRewriteViewModel::cleanupPresets() const
    {
        QVariantList list;
        const bool ready = presetMatchesReady();
        for (std::size_t i = 0; i < m_presets.size(); ++i)
        {
            const auto& p = m_presets[i];
            const bool isGitignore = p.id == kGitignorePresetId;
            QStringList rules;
            QStringList review;
            for (const auto& r : p.rules) (r.review ? review : rules) << QString::fromStdString(r.pattern);
            QVariantMap item;
            item[QStringLiteral("index")] = static_cast<int>(i);
            item[QStringLiteral("id")] = QString::fromStdString(p.id);
            item[QStringLiteral("name")] = isGitignore ? QString::fromStdString(p.name) : builtInPresetName(p);
            item[QStringLiteral("builtIn")] = p.builtIn;
            item[QStringLiteral("isGitignore")] = isGitignore;
            item[QStringLiteral("editable")] = !p.builtIn;
            item[QStringLiteral("rules")] = rules.join(QLatin1Char('\n'));
            item[QStringLiteral("reviewRules")] = review.join(QLatin1Char('\n'));
            item[QStringLiteral("counted")] = ready;
            if (ready)
            {
                const auto& m = m_presetMatches[i];
                item[QStringLiteral("matched")] = m.safeFiles + m.reviewFiles > 0;
                item[QStringLiteral("safeFiles")] = m.safeFiles;
                item[QStringLiteral("safeSizeText")] = formatBytes(m.safeBytes);
                item[QStringLiteral("reviewFiles")] = m.reviewFiles;
                item[QStringLiteral("reviewSizeText")] = formatBytes(m.reviewBytes);
            }
            list.append(std::move(item));
        }
        return list;
    }

    void HistoryRewriteViewModel::showPresetMatches(const int index)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_presets.size() || !m_inventory)
        {
            m_shownPreset = -1;
            m_pathModel.clearPresetFilter();
            emit presetsChanged();
            return;
        }
        refreshPresetMatches();
        if (!presetMatchesReady()) return;
        const auto name = cleanupPresets().at(index).toMap().value(QStringLiteral("name")).toString();
        m_pathModel.setPresetFilter(m_presetMatches[static_cast<std::size_t>(index)], name);
        m_shownPreset = index;
        emit presetsChanged();
    }

    bool HistoryRewriteViewModel::applyPreset(const int index, const bool includeReview)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_presets.size() || !m_inventory) return false;
        refreshPresetMatches();
        if (!presetMatchesReady()) return false;
        m_pathModel.selectPresetMatch(m_presetMatches[static_cast<std::size_t>(index)], includeReview);
        return true;
    }

    bool HistoryRewriteViewModel::saveUserPresets(std::vector<plugins::bo::CleanupPreset> user)
    {
        if (auto saved = m_service.setUserCleanupPresets(user); !saved)
        {
            setError(saved.error());
            emit stateChanged();
            return false;
        }
        const bool counted = presetMatchesReady();
        reloadPresets();
        if (counted) refreshPresetMatches();
        return true;
    }

    int HistoryRewriteViewModel::savePreset(const int index, const QString& name, const QString& rules, const QString& reviewRules)
    {
        const QString trimmedName = name.trimmed();
        auto ruleList = rulesFromText(rules, false);
        for (auto& r : rulesFromText(reviewRules, true)) ruleList.push_back(std::move(r));
        if (trimmedName.isEmpty() || ruleList.empty()) return -1;

        std::vector<plugins::bo::CleanupPreset> user;
        for (const auto& p : m_presets)
            if (!p.builtIn) user.push_back(p);
        plugins::bo::CleanupPreset edited{.id = {}, .name = trimmedName.toStdString(), .fileTypes = {}, .rules = std::move(ruleList), .builtIn = false};
        const bool existing = index >= 0 && static_cast<std::size_t>(index) < m_presets.size() && !m_presets[static_cast<std::size_t>(index)].builtIn;
        if (existing)
        {
            const auto& old = m_presets[static_cast<std::size_t>(index)];
            edited.id = old.id;
            edited.fileTypes = old.fileTypes;
            for (auto& p : user)
                if (p.id == old.id) p = edited;
        }
        else
        {
            edited.id = "user-" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
            user.push_back(edited);
        }
        if (!saveUserPresets(std::move(user))) return -1;
        const auto it = std::ranges::find(m_presets, edited.id, &plugins::bo::CleanupPreset::id);
        return it == m_presets.end() ? -1 : static_cast<int>(it - m_presets.begin());
    }

    int HistoryRewriteViewModel::duplicatePreset(const int index)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_presets.size()) return -1;
        const auto name = cleanupPresets().at(index).toMap().value(QStringLiteral("name")).toString();
        std::vector<plugins::bo::CleanupPreset> user;
        for (const auto& p : m_presets)
            if (!p.builtIn) user.push_back(p);
        auto copy = m_presets[static_cast<std::size_t>(index)];
        copy.id = "user-" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
        copy.name = tr("%1 (copy)").arg(name).toStdString();
        copy.builtIn = false;
        const std::string id = copy.id;
        user.push_back(std::move(copy));
        if (!saveUserPresets(std::move(user))) return -1;
        const auto it = std::ranges::find(m_presets, id, &plugins::bo::CleanupPreset::id);
        return it == m_presets.end() ? -1 : static_cast<int>(it - m_presets.begin());
    }

    bool HistoryRewriteViewModel::deletePreset(const int index)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_presets.size() || m_presets[static_cast<std::size_t>(index)].builtIn) return false;
        const std::string id = m_presets[static_cast<std::size_t>(index)].id;
        std::vector<plugins::bo::CleanupPreset> user;
        for (const auto& p : m_presets)
            if (!p.builtIn && p.id != id) user.push_back(p);
        return saveUserPresets(std::move(user));
    }
} // namespace gf::desktop
