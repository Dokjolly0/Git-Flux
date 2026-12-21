#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <expected>
#include <string_view>

namespace gf::ai::bl
{
    /// Turns the model's text into subject and body, with the same rules for every provider:
    /// - reasoning blocks (<think>...</think>), code fences and a "Commit message:" / "Subject:" label are removed;
    /// - the subject is the first non-empty line, without surrounding quotes or backticks;
    /// - the body is the rest, trailing spaces removed, at most one empty line in a row;
    /// - an answer with no subject is EmptyAnswer.
    class CommitProposalParser
    {
    public:
        [[nodiscard]] static std::expected<bo::CommitProposal, bo::ProviderError> parse(std::string_view text);
    };
} // namespace gf::ai::bl
