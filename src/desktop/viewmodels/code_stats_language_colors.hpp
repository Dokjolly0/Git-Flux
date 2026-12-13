#pragma once

#include <QString>

#include <array>
#include <cstddef>
#include <string_view>

namespace gf::desktop
{
    /// The color of a language in the code statistics: GitHub-inspired hues for common languages, otherwise a
    /// deterministic pick from a fixed palette.
    [[nodiscard]] inline QString codeStatsLanguageColor(const std::string_view languageName)
    {
        if (languageName == "C++" || languageName == "C++ Header") return QStringLiteral("#F34B7D");
        if (languageName == "C" || languageName == "C Header") return QStringLiteral("#64748B");
        if (languageName == "Rust") return QStringLiteral("#DEA584");
        if (languageName == "QML") return QStringLiteral("#41CD52");
        if (languageName == "Python") return QStringLiteral("#3572A5");
        if (languageName == "JavaScript") return QStringLiteral("#F1E05A");
        if (languageName == "TypeScript") return QStringLiteral("#3178C6");
        if (languageName == "CMake") return QStringLiteral("#DA3434");
        if (languageName == "Markdown") return QStringLiteral("#083FA1");
        if (languageName == "JSON") return QStringLiteral("#29A3A3");
        if (languageName == "YAML") return QStringLiteral("#CB171E");
        if (languageName == "Shell" || languageName == "BASH") return QStringLiteral("#89E051");
        if (languageName == "Go") return QStringLiteral("#00ADD8");
        if (languageName == "Java") return QStringLiteral("#B07219");
        if (languageName == "C#") return QStringLiteral("#178600");
        if (languageName == "HTML") return QStringLiteral("#E34C26");
        if (languageName == "CSS") return QStringLiteral("#563D7C");

        constexpr std::array<const char*, 12> kLanguagePalette = {
            "#3B82F6", "#10B981", "#F59E0B", "#EC4899", "#8B5CF6", "#06B6D4",
            "#EF4444", "#84CC16", "#F97316", "#6366F1", "#14B8A6", "#A855F7"
        };
        std::size_t hash = 2166136261u; // FNV-1a
        for (const unsigned char ch : languageName)
        {
            hash ^= ch;
            hash *= 16777619u;
        }
        return QString::fromLatin1(kLanguagePalette[hash % kLanguagePalette.size()]);
    }
} // namespace gf::desktop
