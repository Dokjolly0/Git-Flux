#pragma once

#include "core/shared/utf8_path.hpp"

#include <QString>

#include <filesystem>

namespace gf::desktop
{
    /// Path -> QString without the ANSI code page: `QString::fromStdString(p.string())` corrupts (or throws on)
    /// names outside the system code page on Windows (CJK, Cyrillic, emoji...).
    [[nodiscard]] inline QString pathToQString(const std::filesystem::path& path)
    {
        return QString::fromStdString(core::pathToUtf8(path));
    }

    /// QString -> path without the ANSI code page (see pathToQString).
    [[nodiscard]] inline std::filesystem::path qStringToPath(const QString& path)
    {
        return core::utf8ToPath(path.toStdString());
    }
} // namespace gf::desktop
