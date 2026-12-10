#include "core/modules/terminal/bl/git_completion_engine.hpp"
#include "core/modules/terminal/bl/command_line_tokenizer.hpp"
#include "core/modules/terminal/bl/git_completion_helpers.hpp"

#include <algorithm>
#include <unordered_set>

namespace gf::terminal::bl
{
    namespace
    {
        using namespace detail;

        [[nodiscard]] bool globalOptionTakesSeparateArg(const std::string_view tok) noexcept
        {
            return tok == "-C" || tok == "-c" || tok == "--git-dir" ||
                   tok == "--work-tree" || tok == "--namespace" || tok == "--config-env";
        }

        [[nodiscard]] bool isRemoteCommand(const std::string_view cmd) noexcept
        {
            return cmd == "push" || cmd == "pull" || cmd == "fetch" || cmd == "ls-remote";
        }

        [[nodiscard]] bool isBranchRefCommand(const std::string_view cmd) noexcept
        {
            return cmd == "checkout" || cmd == "switch" || cmd == "merge" || cmd == "rebase" ||
                   cmd == "branch" || cmd == "reset" || cmd == "diff" || cmd == "log" ||
                   cmd == "show" || cmd == "cherry-pick" || cmd == "revert" || cmd == "tag" ||
                   cmd == "describe" || cmd == "shortlog" || cmd == "range-diff" ||
                   cmd == "rev-parse" || cmd == "rev-list" || cmd == "merge-base" ||
                   cmd == "cherry" || cmd == "archive";
        }

        [[nodiscard]] bool isFileCommand(const std::string_view cmd) noexcept
        {
            return cmd == "add" || cmd == "restore" || cmd == "rm" || cmd == "mv" ||
                   cmd == "blame" || cmd == "diff" || cmd == "checkout" || cmd == "reset" ||
                   cmd == "log" || cmd == "check-ignore" || cmd == "check-attr" || cmd == "grep";
        }

        void addBranchAndRefCompletions(const bo::RepoCompletionSnapshot& snap,
                                        const std::string_view prefix,
                                        std::vector<bo::CompletionItem>& out,
                                        std::unordered_set<std::string>& seen,
                                        const bool includeRemoteBranches = true,
                                        const bool includeTagsAndCommits = true)
        {
            auto matchAndPush = [&](const std::string& val,
                                    const std::string& detail,
                                    const std::string& badge,
                                    const bo::CompletionItemKind kind,
                                    const int score)
            {
                if (val.empty()) return;
                if (!prefix.empty() && !startsWithCaseInsensitive(val, prefix)) return;
                if (!seen.insert(val).second) return;

                out.push_back(bo::CompletionItem{
                    .insertText = val,
                    .displayText = val,
                    .detail = detail,
                    .categoryLabel = badge,
                    .kind = kind,
                    .matchStart = 0,
                    .matchLength = prefix.size(),
                    .appendSpace = true,
                    .score = score
                });
            };

            for (const auto& br : snap.localBranches)
            {
                const bool isCurr = (br == snap.currentBranch);
                matchAndPush(br, isCurr ? "Current branch" : "Local branch", "branch",
                             bo::CompletionItemKind::Branch, isCurr ? 620 : 600);
            }

            matchAndPush("HEAD", "Current commit (HEAD)", "ref", bo::CompletionItemKind::Branch, 560);

            if (includeRemoteBranches)
            {
                for (const auto& rbr : snap.remoteBranches)
                {
                    matchAndPush(rbr, "Remote branch", "remote", bo::CompletionItemKind::Branch, 540);
                }
            }

            if (includeTagsAndCommits)
            {
                for (const auto& tag : snap.tags)
                {
                    matchAndPush(tag, "Tag", "tag", bo::CompletionItemKind::Tag, 500);
                }
                for (const auto& commit : snap.recentCommits)
                {
                    matchAndPush(commit.shortSha, commit.summary, "commit", bo::CompletionItemKind::Commit, 450);
                }
            }
        }

        void addRemoteCompletions(const bo::RepoCompletionSnapshot& snap,
                                  const std::string_view prefix,
                                  std::vector<bo::CompletionItem>& out,
                                  std::unordered_set<std::string>& seen)
        {
            for (const auto& remote : snap.remotes)
            {
                if (!prefix.empty() && !startsWithCaseInsensitive(remote, prefix)) continue;
                if (!seen.insert(remote).second) continue;

                out.push_back(bo::CompletionItem{
                    .insertText = remote,
                    .displayText = remote,
                    .detail = "Remote repository",
                    .categoryLabel = "remote",
                    .kind = bo::CompletionItemKind::Remote,
                    .matchStart = 0,
                    .matchLength = prefix.size(),
                    .appendSpace = true,
                    .score = 650
                });
            }
        }

        void addStashCompletions(const bo::RepoCompletionSnapshot& snap,
                                 const std::string_view prefix,
                                 std::vector<bo::CompletionItem>& out,
                                 std::unordered_set<std::string>& seen)
        {
            for (const auto& st : snap.stashes)
            {
                if (!prefix.empty() && !startsWithCaseInsensitive(st.selector, prefix)) continue;
                if (!seen.insert(st.selector).second) continue;

                out.push_back(bo::CompletionItem{
                    .insertText = st.selector,
                    .displayText = st.selector,
                    .detail = st.message,
                    .categoryLabel = "stash",
                    .kind = bo::CompletionItemKind::Stash,
                    .matchStart = 0,
                    .matchLength = prefix.size(),
                    .appendSpace = true,
                    .score = 660
                });
            }
        }

        void addWorkingTreeFileCompletions(const bo::RepoCompletionSnapshot& snap,
                                           const std::string_view prefix,
                                           const bool includeUntracked,
                                           std::vector<bo::CompletionItem>& out,
                                           std::unordered_set<std::string>& seen)
        {
            auto pushFile = [&](const std::string& path, const std::string& detail, const int score)
            {
                if (!prefix.empty() && !startsWithCaseInsensitive(path, prefix)) return;
                if (!seen.insert(path).second) return;

                std::string insert = path;
                if (insert.find(' ') != std::string::npos)
                {
                    insert = "\"" + insert + "\"";
                }
                out.push_back(bo::CompletionItem{
                    .insertText = std::move(insert),
                    .displayText = path,
                    .detail = detail,
                    .categoryLabel = "file",
                    .kind = bo::CompletionItemKind::FilePath,
                    .matchStart = 0,
                    .matchLength = prefix.size(),
                    .appendSpace = true,
                    .score = score
                });
            };

            for (const auto& f : snap.modifiedFiles)
            {
                pushFile(f, "Modified file", 580);
            }
            if (includeUntracked)
            {
                for (const auto& f : snap.untrackedFiles)
                {
                    pushFile(f, "Untracked file", 560);
                }
            }
        }

        void completeContextualGitArguments(const ActiveSegment& seg,
                                          const std::string& subcommand,
                                          const std::vector<std::string>& positionalArgs,
                                          const std::filesystem::path& workingDir,
                                          const bo::RepoCompletionSnapshot& repoSnapshot,
                                          const bool explicitTrigger,
                                          std::unordered_set<std::string>& seen,
                                          bo::CompletionResult& result)
        {
            const auto subSubs = GitCatalogService::subSubcommandsFor(subcommand);
            if (positionalArgs.empty() && !subSubs.empty())
            {
                addCommandListCompletions(subSubs, seg.activePrefix, bo::CompletionItemKind::GitSubcommand, result.items);
                for (const auto& it : result.items) seen.insert(it.displayText);
            }

            if (subcommand == "stash" && !positionalArgs.empty())
            {
                const std::string_view action = positionalArgs[0];
                if (action == "pop" || action == "apply" || action == "drop" ||
                    action == "show" || action == "branch")
                {
                    addStashCompletions(repoSnapshot, seg.activePrefix, result.items, seen);
                }
                return;
            }
            if (subcommand == "remote" && !positionalArgs.empty())
            {
                const std::string_view action = positionalArgs[0];
                if (action == "remove" || action == "rm" || action == "rename" || action == "show" ||
                    action == "prune" || action == "get-url" || action == "set-url" || action == "update" ||
                    action == "set-head" || action == "set-branches")
                {
                    addRemoteCompletions(repoSnapshot, seg.activePrefix, result.items, seen);
                }
                return;
            }
            if (isRemoteCommand(subcommand))
            {
                if (positionalArgs.empty())
                {
                    addRemoteCompletions(repoSnapshot, seg.activePrefix, result.items, seen);
                }
                else
                {
                    addBranchAndRefCompletions(repoSnapshot, seg.activePrefix, result.items, seen,
                                               subcommand != "push", true);
                }
                return;
            }
            if (subcommand == "add")
            {
                if ((seg.activePrefix.empty() || seg.activePrefix == ".") && seen.insert(".").second)
                {
                    result.items.push_back(bo::CompletionItem{
                        .insertText = ".",
                        .displayText = ".",
                        .detail = "Add all changes in the current directory",
                        .categoryLabel = "path",
                        .kind = bo::CompletionItemKind::FilePath,
                        .matchStart = 0,
                        .matchLength = seg.activePrefix.size(),
                        .appendSpace = true,
                        .score = 620
                    });
                }
                addWorkingTreeFileCompletions(repoSnapshot, seg.activePrefix, true, result.items, seen);
                addFilesystemCompletions(workingDir, seg.activePrefix, false, result.items, seen, 400);
                return;
            }
            if (subcommand == "restore" || subcommand == "rm" || subcommand == "mv" || subcommand == "blame")
            {
                addWorkingTreeFileCompletions(repoSnapshot, seg.activePrefix, false, result.items, seen);
                addFilesystemCompletions(workingDir, seg.activePrefix, false, result.items, seen, 400);
                return;
            }
            if (isBranchRefCommand(subcommand))
            {
                addBranchAndRefCompletions(repoSnapshot, seg.activePrefix, result.items, seen,
                                           true, subcommand != "switch");
                if (isFileCommand(subcommand))
                {
                    addWorkingTreeFileCompletions(repoSnapshot, seg.activePrefix, false, result.items, seen);
                }
                return;
            }
            if (subcommand == "worktree" && !positionalArgs.empty() && positionalArgs[0] == "add")
            {
                if (positionalArgs.size() == 1)
                {
                    addFilesystemCompletions(workingDir, seg.activePrefix, true, result.items, seen, 500);
                }
                else
                {
                    addBranchAndRefCompletions(repoSnapshot, seg.activePrefix, result.items, seen, true, true);
                }
                return;
            }
            if (explicitTrigger && seg.activePrefix.empty())
            {
                // When explicitly pressing Ctrl+Space after any other git command, offer files
                // (subcommand flags are appended uniformly below).
                addFilesystemCompletions(workingDir, "", false, result.items, seen, 300);
            }
        }
        [[nodiscard]] std::size_t findGitSubcommandIndex(const ActiveSegment& seg,
                                                         bool& outExpectingGlobalOptValue) noexcept
        {
            outExpectingGlobalOptValue = false;
            for (std::size_t i = 1; i < seg.activeTokenIndex; ++i)
            {
                const std::string_view tok = seg.tokens[i].value;
                if (outExpectingGlobalOptValue)
                {
                    outExpectingGlobalOptValue = false;
                    continue;
                }
                if (tok.starts_with('-'))
                {
                    if (globalOptionTakesSeparateArg(tok)) outExpectingGlobalOptValue = true;
                    continue;
                }
                return i;
            }
            return std::string::npos;
        }

        void appendSubcommandOptionCompletions(const GitCatalogService& catalog,
                                               const std::string& subcommand,
                                               const std::string_view prefix,
                                               const int scorePenalty,
                                               std::unordered_set<std::string>* seenFilter,
                                               bo::CompletionResult& result)
        {
            const auto opts = catalog.cachedOptionsFor(subcommand);
            if (!opts.has_value())
            {
                result.needsSubcommandOptionsLoad = true;
                return;
            }

            if (scorePenalty == 0 && seenFilter == nullptr)
            {
                addOptionCompletions(*opts, prefix, result.items);
                return;
            }

            std::vector<bo::CompletionItem> flagItems;
            addOptionCompletions(*opts, prefix, flagItems);
            for (auto& fi : flagItems)
            {
                fi.score -= scorePenalty;
                if (seenFilter == nullptr || seenFilter->insert(fi.displayText).second)
                {
                    result.items.push_back(std::move(fi));
                }
            }
        }
        [[nodiscard]] bool sudoOptionTakesSeparateArg(const std::string_view tok) noexcept
        {
            return tok == "-u" || tok == "--user" ||
                   tok == "-g" || tok == "--group" ||
                   tok == "-p" || tok == "--prompt" ||
                   tok == "-C" || tok == "--close-from" ||
                   tok == "-D" || tok == "--chdir" ||
                   tok == "-R" || tok == "--chroot" ||
                   tok == "-T" || tok == "--command-timeout" ||
                   tok == "-U" || tok == "--other-user" ||
                   tok == "-h" || tok == "--host" ||
                   tok == "-r" || tok == "--role" ||
                   tok == "-t" || tok == "--type";
        }

        [[nodiscard]] const std::vector<bo::GitOptionSpec>& sudoOptions()
        {
            static const std::vector<bo::GitOptionSpec> kSudoOpts = {
                {"-i", "--login", "", "Run a login shell as the target user", false, false},
                {"-s", "--shell", "", "Run a shell as the target user", false, false},
                {"-u", "--user", "<user>", "Run command as specified user", true, false},
                {"-E", "--preserve-env", "", "Preserve user environment when running command", false, false},
                {"-k", "--reset-timestamp", "", "Invalidate cached credentials", false, false},
                {"-n", "--non-interactive", "", "Avoid prompting for a password", false, false},
                {"-S", "--stdin", "", "Read password from standard input", false, false},
                {"-v", "--validate", "", "Update cached credentials without running a command", false, false},
                {"-H", "--set-home", "", "Set HOME to target user's home directory", false, false},
            };
            return kSudoOpts;
        }

        [[nodiscard]] std::size_t findWrappedCommandIndex(const ActiveSegment& seg,
                                                          const std::string_view wrapperCmd,
                                                          bool& outExpectingOptValue) noexcept
        {
            outExpectingOptValue = false;
            const bool isSudo = (wrapperCmd == "sudo");
            for (std::size_t i = 1; i < seg.activeTokenIndex; ++i)
            {
                const std::string_view tok = seg.tokens[i].value;
                if (outExpectingOptValue)
                {
                    outExpectingOptValue = false;
                    continue;
                }
                if (tok == "--")
                {
                    return (i + 1 < seg.activeTokenIndex) ? (i + 1) : std::string::npos;
                }
                if (tok.starts_with('-'))
                {
                    if (isSudo && sudoOptionTakesSeparateArg(tok))
                    {
                        outExpectingOptValue = true;
                    }
                    else if (wrapperCmd == "pkexec" && tok == "--user")
                    {
                        outExpectingOptValue = true;
                    }
                    continue;
                }
                return i;
            }
            return std::string::npos;
        }
    } // namespace

    bo::CompletionResult GitCompletionEngine::complete(const std::string_view inputLine,
                                                       const std::size_t cursorPos,
                                                       const std::filesystem::path& workingDir,
                                                       const GitCatalogService& catalog,
                                                       const bo::RepoCompletionSnapshot& repoSnapshot,
                                                       const bool explicitTrigger,
                                                       const bo::TargetOs targetOs,
                                                       const bo::TerminalShellKind shellKind,
                                                       const ShellCommandCatalog* shellCatalog)
    {
        const auto seg = CommandLineTokenizer::parseActiveSegment(inputLine, cursorPos);

        bo::CompletionResult result;
        result.replaceStart = seg.activeReplaceStart;
        result.replaceLength = seg.activeReplaceLength;
        result.activePrefix = seg.activePrefix;

        if (seg.activeTokenIndex == 0)
        {
            if (seg.activePrefix.empty() && !explicitTrigger) return result;
            completeInitialCommandToken(seg, workingDir, targetOs, shellKind, shellCatalog, result);
            return result;
        }

        const std::string cmd0 = toLower(seg.tokens[0].value);
        if (cmd0 == "sudo" || cmd0 == "pkexec")
        {
            bool expectingOptValue = false;
            const std::size_t wrappedIdx = findWrappedCommandIndex(seg, cmd0, expectingOptValue);
            if (expectingOptValue)
            {
                return result;
            }
            if (wrappedIdx != std::string::npos)
            {
                const std::size_t sliceOffset = seg.tokens[wrappedIdx].startOffset;
                if (sliceOffset > 0 && sliceOffset <= cursorPos && sliceOffset <= inputLine.size())
                {
                    auto inner = complete(inputLine.substr(sliceOffset),
                                          cursorPos - sliceOffset,
                                          workingDir,
                                          catalog,
                                          repoSnapshot,
                                          explicitTrigger,
                                          targetOs,
                                          shellKind,
                                          shellCatalog);
                    inner.replaceStart += sliceOffset;
                    return inner;
                }
            }
            if (!seg.activePrefix.empty() && seg.activePrefix.front() == '-' && cmd0 == "sudo")
            {
                addOptionCompletions(sudoOptions(), seg.activePrefix, result.items);
                sortCompletionItems(result.items);
                return result;
            }
            completeInitialCommandToken(seg, workingDir, targetOs, shellKind, shellCatalog, result, cmd0);
            return result;
        }

        if (cmd0 != "git")
        {
            completeNonGitCommandArgs(seg, cmd0, workingDir, explicitTrigger, targetOs, result);
            return result;
        }

        bool expectingGlobalOptionValue = false;
        const std::size_t subcommandIndex = findGitSubcommandIndex(seg, expectingGlobalOptionValue);

        if (expectingGlobalOptionValue)
        {
            if (seg.activeTokenIndex > 0 && seg.tokens[seg.activeTokenIndex - 1].value == "-C")
            {
                std::unordered_set<std::string> seen;
                addFilesystemCompletions(workingDir, seg.activePrefix, true, result.items, seen, 600);
            }
            return result;
        }

        if (subcommandIndex == std::string::npos)
        {
            if (!seg.activePrefix.empty() && seg.activePrefix.front() == '-')
            {
                addOptionCompletions(GitCatalogService::globalOptions(), seg.activePrefix, result.items);
            }
            else
            {
                addCommandListCompletions(catalog.allCommands(), seg.activePrefix,
                                          bo::CompletionItemKind::GitCommand, result.items);
            }
            sortCompletionItems(result.items);
            return result;
        }

        const std::string subcommand = seg.tokens[subcommandIndex].value;
        result.activeSubcommand = subcommand;

        bool seenDoubleDash = false;
        std::vector<std::string> positionalArgs;
        for (std::size_t i = subcommandIndex + 1; i < seg.activeTokenIndex; ++i)
        {
            const std::string_view tok = seg.tokens[i].value;
            if (tok == "--") { seenDoubleDash = true; continue; }
            if (!seenDoubleDash && tok.starts_with('-')) continue;
            positionalArgs.emplace_back(tok);
        }

        if (!seenDoubleDash && !seg.activePrefix.empty() && seg.activePrefix.front() == '-')
        {
            appendSubcommandOptionCompletions(catalog, subcommand, seg.activePrefix, 0, nullptr, result);
            sortCompletionItems(result.items);
            return result;
        }

        if (subcommand == "help" && positionalArgs.empty())
        {
            addCommandListCompletions(catalog.allCommands(), seg.activePrefix,
                                      bo::CompletionItemKind::GitCommand, result.items);
            sortCompletionItems(result.items);
            return result;
        }

        std::unordered_set<std::string> seen;
        if (seenDoubleDash)
        {
            addWorkingTreeFileCompletions(repoSnapshot, seg.activePrefix, subcommand == "add", result.items, seen);
            addFilesystemCompletions(workingDir, seg.activePrefix, false, result.items, seen, 400);
        }
        else
        {
            completeContextualGitArguments(seg, subcommand, positionalArgs, workingDir, repoSnapshot,
                                           explicitTrigger, seen, result);
        }

        if (explicitTrigger && !seenDoubleDash && seg.activePrefix.empty())
        {
            appendSubcommandOptionCompletions(catalog, subcommand, "", 200, &seen, result);
        }

        sortCompletionItems(result.items);
        return result;
    }
} // namespace gf::terminal::bl
