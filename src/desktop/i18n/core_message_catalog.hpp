#pragma once

#include <span>

namespace gf::desktop
{
    /// Complete user-visible messages of the core/infrastructure layers (English source text).
    [[nodiscard]] std::span<const char* const> coreExactMessages();

    /// Messages followed by a dynamic part; only the leading text is translated.
    [[nodiscard]] std::span<const char* const> corePrefixMessages();
} // namespace gf::desktop
