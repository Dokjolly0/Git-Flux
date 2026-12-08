#include "infrastructure/process/native_process_utils.hpp"

#include <algorithm>
#include <unordered_map>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cwctype>
#else
#include <unistd.h>
extern char** environ;
#endif

namespace gf::infra::process
{
    std::optional<std::filesystem::path>
    findExecutableInPathValue(const std::filesystem::path::string_type& pathValue,
                              const std::filesystem::path& fileName)
    {
        namespace fs = std::filesystem;
        if (fileName.empty() || fileName.has_parent_path())
        {
            return std::nullopt;
        }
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
    bool isValidEnvironmentEntry(const std::string_view name, const std::string_view value) noexcept
    {
        return !name.empty() && name.find('=') == std::string_view::npos &&
               name.find('\0') == std::string_view::npos && value.find('\0') == std::string_view::npos;
    }

    namespace
    {
        template <typename Char>
        void wipeChars(std::basic_string<Char>& buffer) noexcept
        {
            if (buffer.empty()) return;
#ifdef _WIN32
            SecureZeroMemory(buffer.data(), buffer.size() * sizeof(Char));
#else
            volatile Char* p = buffer.data();
            for (std::size_t i = 0; i < buffer.size(); ++i) p[i] = Char{};
#endif
        }
    } // namespace

    void secureWipe(std::string& buffer) noexcept { wipeChars(buffer); }
    void secureWipe(std::wstring& buffer) noexcept { wipeChars(buffer); }

#ifdef _WIN32
    std::wstring utf8ToWide(const std::string_view utf8)
    {
        if (utf8.empty())
        {
            return {};
        }
        const int needed = MultiByteToWideChar(CP_UTF8, 0,
                                               utf8.data(), static_cast<int>(utf8.size()),
                                               nullptr, 0);
        if (needed <= 0)
        {
            return {};
        }
        std::wstring result(static_cast<std::size_t>(needed), L'\0');
        MultiByteToWideChar(CP_UTF8, 0,
                            utf8.data(), static_cast<int>(utf8.size()),
                            result.data(), needed);
        return result;
    }

    void appendQuotedWindowsArg(std::wstring& cmdLine, const std::wstring_view arg)
    {
        const bool needsQuotes = arg.empty() ||
            arg.find_first_of(L" \t\n\v\"") != std::wstring_view::npos;
        if (!needsQuotes)
        {
            cmdLine.append(arg);
            return;
        }

        cmdLine.push_back(L'"');
        for (std::size_t i = 0; i < arg.size();)
        {
            std::size_t backslashes = 0;
            while (i < arg.size() && arg[i] == L'\\')
            {
                ++backslashes;
                ++i;
            }

            if (i == arg.size())
            {
                cmdLine.append(backslashes * 2, L'\\');
                break;
            }
            if (arg[i] == L'"')
            {
                cmdLine.append(backslashes * 2 + 1, L'\\');
                cmdLine.push_back(L'"');
                ++i;
            }
            else
            {
                cmdLine.append(backslashes, L'\\');
                cmdLine.push_back(arg[i]);
                ++i;
            }
        }
        cmdLine.push_back(L'"');
    }

    std::wstring buildWindowsCommandLine(const std::filesystem::path& executable,
                                         const std::vector<std::string>& utf8Args)
    {
        std::wstring cmdLine;
        appendQuotedWindowsArg(cmdLine, executable.wstring());
        for (const auto& arg : utf8Args)
        {
            cmdLine.push_back(L' ');
            appendQuotedWindowsArg(cmdLine, utf8ToWide(arg));
        }
        return cmdLine;
    }

    std::wstring buildWindowsEnvironmentBlock(
        const std::vector<std::pair<std::string, std::string>>& overrides,
        const std::vector<std::wstring_view>& stripKeys)
    {
        auto toUpperW = [](const std::wstring_view s)
        {
            std::wstring out;
            out.reserve(s.size());
            for (const wchar_t c : s)
            {
                out.push_back(static_cast<wchar_t>(std::towupper(c)));
            }
            return out;
        };

        std::vector<std::pair<std::wstring, std::wstring>> entries;
        std::unordered_map<std::wstring, std::size_t> keyIndex;

        auto shouldStrip = [&](const std::wstring_view upperKey)
        {
            return std::ranges::any_of(stripKeys, [&](const std::wstring_view sk)
            {
                return toUpperW(sk) == upperKey;
            });
        };

        if (LPWCH envStrings = GetEnvironmentStringsW(); envStrings != nullptr)
        {
            const wchar_t* ptr = envStrings;
            while (*ptr != L'\0')
            {
                const std::wstring_view entry(ptr);
                ptr += entry.size() + 1;
                const std::size_t eq = entry.find(L'=', 1);
                if (eq == std::wstring_view::npos) continue;
                std::wstring key(entry.substr(0, eq));
                std::wstring val(entry.substr(eq + 1));
                const std::wstring upper = toUpperW(key);
                if (shouldStrip(upper)) continue;
                keyIndex[upper] = entries.size();
                entries.emplace_back(std::move(key), std::move(val));
            }
            FreeEnvironmentStringsW(envStrings);
        }

        for (const auto& [k, v] : overrides)
        {
            if (!isValidEnvironmentEntry(k, v)) continue;
            std::wstring wk = utf8ToWide(k);
            std::wstring wv = utf8ToWide(v);
            const std::wstring upper = toUpperW(wk);
            if (const auto it = keyIndex.find(upper); it != keyIndex.end())
            {
                entries[it->second].second = std::move(wv);
            }
            else
            {
                keyIndex[upper] = entries.size();
                entries.emplace_back(std::move(wk), std::move(wv));
            }
        }

        std::ranges::sort(entries, [&](const auto& a, const auto& b)
        {
            return toUpperW(a.first) < toUpperW(b.first);
        });

        std::wstring block;
        for (const auto& [k, v] : entries)
        {
            block.append(k);
            block.push_back(L'=');
            block.append(v);
            block.push_back(L'\0');
        }
        block.push_back(L'\0');
        return block;
    }

    std::wstring mergeWindowsEnvironmentBlock(const std::wstring_view block,
                                              const std::vector<std::pair<std::string, std::string>>& overrides)
    {
        const auto upper = [](const std::wstring_view s)
        {
            std::wstring out(s);
            for (auto& c : out) c = static_cast<wchar_t>(std::towupper(c));
            return out;
        };
        std::vector<std::wstring> entries;
        std::size_t pos = 0;
        while (pos < block.size() && block[pos] != L'\0')
        {
            const std::size_t end = block.find(L'\0', pos);
            const std::size_t stop = end == std::wstring_view::npos ? block.size() : end;
            entries.emplace_back(block.substr(pos, stop - pos));
            pos = stop + 1;
        }
        const auto nameOf = [](const std::wstring& entry)
        {
            // "=C:=C:\x" style entries keep their leading '=' as part of the name
            const std::size_t eq = entry.find(L'=', 1);
            return std::wstring_view(entry).substr(0, eq == std::wstring::npos ? entry.size() : eq);
        };
        for (const auto& [k, v] : overrides)
        {
            if (!isValidEnvironmentEntry(k, v)) continue;
            const std::wstring name = utf8ToWide(k);
            const std::wstring key = upper(name);
            std::wstring entry = name + L"=" + utf8ToWide(v);
            const auto it = std::ranges::find_if(entries, [&](const std::wstring& e) { return upper(nameOf(e)) == key; });
            if (it != entries.end()) *it = std::move(entry);
            else entries.push_back(std::move(entry));
        }
        std::ranges::sort(entries, [&](const std::wstring& a, const std::wstring& b)
        {
            return upper(nameOf(a)) < upper(nameOf(b));
        });
        std::wstring result;
        for (auto& e : entries)
        {
            result.append(e);
            result.push_back(L'\0');
            wipeChars(e);
        }
        result.push_back(L'\0');
        return result;
    }
#else
    std::vector<std::string> buildPosixEnvironment(
        const std::vector<std::pair<std::string, std::string>>& overrides,
        const std::vector<std::string_view>& stripKeys)
    {
        std::unordered_map<std::string, std::string> envMap;
        if (environ != nullptr)
        {
            for (char** p = environ; *p != nullptr; ++p)
            {
                const std::string_view entry(*p);
                if (const std::size_t eq = entry.find('='); eq != std::string_view::npos)
                {
                    const std::string_view key = entry.substr(0, eq);
                    if (std::ranges::find(stripKeys, key) != stripKeys.end())
                    {
                        continue;
                    }
                    envMap[std::string(key)] = std::string(entry.substr(eq + 1));
                }
            }
        }
        for (const auto& [k, v] : overrides)
        {
            if (isValidEnvironmentEntry(k, v)) envMap[k] = v;
        }

        std::vector<std::string> result;
        result.reserve(envMap.size());
        for (const auto& [k, v] : envMap)
        {
            result.push_back(k + "=" + v);
        }
        return result;
    }
#endif
} // namespace gf::infra::process
