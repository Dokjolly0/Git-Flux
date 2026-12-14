#pragma once

#include "core/modules/plugins/bl/gitignore_matcher.hpp"
#include "core/modules/plugins/bo/history_rewrite.hpp"
#include "core/modules/plugins/bo/plugin_types.hpp"

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Category of a file from its name, for the filters of the History Cleanup: "python", "dotnet",
    /// "javascript", "web", "java", "cpp", "rust", "go", "swift", "ruby", "php", "shell", "config", "docs",
    /// "images", "media", "archives", "compiled", "fonts" or "other". Case-insensitive on the extension.
    [[nodiscard]] std::string_view fileTypeOf(std::string_view path) noexcept;
    /// Every key fileTypeOf returns, in display order ("other" last).
    [[nodiscard]] std::span<const std::string_view> fileTypeKeys() noexcept;

    /// Presets shipped with GitFlux (from github/gitignore, CC0), trimmed to what should never be in a history.
    /// Rules that are often legitimate are marked `review`.
    [[nodiscard]] const std::vector<bo::CleanupPreset>& builtInCleanupPresets();

    /// The rules of a preset in one matcher; each rule's tag is 1 when it is a `review` rule.
    [[nodiscard]] GitignoreMatcher cleanupPresetMatcher(const bo::CleanupPreset& preset);

    /// User presets as stored in the plugin option `cleanup_presets` (JSON array).
    [[nodiscard]] std::string encodeCleanupPresets(const std::vector<bo::CleanupPreset>& presets);
    /// Reads encodeCleanupPresets' output; unknown keys are skipped, `builtIn` is always false.
    [[nodiscard]] std::expected<std::vector<bo::CleanupPreset>, bo::PluginError> decodeCleanupPresets(std::string_view json);
} // namespace gf::plugins::bl
