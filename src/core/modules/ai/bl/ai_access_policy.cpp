#include "core/modules/ai/bl/ai_access_policy.hpp"

#include <string>

namespace gf::ai::bl
{
    std::optional<bo::AiRepositoryMode>
    AiAccessPolicy::effectiveMode(const bo::AiPreferences& preferences, const std::string_view repositoryId)
    {
        if (!preferences.enabled)
        {
            return std::nullopt;
        }
        if (!repositoryId.empty())
        {
            if (const auto it = preferences.repositoryModes.find(std::string(repositoryId));
                it != preferences.repositoryModes.end())
            {
                return it->second;
            }
        }
        return preferences.defaultRepositoryMode;
    }

    bool AiAccessPolicy::allows(const bo::AiPreferences& preferences, const std::string_view repositoryId,
                                const AiCapability capability)
    {
        const auto mode = effectiveMode(preferences, repositoryId);
        if (!mode)
        {
            return false;
        }
        switch (*mode)
        {
        case bo::AiRepositoryMode::Disabled: return false;
        case bo::AiRepositoryMode::LocalOnly: return capability != AiCapability::ExternalSend;
        case bo::AiRepositoryMode::SendWithConfirmation: return true;
        }
        return false;
    }
} // namespace gf::ai::bl
