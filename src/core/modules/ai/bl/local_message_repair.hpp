#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace gf::ai::bl
{
    /// Mends what the grammar cannot prevent in a local commit message (task 7.9), before the body is reflowed:
    ///
    /// - A subject cut at its length limit: the model went on in the body ("...to the UI and" / "logic. The ...").
    ///   The dangling words leave the subject, and the fragment that finished the sentence leaves the body. A word
    ///   cut at `subjectChars` (LocalEngineProtocol::subjectChars) leaves it too.
    /// - A second header in the subject ("ci: feat: update" when the paths fixed the type), and a capital after
    ///   the header ("feat: Add") when the word is not a name.
    /// - Body lines that are no prose: a path alone, a "--" separator, a "type(scope): ..." header, a line of
    ///   code, the subject again, or a line already written.
    ///
    /// Measured on the last 12 commits of this repository with three models (docs/performance/phase7-gpu.md).
    class LocalMessageRepair
    {
    public:
        [[nodiscard]] static std::string repair(std::string_view message, std::size_t subjectChars = 0);
    };
} // namespace gf::ai::bl
