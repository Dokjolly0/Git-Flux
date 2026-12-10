#include "desktop/viewmodels/commit_box_viewmodel.hpp"

#include "core/modules/git/bl/git_staging_service.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/i18n/core_message_translator.hpp"
#include "desktop/services/serial_git_executor.hpp"

#include <expected>
#include <filesystem>

namespace gf::desktop
{
    CommitBoxViewModel::CommitBoxViewModel(gf::git::bl::GitStagingService& stagingService, QObject* parent)
        : QObject(parent)
          , m_stagingService(stagingService)
          , m_ownedExecutor(std::make_unique<SerialGitExecutor>())
    {
        m_executor = m_ownedExecutor.get();
    }

    CommitBoxViewModel::CommitBoxViewModel(gf::git::bl::GitStagingService& stagingService,
                                           SerialGitExecutor& executor,
                                           QObject* parent)
        : QObject(parent)
          , m_stagingService(stagingService)
          , m_executor(&executor)
    {
    }

    CommitBoxViewModel::~CommitBoxViewModel() = default;

    void CommitBoxViewModel::setCommitMessage(const QString& msg)
    {
        m_commitMessage = msg;
    }

    bool CommitBoxViewModel::executeCommit(const QString& repoPath)
    {
        if (m_commitMessage.trimmed().isEmpty() || m_isBusy || repoPath.trimmed().isEmpty())
        {
            return false;
        }

        m_isBusy = true;
        emit isBusyChanged();

        gf::git::bo::CommitOptions options;
        options.message = m_commitMessage.toStdString();

        const auto rPath = gf::core::utf8ToPath(repoPath.toStdString());
        const QString committedMessage = m_commitMessage;
        const QString committedRepoPath = repoPath;
        auto& staging = m_stagingService;

        m_executor->run(this,
                        [&staging, rPath, options]()
                        {
                            return staging.createCommit(rPath, options);
                        },
                        [this, committedMessage, committedRepoPath](
                        std::expected<gf::git::bo::CommitResult, gf::git::ports::GitOpsError> result)
                        {
                            m_isBusy = false;
                            emit isBusyChanged();

                            if (!result)
                            {
                                // Keep the message: the user fixes the cause and commits again
                                emit commitFailed(translateCoreMessage(result.error().message));
                                return;
                            }

                            // Reset the message unless the user already started a new one meanwhile.
                            if (m_commitMessage == committedMessage)
                            {
                                m_commitMessage.clear();
                            }

                            m_lastCommittedRepoPath = committedRepoPath;
                            emit commitSucceeded(QString::fromStdString(result->commitSha),
                                                 QString::fromStdString(result->summary));
                        });
        return true;
    }

    bool CommitBoxViewModel::waitForIdle(int timeoutMs)
    {
        return waitUntilIdle(timeoutMs, [this]() { return !m_isBusy; });
    }
} // namespace gf::desktop
