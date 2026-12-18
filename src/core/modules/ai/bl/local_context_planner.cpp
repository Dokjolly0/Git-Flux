#include "core/modules/ai/bl/local_context_planner.hpp"

#include "core/modules/ai/bl/local_engine_protocol.hpp"

#include <algorithm>

namespace gf::ai::bl
{
    LocalContextPlan LocalContextPlanner::plan(const bo::LocalModel& model, const bo::LocalGpuMode mode,
                                               const std::optional<LocalDeviceProbe>& probe)
    {
        // The processor's plan: instructions, chat format and answer take what the evidence leaves
        const std::size_t overhead = model.contextTokens > kCpuPackTokens ? model.contextTokens - kCpuPackTokens : 0;
        LocalContextPlan cpu{.contextTokens = model.contextTokens, .maxContextTokens = 0, .packTokens = kCpuPackTokens,
                             .onGpu = false, .device = probe ? probe->device : std::string()};
        if (mode == bo::LocalGpuMode::Off || !probe || !probe->hasGpu()) return cpu;

        const std::uint64_t usable = probe->gpuFreeBytes / 100 * kFreePercent;
        const std::uint64_t fixed = LocalEngineProtocol::gpuBytesNeeded(model.artifact.bytes, 0);
        if (usable <= fixed) return cpu;
        // Whole blocks of 512 tokens, as the worker's batches
        const std::uint64_t memoryTokens = (usable - fixed) / LocalEngineProtocol::kGpuBytesPerToken / 512 * 512;
        const std::size_t maxTokens = static_cast<std::size_t>(std::min<std::uint64_t>(memoryTokens, kMaxContextTokens));
        if (maxTokens < model.contextTokens + kReserveTokens) return cpu; // no room to grow: the worker decides as before

        LocalContextPlan gpu;
        gpu.contextTokens = maxTokens - kReserveTokens;
        gpu.maxContextTokens = maxTokens;
        gpu.packTokens = gpu.contextTokens - overhead;
        gpu.onGpu = true;
        gpu.device = probe->device;
        return gpu;
    }

    const bo::LocalModel& LocalContextPlanner::suggestedModel(const std::vector<bo::LocalModel>& models, const bo::LocalGpuMode mode,
                                                              const std::optional<LocalDeviceProbe>& probe)
    {
        const bo::LocalModel* suggested = nullptr;
        for (const auto& model : models)
        {
            if (!model.recommended) continue;
            suggested = &model;
            break;
        }
        if (suggested == nullptr) suggested = &models.front();

        const bo::LocalModel* best = nullptr;
        for (const auto& model : models)
        {
            if (!model.recommendedWithGpu || !plan(model, mode, probe).onGpu) continue;
            if (best == nullptr || model.gpuMemoryBytes > best->gpuMemoryBytes) best = &model;
        }
        return best != nullptr ? *best : *suggested;
    }
} // namespace gf::ai::bl
