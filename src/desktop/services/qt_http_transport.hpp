#pragma once

#include "core/modules/ai/ports/http_transport.hpp"

namespace gf::desktop
{
    /// IHttpTransport over Qt Network, for the AI providers. Blocking: call it from a worker thread (it runs its
    /// own event loop there). Each call uses a fresh QNetworkAccessManager: no cookies, no cache, no connection
    /// shared with other features.
    ///
    /// - Redirects are never followed: a 3xx is HttpError::Redirect (requests carry code and credentials).
    /// - `timeout` bounds the whole exchange, not only the silence between packets.
    /// - A response larger than `maxResponseBytes` is aborted (TooLarge).
    /// - The stop token aborts the request (Cancelled).
    /// - Nothing is logged: no URL, header, body or error text reaches qDebug.
    class QtHttpTransport final : public ai::ports::IHttpTransport
    {
    public:
        [[nodiscard]] std::expected<ai::bo::HttpResponse, ai::bo::HttpError>
        post(const ai::bo::HttpRequest& request, std::stop_token stopToken) override;
    };
} // namespace gf::desktop
