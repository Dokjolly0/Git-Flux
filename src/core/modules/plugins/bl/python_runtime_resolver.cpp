#include "core/modules/plugins/bl/python_runtime_resolver.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <system_error>
#include <vector>

namespace gf::plugins::bl
{
    namespace
    {
        constexpr auto kVersionProbeTimeout = std::chrono::seconds(10);

        struct Candidate
        {
            std::string_view baseName;
            std::vector<std::string> prefixArguments;
        };

        [[nodiscard]] std::vector<int> splitVersion(const std::string_view text)
        {
            std::vector<int> parts;
            std::size_t pos = 0;
            while (pos <= text.size())
            {
                const std::size_t dot = text.find('.', pos);
                const std::string_view part = text.substr(pos, dot == std::string_view::npos ? text.size() - pos : dot - pos);
                int value = 0;
                const auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), value);
                if (part.empty() || ec != std::errc{} || ptr != part.data() + part.size() || value < 0)
                {
                    return {};
                }
                parts.push_back(value);
                if (dot == std::string_view::npos) break;
                pos = dot + 1;
            }
            return parts;
        }

        [[nodiscard]] std::string cacheKey(const std::filesystem::path& interpreter, const std::vector<std::string>& args)
        {
            std::string key = core::pathToUtf8(interpreter);
            for (const auto& a : args)
            {
                key.push_back('\n');
                key.append(a);
            }
            return key;
        }
    } // namespace

    PythonRuntimeResolver::PythonRuntimeResolver(ports::IExternalProcessRunner& processRunner) noexcept
        : processRunner_(processRunner)
    {
    }

    std::optional<std::string> PythonRuntimeResolver::parsePythonVersion(const std::string_view output)
    {
        constexpr std::string_view kPrefix = "Python ";
        const std::size_t at = output.find(kPrefix);
        if (at == std::string_view::npos) return std::nullopt;
        std::size_t end = at + kPrefix.size();
        while (end < output.size() && ((output[end] >= '0' && output[end] <= '9') || output[end] == '.'))
        {
            ++end;
        }
        std::string version(output.substr(at + kPrefix.size(), end - at - kPrefix.size()));
        while (!version.empty() && version.back() == '.') version.pop_back();
        if (splitVersion(version).size() < 2) return std::nullopt;
        return version;
    }

    bool PythonRuntimeResolver::isVersionAtLeast(const std::string_view version, const std::string_view minVersion)
    {
        const auto have = splitVersion(version);
        const auto need = splitVersion(minVersion);
        if (have.empty()) return false;
        if (need.empty()) return true;
        const std::size_t n = std::max(have.size(), need.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            const int a = i < have.size() ? have[i] : 0;
            const int b = i < need.size() ? need[i] : 0;
            if (a != b) return a > b;
        }
        return true;
    }

    std::optional<std::string>
    PythonRuntimeResolver::probeVersion(const std::filesystem::path& interpreter,
                                        const std::vector<std::string>& prefixArguments) const
    {
        std::error_code ec;
        const auto modified = std::filesystem::last_write_time(interpreter, ec);
        const std::string key = cacheKey(interpreter, prefixArguments);
        {
            std::scoped_lock lock(cacheMutex_);
            if (const auto it = cache_.find(key); it != cache_.end() && !ec && it->second.modified == modified)
            {
                return it->second.version;
            }
        }

        ports::ExternalProcessRequest request;
        request.executable = interpreter;
        request.arguments = prefixArguments;
        request.arguments.emplace_back("--version");
        request.timeout = kVersionProbeTimeout;
        request.maxOutputBytes = 64U * 1024U;

        std::optional<std::string> version;
        if (auto result = processRunner_.run(request); result && result->exitCode == 0)
        {
            version = parsePythonVersion(result->stdOut);
            if (!version) version = parsePythonVersion(result->stdErr);
        }

        if (!ec)
        {
            std::scoped_lock lock(cacheMutex_);
            cache_[key] = CacheEntry{modified, version};
        }
        return version;
    }

    std::expected<ports::ScriptRuntimeInfo, bo::PluginError>
    PythonRuntimeResolver::resolve(const bo::PluginRuntime runtime,
                                   const std::string_view minVersion,
                                   const std::filesystem::path& customInterpreter) const
    {
        if (runtime != bo::PluginRuntime::Python3)
        {
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "Unsupported plugin runtime."
            });
        }

        std::string tooOldVersion;
        const auto tooOldError = [minVersion](const std::string& found)
        {
            // Fixed head + dynamic tail, so the desktop layer can translate the head.
            return bo::PluginError{
                .code = bo::PluginErrorCode::InvalidArgument,
                .message = "The Python interpreter is too old for this plugin. Found: Python " + found
                    + " (required: " + std::string(minVersion) + " or newer)"
            };
        };
        const auto accept = [&](const std::filesystem::path& interpreter, std::vector<std::string> prefixArguments)
            -> std::optional<ports::ScriptRuntimeInfo>
        {
            auto version = probeVersion(interpreter, prefixArguments);
            if (!version) return std::nullopt;
            if (!version->starts_with("3.") || !isVersionAtLeast(*version, minVersion))
            {
                if (tooOldVersion.empty()) tooOldVersion = *version;
                return std::nullopt;
            }
            return ports::ScriptRuntimeInfo{interpreter, std::move(prefixArguments), std::move(*version)};
        };

        if (!customInterpreter.empty())
        {
            std::error_code ec;
            if (!customInterpreter.is_absolute() || !std::filesystem::is_regular_file(customInterpreter, ec) || ec)
            {
                return std::unexpected(bo::PluginError{
                    .code = bo::PluginErrorCode::InvalidCustomPath,
                    .message = "Configured Python interpreter does not exist or is not a regular file."
                });
            }
            if (auto info = accept(customInterpreter, {})) return std::move(*info);
            if (!tooOldVersion.empty())
            {
                return std::unexpected(tooOldError(tooOldVersion));
            }
            return std::unexpected(bo::PluginError{
                .code = bo::PluginErrorCode::BinaryNotFound,
                .message = "Configured Python interpreter did not report a Python 3 version."
            });
        }

#ifdef _WIN32
        const std::vector<Candidate> candidates{
            {"py", {"-3"}},
            {"python", {}},
            {"python3", {}},
        };
#else
        const std::vector<Candidate> candidates{
            {"python3", {}},
            {"python", {}},
        };
#endif
        for (const auto& candidate : candidates)
        {
            const auto found = processRunner_.findExecutableInPath(candidate.baseName);
            if (!found) continue;
            if (auto info = accept(*found, candidate.prefixArguments)) return std::move(*info);
        }

        if (!tooOldVersion.empty())
        {
            return std::unexpected(tooOldError(tooOldVersion));
        }
        return std::unexpected(bo::PluginError{
            .code = bo::PluginErrorCode::BinaryNotFound,
            .message = "Python 3 was not found in system PATH. Install Python 3 or choose an interpreter in the plugin options."
        });
    }
} // namespace gf::plugins::bl
