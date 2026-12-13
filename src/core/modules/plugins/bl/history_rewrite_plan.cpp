#include "core/modules/plugins/bl/history_rewrite_plan.hpp"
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
        for (const auto& operation : plan.operations)
        {
            auto ok = std::visit(
                [&pathSelections](const auto& op) -> std::expected<void, bo::PluginError>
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
                    else if constexpr (std::is_same_v<T, bo::ReplaceText>)
                    {
                        if (op.replacements.empty()) return invalid("Choose at least one text to replace.");
                        if (op.replacements.size() > kMaxEntriesPerOperation) return invalid("Too many texts to replace.");
                        for (const auto& r : op.replacements)
                        {
                            if (auto v = validateText(r.literal, false); !v) return v;
                            if (auto v = validateText(r.replacement, true); !v) return v;
                            if (r.replacement.find("==>") != std::string::npos) return invalid("Replacement cannot contain '==>'.");
                        }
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
            return invalid("Only one 'remove paths' or 'keep only paths' operation can be part of a plan.");
        }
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
        int replaceFiles = 0;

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
                        std::string content;
                        for (const auto& r : op.replacements)
                        {
                            content.append("literal:");
                            content.append(r.literal);
                            content.append("==>");
                            content.append(r.replacement.empty() ? std::string(bo::kDefaultTextReplacement) : r.replacement);
                            content.push_back('\n');
                        }
                        const std::string name = "replace-text-" + std::to_string(++replaceFiles) + ".txt";
                        invocation.files.push_back({name, std::move(content), true});
                        invocation.arguments.insert(invocation.arguments.end(), {"--replace-text", fileArg(name)});
                    }
                    else if constexpr (std::is_same_v<T, bo::RenamePath>)
                    {
                        renames.push_back(op.from + ":" + op.to);
                    }
                },
                operation);
        }
        for (auto& rename : renames)
        {
            invocation.arguments.emplace_back("--path-rename");
            invocation.arguments.push_back(std::move(rename));
        }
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
                else return "Operation";
            },
            operation);
    }
} // namespace gf::plugins::bl
