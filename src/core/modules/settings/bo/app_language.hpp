#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace gf::settings::bo
{
    enum class AppLanguage
    {
        English,
        Italian
    };

    inline constexpr AppLanguage kDefaultLanguage = AppLanguage::English;

    inline constexpr std::array<AppLanguage, 2> kSupportedLanguages{AppLanguage::English, AppLanguage::Italian};

    /// Stable persisted code (BCP-47 primary subtag).
    [[nodiscard]] constexpr std::string_view toCode(const AppLanguage language) noexcept
    {
        switch (language)
        {
        case AppLanguage::English: return "en";
        case AppLanguage::Italian: return "it";
        }
        return "en";
    }

    [[nodiscard]] constexpr std::optional<AppLanguage> parseLanguage(const std::string_view code) noexcept
    {
        for (const auto language : kSupportedLanguages)
        {
            if (toCode(language) == code)
            {
                return language;
            }
        }
        return std::nullopt;
    }
} // namespace gf::settings::bo
