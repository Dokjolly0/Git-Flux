#pragma once

#include <optional>
#include <string_view>

namespace gf::ai::bo
{
    /// What the AI features may do in one repository, once AI is enabled globally.
    enum class AiRepositoryMode
    {
        SendWithConfirmation, // local analysis and, on request, sending to a provider after preview and consent
        /// As SendWithConfirmation, but a send to the destination approved in Settings (AiPreferences::
        /// unconfirmedDestination) skips the confirmation step, unless the secret scan found something
        SendWithoutConfirmation,
        LocalOnly,            // local analysis and the managed local engine; nothing is ever sent
        Disabled              // no AI action in this repository
    };

    /// Until the managed local engine exists, a stricter default would leave the first provider unusable
    /// everywhere. Every send still needs its own preview and confirmation.
    inline constexpr AiRepositoryMode kDefaultRepositoryMode = AiRepositoryMode::SendWithConfirmation;

    /// Persisted value; also the identifier used by the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const AiRepositoryMode mode) noexcept
    {
        switch (mode)
        {
        case AiRepositoryMode::SendWithConfirmation: return "send_with_confirmation";
        case AiRepositoryMode::SendWithoutConfirmation: return "send_without_confirmation";
        case AiRepositoryMode::LocalOnly: return "local_only";
        case AiRepositoryMode::Disabled: return "disabled";
        }
        return "disabled";
    }

    [[nodiscard]] constexpr std::optional<AiRepositoryMode> parseRepositoryMode(const std::string_view code) noexcept
    {
        if (code == "send_with_confirmation") return AiRepositoryMode::SendWithConfirmation;
        if (code == "send_without_confirmation") return AiRepositoryMode::SendWithoutConfirmation;
        if (code == "local_only") return AiRepositoryMode::LocalOnly;
        if (code == "disabled") return AiRepositoryMode::Disabled;
        return std::nullopt;
    }
} // namespace gf::ai::bo
