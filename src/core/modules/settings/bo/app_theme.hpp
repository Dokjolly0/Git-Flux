#pragma once

#include <optional>
#include <string_view>

namespace gf::settings::bo
{
    /// Colour theme of the desktop application.
    enum class AppTheme
    {
        Dark,
        Light
    };

    inline constexpr AppTheme kDefaultTheme = AppTheme::Dark;

    /// Persisted value; also the theme id used by the desktop ThemeManager and the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const AppTheme theme) noexcept
    {
        switch (theme)
        {
        case AppTheme::Dark: return "dark";
        case AppTheme::Light: return "light";
        }
        return "dark";
    }

    [[nodiscard]] constexpr std::optional<AppTheme> parseTheme(const std::string_view code) noexcept
    {
        if (code == "dark") return AppTheme::Dark;
        if (code == "light") return AppTheme::Light;
        return std::nullopt;
    }
} // namespace gf::settings::bo
