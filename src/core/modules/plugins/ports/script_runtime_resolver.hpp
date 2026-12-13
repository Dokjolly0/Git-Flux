#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::ports
{
    /// Interpreter able to run a script plugin, with the version it reported.
    struct ScriptRuntimeInfo
    {
        std::filesystem::path interpreter;
        /// Arguments placed before the script path (e.g. `-3` for the Windows `py` launcher).
        std::vector<std::string> interpreterArguments;
        std::string version;

        [[nodiscard]] bool operator==(const ScriptRuntimeInfo&) const = default;
    };

    /// Finds the interpreter that runs a script plugin (`PluginRuntime` other than Native).
    /// GitFlux never bundles an interpreter: it uses the one on the system, or the one the user configured.
    class IScriptRuntimeResolver
    {
    public:
        virtual ~IScriptRuntimeResolver() = default;

        /// `customInterpreter`, when not empty, is the only candidate (absolute path required).
        /// Fails with `PluginErrorCode::BinaryNotFound` when no interpreter is found and with
        /// `PluginErrorCode::InvalidArgument` when the one found is older than `minVersion` ("major.minor").
        [[nodiscard]] virtual std::expected<ScriptRuntimeInfo, bo::PluginError>
        resolve(bo::PluginRuntime runtime,
                std::string_view minVersion,
                const std::filesystem::path& customInterpreter) const = 0;
    };
} // namespace gf::plugins::ports
