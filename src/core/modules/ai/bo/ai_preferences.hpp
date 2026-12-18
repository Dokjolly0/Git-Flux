#pragma once

#include "core/modules/ai/bo/ai_repository_mode.hpp"

#include <map>
#include <string>

namespace gf::ai::bo
{
    /// The user's AI choices. Only Settings changes them: presets, layouts and imported profiles never do.
    struct AiPreferences
    {
        /// Global switch. Off by default; a missing or invalid stored value also means off.
        bool enabled = false;
        /// Mode of every repository without an exception.
        AiRepositoryMode defaultRepositoryMode = kDefaultRepositoryMode;
        /// Exceptions: repository id -> mode.
        std::map<std::string, AiRepositoryMode> repositoryModes{};
        /// Destination (AiAccessPolicy::destinationKey) the user approved when turning on "Send without
        /// confirmation". Any other provider, URL or model asks for confirmation again.
        std::string unconfirmedDestination{};

        auto operator<=>(const AiPreferences&) const = default;
    };
} // namespace gf::ai::bo
