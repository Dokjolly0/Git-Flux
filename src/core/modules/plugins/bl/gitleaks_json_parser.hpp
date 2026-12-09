#pragma once

#include "core/modules/plugins/bo/plugin_types.hpp"
#include "core/modules/plugins/bo/secret_scan.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Zero-dependency C++23 JSON parser for Gitleaks `--report-format json` array output.
    class GitleaksJsonParser
    {
    public:
        [[nodiscard]] static std::expected<std::vector<bo::SecretFinding>, bo::PluginError>
        parse(std::string_view jsonText, bool maskSecrets = true);

        /// Masks a raw secret value (keeps at most 3 prefix/suffix chars for long secrets, `***` for short).
        [[nodiscard]] static std::string maskSecret(std::string_view raw);
    };
} // namespace gf::plugins::bl
