#pragma once

#include "core/modules/plugins/ports/external_process_runner.hpp"

namespace gf::infra::process
{
    /// Native OS implementation of IExternalProcessRunner:
    /// - Windows: CreateProcessW directly (never cmd.exe) inside a Win32 Job Object with
    ///   overlapped named pipes and immediate std::stop_token cancellation.
    /// - POSIX: posix_spawn in its own process group with non-blocking pipes, poll(), and
    ///   SIGTERM -> SIGKILL escalation on timeout/cancellation.
    class NativeExternalProcessRunner final : public gf::plugins::ports::IExternalProcessRunner
    {
    public:
        [[nodiscard]] std::expected<gf::plugins::ports::ExternalProcessResult,
                                    gf::plugins::ports::ExternalProcessError>
        run(const gf::plugins::ports::ExternalProcessRequest& request,
            std::stop_token stopToken = {}) override;

        [[nodiscard]] std::optional<std::filesystem::path>
        findExecutableInPath(std::string_view executableBaseName) const override;
    };
} // namespace gf::infra::process
