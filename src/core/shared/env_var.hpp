#pragma once

#include "core/shared/utf8_path.hpp"

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

namespace gf::core
{
    /// Reads an environment variable portably. MSVC flags std::getenv as
/// unsafe (C4996) because it is not thread-safe on Windows; this uses
/// _dupenv_s there and std::getenv on other platforms.
    [[nodiscard]] inline std::optional<std::string> getEnvVar(const char* name)
    {
#if defined(_MSC_VER)
        // Wide variant: _dupenv_s returns the value in the ANSI code page, which mangles a home folder like
        // "C:\Users\José" or any non-Latin name; the result is UTF-8
        std::wstring wideName;
        for (const char* p = name; *p != '\0'; ++p) wideName.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*p)));
        wchar_t* buffer = nullptr;
        size_t size = 0;
        if (_wdupenv_s(&buffer, &size, wideName.c_str()) != 0 || !buffer)
        {
            return std::nullopt;
        }
        std::string value = pathToUtf8(std::filesystem::path(std::wstring(buffer)));
        free(buffer);
        return value;
#else
        const char* value = std::getenv(name);
        if (!value)
        {
            return std::nullopt;
        }
        return std::string(value);
#endif
    }

    /// Resolves the current user's home directory (`HOME`, falling back to `USERPROFILE`).
    [[nodiscard]] inline std::optional<std::filesystem::path> getUserHomeDir()
    {
        auto home = getEnvVar("HOME");
        if (!home)
        {
            home = getEnvVar("USERPROFILE");
        }
        if (home && !home->empty())
        {
            return utf8ToPath(*home);
        }
        return std::nullopt;
    }
} // namespace gf::core
