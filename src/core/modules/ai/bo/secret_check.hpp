#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gf::ai::bo
{
    /// A secret scanner finding that falls inside the content about to be sent. Never holds the secret value.
    struct SecretFindingRef
    {
        std::string path;
        std::uint64_t startLine = 0;
        std::uint64_t endLine = 0;
        std::string ruleId;
        std::string description;

        auto operator<=>(const SecretFindingRef&) const = default;
    };

    /// Outcome of the secret scan for one content (pack and note), identified by `contentKey`.
    struct SecretCheck
    {
        enum class State
        {
            NotScanned, // no scanner installed and enabled: the preview says so, sending is not blocked
            Clear,      // scanned, nothing in the content
            Blocked,    // findings in the content: sending needs the user's "Send anyway"
            Failed      // the scan failed or timed out: sending is blocked, "Send anyway" does not apply
        };

        State state = State::NotScanned;
        std::vector<SecretFindingRef> findings;
        std::string contentKey;
        std::string message;

        auto operator<=>(const SecretCheck&) const = default;
    };

    /// "Send anyway": the findings the user accepted, for exactly one content.
    struct SecretOverride
    {
        std::string contentKey;
        std::vector<SecretFindingRef> acknowledged;

        auto operator<=>(const SecretOverride&) const = default;
    };
} // namespace gf::ai::bo
