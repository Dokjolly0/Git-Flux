#include "desktop/viewmodels/working_tree_viewmodel.hpp"
#include "desktop/i18n/core_message_translator.hpp"

#include "core/modules/git/bl/git_working_tree_service.hpp"
#include "core/modules/git/bl/git_staging_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/serial_git_executor.hpp"

#include <expected>
#include <filesystem>

namespace gf::desktop
{
    WorkingTreeViewModel::WorkingTreeViewModel(gf::git::bl::GitWorkingTreeService& statusService,
                                               gf::git::bl::GitStagingService& stagingService,
                                               QObject* parent)
        : QObject(parent)
          , m_statusService(statusService)
          , m_stagingService(stagingService)
          , m_ownedExecutor(std::make_unique<SerialGitExecutor>())
    {
        m_executor = m_ownedExecutor.get();
    }

    WorkingTreeViewModel::WorkingTreeViewModel(gf::git::bl::GitWorkingTreeService& statusService,
                                               gf::git::bl::GitStagingService& stagingService,
                                               SerialGitExecutor& executor,
                                               QObject* parent)
        : QObject(parent)
          , m_statusService(statusService)
          , m_stagingService(stagingService)
          , m_executor(&executor)
    {
    }

    WorkingTreeViewModel::~WorkingTreeViewModel() = default;

    void WorkingTreeViewModel::clearState()
    {
        m_stagedCount = 0;
        m_unstagedCount = 0;
        m_untrackedCount = 0;
        m_isClean = true;
        m_branchName.clear();
        m_headOid.clear();
        m_isDetached = false;
        m_lastRepoPath.clear();
        m_lastStatus = {};
        m_hasLastStatus = false;
    }

    bool WorkingTreeViewModel::refresh(const QString& repoPath)
    {
        if (repoPath.trimmed().isEmpty())
        {
            ++m_generation; // drop any status still being read for the previous repository
            m_requestedPath.clear();
            m_refreshQueued = false;
            clearState();
            emit statusChanged();
            return false;
        }

        m_requestedPath = repoPath;
        if (m_refreshInFlight)
        {
            // Coalesce bursts (poll timer, fs watcher, tab switch): one more read when this ends.
            m_refreshQueued = true;
            return true;
        }
        startRefresh();
        return true;
    }

    void WorkingTreeViewModel::startRefresh()
    {
        m_refreshInFlight = true;
        const QString path = m_requestedPath;
        const quint64 generation = m_generation;
        auto& service = m_statusService;

        m_executor->run(this,
                        [&service, path]()
                        {
                            return service.getWorkingTreeStatus(gf::core::utf8ToPath(path.toStdString()));
                        },
                        [this, path, generation](
                        std::expected<gf::git::bo::RepoWorkingTreeStatus, gf::git::ports::GitOpsError> result)
                        {
                            m_refreshInFlight = false;
                            // Stale: the view cleared or moved to another repository meanwhile.
                            if (generation == m_generation && path == m_requestedPath)
                            {
                                if (result)
                                {
                                    applyStatus(path, *result);
                                }
                                else
                                {
                                    emit operationFailed(translateCoreMessage(result.error().message));
                                }
                            }
                            if (m_refreshQueued)
                            {
                                m_refreshQueued = false;
                                if (!m_requestedPath.isEmpty())
                                {
                                    startRefresh();
                                }
                            }
                        });
    }

    void WorkingTreeViewModel::applyStatus(const QString& repoPath, const gf::git::bo::RepoWorkingTreeStatus& status)
    {
        if (m_hasLastStatus && m_lastRepoPath == repoPath && m_lastStatus == status)
        {
            emit refreshed(repoPath);
            return;
        }

        m_stagedCount = static_cast<int>(status.stagedCount());
        m_unstagedCount = static_cast<int>(status.unstagedCount());
        m_untrackedCount = static_cast<int>(status.untrackedCount());
        m_isClean = status.isClean();

        m_branchName = QString::fromStdString(status.branch.headName);
        m_headOid = QString::fromStdString(status.branch.oid);
        m_isDetached = status.branch.detached;

        m_lastRepoPath = repoPath;
        m_lastStatus = status;
        m_hasLastStatus = true;

        emit statusChanged();
        emit refreshed(repoPath);
    }

    void WorkingTreeViewModel::setPendingOperations(int count)
    {
        const bool wasBusy = m_isBusy;
        m_pendingOperations = count;
        m_isBusy = m_pendingOperations > 0;
        if (m_isBusy != wasBusy)
        {
            emit isBusyChanged();
        }
    }

    bool WorkingTreeViewModel::runMutation(const QString& repoPath, Mutation mutation)
    {
        if (repoPath.trimmed().isEmpty())
        {
            return false;
        }

        setPendingOperations(m_pendingOperations + 1);
        const quint64 generation = m_generation;
        m_executor->run(this,
                        std::move(mutation),
                        [this, repoPath, generation](const std::string& error)
                        {
                            setPendingOperations(m_pendingOperations - 1);
                            if (!error.empty())
                            {
                                emit operationFailed(QString::fromStdString(error));
                            }
                            // Re-read even after a failure (a partial operation may have changed
                            // files), unless the view was cleared or moved to another repository.
                            const bool stillShown = generation == m_generation
                                && (m_requestedPath.isEmpty() || m_requestedPath == repoPath);
                            if (stillShown)
                            {
                                m_hasLastStatus = false;
                                refresh(repoPath);
                            }
                        });
        return true;
    }

    bool WorkingTreeViewModel::stageFile(const QString& repoPath, const QString& filePath)
    {
        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::vector<std::string> files{filePath.toStdString()};
        return runMutation(repoPath, [&staging, rPath, files]() -> std::string
        {
            auto res = staging.stageFiles(rPath, files);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::stageAll(const QString& repoPath)
    {
        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        return runMutation(repoPath, [&staging, rPath]() -> std::string
        {
            auto res = staging.stageAll(rPath);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::unstageFile(const QString& repoPath, const QString& filePath)
    {
        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::vector<std::string> files{filePath.toStdString()};
        return runMutation(repoPath, [&staging, rPath, files]() -> std::string
        {
            auto res = staging.unstageFiles(rPath, files);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::unstageAll(const QString& repoPath)
    {
        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        return runMutation(repoPath, [&staging, rPath]() -> std::string
        {
            auto res = staging.unstageAll(rPath);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::discardFile(const QString& repoPath, const QString& filePath)
    {
        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const std::vector<std::string> files{filePath.toStdString()};
        return runMutation(repoPath, [&staging, rPath, files]() -> std::string
        {
            // 1. Unstage if staged, 2. discard working tree changes
            (void)staging.unstageFiles(rPath, files);
            auto res = staging.discardFiles(rPath, files);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::discardAll(const QString& repoPath)
    {
        // The file list is what the user sees now (collected on the GUI thread).
        std::vector<std::string> allFiles;
        for (const auto* list : {&m_lastStatus.stagedFiles, &m_lastStatus.unstagedFiles, &m_lastStatus.untrackedFiles})
        {
            for (const auto& item : *list)
            {
                allFiles.push_back(item.path);
            }
        }

        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        return runMutation(repoPath, [&staging, rPath, allFiles]() -> std::string
        {
            (void)staging.unstageAll(rPath);
            if (allFiles.empty())
            {
                return {};
            }
            auto res = staging.discardFiles(rPath, allFiles);
            return res ? std::string{} : res.error().message;
        });
    }

    namespace
    {
        [[nodiscard]] std::vector<int> toPositiveLineNumbers(const QVariantList& items)
        {
            std::vector<int> out;
            out.reserve(static_cast<std::size_t>(items.size()));
            for (const QVariant& item : items)
            {
                bool ok = false;
                const int line = item.toInt(&ok);
                if (ok && line > 0)
                {
                    out.push_back(line);
                }
            }
            return out;
        }

        [[nodiscard]] gf::git::bo::DiffScope parseDiffScope(const QString& scope) noexcept
        {
            if (scope.compare(QLatin1String("staged"), Qt::CaseInsensitive) == 0)
            {
                return gf::git::bo::DiffScope::Staged;
            }
            if (scope.compare(QLatin1String("untracked"), Qt::CaseInsensitive) == 0)
            {
                return gf::git::bo::DiffScope::Untracked;
            }
            return gf::git::bo::DiffScope::Unstaged;
        }
    } // namespace

    bool WorkingTreeViewModel::stageLines(const QString& repoPath, const QString& filePath, const QString& scope,
                                          const QVariantList& oldLines, const QVariantList& newLines)
    {
        gf::git::bo::PartialPatchSelection selection{
            .filePath = filePath.toStdString(),
            .scope = parseDiffScope(scope),
            .action = gf::git::bo::PartialStagingAction::Stage,
            .oldLineNumbers = toPositiveLineNumbers(oldLines),
            .newLineNumbers = toPositiveLineNumbers(newLines)
        };
        if (!selection.hasSelectedLines()) return false;

        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        return runMutation(repoPath, [&staging, rPath, selection = std::move(selection)]() -> std::string
        {
            auto res = staging.applyPartialStaging(rPath, selection);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::unstageLines(const QString& repoPath, const QString& filePath,
                                            const QVariantList& oldLines, const QVariantList& newLines)
    {
        gf::git::bo::PartialPatchSelection selection{
            .filePath = filePath.toStdString(),
            .scope = gf::git::bo::DiffScope::Staged,
            .action = gf::git::bo::PartialStagingAction::Unstage,
            .oldLineNumbers = toPositiveLineNumbers(oldLines),
            .newLineNumbers = toPositiveLineNumbers(newLines)
        };
        if (!selection.hasSelectedLines()) return false;

        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        return runMutation(repoPath, [&staging, rPath, selection = std::move(selection)]() -> std::string
        {
            auto res = staging.applyPartialStaging(rPath, selection);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::discardLines(const QString& repoPath, const QString& filePath, const QString& scope,
                                            const QVariantList& oldLines, const QVariantList& newLines)
    {
        gf::git::bo::PartialPatchSelection selection{
            .filePath = filePath.toStdString(),
            .scope = parseDiffScope(scope),
            .action = gf::git::bo::PartialStagingAction::Discard,
            .oldLineNumbers = toPositiveLineNumbers(oldLines),
            .newLineNumbers = toPositiveLineNumbers(newLines)
        };
        if (!selection.hasSelectedLines()) return false;

        auto& staging = m_stagingService;
        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        return runMutation(repoPath, [&staging, rPath, selection = std::move(selection)]() -> std::string
        {
            auto res = staging.applyPartialStaging(rPath, selection);
            return res ? std::string{} : res.error().message;
        });
    }

    bool WorkingTreeViewModel::waitForIdle(int timeoutMs)
    {
        return waitUntilIdle(timeoutMs, [this]()
        {
            return !m_refreshInFlight && !m_refreshQueued && m_pendingOperations <= 0;
        });
    }

    QVariantList WorkingTreeViewModel::getStagedFiles() const
    {
        QVariantList list;
        const auto& items = m_lastStatus.stagedFiles;
        list.reserve(static_cast<qsizetype>(items.size()));
        for (const auto& item : items)
        {
            QVariantMap map;
            map[QStringLiteral("path")] = QString::fromStdString(item.path);
            map[QStringLiteral("oldPath")] = QString::fromStdString(item.originalPath);
            QString statusChar;
            switch (item.kind)
            {
            case git::bo::FileChangeKind::Added:
            case git::bo::FileChangeKind::Untracked:
                statusChar = QStringLiteral("A");
                break;
            case git::bo::FileChangeKind::Deleted:
                statusChar = QStringLiteral("D");
                break;
            case git::bo::FileChangeKind::Renamed:
            case git::bo::FileChangeKind::Copied:
                statusChar = QStringLiteral("R");
                break;
            default:
                statusChar = QStringLiteral("M");
                break;
            }
            map[QStringLiteral("status")] = statusChar;
            map[QStringLiteral("kind")] = QString::fromLatin1(git::bo::fileChangeKindToString(item.kind).data());
            map[QStringLiteral("isStaged")] = true;
            map[QStringLiteral("additions")] = 0;
            map[QStringLiteral("deletions")] = 0;
            list.append(map);
        }
        return list;
    }

    QVariantList WorkingTreeViewModel::getUnstagedFiles() const
    {
        QVariantList list;
        auto appendItems = [&list](const std::vector<git::bo::WorkingTreeFileItem>& items, bool isUntracked,
                                   bool isConflicted = false)
        {
            for (const auto& item : items)
            {
                QVariantMap map;
                map[QStringLiteral("path")] = QString::fromStdString(item.path);
                map[QStringLiteral("oldPath")] = QString::fromStdString(item.originalPath);
                QString statusChar;
                if (isUntracked || item.kind == git::bo::FileChangeKind::Added || item.kind ==
                    git::bo::FileChangeKind::Untracked)
                {
                    statusChar = QStringLiteral("A");
                }
                else if (item.kind == git::bo::FileChangeKind::Deleted)
                {
                    statusChar = QStringLiteral("D");
                }
                else if (item.kind == git::bo::FileChangeKind::Renamed || item.kind == git::bo::FileChangeKind::Copied)
                {
                    statusChar = QStringLiteral("R");
                }
                else
                {
                    statusChar = QStringLiteral("M");
                }
                map[QStringLiteral("status")] = statusChar;
                map[QStringLiteral("kind")] = QString::fromLatin1(git::bo::fileChangeKindToString(item.kind).data());
                map[QStringLiteral("isStaged")] = false;
                // Unmerged path: opening it starts the conflict resolver instead of a diff.
                map[QStringLiteral("isConflicted")] = isConflicted;
                map[QStringLiteral("additions")] = 0;
                map[QStringLiteral("deletions")] = 0;
                list.append(map);
            }
        };
        appendItems(m_lastStatus.unstagedFiles, false);
        appendItems(m_lastStatus.untrackedFiles, true);
        appendItems(m_lastStatus.conflictedFiles, false, true);
        return list;
    }

    QVariantList WorkingTreeViewModel::getAllWorkingFiles() const
    {
        QVariantList list = getStagedFiles();
        list.append(getUnstagedFiles());
        return list;
    }
} // namespace gf::desktop
