#pragma once

#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_repository_mode.hpp"

#include <optional>
#include <string_view>

namespace gf::ai::bl
{
    /// What an AI action needs before it may start.
    enum class AiCapability
    {
        LocalAnalysis,  // inventory, evidence and summary built by GitFlux, no model
        LocalInference, // the managed local engine, without network
        ExternalSend    // data leaves the process for a configured provider (also on loopback)
    };

    /// The single availability check shared by the UI, the services and the start of every AI job. Every AI
    /// entry point asks it, so a direct invocation is refused too when AI is off or the repository forbids it.
    class AiAccessPolicy
    {
    public:
        /// Mode of `repositoryId`, or nullopt when AI is off globally. An unknown or empty id gets the default.
        [[nodiscard]] static std::optional<bo::AiRepositoryMode>
        effectiveMode(const bo::AiPreferences& preferences, std::string_view repositoryId);

        /// ExternalSend only says that sending may be offered: each send still needs the user's consent.
        [[nodiscard]] static bool allows(const bo::AiPreferences& preferences, std::string_view repositoryId,
                                         AiCapability capability);
    };
} // namespace gf::ai::bl
