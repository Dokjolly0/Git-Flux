#pragma once

#include "core/modules/ai/bl/local_context_planner.hpp"
#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_split.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/draft_review.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/local_engine_catalog.hpp"
#include "core/modules/ai/bo/selection_explanation.hpp"
#include "core/modules/ai/ports/local_engine_runner.hpp"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace gf::ai::bl
{
    /// Part summaries of earlier digests (task 7.8), by model and request: regenerating after a small edit reads
    /// again only the parts that changed. Shared with the generation thread.
    struct DigestCache
    {
        std::mutex mutex;
        std::map<std::string, std::vector<std::string>> parts;
    };

    /// What the local runs of this session learned about the GPU (task 7.9). Shared with the generation thread.
    struct LocalDeviceState
    {
        std::mutex mutex;
        /// The device of the last answer: a GPU's name, "cpu", or empty before any (or from a worker v1).
        std::string lastDevice;
        /// A run on the GPU failed and the processor answered: the session stays on the processor.
        bool gpuFailed = false;
        /// The last answer came from the processor after a GPU failure: the dialog says so.
        bool fellBack = false;
    };

    /// A digest (task 7.8) starts part `part` (from 0) of `parts`; `part == parts` is the message itself.
    using LocalPartProgress = std::function<void(std::size_t part, std::size_t parts)>;

    /// Everything a local commit message request depends on.
    struct LocalGenerationInput
    {
        bo::AiTask task = bo::AiTask::CommitMessage;
        bo::AiPreferences preferences{};
        std::string repositoryId{};
        bo::EvidencePack pack{};
        bo::CommitStyleProfile style{};
        std::string note{};
        std::string language = "auto";
        /// Installed worker and weights (LocalEngineInstaller), and the catalog entry of the weights.
        std::filesystem::path worker{};
        std::filesystem::path modelPath{};
        bo::LocalModel model{};
        /// 0: the worker's default, min(8, hardware threads / 2).
        unsigned threads = 0;
        std::size_t maxAnswerTokens = 256;
        /// DraftReview: the message to check.
        bo::CommitProposal draft{};
        /// Explain: what the pack holds.
        bo::ExplainSelection selection{};
        /// Commit message: summaries kept between digests; may be null.
        std::shared_ptr<DigestCache> digestCache{};
        /// Quick generation uses the selected evidence in one pass. The preview can analyze omitted excerpts in parts.
        bool summarizeInParts = true;
        /// Settings > AI (task 7.9). Auto falls back to the processor once a GPU run fails.
        bo::LocalGpuMode gpu = bo::LocalGpuMode::Auto;
        /// May be null: then every run starts with the GPU again.
        std::shared_ptr<LocalDeviceState> device{};
        /// The context the pack was built for (LocalContextPlanner, task 7.9); none: the model's own.
        /// A GPU plan runs only on the GPU: without its memory the run fails with NotConfigured "gpu_memory".
        std::optional<LocalContextPlan> context{};
    };

    /// Commit messages from the managed local engine (task 7.5c). Nothing leaves the device, so there is no
    /// consent step and Local only repositories may use it; AI off or a Disabled repository refuse it. The prompt
    /// is the one the providers receive (CommitPromptBuilder), with Qwen3's thinking off and a grammar that
    /// bounds the answer (LocalEngineProtocol::commitGrammar).
    class LocalCommitGenerator
    {
    public:
        explicit LocalCommitGenerator(ports::ILocalEngineRunner& runner) noexcept;

        /// Asks the worker for its GPU and free memory (task 7.9), in a fraction of a second. Nullopt from a
        /// worker before llm-worker-v3, which does not know the request, or on any failure: the processor's plan.
        [[nodiscard]] std::optional<LocalDeviceProbe> probe(const std::filesystem::path& worker, bo::LocalGpuMode mode,
                                                            std::stop_token stop) const;

        /// The request the worker would receive. NotAllowed or NotConfigured (worker or model missing) otherwise.
        [[nodiscard]] static std::expected<bo::LocalEngineRequest, bo::ProviderError> prepare(const LocalGenerationInput& input);

        /// A change larger than the pack is read in parts first (CommitDigest, task 7.8): one worker run per part,
        /// one after the other, then the message from their summaries. `onPart` follows the parts.
        [[nodiscard]] std::expected<bo::CommitProposal, bo::ProviderError>
        generate(const LocalGenerationInput& input, const ports::LocalEngineProgress& onProgress = {},
                 std::stop_token stop = {}, const LocalPartProgress& onPart = {}) const;

        /// Parts a commit message for `input` would be read in; 0 when the pack is enough (one request).
        [[nodiscard]] static std::size_t digestParts(const LocalGenerationInput& input);

        /// "Check the draft" with the local engine (task 7b.1), bounded by DraftReviewer::grammar.
        [[nodiscard]] std::expected<bo::DraftReview, bo::ProviderError>
        review(const LocalGenerationInput& input, const ports::LocalEngineProgress& onProgress = {},
               std::stop_token stop = {}) const;

        /// "Explain selection" with the local engine (task 7b.2), bounded by SelectionExplainer::grammar.
        [[nodiscard]] std::expected<bo::SelectionExplanation, bo::ProviderError>
        explain(const LocalGenerationInput& input, const ports::LocalEngineProgress& onProgress = {},
                std::stop_token stop = {}) const;

        /// "Assess two commits" with the local engine (task 7b.4), bounded by CommitSplitter::grammar.
        [[nodiscard]] std::expected<bo::CommitSplit, bo::ProviderError>
        split(const LocalGenerationInput& input, const ports::LocalEngineProgress& onProgress = {},
              std::stop_token stop = {}) const;

    private:
        [[nodiscard]] std::expected<std::string, bo::ProviderError>
        run(const LocalGenerationInput& input, const ports::LocalEngineProgress& onProgress, std::stop_token stop) const;
        [[nodiscard]] std::expected<std::string, bo::ProviderError>
        runRequest(const LocalGenerationInput& input, bo::LocalEngineRequest request,
                   const ports::LocalEngineProgress& onProgress, std::stop_token stop) const;

        ports::ILocalEngineRunner& runner_;
    };
} // namespace gf::ai::bl
