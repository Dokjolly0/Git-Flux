#include <catch2/catch_test_macros.hpp>

#include "core/modules/terminal/bl/ansi_parser.hpp"
#include "core/modules/terminal/bl/command_line_tokenizer.hpp"
#include "core/modules/terminal/bl/git_catalog_service.hpp"
#include "core/modules/terminal/bl/git_completion_engine.hpp"
#include "core/modules/terminal/bl/script_parameter_analyzer.hpp"
#include "core/modules/terminal/bl/shell_command_catalog.hpp"
#include "core/shared/utf8_path.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace gf::terminal::bl;
using namespace gf::terminal::bo;

namespace
{
    class MockCatalogExecutor final : public gf::git::ports::IGitCommandExecutor
    {
    public:
        std::expected<gf::git::bo::GitProcessResult, gf::git::bo::GitExecutionError>
        execute(const gf::git::bo::GitCommand& cmd, std::stop_token) override
        {
            gf::git::bo::GitProcessResult res;
            res.exitCode = 0;
            if (!cmd.args.empty() && cmd.args[0] == "help")
            {
                res.stdoutBytes = R"(Main Porcelain Commands
   checkout                Switch branches or restore working tree files
   cherry-pick             Apply the changes introduced by some existing commits
   clean                   Remove untracked files from the working tree
   clone                   Clone a repository into a new directory
   commit                  Record changes to the repository
   status                  Show the working tree status

Ancillary Commands / Manipulators
   config                  Get and set repository or global options

Low-level Commands / Manipulators
   checkout-index          Copy files from the index to the working tree

Low-level Commands / Interrogators
   cat-file                Provide contents or details of repository objects
   check-ignore            Debug gitignore / exclude files
)";
            }
            else if (!cmd.args.empty() && cmd.args[0] == "config")
            {
                res.stdoutBytes = "alias.co checkout\n";
            }
            else if (cmd.args.size() >= 2 && cmd.args[0] == "commit" && cmd.args[1] == "-h")
            {
                res.stdoutBytes = R"(usage: git commit [<options>]

    -a, --[no-]all        commit all changed files
    -m, --message <message>
                          commit message
    --amend               amend previous commit
    --[no-]verify         run pre-commit hooks
)";
            }
            return res;
        }
    };

    [[nodiscard]] bool containsItem(const CompletionResult& res, const std::string_view text)
    {
        return std::ranges::any_of(res.items, [&](const CompletionItem& item)
        {
            return item.displayText == text || item.insertText == text;
        });
    }

    [[nodiscard]] int indexOfItem(const CompletionResult& res, const std::string_view text)
    {
        for (int i = 0; i < static_cast<int>(res.items.size()); ++i)
        {
            if (res.items[static_cast<std::size_t>(i)].displayText == text ||
                res.items[static_cast<std::size_t>(i)].insertText == text)
            {
                return i;
            }
        }
        return -1;
    }
} // namespace

TEST_CASE("AnsiParser parses standard, bright, 256-color and TrueColor SGR codes", "[terminal][ansi]")
{
    SECTION("Basic red/green and reset")
    {
        const auto line = AnsiParser::parseLine("\x1b[31m-old line\x1b[0m \x1b[1;32m+new line\x1b[0m");
        REQUIRE(line.plainText == "-old line +new line");
        REQUIRE(line.spans.size() == 3);
        REQUIRE(line.spans[0].text == "-old line");
        REQUIRE(line.spans[0].style.fgColor == "#F87171");
        REQUIRE_FALSE(line.spans[0].style.bold);
        REQUIRE(line.spans[1].text == " ");
        REQUIRE(line.spans[1].style.fgColor.empty());
        REQUIRE(line.spans[2].text == "+new line");
        REQUIRE(line.spans[2].style.fgColor == "#34D399");
        REQUIRE(line.spans[2].style.bold);
        REQUIRE(line.richHtml.find("color:#F87171;") != std::string::npos);
        REQUIRE(line.richHtml.find("font-weight:700;") != std::string::npos);
    }

    SECTION("256-color and 24-bit TrueColor")
    {
        const auto line = AnsiParser::parseLine("\x1b[38;5;196mred256\x1b[38;2;16;32;48mrgb\x1b[0m");
        REQUIRE(line.plainText == "red256rgb");
        REQUIRE(line.spans.size() == 2);
        REQUIRE(line.spans[0].style.fgColor == "#FF0000");
        REQUIRE(line.spans[1].style.fgColor == "#102030");
    }

    SECTION("Background SGR codes use muted dark palette instead of bright foreground colors")
    {
        const auto line = AnsiParser::parseLine("\x1b[44;1massets\x1b[0m");
        REQUIRE(line.plainText == "assets");
        REQUIRE(line.spans.size() == 1);
        REQUIRE(line.spans[0].style.bold);
        REQUIRE(line.spans[0].style.bgColor == "#122B4A");
    }

    SECTION("Carriage return overwrite for progress lines")
    {
        const auto line = AnsiParser::parseLine("Receiving objects: 10%\rReceiving objects: 65%\rReceiving objects: 100%");
        REQUIRE(line.plainText == "Receiving objects: 100%");
    }

    SECTION("HTML escaping preserves indentation and special chars")
    {
        const auto line = AnsiParser::parseLine("  <tag & \"attr\">");
        REQUIRE(line.plainText == "  <tag & \"attr\">");
        REQUIRE(line.richHtml.find("&nbsp;&nbsp;&lt;tag &amp; &quot;attr&quot;&gt;") != std::string::npos);
    }
}

TEST_CASE("CommandLineTokenizer handles quotes, cursor position and chained commands", "[terminal][tokenizer]")
{
    SECTION("Simple prefix at end")
    {
        const auto seg = CommandLineTokenizer::parseActiveSegment("git c", 5);
        REQUIRE(seg.tokens.size() == 2);
        REQUIRE(seg.tokens[0].value == "git");
        REQUIRE(seg.tokens[1].value == "c");
        REQUIRE(seg.activeTokenIndex == 1);
        REQUIRE(seg.activeReplaceStart == 4);
        REQUIRE(seg.activeReplaceLength == 1);
        REQUIRE(seg.activePrefix == "c");
    }

    SECTION("Trailing space starts new empty token")
    {
        const auto seg = CommandLineTokenizer::parseActiveSegment("git checkout ", 13);
        REQUIRE(seg.tokens.size() == 2);
        REQUIRE(seg.activeTokenIndex == 2);
        REQUIRE(seg.activeReplaceStart == 13);
        REQUIRE(seg.activeReplaceLength == 0);
        REQUIRE(seg.activePrefix.empty());
        REQUIRE(seg.endsWithSpace);
    }

    SECTION("Chained command after && isolates active git segment")
    {
        const std::string line = "git add . && git co";
        const auto seg = CommandLineTokenizer::parseActiveSegment(line, line.size());
        REQUIRE(seg.tokens.size() == 2);
        REQUIRE(seg.tokens[0].value == "git");
        REQUIRE(seg.tokens[1].value == "co");
        REQUIRE(seg.activeTokenIndex == 1);
        REQUIRE(seg.activeReplaceStart == 17);
        REQUIRE(seg.activeReplaceLength == 2);
    }

    SECTION("trySplitSimpleArgs rejects shell metacharacters")
    {
        std::vector<std::string> args;
        REQUIRE(CommandLineTokenizer::trySplitSimpleArgs("git commit -m \"hello world\"", args));
        REQUIRE(args == std::vector<std::string>{"git", "commit", "-m", "hello world"});

        REQUIRE_FALSE(CommandLineTokenizer::trySplitSimpleArgs("git log | grep fix", args));
        REQUIRE_FALSE(CommandLineTokenizer::trySplitSimpleArgs("git add . && git status", args));
    }

    SECTION("containsShellOperators detects unquoted operators while ignoring quoted text")
    {
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd"));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd src"));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd scripts/"));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd scripts\\windows"));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd \"my folder\""));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd \"a && b\""));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd 'a; b'"));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd \"a || b\""));
        REQUIRE_FALSE(CommandLineTokenizer::containsShellOperators("cd 'a | b'"));

        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts/ && ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd src && git status"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts&&ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts\\&&ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts; ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts;ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts || echo fail"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd scripts | cat"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd \"my dir\" && ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd \"scripts\\\" && ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd 'my dir'; ls"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd src & dir"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd src > out.txt"));
        REQUIRE(CommandLineTokenizer::containsShellOperators("cd src\nls"));
    }
}

TEST_CASE("CommandLineTokenizer::needsContinuation follows each shell's line continuation rules", "[terminal][tokenizer]")
{
    using K = TerminalShellKind;

    SECTION("POSIX shells: escaped line end, open quote, trailing && / || / |")
    {
        for (const K kind : {K::PosixShell, K::GitBash, K::Auto})
        {
            CHECK(CommandLineTokenizer::needsContinuation("cmake --preset x \\", kind));
            CHECK(CommandLineTokenizer::needsContinuation("cmake --preset x \\\n  && cmake --build \\", kind));
            CHECK(CommandLineTokenizer::needsContinuation("git commit -m \"first line", kind));
            CHECK(CommandLineTokenizer::needsContinuation("echo 'it is", kind));
            CHECK(CommandLineTokenizer::needsContinuation("make &&", kind));
            CHECK(CommandLineTokenizer::needsContinuation("make ||  ", kind));
            CHECK(CommandLineTokenizer::needsContinuation("git log |", kind));

            CHECK_FALSE(CommandLineTokenizer::needsContinuation("", kind));
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("git status", kind));
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("cmake --preset x \\\n  && cmake --build y", kind));
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("echo a\\\\", kind));   // escaped backslash
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("echo \\ ", kind));       // escaped space
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("echo don\\'t", kind));   // escaped quote
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("echo 'a\\'", kind));     // literal in single quotes
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("git commit -m \"one\ntwo\"", kind));
            CHECK_FALSE(CommandLineTokenizer::needsContinuation("sleep 5 &", kind));
        }
    }

    SECTION("PowerShell continues after a backtick, not a backslash")
    {
        CHECK(CommandLineTokenizer::needsContinuation("Get-ChildItem `", K::PowerShell));
        CHECK(CommandLineTokenizer::needsContinuation("Write-Host \"open", K::PowerShell));
        CHECK(CommandLineTokenizer::needsContinuation("Get-Process |", K::PowerShell));
        CHECK_FALSE(CommandLineTokenizer::needsContinuation("cd C:\\", K::PowerShell));
    }

    SECTION("cmd continues only after a caret")
    {
        CHECK(CommandLineTokenizer::needsContinuation("dir ^", K::Cmd));
        CHECK_FALSE(CommandLineTokenizer::needsContinuation("cd C:\\", K::Cmd));
        CHECK_FALSE(CommandLineTokenizer::needsContinuation("echo \"open", K::Cmd));
        CHECK_FALSE(CommandLineTokenizer::needsContinuation("dir |", K::Cmd));
    }
}

TEST_CASE("GitCatalogService parses git help -a, aliases, and subcommand options", "[terminal][catalog]")
{
    SECTION("parseHelpAllOutput extracts all categories and ignores guides")
    {
        const std::string sample = R"(See 'git help <command>' to read about a specific subcommand

Main Porcelain Commands
   checkout                Switch branches or restore working tree files
   commit                  Record changes to the repository

Ancillary Commands / Manipulators
   config                  Get and set repository or global options

Low-level Commands / Interrogators
   cat-file                Provide contents or details of repository objects

User-facing repository, command and file interfaces
   attributes              Defining attributes per path

External commands
   lfs
)";
        const auto cmds = GitCatalogService::parseHelpAllOutput(sample);
        REQUIRE(cmds.size() == 5);
        REQUIRE(cmds[0].name == "checkout");
        REQUIRE(cmds[0].category == GitCommandCategory::MainPorcelain);
        REQUIRE(cmds[2].name == "config");
        REQUIRE(cmds[2].category == GitCommandCategory::AncillaryManipulator);
        REQUIRE(cmds[3].name == "cat-file");
        REQUIRE(cmds[3].category == GitCommandCategory::LowLevelInterrogator);
        REQUIRE(cmds[4].name == "lfs");
        REQUIRE(cmds[4].category == GitCommandCategory::External);
    }

    SECTION("parseAliasesOutput extracts user aliases and expansions")
    {
        const std::string sample =
            "alias.st status -sb\n"
            "alias.co checkout\n"
            "alias.lg log --oneline --graph --decorate\n";
        const auto aliases = GitCatalogService::parseAliasesOutput(sample);
        REQUIRE(aliases.size() == 3);
        REQUIRE(aliases[0].name == "st");
        REQUIRE(aliases[0].category == GitCommandCategory::Alias);
        REQUIRE(aliases[0].description == "Alias: status -sb");
        REQUIRE(aliases[2].name == "lg");
    }

    SECTION("parseSubcommandHelpOptions parses short, long, negatable and wrapped descriptions")
    {
        const std::string sample = R"(usage: git commit [<options>]

    -q, --[no-]quiet      suppress summary after successful commit
    -m, --[no-]message <message>
                          commit message
    --amend               amend previous commit
)";
        const auto opts = GitCatalogService::parseSubcommandHelpOptions(sample);
        REQUIRE(opts.size() == 3);
        REQUIRE(opts[0].shortFlag == "-q");
        REQUIRE(opts[0].longFlag == "--quiet");
        REQUIRE(opts[0].isNegatable);
        REQUIRE(opts[1].shortFlag == "-m");
        REQUIRE(opts[1].longFlag == "--message");
        REQUIRE(opts[1].takesValue);
        REQUIRE(opts[1].description == "commit message");
        REQUIRE(opts[2].longFlag == "--amend");
        REQUIRE_FALSE(opts[2].isNegatable);
    }

    SECTION("parseCompletionHelperOptions extracts flags and value flags")
    {
        const auto opts = GitCatalogService::parseCompletionHelperOptions("--amend --message= --no-verify --");
        REQUIRE(opts.size() == 3);
        REQUIRE(opts[0].longFlag == "--amend");
        REQUIRE_FALSE(opts[0].takesValue);
        REQUIRE(opts[1].longFlag == "--message");
        REQUIRE(opts[1].takesValue);
        REQUIRE(opts[2].longFlag == "--no-verify");
    }
}

TEST_CASE("GitCompletionEngine progressively filters all Git commands, flags and repo context", "[terminal][completion]")
{
    MockCatalogExecutor mockExecutor;
    GitCatalogService catalog(&mockExecutor);
    catalog.discoverAllCommands();
    REQUIRE(catalog.loadOptionsFor("commit").size() == 4);

    RepoCompletionSnapshot snap;
    snap.currentBranch = "main";
    snap.localBranches = {"main", "feature/cli-terminal", "develop"};
    snap.remoteBranches = {"origin/main", "origin/develop"};
    snap.remotes = {"origin", "upstream"};
    snap.tags = {"v1.0.0"};
    snap.stashes = {{"stash@{0}", "WIP on main: terminal work"}};
    snap.modifiedFiles = {"src/main.cpp", "README.md"};
    snap.untrackedFiles = {"notes.txt"};

    SECTION("`git c` returns ALL c* commands (porcelain, alias, ancillary, plumbing) ranked by category")
    {
        const auto res = GitCompletionEngine::complete("git c", 5, {}, catalog, snap);
        REQUIRE(res.items.size() >= 10); // all commands starting with 'c', NOT 'status'
        REQUIRE(std::ranges::all_of(res.items, [](const CompletionItem& item)
        {
            return !item.displayText.empty() && item.displayText.front() == 'c';
        }));
        REQUIRE_FALSE(containsItem(res, "status"));
        REQUIRE(containsItem(res, "checkout"));
        REQUIRE(containsItem(res, "cherry-pick"));
        REQUIRE(containsItem(res, "commit"));
        REQUIRE(containsItem(res, "co"));
        REQUIRE(containsItem(res, "config"));
        REQUIRE(containsItem(res, "cat-file"));
        REQUIRE(containsItem(res, "check-ignore"));
        REQUIRE(containsItem(res, "checkout-index"));

        // Porcelain ranked before Alias, Alias before Ancillary, Ancillary before Plumbing
        REQUIRE(indexOfItem(res, "checkout") < indexOfItem(res, "co"));
        REQUIRE(indexOfItem(res, "co") < indexOfItem(res, "config"));
        REQUIRE(indexOfItem(res, "config") < indexOfItem(res, "cat-file"));
    }

    SECTION("Progressive letter-by-letter narrowing: git c -> git ch -> git checko")
    {
        const auto r1 = GitCompletionEngine::complete("git ch", 6, {}, catalog, snap);
        REQUIRE(containsItem(r1, "checkout"));
        REQUIRE(containsItem(r1, "cherry-pick"));
        REQUIRE(containsItem(r1, "check-ignore"));
        REQUIRE(containsItem(r1, "checkout-index"));
        REQUIRE_FALSE(containsItem(r1, "commit"));
        REQUIRE_FALSE(containsItem(r1, "cat-file"));

        const auto r2 = GitCompletionEngine::complete("git checko", 10, {}, catalog, snap);
        REQUIRE(r2.items.size() == 2);
        REQUIRE(r2.items[0].displayText == "checkout");
        REQUIRE(r2.items[1].displayText == "checkout-index");
    }

    SECTION("Substring fallback activates when zero prefix matches exist")
    {
        const auto res = GitCompletionEngine::complete("git pick", 8, {}, catalog, snap);
        REQUIRE(res.items.size() == 1);
        REQUIRE(res.items[0].displayText == "cherry-pick");
        REQUIRE(res.items[0].matchStart == 7);
        REQUIRE(res.items[0].matchLength == 4);
    }

    SECTION("Subcommand flags including negated --no-* flags")
    {
        const auto r1 = GitCompletionEngine::complete("git commit --a", 14, {}, catalog, snap);
        REQUIRE(containsItem(r1, "--all"));
        REQUIRE(containsItem(r1, "--amend"));
        REQUIRE_FALSE(containsItem(r1, "--message"));

        const auto r2 = GitCompletionEngine::complete("git commit --no-v", 17, {}, catalog, snap);
        REQUIRE(containsItem(r2, "--no-verify"));
    }

    SECTION("Sub-subcommands and stashes")
    {
        const auto r1 = GitCompletionEngine::complete("git stash p", 11, {}, catalog, snap);
        REQUIRE(containsItem(r1, "pop"));
        REQUIRE(containsItem(r1, "push"));

        const auto r2 = GitCompletionEngine::complete("git stash pop ", 14, {}, catalog, snap);
        REQUIRE(containsItem(r2, "stash@{0}"));
    }

    SECTION("Context-aware branches, remotes, and working tree files")
    {
        const auto brRes = GitCompletionEngine::complete("git checkout feat", 17, {}, catalog, snap);
        REQUIRE(containsItem(brRes, "feature/cli-terminal"));

        const auto remRes = GitCompletionEngine::complete("git push ", 9, {}, catalog, snap);
        REQUIRE(containsItem(remRes, "origin"));
        REQUIRE(containsItem(remRes, "upstream"));

        const auto pushBranchRes = GitCompletionEngine::complete("git push origin f", 17, {}, catalog, snap);
        REQUIRE(containsItem(pushBranchRes, "feature/cli-terminal"));

        const auto addRes = GitCompletionEngine::complete("git add ", 8, {}, catalog, snap);
        REQUIRE(containsItem(addRes, "."));
        REQUIRE(containsItem(addRes, "src/main.cpp"));
        REQUIRE(containsItem(addRes, "notes.txt"));
    }

    SECTION("Chained command autocompletes after &&")
    {
        const std::string line = "git add . && git co";
        const auto res = GitCompletionEngine::complete(line, line.size(), {}, catalog, snap);
        REQUIRE(containsItem(res, "commit"));
        REQUIRE(containsItem(res, "config"));
        REQUIRE(containsItem(res, "co"));
        REQUIRE(res.replaceStart == 17);
        REQUIRE(res.replaceLength == 2);
    }

    SECTION("Filesystem directories and files autocomplete at token 0 and with Windows backslashes")
    {
        const auto cwd = std::filesystem::current_path();
        if (std::filesystem::exists(cwd / "scripts"))
        {
            // Bare `sc` at position 0 suggests `scripts/`
            const auto r1 = GitCompletionEngine::complete("sc", 2, cwd, catalog, snap);
            REQUIRE(containsItem(r1, "scripts/"));

            // Windows backslash prefix `.\sc` preserves separator and suggests `.\scripts\`
            const auto r2 = GitCompletionEngine::complete(".\\sc", 4, cwd, catalog, snap);
            REQUIRE(containsItem(r2, ".\\scripts\\"));

            // `cd sc` (incomplete prefix) suggests `scripts/` without ExecuteAction
            const auto r3 = GitCompletionEngine::complete("cd sc", 5, cwd, catalog, snap);
            REQUIRE(containsItem(r3, "scripts/"));
            REQUIRE_FALSE(r3.items.empty());
            REQUIRE(r3.items[0].kind != CompletionItemKind::ExecuteAction);

            // `cd scripts` (existing dir with suggestions) puts ExecuteAction at row 0 so Enter executes
            const auto r4 = GitCompletionEngine::complete("cd scripts", 10, cwd, catalog, snap);
            REQUIRE(r4.items.size() >= 2);
            REQUIRE(r4.items[0].kind == CompletionItemKind::ExecuteAction);
            REQUIRE(r4.items[0].displayText == "Run command");
            REQUIRE(containsItem(r4, "scripts/"));

            // `cd scripts/` (existing dir with subfolders) puts ExecuteAction at row 0 ahead of subfolders
            const auto r5 = GitCompletionEngine::complete("cd scripts/", 11, cwd, catalog, snap);
            REQUIRE(r5.items.size() >= 2);
            REQUIRE(r5.items[0].kind == CompletionItemKind::ExecuteAction);
            REQUIRE(r5.items[0].displayText == "Run command");
            REQUIRE(containsItem(r5, "scripts/windows/"));
            REQUIRE(containsItem(r5, "scripts/linux/"));

            // `cd scripts ` (trailing space -> 2nd arg) does not suggest unrelated root folders
            const auto r6 = GitCompletionEngine::complete("cd scripts ", 11, cwd, catalog, snap);
            REQUIRE(r6.items.empty());
        }
    }
}

TEST_CASE("ScriptParameterAnalyzer statically extracts parameters and descriptions across script types", "[terminal][scripts]")
{
    SECTION("PowerShell param() with comment-based .PARAMETER help, Alias and ValidateSet")
    {
        const std::string ps1 = R"(<#
.SYNOPSIS
    Demo build script
.PARAMETER Target
    Build only the specified CMake target
.PARAMETER Mode
    Build configuration mode
#>
param(
    [Alias("t")][string]$Target,
    [ValidateSet("Debug", "Release")][string]$Mode = "Release",
    [Alias("c")][switch]$Clean,
    [int]$Jobs = 8 # Parallel jobs
)
)";
        const auto meta = ScriptParameterAnalyzer::parsePowerShell(ps1);
        REQUIRE(meta.kind == ScriptKind::PowerShell);
        REQUIRE(meta.params.size() == 4);

        REQUIRE(meta.params[0].name == "-Target");
        REQUIRE(meta.params[0].aliases == std::vector<std::string>{"-t"});
        REQUIRE(meta.params[0].valueHint == "<string>");
        REQUIRE(meta.params[0].description == "Build only the specified CMake target");
        REQUIRE(meta.params[0].takesValue);

        REQUIRE(meta.params[1].name == "-Mode");
        REQUIRE(meta.params[1].allowedValues == std::vector<std::string>{"Debug", "Release"});
        REQUIRE(meta.params[1].description == "Build configuration mode");

        REQUIRE(meta.params[2].name == "-Clean");
        REQUIRE_FALSE(meta.params[2].takesValue);

        REQUIRE(meta.params[3].name == "-Jobs");
        REQUIRE(meta.params[3].description == "Parallel jobs");
    }

    SECTION("POSIX shell script case arms, getopts and help descriptions")
    {
        const std::string sh = R"(#!/usr/bin/env bash
# Options:
#   -q, --qt            Build Desktop Qt Quick 6 preset
#   -t, --target NAME   Build only the specified target
#   -v, --verbose       Verbose compiler output
while [[ $# -gt 0 ]]; do
  case "$1" in
    -q|--qt) PRESET=qt; shift ;;
    -t|--target) TARGET="$2"; shift 2 ;;
    --clean) CLEAN=true; shift ;;
  esac
done
)";
        const auto meta = ScriptParameterAnalyzer::parsePosixShell(sh);
        REQUIRE(meta.kind == ScriptKind::PosixShell);
        REQUIRE(meta.params.size() >= 4);

        auto findParam = [&](const std::string_view name) -> const ScriptParamSpec*
        {
            for (const auto& p : meta.params)
            {
                if (p.name == name) return &p;
            }
            return nullptr;
        };

        const auto* qt = findParam("--qt");
        REQUIRE(qt != nullptr);
        REQUIRE(qt->description == "Build Desktop Qt Quick 6 preset");
        REQUIRE(std::ranges::find(qt->aliases, "-q") != qt->aliases.end());

        const auto* target = findParam("--target");
        REQUIRE(target != nullptr);
        REQUIRE(target->takesValue);
        REQUIRE(target->valueHint == "NAME");

        REQUIRE(findParam("--clean") != nullptr);
    }

    SECTION("Windows Batch script flags and echo usage descriptions")
    {
        const std::string bat = R"(@echo off
REM   /clean       Clean build folder
echo   --release   Build release binary
if /i "%~1"=="/clean" goto do_clean
if "%1"=="--release" set MODE=Release
if "%1"=="/?" goto help
)";
        const auto meta = ScriptParameterAnalyzer::parseBatch(bat);
        REQUIRE(meta.kind == ScriptKind::Batch);
        REQUIRE(meta.params.size() == 3);
        REQUIRE(meta.params[0].name == "/clean");
        REQUIRE(meta.params[0].description == "Clean build folder");
        REQUIRE(meta.params[1].name == "--release");
        REQUIRE(meta.params[1].description == "Build release binary");
        REQUIRE(meta.params[2].name == "/?");
    }

    SECTION("Python argparse add_argument and choices extraction")
    {
        const std::string py = R"(#!/usr/bin/env python3
import argparse
p = argparse.ArgumentParser()
p.add_argument("-o", "--output", metavar="DIR", help="Output directory path")
p.add_argument("--format", choices=["png", "ico", "svg"], help="Target image format")
p.add_argument("-v", "--verbose", action="store_true", help="Enable verbose logging")
)";
        const auto meta = ScriptParameterAnalyzer::parsePython(py);
        REQUIRE(meta.kind == ScriptKind::Python);
        REQUIRE(meta.params.size() == 3);

        REQUIRE(meta.params[0].name == "--output");
        REQUIRE(meta.params[0].aliases == std::vector<std::string>{"-o"});
        REQUIRE(meta.params[0].valueHint == "<DIR>");
        REQUIRE(meta.params[0].description == "Output directory path");
        REQUIRE(meta.params[0].takesValue);

        REQUIRE(meta.params[1].name == "--format");
        REQUIRE(meta.params[1].allowedValues == std::vector<std::string>{"png", "ico", "svg"});

        REQUIRE(meta.params[2].name == "--verbose");
        REQUIRE_FALSE(meta.params[2].takesValue);
    }

    SECTION("End-to-end completion on real repository scripts (PowerShell + Bash)")
    {
        const auto cwd = std::filesystem::current_path();
        GitCatalogService catalog;
        RepoCompletionSnapshot snap;

        if (std::filesystem::exists(cwd / "scripts/windows/build.ps1"))
        {
            // Right after script name: row 0 is "Run without parameters", no unrelated root files
            const std::string cmd0 = ".\\scripts\\windows\\build.ps1 ";
            const auto res0 = GitCompletionEngine::complete(cmd0, cmd0.size(), cwd, catalog, snap, false, TargetOs::Windows);
            REQUIRE_FALSE(res0.items.empty());
            REQUIRE(res0.items[0].kind == CompletionItemKind::ExecuteAction);
            REQUIRE(res0.items[0].displayText == "Run without parameters");
            REQUIRE(containsItem(res0, "-Qt"));
            REQUIRE(containsItem(res0, "-Clean"));
            REQUIRE_FALSE(containsItem(res0, "CMakeLists.txt"));
            REQUIRE_FALSE(containsItem(res0, "assets/"));

            // After inserting a switch parameter `-Clean `: row 0 becomes "Run script",
            // `-Clean` is excluded, and even with explicitTrigger (Tab) root files are NOT mixed in
            const std::string cmd1 = ".\\scripts\\windows\\build.ps1 -Clean ";
            const auto res1 = GitCompletionEngine::complete(cmd1, cmd1.size(), cwd, catalog, snap, true, TargetOs::Windows);
            REQUIRE_FALSE(res1.items.empty());
            REQUIRE(res1.items[0].kind == CompletionItemKind::ExecuteAction);
            REQUIRE(res1.items[0].displayText == "Run script");
            REQUIRE_FALSE(containsItem(res1, "-Clean"));
            REQUIRE(containsItem(res1, "-Qt"));
            REQUIRE_FALSE(containsItem(res1, "CMakeLists.txt"));
            REQUIRE_FALSE(containsItem(res1, "assets/"));

            // After a value-taking parameter `-Target `, wait for value (no ExecuteAction row)
            const std::string cmdVal = ".\\scripts\\windows\\build.ps1 -Target ";
            const auto resVal = GitCompletionEngine::complete(cmdVal, cmdVal.size(), cwd, catalog, snap, false, TargetOs::Windows);
            REQUIRE(resVal.items.empty());

            // Once the value is provided + space, "Run script" + remaining params reappear
            const std::string cmdAfterVal = ".\\scripts\\windows\\build.ps1 -Target git_flux ";
            const auto resAfterVal = GitCompletionEngine::complete(cmdAfterVal, cmdAfterVal.size(), cwd, catalog, snap, false, TargetOs::Windows);
            REQUIRE_FALSE(resAfterVal.items.empty());
            REQUIRE(resAfterVal.items[0].kind == CompletionItemKind::ExecuteAction);
            REQUIRE(resAfterVal.items[0].displayText == "Run script");
            REQUIRE_FALSE(containsItem(resAfterVal, "-Target"));

            // Prefix filtering `-t` matches `-Target` and alias `-t`
            const std::string cmd = ".\\scripts\\windows\\build.ps1 -t";
            const auto res = GitCompletionEngine::complete(cmd, cmd.size(), cwd, catalog, snap, false, TargetOs::Windows);
            REQUIRE(containsItem(res, "-Target"));
            REQUIRE(containsItem(res, "-t"));
        }

        if (std::filesystem::exists(cwd / "scripts/linux/build.sh"))
        {
            const std::string cmd = "./scripts/linux/build.sh --c";
            const auto res = GitCompletionEngine::complete(cmd, cmd.size(), cwd, catalog, snap, false, TargetOs::Linux);
            REQUIRE(containsItem(res, "--core"));
            REQUIRE(containsItem(res, "--clean"));
            REQUIRE(containsItem(res, "--configure"));
        }
    }
}

TEST_CASE("ShellCommandCatalog & GitCompletionEngine provide shell-aware commands, sudo chaining, and safe PATH indexing", "[terminal][completion][shell]")
{
    MockCatalogExecutor exec;
    GitCatalogService catalog(&exec);
    catalog.discoverAllCommands();

    RepoCompletionSnapshot snap;
    snap.currentBranch = "develop";
    snap.localBranches = {"main", "develop"};

    ShellCommandCatalog shellCatalog;
    shellCatalog.setPathExecutables({"apt", "cmake", "docker", "ninja", "python3", "ls"});

    const std::filesystem::path emptyDir;

    SECTION("Curated command suggestions match the active shell without cross-shell leakage")
    {
        const auto bashRes = GitCompletionEngine::complete(
            "", 0, emptyDir, catalog, snap, true, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(bashRes, "git"));
        REQUIRE(containsItem(bashRes, "ls"));
        REQUIRE(containsItem(bashRes, "grep"));
        REQUIRE(containsItem(bashRes, "sudo"));
        REQUIRE(containsItem(bashRes, "chmod"));
        REQUIRE_FALSE(containsItem(bashRes, "Get-ChildItem"));
        REQUIRE_FALSE(containsItem(bashRes, "findstr"));
        // Empty Ctrl+Space does not dump PATH executables into the popup
        REQUIRE_FALSE(containsItem(bashRes, "cmake"));

        const auto psRes = GitCompletionEngine::complete(
            "", 0, emptyDir, catalog, snap, true, TargetOs::Windows, TerminalShellKind::PowerShell, &shellCatalog);
        REQUIRE(containsItem(psRes, "Get-ChildItem"));
        REQUIRE(containsItem(psRes, "Select-String"));
        REQUIRE(containsItem(psRes, "Test-Path"));
        REQUIRE(containsItem(psRes, "cls"));
        REQUIRE_FALSE(containsItem(psRes, "chmod"));
        REQUIRE_FALSE(containsItem(psRes, "findstr"));

        const auto cmdRes = GitCompletionEngine::complete(
            "", 0, emptyDir, catalog, snap, true, TargetOs::Windows, TerminalShellKind::Cmd, &shellCatalog);
        REQUIRE(containsItem(cmdRes, "dir"));
        REQUIRE(containsItem(cmdRes, "findstr"));
        REQUIRE(containsItem(cmdRes, "tasklist"));
        REQUIRE(containsItem(cmdRes, "cls"));
        REQUIRE_FALSE(containsItem(cmdRes, "Get-ChildItem"));
        REQUIRE_FALSE(containsItem(cmdRes, "chmod"));
    }

    SECTION("Typing a prefix surfaces cached PATH executables without duplicating curated shell commands")
    {
        const auto cmRes = GitCompletionEngine::complete(
            "cm", 2, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(cmRes, "cmake"));

        const auto lsRes = GitCompletionEngine::complete(
            "ls", 2, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        int lsCount = 0;
        for (const auto& item : lsRes.items)
        {
            if (item.displayText == "ls") ++lsCount;
        }
        REQUIRE(lsCount == 1);
    }

    SECTION("sudo chaining suggests commands, sudo flags, and delegates nested git completions")
    {
        const auto afterSudo = GitCompletionEngine::complete(
            "sudo ", 5, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(afterSudo, "git"));
        REQUIRE(containsItem(afterSudo, "ls"));
        REQUIRE_FALSE(containsItem(afterSudo, "sudo"));
        REQUIRE(afterSudo.replaceStart == 5);

        const auto sudoApt = GitCompletionEngine::complete(
            "sudo ap", 7, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(sudoApt, "apt"));
        REQUIRE(sudoApt.replaceStart == 5);
        REQUIRE(sudoApt.replaceLength == 2);

        const auto sudoFlag = GitCompletionEngine::complete(
            "sudo -", 6, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(sudoFlag, "-u"));
        REQUIRE(containsItem(sudoFlag, "-E"));

        const auto sudoGit = GitCompletionEngine::complete(
            "sudo git ch", 11, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(sudoGit, "checkout"));
        REQUIRE(containsItem(sudoGit, "cherry-pick"));
        REQUIRE(sudoGit.replaceStart == 9);
        REQUIRE(sudoGit.replaceLength == 2);

        const auto sudoUserGit = GitCompletionEngine::complete(
            "sudo -u root git ch", 19, emptyDir, catalog, snap, false, TargetOs::Linux, TerminalShellKind::PosixShell, &shellCatalog);
        REQUIRE(containsItem(sudoUserGit, "checkout"));
        REQUIRE(sudoUserGit.replaceStart == 17);
        REQUIRE(sudoUserGit.replaceLength == 2);
    }

    SECTION("scanPathString only scans absolute directories and skips relative entries and non-executables")
    {
        const auto base = std::filesystem::temp_directory_path() / "gf_shell_path_scan_test";
        std::error_code ec;
        std::filesystem::remove_all(base, ec);
        const auto absBin = base / "abs_bin";
        const auto subDir = absBin / "nested_dir";
        REQUIRE(std::filesystem::create_directories(subDir));

#ifndef _WIN32
        const auto execFile = absBin / "gf_fake_tool";
        const auto nonExecFile = absBin / "gf_readme.txt";
        {
            std::ofstream(execFile) << "#!/bin/sh\n";
            std::ofstream(nonExecFile) << "plain text\n";
        }
        std::filesystem::permissions(execFile,
            std::filesystem::perms::owner_read | std::filesystem::perms::owner_write | std::filesystem::perms::owner_exec,
            std::filesystem::perm_options::replace);
        std::filesystem::permissions(nonExecFile,
            std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
            std::filesystem::perm_options::replace);

        // Include empty, ".", and relative entries alongside our absolute test directory
        const std::string fakePath = ".:relative/dir::" + gf::core::pathToUtf8(absBin);
        const auto found = ShellCommandCatalog::scanPathString(fakePath, TargetOs::Linux);
        REQUIRE(std::ranges::find(found, "gf_fake_tool") != found.end());
        REQUIRE(std::ranges::find(found, "gf_readme.txt") == found.end());
        REQUIRE(std::ranges::find(found, "nested_dir") == found.end());
#else
        const auto exeFile = absBin / "gf_fake_tool.exe";
        const auto txtFile = absBin / "gf_readme.txt";
        {
            std::ofstream(exeFile) << "stub";
            std::ofstream(txtFile) << "plain text";
        }
        const std::string fakePath = ".;relative\\dir;;" + gf::core::pathToUtf8(absBin);
        const auto found = ShellCommandCatalog::scanPathString(fakePath, TargetOs::Windows, ".EXE;.CMD");
        REQUIRE(std::ranges::find(found, "gf_fake_tool") != found.end());
        REQUIRE(std::ranges::find(found, "gf_readme") == found.end());
        REQUIRE(std::ranges::find(found, "nested_dir") == found.end());
#endif

        std::filesystem::remove_all(base, ec);
    }
}
