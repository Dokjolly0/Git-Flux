#pragma once

#include "core/modules/plugins/ports/external_process_runner.hpp"
#include "core/modules/plugins/ports/script_runtime_resolver.hpp"

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace gf::plugins::bl
{
    /// Finds a Python 3 interpreter for script plugins. Candidates, in order: the configured interpreter
    /// only, when set; otherwise `py -3` (Windows launcher), `python3` and `python` looked up through the
    /// safe PATH search of IExternalProcessRunner (absolute PATH entries only, CWE-427).
    /// The version each interpreter reports is cached per path and modification time, so the plugin
    /// list can be rebuilt often without spawning Python every time.
    class PythonRuntimeResolver final : public ports::IScriptRuntimeResolver
    {
    public:
        explicit PythonRuntimeResolver(ports::IExternalProcessRunner& processRunner) noexcept;

        [[nodiscard]] std::expected<ports::ScriptRuntimeInfo, bo::PluginError>
        resolve(bo::PluginRuntime runtime,
                std::string_view minVersion,
                const std::filesystem::path& customInterpreter) const override;

        /// "Python 3.12.1" (stdout or, before Python 3.4, stderr) -> "3.12.1".
        [[nodiscard]] static std::optional<std::string> parsePythonVersion(std::string_view output);

        /// Compares dotted numeric versions ("3.10.2" >= "3.6"); an unparsable version never satisfies.
        [[nodiscard]] static bool isVersionAtLeast(std::string_view version, std::string_view minVersion);

    private:
        [[nodiscard]] std::optional<std::string>
        probeVersion(const std::filesystem::path& interpreter, const std::vector<std::string>& prefixArguments) const;

        ports::IExternalProcessRunner& processRunner_;

        struct CacheEntry
        {
            std::filesystem::file_time_type modified{};
            std::optional<std::string> version;
        };
        mutable std::mutex cacheMutex_;
        mutable std::map<std::string, CacheEntry, std::less<>> cache_;
    };
} // namespace gf::plugins::bl
