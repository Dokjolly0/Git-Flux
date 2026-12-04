#include "core/modules/groups/bl/group_service.hpp"
#include "core/shared/id_generator.hpp"
#include "core/shared/time_utils.hpp"

#include <algorithm>
#include <unordered_map>

namespace gf::groups::bl
{
    using bo::Group;
    using bo::GroupId;
    using repositories::bo::Repository;
    using repositories::bo::RepositoryId;
    using core::currentUnixMs;

    GroupService::GroupService(ports::IGroupStore& groupStore,
                               repositories::ports::IRepositoryStore& repoStore) noexcept
        : groupStore_(groupStore)
          , repoStore_(repoStore)
    {
    }

    std::expected<Group, GroupServiceError>
    GroupService::createGroup(std::string name, std::vector<RepositoryId> repoIds, std::string color) const
    {
        if (name.empty())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::InvalidName,
                .message = "The group name cannot be empty"
            });
        }

        if (!bo::isValidGroupColor(color))
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::InvalidColor,
                .message = "Invalid group color (expected #RRGGBB format)"
            });
        }

        // Verify existence of all provided repositories
        for (const auto& rId : repoIds)
        {
            const auto r = repoStore_.getById(rId);
            if (!r)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::StorageError,
                    .message = r.error().message
                });
            }
            if (!r->has_value())
            {
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::RepositoryNotFound,
                    .message = "Repository not found in the catalog: " + rId.value()
                });
            }
        }

        const auto now = currentUnixMs();
        Group g{
            .id = GroupId(core::generateUniqueId("grp")),
            .name = std::move(name),
            .color = std::move(color),
            .repositoryIds = std::move(repoIds),
            .createdAtUnixEpochMs = now,
            .updatedAtUnixEpochMs = now
        };

        if (const auto saveRes = groupStore_.save(g); !saveRes)
        {
            if (saveRes.error().kind == ports::GroupStoreError::Kind::DuplicateName)
            {
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::DuplicateName,
                    .message = "A group with this name already exists"
                });
            }
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        return g;
    }

    std::expected<Group, GroupServiceError>
    GroupService::renameGroup(const GroupId& id, std::string newName) const
    {
        if (newName.empty())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::InvalidName,
                .message = "The new name cannot be empty"
            });
        }

        auto existing = groupStore_.getById(id);
        if (!existing)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = existing.error().message
            });
        }
        if (!existing->has_value())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::NotFound,
                .message = "Group not found: " + id.value()
            });
        }

        auto g = std::move(**existing);
        g.name = std::move(newName);
        g.updatedAtUnixEpochMs = currentUnixMs();

        if (const auto saveRes = groupStore_.save(g); !saveRes)
        {
            if (saveRes.error().kind == ports::GroupStoreError::Kind::DuplicateName)
            {
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::DuplicateName,
                    .message = "A group with this name already exists"
                });
            }
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        return g;
    }

    std::expected<Group, GroupServiceError>
    GroupService::updateGroupColor(const GroupId& id, std::string color) const
    {
        if (!bo::isValidGroupColor(color))
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::InvalidColor,
                .message = "Invalid group color (expected #RRGGBB format)"
            });
        }

        auto existing = groupStore_.getById(id);
        if (!existing)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = existing.error().message
            });
        }
        if (!existing->has_value())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::NotFound,
                .message = "Group not found: " + id.value()
            });
        }

        auto g = std::move(**existing);
        g.color = std::move(color);
        g.updatedAtUnixEpochMs = currentUnixMs();

        if (const auto saveRes = groupStore_.save(g); !saveRes)
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = saveRes.error().message
            });
        }

        return g;
    }

    std::expected<Group, GroupServiceError>
    GroupService::addRepositoryToGroup(const GroupId& id, const RepositoryId& repoId) const
    {
        const auto repoRes = repoStore_.getById(repoId);
        if (!repoRes)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = repoRes.error().message
            });
        }
        if (!repoRes->has_value())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::RepositoryNotFound,
                .message = "Repository does not exist in the catalog"
            });
        }

        auto groupRes = groupStore_.getById(id);
        if (!groupRes)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = groupRes.error().message
            });
        }
        if (!groupRes->has_value())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::NotFound,
                .message = "Group not found"
            });
        }

        auto g = std::move(**groupRes);
        if (!g.contains(repoId))
        {
            g.repositoryIds.push_back(repoId);
            g.updatedAtUnixEpochMs = currentUnixMs();
            if (const auto saveRes = groupStore_.save(g); !saveRes)
            {
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::StorageError,
                    .message = saveRes.error().message
                });
            }
        }

        return g;
    }

    std::expected<Group, GroupServiceError>
    GroupService::removeRepositoryFromGroup(const GroupId& id, const RepositoryId& repoId) const
    {
        auto groupRes = groupStore_.getById(id);
        if (!groupRes)
        {
            // A store failure is not "not found": report it as such
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = groupRes.error().message
            });
        }
        if (!groupRes->has_value())
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::NotFound,
                .message = "Group not found"
            });
        }

        auto g = std::move(**groupRes);
        if (const auto it = std::ranges::find(g.repositoryIds, repoId); it != g.repositoryIds.end())
        {
            g.repositoryIds.erase(it);
            g.updatedAtUnixEpochMs = currentUnixMs();
            if (const auto saveRes = groupStore_.save(g); !saveRes)
            {
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::StorageError,
                    .message = saveRes.error().message
                });
            }
        }

        return g;
    }

    std::expected<bool, GroupServiceError>
    GroupService::deleteGroup(const GroupId& id) const
    {
        auto res = groupStore_.remove(id);
        if (!res)
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return *res;
    }

    std::expected<std::optional<Group>, GroupServiceError>
    GroupService::getGroup(const GroupId& id) const
    {
        auto res = groupStore_.getById(id);
        if (!res)
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return std::move(*res);
    }

    std::expected<std::vector<Group>, GroupServiceError>
    GroupService::getAllGroups() const
    {
        auto res = groupStore_.getAll();
        if (!res)
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return std::move(*res);
    }

    std::expected<std::vector<Group>, GroupServiceError>
    GroupService::getGroupsForRepository(const RepositoryId& repoId) const
    {
        auto res = groupStore_.getGroupsContainingRepository(repoId);
        if (!res)
        {
            return std::unexpected(GroupServiceError{
                .kind = GroupServiceError::Kind::StorageError,
                .message = res.error().message
            });
        }
        return std::move(*res);
    }

    std::expected<QuickOpenContext, GroupServiceError>
    GroupService::resolveQuickOpenContext(const std::vector<GroupId>& selectedGroupIds,
                                          const std::vector<RepositoryId>& selectedRepositoryIds) const
    {
        QuickOpenContext ctx;
        ctx.selectedGroupIds = selectedGroupIds;
        ctx.selectedRepositoryIds = selectedRepositoryIds;

        // Repository id -> index in ctx.repositories (also acts as the "seen" set).
        // Ids that could not be loaded map to npos so they are not looked up twice.
        constexpr auto kUnresolved = static_cast<std::size_t>(-1);
        std::unordered_map<RepositoryId, std::size_t> indexById;

        const auto resolve = [&](const RepositoryId& rId) -> std::expected<std::size_t, GroupServiceError>
        {
            if (const auto it = indexById.find(rId); it != indexById.end())
            {
                return it->second;
            }

            auto repoRes = repoStore_.getById(rId);
            if (!repoRes)
            {
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::StorageError,
                    .message = repoRes.error().message
                });
            }

            std::size_t index = kUnresolved;
            if (repoRes->has_value())
            {
                index = ctx.repositories.size();
                ctx.repositories.push_back(std::move(**repoRes));
                ctx.repositorySourceGroupIds.emplace_back();
                ctx.repositoryExplicitlySelected.push_back(false);
            }
            indexById.emplace(rId, index);
            return index;
        };

        for (const auto& gId : selectedGroupIds)
        {
            auto gRes = groupStore_.getById(gId);
            if (!gRes)
            {
                // A store failure is not "not found": report it as such
                return std::unexpected(GroupServiceError{
                    .kind = GroupServiceError::Kind::StorageError,
                    .message = gRes.error().message
                });
            }
            if (!gRes->has_value())
            {
                continue; // Skip missing groups
            }

            const auto& grp = **gRes;
            ctx.totalRepositoryReferences += grp.repositoryIds.size();

            for (const auto& rId : grp.repositoryIds)
            {
                const auto indexRes = resolve(rId);
                if (!indexRes)
                {
                    return std::unexpected(indexRes.error());
                }
                if (*indexRes != kUnresolved)
                {
                    auto& sources = ctx.repositorySourceGroupIds[*indexRes];
                    if (std::ranges::find(sources, gId) == sources.end())
                    {
                        sources.push_back(gId);
                    }
                }
            }
        }

        for (const auto& rId : selectedRepositoryIds)
        {
            ++ctx.totalRepositoryReferences;
            const auto indexRes = resolve(rId);
            if (!indexRes)
            {
                return std::unexpected(indexRes.error());
            }
            if (*indexRes != kUnresolved)
            {
                ctx.repositoryExplicitlySelected[*indexRes] = true;
            }
        }

        return ctx;
    }
} // namespace gf::groups::bl
