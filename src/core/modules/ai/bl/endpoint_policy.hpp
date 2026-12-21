#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <expected>
#include <string_view>

namespace gf::ai::bl
{
    /// Which base URLs GitFlux sends to. An endpoint is a service outside the process even on localhost: it may
    /// forward the data. So:
    /// - https:// anywhere; http:// only on explicit loopback hosts (localhost, 127.0.0.0/8, [::1]);
    /// - no user name or password in the URL, no query or fragment, no ".." segment, no spaces or controls;
    /// - the path is kept as given ("/v1"), trailing slashes removed; the call goes to path + "/chat/completions".
    class EndpointPolicy
    {
    public:
        [[nodiscard]] static std::expected<bo::ProviderEndpoint, bo::ProviderError> parse(std::string_view baseUrl);
        [[nodiscard]] static bool isLoopbackHost(std::string_view host) noexcept;
    };
} // namespace gf::ai::bl
