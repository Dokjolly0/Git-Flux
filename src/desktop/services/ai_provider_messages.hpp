#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <QString>

namespace gf::desktop
{
    /// What to tell the user about a failed generation or connection test, translated. The draft is never touched,
    /// so the texts only say what happened and what to check.
    [[nodiscard]] QString aiProviderErrorText(const ai::bo::ProviderError& error);
} // namespace gf::desktop
