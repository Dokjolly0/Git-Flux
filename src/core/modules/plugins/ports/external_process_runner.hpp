#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::ports
{
    struct ExternalProcessRequest
    {
        std::filesystem::path executable;
        std::vector<std::string> arguments;
        std::filesystem::path workingDirectory;
        std::chrono::milliseconds timeout{std::chrono::seconds(60)};
        std::size_t maxOutputBytes = 32U * 1024U * 1024U; // 32 MiB safety cap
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
