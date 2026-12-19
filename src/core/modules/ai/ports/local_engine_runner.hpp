#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/local_engine.hpp"

#include <chrono>
#include <expected>
#include <filesystem>
#include <functional>
#include <stop_token>

namespace gf::ai::ports
{
    struct LocalEngineRun
    {
        std::filesystem::path worker;
        bo::LocalEngineRequest request;
        /// Whole run: loading, prompt and answer. A full pack takes about a minute on 8 CPU threads (task 7.5a).
        std::chrono::milliseconds timeout{std::chrono::minutes(10)};
    };

    /// Loaded and progress events, as they arrive, on the runner's thread.
    using LocalEngineProgress = std::function<void(const bo::LocalEngineEvent&)>;

    /// Starts gf_llm_worker for one request (task 7.5c): request on its stdin, events from its stdout, process
    /// ended on completion, cancellation or timeout. Returns the "done" event, or the "probe" event for a probe;
    /// a worker error, a crash or an unreadable line becomes a ProviderError.
    class ILocalEngineRunner
    {
    public:
        virtual ~ILocalEngineRunner() = default;

        [[nodiscard]] virtual std::expected<bo::LocalEngineEvent, bo::ProviderError>
        run(const LocalEngineRun& run, const LocalEngineProgress& onProgress, std::stop_token stop) = 0;
    };
} // namespace gf::ai::ports
