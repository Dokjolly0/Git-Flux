#include "core/modules/ai/bl/local_commit_generator.hpp"

#include "core/modules/ai/bl/ai_access_policy.hpp"
#include "core/modules/ai/bl/commit_prompt.hpp"
#include "core/modules/ai/bl/commit_proposal_parser.hpp"
#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "core/shared/utf8_path.hpp"

#include <system_error>

namespace gf::ai::bl
{
    namespace
    {
        using Kind = bo::ProviderError::Kind;

        std::unexpected<bo::ProviderError> fail(const Kind kind, std::string detail = {})
        {
            return std::unexpected(bo::ProviderError{.kind = kind, .httpStatus = 0, .detail = std::move(detail)});
        }

        bool isFile(const std::filesystem::path& path)
        {
            std::error_code ec;
            return !path.empty() && path.is_absolute() && std::filesystem::is_regular_file(path, ec);
        }
    } // namespace

    LocalCommitGenerator::LocalCommitGenerator(ports::ILocalEngineRunner& runner) noexcept
        : runner_(runner)
    {
    }

    std::expected<bo::LocalEngineRequest, bo::ProviderError> LocalCommitGenerator::prepare(const LocalGenerationInput& input)
    {
        if (!AiAccessPolicy::allows(input.preferences, input.repositoryId, AiCapability::LocalInference))
        {
            return fail(Kind::NotAllowed);
        }
        if (!isFile(input.worker)) return fail(Kind::NotConfigured, "local worker");
        if (!isFile(input.modelPath) || input.modelPath.extension() != ".gguf") return fail(Kind::NotConfigured, "local model");

        const CommitPrompt prompt = CommitPromptBuilder::build(input.pack, input.style, input.note, input.language);
        bo::LocalEngineRequest request;
        request.modelPath = core::pathToUtf8(input.modelPath);
        request.format = input.model.format;
        request.system = prompt.system;
        request.user = prompt.user;
        request.grammar = LocalEngineProtocol::commitGrammar(input.style);
        request.maxTokens = input.maxAnswerTokens;
        request.threads = input.threads;
        request.contextLimit = input.model.contextTokens;
        request.temperature = 0.2;
        return request;
    }

    std::expected<bo::CommitProposal, bo::ProviderError> LocalCommitGenerator::generate(const LocalGenerationInput& input,
                                                                                       const ports::LocalEngineProgress& onProgress,
                                                                                       const std::stop_token stop) const
    {
        auto request = prepare(input);
        if (!request) return std::unexpected(request.error());
        if (stop.stop_requested()) return fail(Kind::Cancelled);

        const auto done = runner_.run(ports::LocalEngineRun{.worker = input.worker, .request = std::move(*request)}, onProgress, stop);
        if (!done) return std::unexpected(done.error());
        if (done->code == "length") return fail(Kind::Truncated);
        return CommitProposalParser::parse(done->text);
    }
} // namespace gf::ai::bl
