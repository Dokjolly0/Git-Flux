#pragma once

#include "core/modules/ai/bo/local_engine.hpp"
#include "core/modules/ai/bo/local_engine_catalog.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gf::ai::bl
{
    /// What gf_llm_worker answered to a probe (task 7.9): the GPU a model would run on and its free memory.
    struct LocalDeviceProbe
    {
        /// The GPU's name, or "cpu" without a usable GPU.
        std::string device = "cpu";
        std::uint64_t gpuFreeBytes = 0;
        std::uint64_t gpuTotalBytes = 0;

        [[nodiscard]] bool hasGpu() const noexcept { return device != "cpu" && gpuFreeBytes > 0; }
    };

    /// The context of one local run and the evidence that fits in it.
    struct LocalContextPlan
    {
        /// Context of a commit message request; the tasks that need more add their own tokens.
        std::size_t contextTokens = 0;
        /// Largest context the GPU has the memory for (the worker's rule); 0 on the processor: no bound.
        std::size_t maxContextTokens = 0;
        /// Evidence budget (EvidenceRequest::budgetTokens).
        std::size_t packTokens = 0;
        /// A context larger than the processor's: it must run on the GPU, never fall back to the processor.
        bool onGpu = false;
        /// The probe's device name, "cpu" or empty without a probe.
        std::string device{};

        /// The context to ask for: `contextTokens` plus a task's extra tokens, within what the GPU has room for.
        [[nodiscard]] std::size_t limitWith(const std::size_t extraTokens) const noexcept
        {
            const std::size_t wanted = contextTokens + extraTokens;
            return maxContextTokens > 0 && wanted > maxContextTokens ? maxContextTokens : wanted;
        }
    };

    /// Sizes the local context from the device (task 7.9). On the processor it stays the model's measured one
    /// (4,608 tokens with 3,072 of evidence): there the limit is time, the prompt is read at a few hundred tokens
    /// a second. On a GPU it grows to what the free memory holds next to the weights, up to Qwen3's native
    /// 32,768 tokens: the 4B model read 16,590 tokens in 27 s on an RTX 4070 Laptop, in 6.6 GiB.
    class LocalContextPlanner
    {
    public:
        /// The processor's evidence budget: EvidenceRequest's default.
        static constexpr std::size_t kCpuPackTokens = 3072;
        /// Qwen3's native context (its GGUF declares 40,960, read with YaRN beyond 32,768).
        static constexpr std::size_t kMaxContextTokens = 32768;
        /// Kept free for the tasks that add tokens (draft review, explanation, split, the digest's message).
        static constexpr std::size_t kReserveTokens = 2048;
        /// The share of the probed free memory that is planned: other programs may take some before the run.
        static constexpr std::uint64_t kFreePercent = 90;

        [[nodiscard]] static LocalContextPlan plan(const bo::LocalModel& model, bo::LocalGpuMode mode,
                                                   const std::optional<LocalDeviceProbe>& probe);

        /// The model to suggest for this computer: of the models measured better on a GPU, the largest whose plan
        /// runs on the probed GPU; the default model (`recommended`) on the processor, with Processor only or
        /// without a probe. `models` must not be empty. Settings shows it; it never replaces the user's choice.
        [[nodiscard]] static const bo::LocalModel& suggestedModel(const std::vector<bo::LocalModel>& models, bo::LocalGpuMode mode,
                                                                  const std::optional<LocalDeviceProbe>& probe);
    };
} // namespace gf::ai::bl
