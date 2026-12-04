#include "core/modules/workspaces/bl/workspace_service.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/time_utils.hpp"

#include <unordered_set>

namespace gf::workspaces::bl
{
    using bo::PanelLayoutState;
    using bo::Workspace;
    using bo::WorkspaceId;
    using bo::WorkspaceSession;
    using groups::bo::GroupId;
    using repositories::bo::Repository;
    using repositories::bo::RepositoryId;
    using core::currentUnixMs;

    WorkspaceService::WorkspaceService(ports::IWorkspaceStore& wsStore,
                                       groups::ports::IGroupStore& groupStore,
                                       repositories::ports::IRepositoryStore& repoStore) noexcept
        : wsStore_(wsStore)
          , groupStore_(groupStore)
          , repoStore_(repoStore)
    {
    }

    std::expected<Workspace, WorkspaceServiceError>
    WorkspaceService::createWorkspace(std::string name,
                                      std::vector<GroupId> groupIds,
                                      std::vector<RepositoryId> directRepoIds,
                                      std::string color) const
    {
        if (name.empty())
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::InvalidName,
                .message = "The workspace name cannot be empty"
            });
        }

        if (!groups::bo::isValidGroupColor(color))
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::InvalidColor,
                .message = "Invalid workspace color (expected #RRGGBB format)"
            });
        }

        // Validate included groups
        for (const auto& gId : groupIds)
        {
            const auto g = groupStore_.getById(gId);
            if (!g)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::StorageError,
                    .message = g.error().message
                });
            }
            if (!g->has_value())
            {
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::GroupNotFound,
                    .message = "Group not found: " + gId.value()
                });
            }
        }

        // Validate direct repositories
        for (const auto& rId : directRepoIds)
        {
            const auto r = repoStore_.getById(rId);
            if (!r)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::StorageError,
                    .message = r.error().message
                });
            }
            if (!r->has_value())
            {
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::RepositoryNotFound,
                    .message = "Direct repository not found in the catalog: " + rId.value()
                });
            }
        }

        const auto now = currentUnixMs();
        Workspace ws{
            .id = WorkspaceId(core::generateUniqueId("ws")),
            .name = std::move(name),
            .color = std::move(color),
            .groupIds = std::move(groupIds),
            .directRepositoryIds = std::move(directRepoIds),
            .createdAtUnixEpochMs = now,
            .updatedAtUnixEpochMs = now
        };

        if (const auto saveRes = wsStore_.save(ws); !saveRes)
        {
            if (saveRes.error().kind == ports::WorkspaceStoreError::Kind::DuplicateName)
            {
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::DuplicateName,
                    .message = "A workspace with this name already exists"
                });
            }
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        if (const auto sessionRes = createDefaultSession(ws.id, now); !sessionRes)
        {
            return std::unexpected(sessionRes.error());
        }

        return ws;
    }

    std::expected<Workspace, WorkspaceServiceError>
    WorkspaceService::renameWorkspace(const WorkspaceId& id, std::string newName) const
    {
        if (newName.empty())
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::InvalidName,
                .message = "The new workspace name cannot be empty"
            });
        }

        auto existing = wsStore_.getById(id);
        if (!existing)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = existing.error().message
            });
        }
        if (!existing->has_value())
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::NotFound,
                .message = "Workspace not found: " + id.value()
            });
        }

        auto ws = std::move(**existing);
        ws.name = std::move(newName);
        ws.updatedAtUnixEpochMs = currentUnixMs();

        if (const auto saveRes = wsStore_.save(ws); !saveRes)
        {
            if (saveRes.error().kind == ports::WorkspaceStoreError::Kind::DuplicateName)
            {
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::DuplicateName,
                    .message = "A workspace with this name already exists"
                });
            }
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        return ws;
    }

    std::expected<Workspace, WorkspaceServiceError>
    WorkspaceService::updateWorkspaceColor(const WorkspaceId& id, std::string color) const
    {
        if (!groups::bo::isValidGroupColor(color))
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::InvalidColor,
                .message = "Invalid workspace color (expected #RRGGBB format)"
            });
        }

        auto existing = wsStore_.getById(id);
        if (!existing)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = existing.error().message
            });
        }
        if (!existing->has_value())
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::NotFound,
                .message = "Workspace not found: " + id.value()
            });
        }

        auto ws = std::move(**existing);
        ws.color = std::move(color);
        ws.updatedAtUnixEpochMs = currentUnixMs();

        if (const auto saveRes = wsStore_.save(ws); !saveRes)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        return ws;
    }

    std::expected<Workspace, WorkspaceServiceError>
    WorkspaceService::updateWorkspaceComposition(const WorkspaceId& id,
                                                 std::vector<GroupId> groupIds,
                                                 std::vector<RepositoryId> directRepoIds) const
    {
        auto wsRes = wsStore_.getById(id);
        if (!wsRes)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = wsRes.error().message
            });
        }
        if (!wsRes->has_value())
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::NotFound,
                .message = "Workspace not found"
            });
        }

        // Validate groups
        for (const auto& gId : groupIds)
        {
            const auto g = groupStore_.getById(gId);
            if (!g)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::StorageError,
                    .message = g.error().message
                });
            }
            if (!g->has_value())
            {
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::GroupNotFound,
                    .message = "Group not found: " + gId.value()
                });
            }
        }

        // Validate direct repositories
        for (const auto& rId : directRepoIds)
        {
            const auto r = repoStore_.getById(rId);
            if (!r)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::StorageError,
                    .message = r.error().message
                });
            }
            if (!r->has_value())
            {
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::RepositoryNotFound,
                    .message = "Repository not found: " + rId.value()
                });
            }
        }

        auto ws = std::move(**wsRes);
        ws.groupIds = std::move(groupIds);
        ws.directRepositoryIds = std::move(directRepoIds);
        ws.updatedAtUnixEpochMs = currentUnixMs();

        if (const auto saveRes = wsStore_.save(ws); !saveRes)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        return ws;
    }

    std::expected<bool, WorkspaceServiceError>
    WorkspaceService::deleteWorkspace(const WorkspaceId& id) const
    {
        auto res = wsStore_.remove(id);
        if (!res)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return *res;
    }

    std::expected<std::optional<Workspace>, WorkspaceServiceError>
    WorkspaceService::getWorkspace(const WorkspaceId& id) const
    {
        auto res = wsStore_.getById(id);
        if (!res)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return std::move(*res);
    }

    std::expected<std::vector<Workspace>, WorkspaceServiceError>
    WorkspaceService::getAllWorkspaces() const
    {
        auto res = wsStore_.getAll();
        if (!res)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return std::move(*res);
    }

    std::expected<std::vector<Repository>, WorkspaceServiceError>
    WorkspaceService::resolveWorkspaceRepositories(const WorkspaceId& id) const
    {
        auto wsRes = wsStore_.getById(id);
        if (!wsRes)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = wsRes.error().message
            });
        }
        if (!wsRes->has_value())
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::NotFound,
                .message = "Workspace not found: " + id.value()
            });
        }

        const auto& ws = **wsRes;
        std::unordered_set<RepositoryId> seenIds;
        std::vector<Repository> resolved;

        // 1. Repository dai gruppi inclusi (in ordine)
        for (const auto& gId : ws.groupIds)
        {
            auto gRes = groupStore_.getById(gId);
            if (!gRes)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(WorkspaceServiceError{
                    .kind = WorkspaceServiceError::Kind::StorageError,
                    .message = gRes.error().message
                });
            }
            if (!gRes->has_value())
            {
                continue;
            }
            for (const auto& rId : (*gRes)->repositoryIds)
            {
                if (seenIds.insert(rId).second)
                {
                    auto repoRes = repoStore_.getById(rId);
                    if (!repoRes)
                    {
                        return std::unexpected(WorkspaceServiceError{
                            .kind = WorkspaceServiceError::Kind::StorageError,
                            .message = repoRes.error().message
                        });
                    }
                    if (repoRes->has_value())
                    {
                        resolved.push_back(std::move(**repoRes));
                    }
                }
            }
        }

        // 2. Direct repositories of the workspace
        for (const auto& rId : ws.directRepositoryIds)
        {
            if (seenIds.insert(rId).second)
            {
                auto repoRes = repoStore_.getById(rId);
                if (!repoRes)
                {
                    return std::unexpected(WorkspaceServiceError{
                        .kind = WorkspaceServiceError::Kind::StorageError,
                        .message = repoRes.error().message
                    });
                }
                if (repoRes->has_value())
                {
                    resolved.push_back(std::move(**repoRes));
                }
            }
        }

        return resolved;
    }

    std::expected<WorkspaceSession, WorkspaceServiceError>
    WorkspaceService::createDefaultSession(const WorkspaceId& id, const std::int64_t updatedAtMs) const
    {
        std::vector<RepositoryId> openTabs;
        std::optional<RepositoryId> activeRepo;
        const auto reposRes = resolveWorkspaceRepositories(id);
        if (!reposRes)
        {
            return std::unexpected(reposRes.error());
        }
        if (!reposRes->empty())
        {
            openTabs.push_back(reposRes->front().id);
            activeRepo = reposRes->front().id;
        }

        WorkspaceSession session{
            .workspaceId = id,
            .schemaVersion = 1,
            .openedRepositoryIds = std::move(openTabs),
            .activeRepositoryId = activeRepo,
            .layout = PanelLayoutState{},
            .customStateJson = "{}",
            .updatedAtUnixEpochMs = updatedAtMs
        };
        if (const auto saveRes = wsStore_.saveSession(session); !saveRes)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }
        return session;
    }

    std::expected<WorkspaceSession, WorkspaceServiceError>
    WorkspaceService::loadOrCreateSession(const WorkspaceId& id) const
    {
        auto existing = wsStore_.getSession(id);
        if (!existing)
        {
            // A read failure (locked or busy database, I/O) must not be answered with a default session:
            // saving it would overwrite the user's tabs and layout
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = existing.error().message
            });
        }
        if (existing->has_value())
        {
            return std::move(**existing);
        }

        return createDefaultSession(id, currentUnixMs());
    }

    std::expected<void, WorkspaceServiceError>
    WorkspaceService::saveSession(const WorkspaceSession& session) const
    {
        if (const auto saveRes = wsStore_.saveSession(session); !saveRes)
        {
            return std::unexpected(WorkspaceServiceError{
                .kind = WorkspaceServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }
        return {};
    }
} // namespace gf::workspaces::bl
