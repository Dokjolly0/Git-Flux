#include "core/modules/terminal/bl/git_completion_helpers.hpp"
#include "core/modules/terminal/bl/script_parameter_analyzer.hpp"
#include "core/shared/string_utils.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace gf::terminal::bl::detail
{
    namespace
    {
        [[nodiscard]] bool isScriptInterpreter(const std::string_view cmdLower) noexcept
        {
            return cmdLower == "pwsh" || cmdLower == "pwsh.exe" ||
                   cmdLower == "powershell" || cmdLower == "powershell.exe" ||
                   cmdLower == "bash" || cmdLower == "bash.exe" ||
                   cmdLower == "sh" || cmdLower == "zsh" ||
                   cmdLower == "cmd" || cmdLower == "cmd.exe" ||
                   cmdLower == "py" || cmdLower == "python" || cmdLower == "python3" ||
                   cmdLower == "python.exe" || cmdLower == "python3.exe";
        }

        [[nodiscard]] std::string scriptDetailLabel(const bo::ScriptKind kind)
        {
            switch (kind)
            {
            case bo::ScriptKind::PowerShell: return "Script PowerShell";
            case bo::ScriptKind::Batch: return "Script Batch";
            case bo::ScriptKind::PosixShell: return "Script Shell";
            case bo::ScriptKind::Python: return "Script Python";
            default: return "File";
            }
        }

        [[nodiscard]] std::filesystem::path resolvePathByKind(const std::filesystem::path& workingDir,
                                                            const std::string_view rawToken,
                                                            const bool expectDirectory)
        {
            if (rawToken.empty() || workingDir.empty()) return {};
            std::string normalized(rawToken);
            std::ranges::replace(normalized, '\\', '/');
            const std::filesystem::path rel = gf::core::utf8ToPath(normalized);
            const std::filesystem::path full = rel.is_absolute() ? rel : (workingDir / rel);
            std::error_code ec;
            const bool matched = expectDirectory
                                     ? std::filesystem::is_directory(full, ec)
                                     : std::filesystem::is_regular_file(full, ec);
            if (std::filesystem::exists(full, ec) && matched)
            {
                return full;
            }
            return {};
        }

        [[nodiscard]] std::filesystem::path resolveTokenPath(const std::filesystem::path& workingDir,
                                                             const std::string_view rawToken)
        {
            return resolvePathByKind(workingDir, rawToken, false);
        }

        [[nodiscard]] const bo::ScriptParamSpec* findMatchingScriptParam(const bo::ScriptMetadata& meta,
                                                                         const std::string_view token)
        {
            if (token.empty()) return nullptr;
            const std::string tokLow = toLower(token);
            for (const auto& p : meta.params)
            {
                if (toLower(p.name) == tokLow) return &p;
                for (const auto& a : p.aliases)
                {
                    if (toLower(a) == tokLow) return &p;
                }
            }
            return nullptr;
        }

        void addScriptParamCompletions(const bo::ScriptMetadata& meta,
                                       const std::string_view prefix,
                                       const std::string_view prevToken,
                                       const std::unordered_set<std::string>& usedCanonicalLower,
                                       const bool hasExistingArgs,
                                       std::vector<bo::CompletionItem>& out,
                                       std::unordered_set<std::string>& seen,
                                       bool& outPrevExpectsValue)
        {
            outPrevExpectsValue = false;

            // 1. Check if the previous token is a parameter that expects a value
            if (const auto* prevParam = findMatchingScriptParam(meta, prevToken);
                prevParam && prevParam->takesValue)
            {
                outPrevExpectsValue = true;
                if (!prevParam->allowedValues.empty())
                {
                    for (const auto& val : prevParam->allowedValues)
                    {
                        if (!prefix.empty() && !startsWithCaseInsensitive(val, prefix)) continue;
                        if (!seen.insert(val).second) continue;
                        out.push_back(bo::CompletionItem{
                            .insertText = val,
                            .displayText = val,
                            .detail = prevParam->description.empty()
                                          ? ("Value for " + prevParam->name)
                                          : prevParam->description,
                            .categoryLabel = "value",
                            .kind = bo::CompletionItemKind::GitFlag,
                            .matchStart = 0,
                            .matchLength = prefix.size(),
                            .appendSpace = true,
                            .score = 720
                        });
                    }
                }
                return;
            }

            // 2. When activePrefix is empty, place an explicit top row so the user clearly sees
            //    that pressing Enter runs the script instead of selecting the first flag.
            if (prefix.empty())
            {
                out.push_back(bo::CompletionItem{
                    .insertText = "",
                    .displayText = hasExistingArgs ? "Run script" : "Run without parameters",
                    .detail = hasExistingArgs
                                  ? "Press Enter to run with the selected parameters"
                                  : "Press Enter to start with the default values",
                    .categoryLabel = "run",
                    .kind = bo::CompletionItemKind::ExecuteAction,
                    .matchStart = 0,
                    .matchLength = 0,
                    .appendSpace = false,
                    .score = 2000
                });
            }

            // 3. Suggest all remaining (unused) script parameters and matching aliases
            const std::string badge(bo::scriptKindBadge(meta.kind));
            auto pushFlag = [&](const std::string& flag,
                                const std::string& valueHint,
                                const std::string& desc,
                                const int score)
            {
                if (flag.empty()) return;
                if (!prefix.empty() && !startsWithCaseInsensitive(flag, prefix)) return;
                if (!seen.insert(toLower(flag)).second) return;

                std::string display = flag;
                if (!valueHint.empty())
                {
                    display.push_back(' ');
                    display.append(valueHint);
                }

                out.push_back(bo::CompletionItem{
                    .insertText = flag,
                    .displayText = std::move(display),
                    .detail = desc.empty() ? ("Parameter " + badge) : desc,
                    .categoryLabel = "param",
                    .kind = bo::CompletionItemKind::GitFlag,
                    .matchStart = 0,
                    .matchLength = prefix.size(),
                    .appendSpace = true,
                    .score = score
                });
            };

            for (const auto& p : meta.params)
            {
                if (usedCanonicalLower.contains(toLower(p.name)))
                {
                    continue;
                }

                std::string desc = p.description;
                if (!p.aliases.empty())
                {
                    std::string aliasStr;
                    for (std::size_t i = 0; i < p.aliases.size(); ++i)
                    {
                        if (i > 0) aliasStr += ", ";
                        aliasStr += p.aliases[i];
                    }
                    if (desc.empty())
                    {
                        desc = "Alias: " + aliasStr;
                    }
                    else
                    {
                        desc = "[" + aliasStr + "] " + desc;
                    }
                }

                pushFlag(p.name, p.valueHint, desc, 660);

                if (!prefix.empty())
                {
                    for (const auto& alias : p.aliases)
                    {
                        if (startsWithCaseInsensitive(alias, prefix))
                        {
                            const std::string aliasDesc = p.name + (p.description.empty() ? "" : (" — " + p.description));
                            pushFlag(alias, p.valueHint, aliasDesc, 640);
                        }
                    }
                }
            }
        }
    } // namespace

    std::string toLower(const std::string_view sv)
    {
        return core::toLowerAscii(sv);
    }

    void sortCompletionItems(std::vector<bo::CompletionItem>& items)
    {
        std::ranges::stable_sort(items, [](const bo::CompletionItem& a, const bo::CompletionItem& b)
        {
            if (a.score != b.score) return a.score > b.score;
            return a.displayText < b.displayText;
        });
    }

    bool startsWithCaseInsensitive(const std::string_view text, const std::string_view prefix) noexcept
    {
        if (prefix.size() > text.size()) return false;
        for (std::size_t i = 0; i < prefix.size(); ++i)
        {
            if (std::tolower(static_cast<unsigned char>(text[i])) !=
                std::tolower(static_cast<unsigned char>(prefix[i])))
            {
                return false;
            }
        }
        return true;
    }

    std::size_t findCaseInsensitive(const std::string_view text, const std::string_view needle)
    {
        if (needle.empty()) return 0;
        const std::string lt = toLower(text);
        const std::string ln = toLower(needle);
        return lt.find(ln);
    }

    void addFilesystemCompletions(const std::filesystem::path& workingDir,
                                  const std::string_view prefix,
                                  const bool directoriesOnly,
                                  std::vector<bo::CompletionItem>& out,
                                  std::unordered_set<std::string>& seen,
                                  const int baseScore,
                                  const bo::TargetOs targetOs)
    {
        if (workingDir.empty()) return;

        std::error_code ec;
        if (!std::filesystem::exists(workingDir, ec) || !std::filesystem::is_directory(workingDir, ec))
        {
            return;
        }

        const bool useBackslash = (prefix.find('\\') != std::string_view::npos);
        std::string normalized(prefix);
        std::ranges::replace(normalized, '\\', '/');

        std::string dirPrefix;
        std::string leafPrefix = normalized;
        if (const std::size_t slash = normalized.rfind('/'); slash != std::string::npos)
        {
            dirPrefix = normalized.substr(0, slash + 1);
            leafPrefix = normalized.substr(slash + 1);
        }

        std::filesystem::path searchDir = workingDir;
        if (!dirPrefix.empty())
        {
            const std::filesystem::path rel = gf::core::utf8ToPath(dirPrefix);
            searchDir = rel.is_absolute() ? rel : (workingDir / rel);
        }

        if (!std::filesystem::exists(searchDir, ec) || !std::filesystem::is_directory(searchDir, ec))
        {
            return;
        }

        constexpr std::size_t kMaxEntries = 80;
        std::size_t added = 0;

        // Explicit increment(ec): the range-for operator++ throws on I/O errors (network share, folder removed
        // while listing), and this runs on a background thread
        std::filesystem::directory_iterator it(searchDir, std::filesystem::directory_options::skip_permission_denied,
                                               ec);
        for (; !ec && it != std::filesystem::directory_iterator{}; it.increment(ec))
        {
            const auto& entry = *it;
            if (added >= kMaxEntries) break;

            const std::string name = gf::core::pathToUtf8(entry.path().filename());
            if (name == ".git") continue;
            if (leafPrefix.empty() && !name.empty() && name.front() == '.') continue;

            const bool isDir = entry.is_directory(ec);
            if (directoriesOnly && !isDir) continue;

            if (!leafPrefix.empty() && !startsWithCaseInsensitive(name, leafPrefix))
            {
                continue;
            }

            std::string candidate = dirPrefix + name;
            if (isDir)
            {
                candidate.push_back('/');
            }
            if (useBackslash)
            {
                std::ranges::replace(candidate, '/', '\\');
            }

            if (!seen.insert(candidate).second) continue;

            std::string insertText = candidate;
            if (insertText.find(' ') != std::string::npos)
            {
                insertText = "\"" + insertText + "\"";
            }

            std::string detail = isDir ? "Directory" : "File";
            std::string categoryLabel = isDir ? "dir" : "file";
            int score = baseScore + (isDir ? 5 : 0);

            if (!isDir)
            {
                const auto sKind = ScriptParameterAnalyzer::detectScriptKind(entry.path());
                if (sKind != bo::ScriptKind::Unknown)
                {
                    categoryLabel = std::string(bo::scriptKindBadge(sKind));
                    detail = scriptDetailLabel(sKind);
                    if (bo::isScriptNativeToOs(sKind, targetOs))
                    {
                        score += 12;
                    }
                    else
                    {
                        score -= 5;
                    }
                }
            }

            out.push_back(bo::CompletionItem{
                .insertText = std::move(insertText),
                .displayText = candidate,
                .detail = std::move(detail),
                .categoryLabel = std::move(categoryLabel),
                .kind = bo::CompletionItemKind::FilePath,
                .matchStart = dirPrefix.size(),
                .matchLength = leafPrefix.size(),
                .appendSpace = !isDir,
                .score = score
            });
            ++added;
        }
    }

    void addOptionCompletions(const std::vector<bo::GitOptionSpec>& options,
                              const std::string_view prefix,
                              std::vector<bo::CompletionItem>& out)
    {
        const bool onlyLong = prefix.starts_with("--");
        const bool isSingleDash = (prefix == "-");

        std::unordered_set<std::string> seen;

        auto tryAdd = [&](const std::string& flag,
                          const std::string& valueHint,
                          const std::string& desc,
                          const bool takesValue,
                          const int bonusScore)
        {
            if (flag.empty()) return;
            if (!startsWithCaseInsensitive(flag, prefix)) return;
            if (!seen.insert(flag).second) return;

            std::string display = flag;
            if (!valueHint.empty())
            {
                if (valueHint.front() != '=' && valueHint.front() != '[')
                {
                    display.push_back(' ');
                }
                display.append(valueHint);
            }

            std::string insert = flag;
            bool appendSpace = true;
            if (takesValue && !valueHint.empty() && valueHint.front() == '=')
            {
                insert.push_back('=');
                appendSpace = false;
            }

            out.push_back(bo::CompletionItem{
                .insertText = std::move(insert),
                .displayText = std::move(display),
                .detail = desc,
                .categoryLabel = "flag",
                .kind = bo::CompletionItemKind::GitFlag,
                .matchStart = 0,
                .matchLength = prefix.size(),
                .appendSpace = appendSpace,
                .score = 400 + bonusScore
            });
        };

        for (const auto& opt : options)
        {
            if (!onlyLong && !opt.shortFlag.empty())
            {
                std::string desc = opt.description;
                if (!opt.longFlag.empty())
                {
                    desc = opt.longFlag + (desc.empty() ? "" : (" — " + desc));
                }
                tryAdd(opt.shortFlag, opt.valueHint, desc, opt.takesValue, 20);
            }

            if (!opt.longFlag.empty())
            {
                if (isSingleDash || onlyLong || startsWithCaseInsensitive(opt.longFlag, prefix))
                {
                    tryAdd(opt.longFlag, opt.valueHint, opt.description, opt.takesValue, 10);
                }
                if (opt.isNegatable && opt.longFlag.size() > 2)
                {
                    const std::string negFlag = "--no-" + opt.longFlag.substr(2);
                    if (startsWithCaseInsensitive(negFlag, prefix))
                    {
                        tryAdd(negFlag, "",
                               opt.description.empty() ? "Negated option" : ("No: " + opt.description),
                               false, 0);
                    }
                }
            }
        }
    }

    void addCommandListCompletions(const std::vector<bo::GitCommandSpec>& commands,
                                   const std::string_view prefix,
                                   const bo::CompletionItemKind defaultKind,
                                   std::vector<bo::CompletionItem>& out)
    {
        std::vector<bo::CompletionItem> prefixMatches;
        std::vector<bo::CompletionItem> substringMatches;

        for (const auto& cmd : commands)
        {
            const int catPrio = bo::categoryPriority(cmd.category);
            const bo::CompletionItemKind kind =
                (cmd.category == bo::GitCommandCategory::Alias) ? bo::CompletionItemKind::GitAlias : defaultKind;
            const std::string badge(bo::categoryBadgeLabel(cmd.category));

            if (prefix.empty() || startsWithCaseInsensitive(cmd.name, prefix))
            {
                const int exactBonus = (!prefix.empty() && cmd.name.size() == prefix.size()) ? 50 : 0;
                prefixMatches.push_back(bo::CompletionItem{
                    .insertText = cmd.name,
                    .displayText = cmd.name,
                    .detail = cmd.description,
                    .categoryLabel = badge,
                    .kind = kind,
                    .matchStart = 0,
                    .matchLength = prefix.size(),
                    .appendSpace = true,
                    .score = 1000 - catPrio * 40 + exactBonus
                });
            }
            else if (!prefix.empty())
            {
                if (const std::size_t idx = findCaseInsensitive(cmd.name, prefix); idx != std::string::npos)
                {
                    substringMatches.push_back(bo::CompletionItem{
                        .insertText = cmd.name,
                        .displayText = cmd.name,
                        .detail = cmd.description,
                        .categoryLabel = badge,
                        .kind = kind,
                        .matchStart = idx,
                        .matchLength = prefix.size(),
                        .appendSpace = true,
                        .score = 300 - catPrio * 20
                    });
                }
            }
        }

        auto& chosen = !prefixMatches.empty() ? prefixMatches : substringMatches;
        out.insert(out.end(), std::make_move_iterator(chosen.begin()), std::make_move_iterator(chosen.end()));
    }

    void completeInitialCommandToken(const ActiveSegment& seg,
                                     const std::filesystem::path& workingDir,
                                     const bo::TargetOs targetOs,
                                     const bo::TerminalShellKind shellKind,
                                     const ShellCommandCatalog* shellCatalog,
                                     bo::CompletionResult& result,
                                     const std::string_view excludeCommand)
    {
        std::unordered_set<std::string> seen;
        std::unordered_set<std::string> seenLower;

        const bool looksLikePath = !seg.activePrefix.empty() &&
            (seg.activePrefix.front() == '.' ||
             seg.activePrefix.find('/') != std::string::npos ||
             seg.activePrefix.find('\\') != std::string::npos);

        const std::string excludeLower = toLower(excludeCommand);
        const std::string prefixLower = toLower(seg.activePrefix);

        if (!looksLikePath)
        {
            const auto curated = ShellCommandCatalog::curatedCommandsFor(shellKind, targetOs);
            for (const auto& cmd : curated)
            {
                const std::string nameLower = toLower(cmd.name);
                if (!excludeLower.empty() && nameLower == excludeLower) continue;

                std::size_t matchStart = 0;
                std::size_t matchLen = 0;
                int bonus = 0;
                if (seg.activePrefix.empty())
                {
                    matchStart = 0;
                    matchLen = 0;
                }
                else if (startsWithCaseInsensitive(cmd.name, seg.activePrefix))
                {
                    matchStart = 0;
                    matchLen = seg.activePrefix.size();
                    bonus = (nameLower == prefixLower) ? 60 : 20;
                }
                else if (const std::size_t subPos = findCaseInsensitive(cmd.name, seg.activePrefix);
                         subPos != std::string::npos)
                {
                    matchStart = subPos;
                    matchLen = seg.activePrefix.size();
                    bonus = -120;
                }
                else
                {
                    continue;
                }

                if (!seenLower.insert(nameLower).second) continue;
                seen.emplace(cmd.name);

                result.items.push_back(bo::CompletionItem{
                    .insertText = std::string(cmd.name),
                    .displayText = std::string(cmd.name),
                    .detail = std::string(cmd.detail),
                    .categoryLabel = std::string(cmd.badge),
                    .kind = bo::CompletionItemKind::ShellBuiltin,
                    .matchStart = matchStart,
                    .matchLength = matchLen,
                    .appendSpace = cmd.appendSpace,
                    .score = cmd.score + bonus
                });
            }

            // Append matching executables discovered asynchronously in absolute PATH directories.
            // Only queried when the user has started typing a prefix so Ctrl+Space on an empty prompt
            // stays focused on builtins, curated shell commands, and local scripts.
            if (!seg.activePrefix.empty())
            {
                const ShellCommandCatalog& cat = shellCatalog ? *shellCatalog : ShellCommandCatalog::instance();
                const auto pathExes = cat.pathExecutables();
                constexpr std::size_t kMaxPathMatches = 40;
                std::vector<bo::CompletionItem> pathMatches;
                pathMatches.reserve(std::min<std::size_t>(pathExes.size(), kMaxPathMatches + 4));

                for (const auto& exe : pathExes)
                {
                    if (!startsWithCaseInsensitive(exe, seg.activePrefix)) continue;
                    const std::string exeLower = toLower(exe);
                    if (!excludeLower.empty() && exeLower == excludeLower) continue;
                    if (!seenLower.insert(exeLower).second) continue;
                    seen.insert(exe);

                    const bool exact = (exeLower == prefixLower);
                    pathMatches.push_back(bo::CompletionItem{
                        .insertText = exe,
                        .displayText = exe,
                        .detail = "Executable in PATH",
                        .categoryLabel = "path",
                        .kind = bo::CompletionItemKind::ShellBuiltin,
                        .matchStart = 0,
                        .matchLength = seg.activePrefix.size(),
                        .appendSpace = true,
                        .score = exact ? 480 : 420
                    });
                }

                // Always keep exact matches before applying the cap so Smart Enter executes exact commands.
                sortCompletionItems(pathMatches);
                if (pathMatches.size() > kMaxPathMatches)
                {
                    pathMatches.resize(kMaxPathMatches);
                }
                for (auto& item : pathMatches)
                {
                    result.items.push_back(std::move(item));
                }
            }
        }

        addFilesystemCompletions(workingDir, seg.activePrefix, false, result.items, seen, 500, targetOs);
        sortCompletionItems(result.items);
    }

    void completeNonGitCommandArgs(const ActiveSegment& seg,
                                   const std::string& cmd0,
                                   const std::filesystem::path& workingDir,
                                   const bool explicitTrigger,
                                   const bo::TargetOs targetOs,
                                   bo::CompletionResult& result)
    {
        std::unordered_set<std::string> seen;
        std::filesystem::path scriptPath;
        std::size_t scriptTokenIdx = std::string::npos;

        if (const auto direct = resolveTokenPath(workingDir, seg.tokens[0].value); !direct.empty())
        {
            scriptPath = direct;
            scriptTokenIdx = 0;
        }
        else if (isScriptInterpreter(cmd0))
        {
            for (std::size_t i = 1; i < seg.activeTokenIndex; ++i)
            {
                if (seg.tokens[i].value.starts_with('-')) continue;
                if (const auto resolved = resolveTokenPath(workingDir, seg.tokens[i].value); !resolved.empty())
                {
                    scriptPath = resolved;
                    scriptTokenIdx = i;
                    break;
                }
            }
        }

        bool inParameterizedScript = false;
        bool prevExpectsValue = false;
        if (!scriptPath.empty())
        {
            const auto meta = ScriptParameterAnalyzer::analyzeFileCached(scriptPath);
            if (!meta.params.empty())
            {
                inParameterizedScript = true;
                const bool hasExistingArgs = (seg.activeTokenIndex > scriptTokenIdx + 1);
                const std::string_view prevTok = hasExistingArgs
                    ? std::string_view(seg.tokens[seg.activeTokenIndex - 1].value)
                    : std::string_view{};

                std::unordered_set<std::string> usedCanonicalLower;
                for (std::size_t i = scriptTokenIdx + 1; i < seg.activeTokenIndex; ++i)
                {
                    if (const auto* matched = findMatchingScriptParam(meta, seg.tokens[i].value))
                    {
                        usedCanonicalLower.insert(toLower(matched->name));
                    }
                }

                addScriptParamCompletions(meta, seg.activePrefix, prevTok, usedCanonicalLower,
                                          hasExistingArgs, result.items, seen, prevExpectsValue);
            }
        }

        const bool onlyFlagPrefix = !seg.activePrefix.empty() && seg.activePrefix.front() == '-';
        const bool looksLikePathPrefix = !seg.activePrefix.empty() &&
                                         (seg.activePrefix.find('/') != std::string::npos ||
                                          seg.activePrefix.find('\\') != std::string::npos ||
                                          seg.activePrefix.front() == '.');
        const bool isCdFirstArg = (cmd0 == "cd" && seg.activeTokenIndex == 1);
        const bool shouldSuggestFs = inParameterizedScript
            ? (!onlyFlagPrefix &&
               ((prevExpectsValue && result.items.empty() &&
                 (explicitTrigger || !seg.activePrefix.empty())) ||
                looksLikePathPrefix))
            : (!onlyFlagPrefix &&
               (isCdFirstArg ||
                (cmd0 != "cd" && (explicitTrigger || !seg.activePrefix.empty()))));

        if (shouldSuggestFs)
        {
            addFilesystemCompletions(workingDir, seg.activePrefix, cmd0 == "cd", result.items, seen, 500, targetOs);

            if (!inParameterizedScript && !seg.activePrefix.empty() && !result.items.empty())
            {
                const bool isExistingDir = !resolvePathByKind(workingDir, seg.activePrefix, true).empty();
                const bool isExistingFile = (cmd0 != "cd") && !resolveTokenPath(workingDir, seg.activePrefix).empty();
                if (isExistingDir || isExistingFile)
                {
                    result.items.push_back(bo::CompletionItem{
                        .insertText = "",
                        .displayText = "Run command",
                        .detail = (cmd0 == "cd")
                            ? ("Press Enter to open \"" + seg.activePrefix + "\"")
                            : ("Press Enter to run with \"" + seg.activePrefix + "\""),
                        .categoryLabel = "run",
                        .kind = bo::CompletionItemKind::ExecuteAction,
                        .matchStart = 0,
                        .matchLength = 0,
                        .appendSpace = false,
                        .score = 2000
                    });
                }
            }
        }

        sortCompletionItems(result.items);
    }
} // namespace gf::terminal::bl::detail
