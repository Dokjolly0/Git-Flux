#include "core/modules/plugins/bl/history_rewrite_plan.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <type_traits>

namespace gf::plugins::bl
{
    namespace
    {
        [[nodiscard]] std::unexpected<bo::PluginError> invalid(std::string message)
        {
            return std::unexpected(bo::PluginError{.code = bo::PluginErrorCode::InvalidArgument, .message = std::move(message)});
        }

        [[nodiscard]] bool hasLineBreakOrNul(const std::string_view text) noexcept
        {
            return text.find_first_of(std::string_view("\r\n\0", 3)) != std::string_view::npos;
        }

        [[nodiscard]] std::expected<void, bo::PluginError> validateText(const std::string_view text, const bool allowEmpty)
        {
            if (text.empty() && !allowEmpty) return invalid("Text to replace cannot be empty.");
            if (text.size() > HistoryRewritePlanBuilder::kMaxTextBytes) return invalid("Text is too long (4096 bytes at most).");
            if (hasLineBreakOrNul(text)) return invalid("Text cannot contain line breaks.");
            return {};
        }

        [[nodiscard]] std::expected<void, bo::PluginError> validatePatterns(const std::vector<bo::PathPattern>& patterns)
        {
            if (patterns.empty()) return invalid("Choose at least one path.");
            if (patterns.size() > HistoryRewritePlanBuilder::kMaxEntriesPerOperation) return invalid("Too many paths in one operation.");
            for (const auto& p : patterns)
            {
                if (auto ok = HistoryRewritePlanBuilder::validatePath(p.pattern); !ok) return ok;
            }
            return {};
        }

        [[nodiscard]] std::expected<void, bo::PluginError> validateReplacements(const std::vector<bo::TextReplacement>& replacements)
        {
            if (replacements.empty()) return invalid("Choose at least one text to replace.");
            if (replacements.size() > HistoryRewritePlanBuilder::kMaxEntriesPerOperation) return invalid("Too many texts to replace.");
            for (const auto& r : replacements)
            {
                if (auto v = validateText(r.literal, false); !v) return v;
                if (auto v = validateText(r.replacement, true); !v) return v;
                if (r.replacement.find("==>") != std::string::npos) return invalid("Replacement cannot contain '==>'.");
            }
            return {};
        }

        [[nodiscard]] std::string replacementsFile(const std::vector<bo::TextReplacement>& replacements)
        {
            std::string content;
            for (const auto& r : replacements)
            {
                content.append("literal:");
                content.append(r.literal);
                content.append("==>");
                content.append(r.replacement.empty() ? std::string(bo::kDefaultTextReplacement) : r.replacement);
                content.push_back('\n');
            }
            return content;
        }

        /// A mailmap name or email: one line, none of the characters the mailmap syntax uses.
        [[nodiscard]] std::expected<void, bo::PluginError> validateIdentityField(const std::string_view value)
        {
            if (value.size() > 256) return invalid("Names and emails are limited to 256 characters.");
            if (hasLineBreakOrNul(value) || value.find_first_of("<>#") != std::string_view::npos)
                return invalid("Names and emails cannot contain '<', '>', '#' or line breaks.");
            return {};
        }

        /// A tag name prefix (may be empty): no characters git refuses in ref names.
        [[nodiscard]] std::expected<void, bo::PluginError> validateTagPrefix(const std::string_view prefix)
        {
            if (prefix.size() > 200) return invalid("Tag prefix is too long.");
            for (const char c : prefix)
            {
                const auto u = static_cast<unsigned char>(c);
                if (u < 0x20 || u == 0x7F || c == ' ' || c == '~' || c == '^' || c == ':' || c == '?' || c == '*'
                    || c == '[' || c == '\\')
                {
                    return invalid("Tag prefix contains a character not allowed in tag names.");
                }
            }
            if (prefix.find("..") != std::string_view::npos || prefix.find("@{") != std::string_view::npos
                || prefix.starts_with('/') || prefix.starts_with('-') || prefix.starts_with('.'))
            {
                return invalid("Tag prefix contains a character not allowed in tag names.");
            }
            return {};
        }

        [[nodiscard]] std::expected<void, bo::PluginError> validateDirectory(const std::string_view directory)
        {
            if (auto v = HistoryRewritePlanBuilder::validatePath(directory); !v) return v;
            if (directory.find(':') != std::string_view::npos) return invalid("Renamed paths cannot contain ':'.");
            return {};
        }

        [[nodiscard]] std::string pathsFile(const std::vector<bo::PathPattern>& patterns)
        {
            std::string content;
            for (const auto& p : patterns)
            {
                // An explicit prefix on every line: a path starting with '#', "regex:" or "glob:" stays literal.
                content.append(p.kind == bo::PathMatchKind::Glob ? "glob:" : "literal:");
                content.append(p.pattern);
                content.push_back('\n');
            }
            return content;
        }
    } // namespace

    std::expected<void, bo::PluginError> HistoryRewritePlanBuilder::validatePath(const std::string_view path,
                                                                                const bool allowEmpty)
    {
        if (path.empty())
        {
            if (allowEmpty) return {};
            return invalid("Path cannot be empty.");
        }
        if (path.size() > kMaxTextBytes) return invalid("Path is too long.");
        if (hasLineBreakOrNul(path)) return invalid("Path cannot contain line breaks.");
        if (path.find("==>") != std::string_view::npos) return invalid("Path cannot contain '==>'.");
        if (path.find('\\') != std::string_view::npos) return invalid("Use '/' as the path separator.");
        if (path.front() == '/') return invalid("Path must be relative to the repository root.");
        if (path.size() >= 2 && path[1] == ':') return invalid("Path must be relative to the repository root.");

        std::size_t start = 0;
        while (start <= path.size())
        {
            const std::size_t slash = path.find('/', start);
            const std::string_view part = path.substr(start, slash == std::string_view::npos ? path.size() - start : slash - start);
            if (part == "." || part == "..") return invalid("Path cannot contain '.' or '..' components.");
            if (part == ".git") return invalid("Path cannot name the .git directory.");
            if (slash == std::string_view::npos) break;
            start = slash + 1;
        }
        return {};
    }

    std::expected<void, bo::PluginError> HistoryRewritePlanBuilder::validate(const bo::RewritePlan& plan)
    {
        if (plan.operations.empty()) return invalid("The rewrite plan is empty.");
        if (plan.operations.size() > kMaxOperations) return invalid("The rewrite plan has too many operations.");

        int pathSelections = 0;
        int identityRewrites = 0;
        int tagRenames = 0;
        for (const auto& operation : plan.operations)
        {
            auto ok = std::visit(
                [&pathSelections, &identityRewrites, &tagRenames](const auto& op) -> std::expected<void, bo::PluginError>
                {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, bo::RemovePaths> || std::is_same_v<T, bo::KeepOnlyPaths>)
                    {
                        ++pathSelections;
                        return validatePatterns(op.patterns);
                    }
                    else if constexpr (std::is_same_v<T, bo::StripBlobsBiggerThan>)
                    {
                        constexpr std::uint64_t kMax = 1ULL << 40; // 1 TiB
                        if (op.bytes == 0 || op.bytes > kMax) return invalid("Blob size limit must be between 1 byte and 1 TiB.");
                        return {};
                    }
                    else if constexpr (std::is_same_v<T, bo::ReplaceText> || std::is_same_v<T, bo::ReplaceMessageText>)
                    {
                        return validateReplacements(op.replacements);
                    }
                    else if constexpr (std::is_same_v<T, bo::RewriteIdentities>)
                    {
                        ++identityRewrites;
                        if (op.mappings.empty()) return invalid("Choose at least one identity to rewrite.");
                        if (op.mappings.size() > kMaxEntriesPerOperation) return invalid("Too many identities to rewrite.");
                        for (const auto& m : op.mappings)
                        {
                            for (const auto* field : {&m.oldName, &m.oldEmail, &m.newName, &m.newEmail})
                            {
                                if (auto v = validateIdentityField(*field); !v) return v;
                            }
                            if (core::trim(m.oldEmail).empty()) return invalid("The current email of an identity is required.");
                            if (core::trim(m.newName).empty() && core::trim(m.newEmail).empty())
                                return invalid("Enter the new name or the new email.");
                        }
                        return {};
                    }
                    else if constexpr (std::is_same_v<T, bo::ExtractSubdirectory>)
                    {
                        ++pathSelections;
                        return validateDirectory(op.directory);
                    }
                    else if constexpr (std::is_same_v<T, bo::MoveToSubdirectory>)
                    {
                        return validateDirectory(op.directory);
                    }
                    else if constexpr (std::is_same_v<T, bo::RenameTags>)
                    {
                        ++tagRenames;
                        if (auto v = validateTagPrefix(op.oldPrefix); !v) return v;
                        if (auto v = validateTagPrefix(op.newPrefix); !v) return v;
                        if (op.oldPrefix == op.newPrefix) return invalid("The new tag prefix is the same as the old one.");
                        return {};
                    }
                    else if constexpr (std::is_same_v<T, bo::RenamePath>)
                    {
                        if (auto v = validatePath(op.from); !v) return v;
                        if (auto v = validatePath(op.to, true); !v) return v;
                        if (op.from.find(':') != std::string::npos || op.to.find(':') != std::string::npos)
                            return invalid("Renamed paths cannot contain ':'.");
                        if (op.to.empty() && !op.from.ends_with('/'))
                            return invalid("Only a directory can be moved to the repository root.");
                        if (!op.to.empty() && op.from.ends_with('/') != op.to.ends_with('/'))
                            return invalid("Rename a directory to a directory: both paths must end with '/'.");
                        if (op.from == op.to) return invalid("The new path is the same as the old one.");
                        return {};
                    }
                    else
                    {
                        return {};
                    }
                },
                operation);
            if (!ok) return ok;
        }
        if (pathSelections > 1)
        {
            return invalid("A plan can select paths only once: remove paths, keep only paths or extract a folder.");
        }
        if (identityRewrites > 1) return invalid("A plan can rewrite identities only once.");
        if (tagRenames > 1) return invalid("A plan can rename tags only once.");
        return {};
    }

    std::expected<FilterRepoInvocation, bo::PluginError>
    HistoryRewritePlanBuilder::build(const bo::RewritePlan& plan, const std::filesystem::path& argumentDirectory)
    {
        if (auto ok = validate(plan); !ok) return std::unexpected(ok.error());

        FilterRepoInvocation invocation;
        invocation.arguments.emplace_back("--force");

        const auto fileArg = [&](std::string fileName) { return core::pathToUtf8(argumentDirectory / core::utf8ToPath(fileName)); };
        std::vector<std::string> renames;
        std::vector<std::string> nests;
        int replaceFiles = 0;
        int messageFiles = 0;

        for (const auto& operation : plan.operations)
        {
            std::visit(
                [&](const auto& op)
                {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, bo::RemovePaths>)
                    {
                        invocation.files.push_back({"paths-remove.txt", pathsFile(op.patterns), false});
                        invocation.arguments.insert(invocation.arguments.end(),
                                                    {"--invert-paths", "--paths-from-file", fileArg("paths-remove.txt")});
                    }
                    else if constexpr (std::is_same_v<T, bo::KeepOnlyPaths>)
                    {
                        invocation.files.push_back({"paths-keep.txt", pathsFile(op.patterns), false});
                        invocation.arguments.insert(invocation.arguments.end(),
                                                    {"--paths-from-file", fileArg("paths-keep.txt")});
                    }
                    else if constexpr (std::is_same_v<T, bo::StripBlobsBiggerThan>)
                    {
                        invocation.arguments.insert(invocation.arguments.end(),
                                                    {"--strip-blobs-bigger-than", std::to_string(op.bytes)});
                    }
                    else if constexpr (std::is_same_v<T, bo::ReplaceText>)
                    {
                        const std::string name = "replace-text-" + std::to_string(++replaceFiles) + ".txt";
                        invocation.files.push_back({name, replacementsFile(op.replacements), true});
                        invocation.arguments.insert(invocation.arguments.end(), {"--replace-text", fileArg(name)});
                    }
                    else if constexpr (std::is_same_v<T, bo::ReplaceMessageText>)
                    {
                        const std::string name = "replace-message-" + std::to_string(++messageFiles) + ".txt";
                        invocation.files.push_back({name, replacementsFile(op.replacements), true});
                        invocation.arguments.insert(invocation.arguments.end(), {"--replace-message", fileArg(name)});
                    }
                    else if constexpr (std::is_same_v<T, bo::RewriteIdentities>)
                    {
                        // "New Name <new@x> Old Name <old@x>": an empty new field keeps the old value.
                        std::string content;
                        for (const auto& m : op.mappings)
                        {
                            content.append(core::trim(m.newName));
                            content.append(" <").append(core::trim(m.newEmail)).append("> ");
                            if (!core::trim(m.oldName).empty()) content.append(core::trim(m.oldName)).push_back(' ');
                            content.append("<").append(core::trim(m.oldEmail)).append(">\n");
                        }
                        invocation.files.push_back({"mailmap.txt", std::move(content), false});
                        invocation.arguments.insert(invocation.arguments.end(), {"--mailmap", fileArg("mailmap.txt")});
                    }
                    else if constexpr (std::is_same_v<T, bo::ExtractSubdirectory>)
                    {
                        // `=` form: a directory starting with '-' is never read as an option.
                        invocation.arguments.push_back("--subdirectory-filter=" + op.directory);
                    }
                    else if constexpr (std::is_same_v<T, bo::MoveToSubdirectory>)
                    {
                        nests.push_back("--to-subdirectory-filter=" + op.directory);
                    }
                    else if constexpr (std::is_same_v<T, bo::RenameTags>)
                    {
                        invocation.arguments.push_back("--tag-rename=" + op.oldPrefix + ":" + op.newPrefix);
                    }
                    else if constexpr (std::is_same_v<T, bo::RenamePath>)
                    {
                        renames.push_back(op.from + ":" + op.to);
                    }
                },
                operation);
        }
        // Renames after the path filters; moving everything into a folder last.
        for (auto& rename : renames) invocation.arguments.push_back("--path-rename=" + std::move(rename));
        for (auto& nest : nests) invocation.arguments.push_back(std::move(nest));
        return invocation;
    }

    std::string HistoryRewritePlanBuilder::describe(const bo::RewriteOperation& operation)
    {
        return std::visit(
            [](const auto& op) -> std::string
            {
                using T = std::decay_t<decltype(op)>;
                const auto listPatterns = [](const std::vector<bo::PathPattern>& patterns)
                {
                    std::string out;
                    for (std::size_t i = 0; i < patterns.size(); ++i)
                    {
                        if (i == 3)
                        {
                            out.append(", +" + std::to_string(patterns.size() - 3));
                            break;
                        }
                        if (i > 0) out.append(", ");
                        out.append(patterns[i].pattern);
                    }
                    return out;
                };
                if constexpr (std::is_same_v<T, bo::RemovePaths>) return "Remove paths: " + listPatterns(op.patterns);
                else if constexpr (std::is_same_v<T, bo::KeepOnlyPaths>) return "Keep only paths: " + listPatterns(op.patterns);
                else if constexpr (std::is_same_v<T, bo::StripBlobsBiggerThan>)
                    return "Strip blobs bigger than " + std::to_string(op.bytes) + " bytes";
                else if constexpr (std::is_same_v<T, bo::ReplaceText>)
                    return "Replace " + std::to_string(op.replacements.size()) + " text(s) in file contents";
                else if constexpr (std::is_same_v<T, bo::RenamePath>)
                    return "Rename " + op.from + " to " + (op.to.empty() ? std::string("(root)") : op.to);
                else if constexpr (std::is_same_v<T, bo::RewriteIdentities>)
                    return "Rewrite " + std::to_string(op.mappings.size()) + " author identities";
                else if constexpr (std::is_same_v<T, bo::ReplaceMessageText>)
                    return "Replace " + std::to_string(op.replacements.size()) + " text(s) in commit messages";
                else if constexpr (std::is_same_v<T, bo::ExtractSubdirectory>)
                    return "Extract folder " + op.directory;
                else if constexpr (std::is_same_v<T, bo::MoveToSubdirectory>)
                    return "Move everything into folder " + op.directory;
                else if constexpr (std::is_same_v<T, bo::RenameTags>)
                    return "Rename tags " + op.oldPrefix + "* to " + op.newPrefix + "*";
                else return "Operation";
            },
            operation);
    }
} // namespace gf::plugins::bl
