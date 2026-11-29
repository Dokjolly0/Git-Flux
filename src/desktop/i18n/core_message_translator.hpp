#pragma once

#include <QString>

#include <string>
#include <string_view>

namespace gf::desktop
{
    /// Translates a message produced by the Qt-free core/infrastructure layers.
    ///
    /// The core only knows English text. A message is translated when it matches a catalog entry
    /// exactly, or when it starts with a catalog prefix followed by a dynamic part (the dynamic part
    /// is kept as is). "Unable to <action>: <details>" messages translate the action separately.
    /// Unknown messages (for example raw git output) are returned unchanged.
    [[nodiscard]] QString translateCoreMessage(std::string_view message);
    [[nodiscard]] QString translateCoreMessage(const std::string& message);
} // namespace gf::desktop
