#pragma once

#include "desktop/viewmodels/branch_manager_viewmodel.hpp"
#include "desktop/services/serial_git_executor.hpp"

#include <QString>

#include <utility>

namespace gf::desktop
{
    namespace detail
    {
        // Drop targets and PR comparisons may carry remote prefixes ("origin/foo").
        [[nodiscard]] inline QString localBranchName(const QString& name)
        {
            return name.startsWith(QLatin1String("origin/")) ? name.mid(7) : name;
        }
    } // namespace detail

    template <typename Work, typename Finish>
    int BranchManagerViewModel::runOperation(const QString& startMessage, Work work, Finish finish)
    {
        const int id = ++m_lastOperationId;
        setStatusMessage(startMessage);
        ++m_pendingOperations;
        updateBusy();

        const auto repoPath = m_repoPath;
        m_executor->run(this, std::move(work),
                        [this, id, repoPath, finish](auto result) mutable
                        {
                            --m_pendingOperations;
                            finish(id, repoPath == m_repoPath, std::move(result));
                            updateBusy();
                        });
        return id;
    }
} // namespace gf::desktop
