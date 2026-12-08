#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::infra::process
{
    /// First regular executable `fileName` inside an absolute directory of `pathValue`
    /// (entries separated by ';' on Windows, ':' elsewhere). Empty and relative entries are
    /// skipped so the current working directory is never searched (CWE-427).
    [[nodiscard]] std::optional<std::filesystem::path>
    findExecutableInPathValue(const std::filesystem::path::string_type& pathValue,
                              const std::filesystem::path& fileName);
    /// An environment entry the OS can represent unambiguously: a non-empty name without '=' or NUL and a
    /// value without NUL. Others are dropped (a NUL would cut the block, an '=' in the name would set
    /// another variable).
    [[nodiscard]] bool isValidEnvironmentEntry(std::string_view name, std::string_view value) noexcept;

    /// Overwrites a buffer that held a secret (e.g. an environment block with a password) before it is freed.
    void secureWipe(std::string& buffer) noexcept;
    void secureWipe(std::wstring& buffer) noexcept;

#ifdef _WIN32
    [[nodiscard]] std::wstring utf8ToWide(std::string_view utf8);

    /// Applies MSVCRT / CommandLineToArgvW quoting rules directly without passing through cmd.exe.
    void appendQuotedWindowsArg(std::wstring& cmdLine, std::wstring_view arg);

    [[nodiscard]] std::wstring buildWindowsCommandLine(const std::filesystem::path& executable,
                                                       const std::vector<std::string>& utf8Args);

    [[nodiscard]] std::wstring buildWindowsEnvironmentBlock(
        const std::vector<std::pair<std::string, std::string>>& overrides,
        const std::vector<std::wstring_view>& stripKeys = {});

    /// `block` (a Windows environment block) with `overrides` applied: an existing variable is replaced
    /// (names compare case-insensitively), a new one inserted, and the result stays sorted as CreateProcess
    /// requires. Used for per-command variables on top of a cached block.
    [[nodiscard]] std::wstring mergeWindowsEnvironmentBlock(
        std::wstring_view block, const std::vector<std::pair<std::string, std::string>>& overrides);
#else
    [[nodiscard]] std::vector<std::string> buildPosixEnvironment(
        const std::vector<std::pair<std::string, std::string>>& overrides,
        const std::vector<std::string_view>& stripKeys = {});
#endif
} // namespace gf::infra::process
