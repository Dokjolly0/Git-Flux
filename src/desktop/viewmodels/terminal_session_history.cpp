#include "desktop/viewmodels/terminal_session_internal.hpp"

#include "core/modules/terminal/bl/terminal_history_policy.hpp"
#include "core/modules/terminal/bo/terminal_history_models.hpp"
#include "core/modules/terminal/ports/terminal_history_store.hpp"
#include "core/shared/time_utils.hpp"

#include <QLoggingCategory>
#include <QVariantMap>

#include <algorithm>

namespace gf::desktop
{
    namespace
    {
        Q_LOGGING_CATEGORY(lcTerminalHistory, "gitflux.terminal.history")

        constexpr auto kInMemoryLimit = static_cast<qsizetype>(gf::terminal::bo::kInMemoryHistoryLimit);

        void capInMemory(QStringList& history)
        {
            if (history.size() > kInMemoryLimit)
            {
                history.erase(history.begin(), history.begin() + (history.size() - kInMemoryLimit));
            }
        }

        template <typename T>
        void warnOnError(const std::expected<T, gf::terminal::ports::TerminalHistoryStoreError>& result,
                         const char* operation)
        {
            if (!result)
            {
                qCWarning(lcTerminalHistory) << operation << "failed:" << QString::fromStdString(result.error().message);
            }
        }
    } // namespace

    bool TerminalSessionViewModel::canPersistHistory(const RepoTerminalBucket& bucket) const noexcept
    {
        return m_historyStore && m_historyPersistenceEnabled && !bucket.repoId.isEmpty();
    }

    void TerminalSessionViewModel::loadBucketHistory(RepoTerminalBucket& bucket)
    {
        if (!canPersistHistory(bucket)) return;

        const auto loaded = m_historyStore->loadRecent(bucket.repoId.toStdString(),
                                                       gf::terminal::bo::kInMemoryHistoryLimit);
        warnOnError(loaded, "Loading the terminal history");
        if (!loaded) return;

        // Saved commands come first; anything already run in this session stays the most recent.
        QStringList merged;
        merged.reserve(static_cast<qsizetype>(loaded->size()) + bucket.history.size());
        for (const auto& entry : *loaded)
        {
            const QString command = QString::fromStdString(entry.command);
            if (!bucket.history.contains(command))
            {
                merged.append(command);
            }
        }
        merged.append(bucket.history);
        capInMemory(merged);
        bucket.history = std::move(merged);
        for (auto& tab : bucket.tabs)
        {
            tab->historyCursor = -1;
        }
    }

    void TerminalSessionViewModel::recordHistory(RepoTerminalBucket& bucket,
                                                 const QString& rawLine,
                                                 const QString& trimmed,
                                                 const QString& workingDir)
    {
        using gf::terminal::bl::HistoryDecision;
        const std::string rawUtf8 = rawLine.toStdString();
        const HistoryDecision decision = gf::terminal::bl::TerminalHistoryPolicy::decide(rawUtf8);
        if (decision == HistoryDecision::Skip) return;

        // Each command appears once: running it again moves it to the most recent position.
        bucket.history.removeAll(trimmed);
        bucket.history.append(trimmed);
        capInMemory(bucket.history);
        // Indexes shifted: tabs browsing the shared history start again from the newest entry.
        for (auto& tab : bucket.tabs)
        {
            tab->historyCursor = -1;
        }

        if (decision != HistoryDecision::Persist || !canPersistHistory(bucket)) return;

        const std::string repoId = bucket.repoId.toStdString();
        warnOnError(m_historyStore->record(repoId, trimmed.toStdString(), workingDir.toStdString(),
                                           gf::core::currentUnixMs()),
                    "Saving a terminal command");
        if (m_historyMaxEntries > 0)
        {
            warnOnError(m_historyStore->trim(repoId, static_cast<std::size_t>(m_historyMaxEntries)),
                        "Trimming the terminal history");
        }
    }

    void TerminalSessionViewModel::setHistoryPersistence(const bool enabled, const int maxEntries)
    {
        const int nextMax = std::max(0, maxEntries);
        const bool limitTightened = nextMax > 0 && (m_historyMaxEntries == 0 || nextMax < m_historyMaxEntries);
        const bool turnedOn = enabled && !m_historyPersistenceEnabled;

        m_historyPersistenceEnabled = enabled;
        m_historyMaxEntries = nextMax;

        if (!m_historyStore) return;
        if (limitTightened)
        {
            warnOnError(m_historyStore->trimAll(static_cast<std::size_t>(nextMax)), "Trimming the terminal history");
        }
        if (turnedOn)
        {
            // Repositories opened while saving was off only hold this session's commands: add the saved ones.
            for (auto& [key, bucket] : m_buckets)
            {
                loadBucketHistory(*bucket);
            }
        }
    }

    void TerminalSessionViewModel::clearActiveRepoHistory()
    {
        auto* bucket = activeBucket();
        if (!bucket) return;

        bucket->history.clear();
        for (auto& tab : bucket->tabs)
        {
            tab->historyCursor = -1;
        }
        if (m_historyStore && !bucket->repoId.isEmpty())
        {
            warnOnError(m_historyStore->clear(bucket->repoId.toStdString()), "Clearing the terminal history");
        }
        dismissCompletions();
    }

    void TerminalSessionViewModel::clearAllHistory()
    {
        for (auto& [key, bucket] : m_buckets)
        {
            bucket->history.clear();
            for (auto& tab : bucket->tabs)
            {
                tab->historyCursor = -1;
            }
        }
        if (m_historyStore)
        {
            warnOnError(m_historyStore->clearAll(), "Clearing the terminal history");
        }
        dismissCompletions();
    }

    QVariantList TerminalSessionViewModel::searchHistory(const QString& query, const int limit)
    {
        QVariantList results;
        const auto* bucket = activeBucket();
        if (!bucket || limit <= 0) return results;

        const QString needle = query.trimmed();

        if (canPersistHistory(*bucket))
        {
            const auto found = m_historyStore->search(bucket->repoId.toStdString(), needle.toStdString(),
                                                      static_cast<std::size_t>(limit));
            warnOnError(found, "Searching the terminal history");
            if (found)
            {
                results.reserve(static_cast<qsizetype>(found->size()));
                for (const auto& entry : *found)
                {
                    results.append(QVariantMap{
                        {QStringLiteral("command"), QString::fromStdString(entry.command)},
                        {QStringLiteral("workingDir"), QString::fromStdString(entry.workingDir)},
                        {QStringLiteral("lastUsedAtMs"), QVariant::fromValue<qint64>(entry.lastUsedAtMs)},
                    });
                }
                return results;
            }
        }

        // Saving is off (or the store failed): search what this session remembers.
        for (qsizetype i = bucket->history.size() - 1; i >= 0 && results.size() < limit; --i)
        {
            const QString& command = bucket->history[i];
            if (needle.isEmpty() || command.contains(needle, Qt::CaseInsensitive))
            {
                results.append(QVariantMap{
                    {QStringLiteral("command"), command},
                    {QStringLiteral("workingDir"), QString()},
                    {QStringLiteral("lastUsedAtMs"), QVariant::fromValue<qint64>(0)},
                });
            }
        }
        return results;
    }
} // namespace gf::desktop
