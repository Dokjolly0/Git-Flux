#pragma once

#include "core/modules/groups/bo/group.hpp"
#include "core/modules/groups/ports/group_store.hpp"
#include "core/modules/repositories/bo/repository.hpp"
#include "core/modules/repositories/ports/repository_store.hpp"

#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace gf::groups::bl
{
    struct GroupServiceError
    {
        enum class Kind
        {
            NotFound,
            DuplicateName,
            RepositoryNotFound,
            InvalidName,
            InvalidColor,
            StorageError
        };

        Kind kind = Kind::StorageError;
        std::string message;
    };

    struct QuickOpenContext
    {
        std::vector<bo::GroupId> selectedGroupIds;
        std::vector<repositories::bo::RepositoryId> selectedRepositoryIds; // Requested individually
        std::vector<repositories::bo::Repository> repositories; // Deduplicated, ordered: group repos first, then individual ones
        // Parallel to `repositories`: the selected groups that contain each repository (empty when added only individually)
        std::vector<std::vector<bo::GroupId>> repositorySourceGroupIds;
        // Parallel to `repositories`: true when the repository was also requested individually
        std::vector<bool> repositoryExplicitlySelected;
        std::size_t totalRepositoryReferences = 0; // Count before deduplication (group members + individual picks)
    };

    class GroupService
    {
    public:
        GroupService(ports::IGroupStore& groupStore,
                     repositories::ports::IRepositoryStore& repoStore) noexcept;

        [[nodiscard]] std::expected<bo::Group, GroupServiceError>
        createGroup(std::string name,
                    std::vector<repositories::bo::RepositoryId> repoIds = {},
                    std::string color = {}) const;

        [[nodiscard]] std::expected<bo::Group, GroupServiceError>
        renameGroup(const bo::GroupId& id, std::string newName) const;

        [[nodiscard]] std::expected<bo::Group, GroupServiceError>
        updateGroupColor(const bo::GroupId& id, std::string color) const;

        [[nodiscard]] std::expected<bo::Group, GroupServiceError>
        addRepositoryToGroup(const bo::GroupId& id, const repositories::bo::RepositoryId& repoId) const;

        [[nodiscard]] std::expected<bo::Group, GroupServiceError>
        removeRepositoryFromGroup(const bo::GroupId& id, const repositories::bo::RepositoryId& repoId) const;

        [[nodiscard]] std::expected<bool, GroupServiceError>
        deleteGroup(const bo::GroupId& id) const;

        [[nodiscard]] std::expected<std::optional<bo::Group>, GroupServiceError>
        getGroup(const bo::GroupId& id) const;

        [[nodiscard]] std::expected<std::vector<bo::Group>, GroupServiceError>
        getAllGroups() const;

        [[nodiscard]] std::expected<std::vector<bo::Group>, GroupServiceError>
        getGroupsForRepository(const repositories::bo::RepositoryId& repoId) const;

        [[nodiscard]] std::expected<QuickOpenContext, GroupServiceError>
        resolveQuickOpenContext(const std::vector<bo::GroupId>& selectedGroupIds,
                                const std::vector<repositories::bo::RepositoryId>& selectedRepositoryIds = {}) const;

    private:
        ports::IGroupStore& groupStore_;
        repositories::ports::IRepositoryStore& repoStore_;
    };
} // namespace gf::groups::bl
