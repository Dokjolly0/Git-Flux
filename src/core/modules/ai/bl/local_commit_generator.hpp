#pragma once

#include "core/modules/ai/bo/ai_preferences.hpp"
#include "core/modules/ai/bo/ai_provider.hpp"
#include "core/modules/ai/bo/commit_split.hpp"
#include "core/modules/ai/bo/commit_style.hpp"
#include "core/modules/ai/bo/draft_review.hpp"
#include "core/modules/ai/bo/evidence_models.hpp"
#include "core/modules/ai/bo/local_engine_catalog.hpp"
#include "core/modules/ai/bo/selection_explanation.hpp"
#include "core/modules/ai/ports/local_engine_runner.hpp"

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>

namespace gf::ai::bl
{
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
    };

    /// Commit messages from the managed local engine (task 7.5c). Nothing leaves the device, so there is no
    /// consent step and Local only repositories may use it; AI off or a Disabled repository refuse it. The prompt
    /// is the one the providers receive (CommitPromptBuilder), with Qwen3's thinking off and a grammar that
    /// bounds the answer (LocalEngineProtocol::commitGrammar).
    class LocalCommitGenerator
    {
    public:
        explicit LocalCommitGenerator(ports::ILocalEngineRunner& runner) noexcept;

        /// The request the worker would receive. NotAllowed or NotConfigured (worker or model missing) otherwise.
        [[nodiscard]] static std::expected<bo::LocalEngineRequest, bo::ProviderError> prepare(const LocalGenerationInput& input);

        [[nodiscard]] std::expected<bo::CommitProposal, bo::ProviderError>
        generate(const LocalGenerationInput& input, const ports::LocalEngineProgress& onProgress = {},
                 std::stop_token stop = {}) const;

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

        ports::ILocalEngineRunner& runner_;
    };
} // namespace gf::ai::bl
