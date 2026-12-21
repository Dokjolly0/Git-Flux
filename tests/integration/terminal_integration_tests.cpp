#include <catch2/catch_test_macros.hpp>

#include "core/modules/terminal/bl/git_catalog_service.hpp"
#include "core/modules/terminal/bl/git_completion_engine.hpp"
#include "fixture_generator.hpp"
#include "infrastructure/git/git_discovery.hpp"
#include "infrastructure/git/native/native_git_executor.hpp"
#include "infrastructure/terminal/native_terminal_process_runner.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>

using namespace gf::terminal::bl;
using namespace gf::terminal::bo;

TEST_CASE("GitCatalogService dynamically discovers full installed Git command set and flags", "[integration][terminal][catalog]")
{
    const auto discovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(discovery.has_value());
    const auto gitExe = discovery->directBinaryPath.empty() ? discovery->discoveredInPath : discovery->directBinaryPath;

    gf::infra::git::NativeGitCommandExecutor executor(gitExe);
    GitCatalogService catalog(&executor);
    catalog.discoverAllCommands();

    REQUIRE(catalog.isDiscovered());
    const auto all = catalog.allCommands();
    // Real Git installations expose well over 100 porcelain + ancillary + plumbing commands
    REQUIRE(all.size() >= 100);

    auto hasCmd = [&](const std::string_view name)
    {
        return std::ranges::any_of(all, [&](const GitCommandSpec& c) { return c.name == name; });
    };

    REQUIRE(hasCmd("checkout"));
    REQUIRE(hasCmd("commit"));
    REQUIRE(hasCmd("worktree"));
    REQUIRE(hasCmd("bisect"));
    REQUIRE(hasCmd("cat-file"));
    REQUIRE(hasCmd("rev-parse"));
    REQUIRE(hasCmd("check-ignore"));

    // Verify progressive completion for `git c` includes porcelain AND plumbing commands
    const auto cRes = GitCompletionEngine::complete("git c", 5, {}, catalog, {});
    REQUIRE(cRes.items.size() >= 12);
    REQUIRE(std::ranges::any_of(cRes.items, [](const CompletionItem& it) { return it.displayText == "checkout"; }));
    REQUIRE(std::ranges::any_of(cRes.items, [](const CompletionItem& it) { return it.displayText == "cat-file"; }));

    // Verify on-demand option discovery for `commit`
    const auto commitOpts = catalog.loadOptionsFor("commit");
    REQUIRE(commitOpts.size() >= 10);
    REQUIRE(std::ranges::any_of(commitOpts, [](const GitOptionSpec& o) { return o.longFlag == "--amend"; }));
    REQUIRE(std::ranges::any_of(commitOpts, [](const GitOptionSpec& o) { return o.longFlag == "--message"; }));
}

#ifdef _WIN32
TEST_CASE("Windows terminal runs timeout in a batch script with console input and separate logs",
          "[integration][terminal][runner]")
{
    gf::tools::ScopedTempDir workDir("gf_terminal_");
    {
        std::ofstream script(workDir.path() / "wait script.cmd");
        script << "@echo off\n"
                  "timeout.exe /t 1 /nobreak >nul || exit /b 31\n"
                  "set /p \"reply=gitflux_ready:\"\n"
                  "if not \"%reply%\"==\"answer\" exit /b 32\n"
                  "echo gitflux_stdout\n"
                  "echo gitflux_stderr 1>&2\n";
        REQUIRE(script);
    }

    gf::infra::terminal::NativeTerminalProcessRunner runner({});
    TerminalExecutionRequest req;
    req.commandLine = "call \"wait script.cmd\"";
    req.workingDirectory = workDir.path();
    req.shellKind = TerminalShellKind::Cmd;

    std::string capturedOut;
    std::string capturedErr;
    std::atomic<bool> ready{false};
    TerminalCommandResult finalRes;
    TerminalExecutionCallbacks callbacks;
    callbacks.onOutput = [&](TerminalOutputStream stream, std::string_view chunk)
    {
        if (stream == TerminalOutputStream::Stdout)
        {
            capturedOut.append(chunk);
            if (capturedOut.find("gitflux_ready:") != std::string::npos)
            {
                ready.store(true, std::memory_order_release);
            }
        }
        else if (stream == TerminalOutputStream::Stderr)
        {
            capturedErr.append(chunk);
        }
    };
    callbacks.onFinished = [&](const TerminalCommandResult& res) { finalRes = res; };

    auto started = runner.start(req, std::move(callbacks));
    REQUIRE(started.has_value());
    auto& handle = **started;
    const auto waitUntil = [&](const auto& predicate)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!predicate() && handle.isRunning() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };
    waitUntil([&] { return ready.load(std::memory_order_acquire); });
    const bool sentInput = ready.load(std::memory_order_acquire) && handle.writeStdin("answer\n");
    if (sentInput)
    {
        waitUntil([&] { return !handle.isRunning(); });
    }
    if (handle.isRunning()) handle.terminate();
    handle.wait();

    INFO("Stdout: " << capturedOut << "\nStderr: " << capturedErr);
    REQUIRE(sentInput);
    REQUIRE_FALSE(finalRes.wasCancelled);
    REQUIRE(finalRes.exitCode == 0);
    CHECK(capturedOut.find("gitflux_stdout") != std::string::npos);
    CHECK(capturedOut.find("gitflux_stderr") == std::string::npos);
    CHECK(capturedErr.find("gitflux_stderr") != std::string::npos);
}
#endif

TEST_CASE("NativeTerminalProcessRunner streams Git and shell output in target working directory", "[integration][terminal][runner]")
{
    const auto discovery = gf::infra::git::GitDiscovery::discover();
    REQUIRE(discovery.has_value());
    const auto gitExe = discovery->directBinaryPath.empty() ? discovery->discoveredInPath : discovery->directBinaryPath;

    gf::infra::terminal::NativeTerminalProcessRunner runner(gitExe);
    REQUIRE_FALSE(runner.availableShells().empty());
    // Tabs and the default shell setting refer to a shell by id: each one is listed once
    std::set<std::string> shellIds;
    for (const auto& shell : runner.availableShells())
    {
        CHECK(shellIds.insert(shell.id).second);
    }

    const auto workDir = std::filesystem::current_path();

    SECTION("Direct Git fast-path streams output and reports exit code 0")
    {
        std::mutex mu;
        std::string capturedOut;
        TerminalCommandResult finalRes;
        std::atomic<bool> done{false};

        TerminalExecutionRequest req;
        req.commandLine = "git --version";
        req.workingDirectory = workDir;

        TerminalExecutionCallbacks cb;
        cb.onOutput = [&](const TerminalOutputStream stream, const std::string_view chunk)
        {
            if (stream == TerminalOutputStream::Stdout)
            {
                std::scoped_lock lock(mu);
                capturedOut.append(chunk);
            }
        };
        cb.onFinished = [&](const TerminalCommandResult& res)
        {
            finalRes = res;
            done.store(true, std::memory_order_release);
        };

        auto handle = runner.start(req, std::move(cb));
        REQUIRE(handle.has_value());
        (*handle)->wait();

        REQUIRE(done.load(std::memory_order_acquire));
        REQUIRE(finalRes.exitCode == 0);
        REQUIRE_FALSE(finalRes.wasCancelled);
        REQUIRE(capturedOut.find("git version") != std::string::npos);
    }

    SECTION("Non-git shell command executes cleanly")
    {
        std::mutex mu;
        std::string capturedOut;
        TerminalCommandResult finalRes;

        TerminalExecutionRequest req;
        req.commandLine = "echo gitflux_cli_ok";
        req.workingDirectory = workDir;

        TerminalExecutionCallbacks cb;
        cb.onOutput = [&](const TerminalOutputStream stream, const std::string_view chunk)
        {
            if (stream == TerminalOutputStream::Stdout)
            {
                std::scoped_lock lock(mu);
                capturedOut.append(chunk);
            }
        };
        cb.onFinished = [&](const TerminalCommandResult& res)
        {
            finalRes = res;
        };

        auto handle = runner.start(req, std::move(cb));
        REQUIRE(handle.has_value());
        (*handle)->wait();

        REQUIRE(finalRes.exitCode == 0);
        REQUIRE(capturedOut.find("gitflux_cli_ok") != std::string::npos);
    }

    SECTION("Shell command changing directory reports updated finalWorkingDirectory")
    {
        if (std::filesystem::exists(workDir / "scripts"))
        {
            TerminalCommandResult finalRes;
            TerminalExecutionRequest req;
            req.commandLine = "cd scripts/ && echo cwd_tracked";
            req.workingDirectory = workDir;

            TerminalExecutionCallbacks cb;
            cb.onFinished = [&](const TerminalCommandResult& res)
            {
                finalRes = res;
            };

            auto handle = runner.start(req, std::move(cb));
            REQUIRE(handle.has_value());
            (*handle)->wait();

            REQUIRE(finalRes.exitCode == 0);
            REQUIRE(finalRes.finalWorkingDirectory.has_value());
            std::error_code ec;
            REQUIRE(std::filesystem::equivalent(*finalRes.finalWorkingDirectory, workDir / "scripts", ec));
        }
    }

#ifndef _WIN32
    SECTION("POSIX output advertises a line-oriented terminal while keeping a PTY")
    {
        std::string capturedOut;
        TerminalCommandResult finalRes;
        TerminalExecutionRequest req;
        req.commandLine = "test -t 0 && test -t 1 && printf '%s\\n' \"$TERM\"";
        req.workingDirectory = workDir;

        TerminalExecutionCallbacks cb;
        cb.onOutput = [&](const TerminalOutputStream stream, const std::string_view chunk)
        {
            if (stream == TerminalOutputStream::Stdout)
            {
                capturedOut.append(chunk);
            }
        };
        cb.onFinished = [&](const TerminalCommandResult& res)
        {
            finalRes = res;
        };

        auto handle = runner.start(req, std::move(cb));
        REQUIRE(handle.has_value());
        (*handle)->wait();

        CHECK(finalRes.exitCode == 0);
        CHECK(capturedOut == "dumb\n");
    }

    SECTION("POSIX PTY detects no-echo password prompts, reads secret from /dev/tty, and restores echo")
    {
        std::mutex mu;
        std::string capturedOut;
        std::atomic<bool> sawPasswordPrompt{false};
        std::atomic<bool> currentlyPassword{false};
        std::atomic<bool> sawPromptCleared{false};
        TerminalCommandResult finalRes;

        TerminalExecutionRequest req;
        // Simulates sudo/ssh: disables ECHO on /dev/tty, prints prompt without newline, reads secret, restores ECHO
        req.commandLine = "stty -echo </dev/tty && printf 'Password: ' >/dev/tty && IFS= read -r pw </dev/tty && stty echo </dev/tty && printf '\\nLEN=%d\\n' \"${#pw}\"";
        req.workingDirectory = workDir;

        TerminalExecutionCallbacks cb;
        cb.onOutput = [&](const TerminalOutputStream stream, const std::string_view chunk)
        {
            if (stream == TerminalOutputStream::Stdout)
            {
                std::scoped_lock lock(mu);
                capturedOut.append(chunk);
            }
        };
        cb.onPasswordPromptChanged = [&](const bool awaiting)
        {
            currentlyPassword.store(awaiting, std::memory_order_release);
            if (awaiting)
            {
                sawPasswordPrompt.store(true, std::memory_order_release);
            }
            else if (sawPasswordPrompt.load(std::memory_order_acquire))
            {
                sawPromptCleared.store(true, std::memory_order_release);
            }
        };
        cb.onFinished = [&](const TerminalCommandResult& res)
        {
            finalRes = res;
        };

        auto handle = runner.start(req, std::move(cb));
        REQUIRE(handle.has_value());

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (!sawPasswordPrompt.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        REQUIRE(sawPasswordPrompt.load(std::memory_order_acquire));
        REQUIRE((*handle)->isPasswordPrompt());
        {
            std::scoped_lock lock(mu);
            REQUIRE(capturedOut.find("Password: ") != std::string::npos);
        }

        REQUIRE((*handle)->writeStdin("s3cr3t!\n"));
        (*handle)->wait();

        REQUIRE(finalRes.exitCode == 0);
        REQUIRE(sawPromptCleared.load(std::memory_order_acquire));
        REQUIRE_FALSE(currentlyPassword.load(std::memory_order_acquire));
        {
            std::scoped_lock lock(mu);
            REQUIRE(capturedOut.find("LEN=7") != std::string::npos);
            REQUIRE(capturedOut.find("s3cr3t!") == std::string::npos);
        }
    }
#endif
}
