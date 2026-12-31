#pragma once

#include "core/modules/git/bo/diff_models.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace gf::git::bl
{
    struct PatchBuildResult
    {
        std::string patch{};
        /// True when every changed (+ / -) line in the input diff was selected.
        bool appliesToWholeFile = false;
        int selectedLinesCount = 0;
    };

    /// Constructs an exact, CRLF-preserving unified patch for `git apply` from a raw `git diff`
    /// output and a set of selected deleted (old-side) and added (new-side) line numbers.
    ///
    /// - `PartialStagingAction::Stage`: forward patch for `git apply --cached --unidiff-zero`.
    ///   Unselected deletions become context lines; unselected additions are omitted.
    /// - `PartialStagingAction::Unstage` / `Discard`: reverse patch for `git apply --reverse --unidiff-zero`
    ///   (with `--cached` for unstage). Unselected additions become context lines; unselected deletions are omitted.
    [[nodiscard]] std::expected<PatchBuildResult, std::string>
    buildPartialPatch(std::string_view rawUnifiedDiff, const bo::PartialPatchSelection& selection);
} // namespace gf::git::bl
