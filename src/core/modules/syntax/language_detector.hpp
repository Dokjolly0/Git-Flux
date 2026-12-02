#pragma once

#include <string>
#include <string_view>

namespace gf::core::syntax
{
    enum class Language
    {
        Unknown,
        Cpp,
        C,
        CSharp,
        Java,
        Kotlin,
        Swift,
        Python,
        JavaScript,
        TypeScript,
        Rust,
        Go,
        Ruby,
        Php,
        Html,
        Css,
        Json,
        Yaml,
        Xml,
        Xaml,
        Sql,
        Shell,
        PowerShell,
        Qml,
        Markdown,
        CMake,
        Makefile,
        Docker,
        Git
    };

    struct LanguageInfo
    {
        Language language = Language::Unknown;
        std::string name = "Plain Text";
        // App icon name for the language family (resolved by the desktop icon catalog, flux_icon_catalog.cpp)
        std::string icon = "file";
    };

    class LanguageDetector
    {
    public:
        [[nodiscard]] static LanguageInfo detect(std::string_view filePath) noexcept;
        [[nodiscard]] static Language fromCodeFenceInfo(std::string_view infoString) noexcept;

    private:
        [[nodiscard]] static Language fromExtension(std::string_view ext) noexcept;
        [[nodiscard]] static Language fromFileName(std::string_view fileName) noexcept;
    };
} // namespace gf::core::syntax
