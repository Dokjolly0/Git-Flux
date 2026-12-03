#include "infrastructure/git/git_discovery.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cstdlib>
#include <unistd.h>
#endif

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

namespace gf::infra::git
{
    std::optional<std::filesystem::path>
    GitDiscovery::findInPath(const std::filesystem::path::string_type& pathValue, const std::filesystem::path& fileName)
    {
        namespace fs = std::filesystem;
#ifdef _WIN32
        constexpr auto kSeparator = L';';
#else
        constexpr auto kSeparator = ':';
#endif
        std::size_t start = 0;
        while (start <= pathValue.size())
        {
            const std::size_t end = std::min(pathValue.find(kSeparator, start), pathValue.size());
            auto entry = pathValue.substr(start, end - start);
            start = end + 1;
#ifdef _WIN32
            // PATH entries may be quoted ("C:\Program Files\Git\cmd")
            if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
            {
                entry = entry.substr(1, entry.size() - 2);
            }
#endif
            if (entry.empty()) continue;
            const fs::path dir(entry);
            if (!dir.is_absolute()) continue;

            const fs::path candidate = (dir / fileName).lexically_normal();
            std::error_code ec;
            if (!fs::is_regular_file(candidate, ec) || ec) continue;
#ifndef _WIN32
            if (::access(candidate.c_str(), X_OK) != 0) continue;
#endif
            return candidate;
        }
        return std::nullopt;
    }

    std::expected<gf::git::bo::GitExecutableInfo, gf::git::bo::GitExecutionError>
    GitDiscovery::discover()
    {
        namespace fs = std::filesystem;
        using gf::git::bo::GitErrorKind;
        using gf::git::bo::GitExecutableInfo;
        using gf::git::bo::GitExecutionError;

        GitExecutableInfo info;

#ifdef _WIN32
        // Not SearchPathW(nullptr, ...): it looks in the current directory before PATH
        std::wstring pathValue;
        if (const DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0); needed > 0)
        {
            pathValue.resize(needed);
            const DWORD written = GetEnvironmentVariableW(L"PATH", pathValue.data(), needed);
            pathValue.resize(written < needed ? written : 0);
        }
        const auto found = findInPath(pathValue, L"git.exe");
        if (!found)
        {
            return std::unexpected(GitExecutionError{
                .kind = GitErrorKind::ExecutableNotFound,
                .message = "Unable to find git.exe in the system PATH"
            });
        }

        info.discoveredInPath = *found;
        info.directBinaryPath = info.discoveredInPath;

        // Check if path points to "...\Git\cmd\git.exe" (Git for Windows wrapper shim)
        if (const fs::path parentDir = info.discoveredInPath.parent_path();
            gf::core::toLowerAscii(gf::core::pathToUtf8(parentDir.filename())) == "cmd")
        {
            const fs::path gitRoot = parentDir.parent_path();
            const fs::path candidates[] = {
                gitRoot / "ucrt64" / "bin" / "git.exe",
                gitRoot / "mingw64" / "bin" / "git.exe",
                gitRoot / "clangarm64" / "bin" / "git.exe",
                gitRoot / "mingw32" / "bin" / "git.exe"
            };
            for (const auto& candidate : candidates)
            {
                if (std::error_code ec; fs::exists(candidate, ec) && !ec)
                {
                    info.directBinaryPath = candidate.lexically_normal();
                    info.isWindowsCmdShim = true;
                    break;
                }
            }
        }
#else
        const char* pathEnv = std::getenv("PATH");
        const auto found = pathEnv ? findInPath(pathEnv, "git") : std::nullopt;
        if (!found)
        {
            return std::unexpected(GitExecutionError{
                .kind = GitErrorKind::ExecutableNotFound,
                .message = "Unable to find the git executable in the PATH"
            });
        }
        info.discoveredInPath = *found;
        info.directBinaryPath = *found;
#endif

        return info;
    }
} // namespace gf::infra::git
