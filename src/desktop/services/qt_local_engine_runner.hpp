#pragma once

#include "core/modules/ai/ports/local_engine_runner.hpp"

namespace gf::desktop::services
{
    /// Runs gf_llm_worker with QProcess (task 7.5c). Blocking: call it off the GUI thread.
    ///
    /// The worker starts in its own folder (never a repository), with an almost empty environment, no
    /// arguments, the request written to its stdin and stdin closed. Its stdout is read line by line (at most
    /// 4 MiB in all); stderr is discarded. The process is killed on cancellation, on timeout, on an unreadable
    /// line, and when the "done" or "error" event has been read but the process does not exit.
    class QtLocalEngineRunner final : public ai::ports::ILocalEngineRunner
    {
    public:
        [[nodiscard]] std::expected<ai::bo::LocalEngineEvent, ai::bo::ProviderError>
        run(const ai::ports::LocalEngineRun& run, const ai::ports::LocalEngineProgress& onProgress,
            std::stop_token stop) override;
    };
} // namespace gf::desktop::services
