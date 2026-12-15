#pragma once

#include "core/modules/ai/bo/ai_provider.hpp"

#include <expected>
#include <stop_token>

namespace gf::ai::ports
{
    /// Carries one HTTP POST. Implementations must not follow redirects, must honour the timeout, the response
    /// cap and the stop token, and must not log the request, the response or the headers.
    class IHttpTransport
    {
    public:
        virtual ~IHttpTransport() = default;

        [[nodiscard]] virtual std::expected<bo::HttpResponse, bo::HttpError>
        post(const bo::HttpRequest& request, std::stop_token stopToken) = 0;
    };
} // namespace gf::ai::ports
