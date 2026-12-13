#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::plugins::ports
{
    /// Optional line-level streaming callback invoked from the runner thread as stdout/stderr arrives.
    using ExternalProcessOutputCallback = std::function<void(bool isStdErr, std::string_view line)>;

    struct ExternalProcessRequest
    {
        std::filesystem::path executable;
        std::vector<std::string> arguments;
        std::filesystem::path workingDirectory;
        std::chrono::milliseconds timeout{std::chrono::seconds(60)};
        std::size_t maxOutputBytes = 32U * 1024U * 1024U; // 32 MiB safety cap
        /// Extra or overridden environment variables applied only to the child process (e.g. GOMAXPROCS).
        std::vector<std::pair<std::string, std::string>> extraEnvironment;
        /// Optional callback invoked incrementally for each completed line of stdout/stderr.
        ExternalProcessOutputCallback onOutputLine;
    };

    struct ExternalProcessResult
    {
        int exitCode = -1;
        std::string stdOut;
        std::string stdErr;
        std::int64_t elapsedMs = 0;
    };

    enum class ExternalProcessErrorKind
    {
        NotFound,
        SpawnFailed,
        TimedOut,
        Cancelled,
        OutputLimitExceeded,
        InternalError
    };

    struct ExternalProcessError
    {
        ExternalProcessErrorKind kind = ExternalProcessErrorKind::InternalError;
        std::string message;
    };

    /// Executes external plugin binaries directly (never through a shell) and locates executables in PATH safely.
    class IExternalProcessRunner
    {
    public:
        virtual ~IExternalProcessRunner() = default;

        [[nodiscard]] virtual std::expected<ExternalProcessResult, ExternalProcessError>
        run(const ExternalProcessRequest& request, std::stop_token stopToken = {}) = 0;

        /// Safe PATH lookup (absolute PATH entries only, regular file only, never current working directory — CWE-427).
        [[nodiscard]] virtual std::optional<std::filesystem::path>
        findExecutableInPath(std::string_view executableBaseName) const = 0;
    };
} // namespace gf::plugins::ports
