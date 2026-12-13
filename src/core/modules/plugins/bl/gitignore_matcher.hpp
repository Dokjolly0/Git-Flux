#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Matches paths against .gitignore rules, as git does (gitignore(5)): comments, `\` escapes, `!` negation,
    /// `dir/` for folders only, rules with a '/' anchored to their .gitignore's folder, others matched on the name
    /// at any depth, `*`, `?`, `[...]` and `**`. Case-sensitive. The last rule that matches decides.
    ///
    /// A path inside an ignored folder is ignored whatever the rules say about it (git cannot re-include it):
    /// callers walking a tree check the folders first.
    class GitignoreMatcher
    {
    public:
        struct Rule
        {
            std::string pattern;
            /// Folder of the .gitignore the rule comes from, without '/' ("" = the root).
            std::string baseDirectory;
            bool negated = false;
            bool directoryOnly = false;
            /// Had a '/' before its end: matched against the path below baseDirectory, not only the name.
            bool anchored = false;
            /// Free value of the caller (e.g. "check before removing" for a preset rule).
            int tag = 0;
        };

        /// Adds the lines of a .gitignore found in `baseDirectory`. Returns the number of rules added.
        std::size_t addLines(std::string_view text, std::string_view baseDirectory = {}, int tag = 0);
        /// Adds one line; false for blanks and comments.
        bool addLine(std::string_view line, std::string_view baseDirectory = {}, int tag = 0);

        [[nodiscard]] bool empty() const noexcept { return rules_.empty(); }
        [[nodiscard]] const std::vector<Rule>& rules() const noexcept { return rules_; }

        /// Index of the last rule that matches `path` (relative to the repository, no leading or trailing '/'),
        /// or -1. The rule may be a negation.
        [[nodiscard]] int lastMatch(std::string_view path, bool isDirectory) const;
        /// The last matching rule is an ignore rule (not a negation).
        [[nodiscard]] bool isIgnored(std::string_view path, bool isDirectory) const;

        /// Shell glob with git's pathname rules: `*` and `?` stop at '/', `**` between slashes crosses folders.
        [[nodiscard]] static bool wildmatch(std::string_view pattern, std::string_view text);

    private:
        std::vector<Rule> rules_;
    };
} // namespace gf::plugins::bl
