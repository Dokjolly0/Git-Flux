#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::ai::bo
{
    /// The protocol GitFlux speaks to the provider (task 7.4b). The first one works with every server that
    /// copies OpenAI's chat completions; the others are the providers' own APIs.
    enum class ProviderKind
    {
        OpenAiCompatible, // POST {base}/chat/completions, Authorization: Bearer
        OpenAi,           // POST {base}/responses with store:false, Authorization: Bearer
        Gemini,           // POST {base}/models/{model}:generateContent, x-goog-api-key
        Anthropic         // POST {base}/messages, x-api-key and anthropic-version
    };

    [[nodiscard]] constexpr std::string_view providerKindId(const ProviderKind kind) noexcept
    {
        switch (kind)
        {
        case ProviderKind::OpenAi: return "openai";
        case ProviderKind::Gemini: return "gemini";
        case ProviderKind::Anthropic: return "anthropic";
        case ProviderKind::OpenAiCompatible: break;
        }
        return "openai_compatible";
    }

    /// Unknown values fall back to the compatible protocol, which needs an explicit base URL anyway.
    [[nodiscard]] constexpr ProviderKind providerKindFromId(const std::string_view id) noexcept
    {
        if (id == "openai") return ProviderKind::OpenAi;
        if (id == "gemini") return ProviderKind::Gemini;
        if (id == "anthropic") return ProviderKind::Anthropic;
        return ProviderKind::OpenAiCompatible;
    }

    /// Base URL proposed when the user picks a native provider. Empty for the compatible protocol: the user
    /// names the server.
    [[nodiscard]] constexpr std::string_view defaultBaseUrl(const ProviderKind kind) noexcept
    {
        switch (kind)
        {
        case ProviderKind::OpenAi: return "https://api.openai.com/v1";
        case ProviderKind::Gemini: return "https://generativelanguage.googleapis.com/v1beta";
        case ProviderKind::Anthropic: return "https://api.anthropic.com/v1";
        case ProviderKind::OpenAiCompatible: break;
        }
        return {};
    }

    /// Native providers always authenticate with a key; compatible servers on the device often need none.
    [[nodiscard]] constexpr bool requiresKey(const ProviderKind kind) noexcept
    {
        return kind != ProviderKind::OpenAiCompatible;
    }

    /// The provider the user configured (Settings > AI). The API key is stored encrypted with CryptoVault and
    /// bound to the base URL it was entered for: another URL never receives it.
    struct AiProviderSettings
    {
        ProviderKind kind = ProviderKind::OpenAiCompatible;
        /// Explicit base URL, e.g. "https://api.example.com/v1" or "http://127.0.0.1:11434/v1".
        std::string baseUrl{};
        std::string model{};
        /// CryptoVault output encoded by encodeSecret() (desktop), empty when there is no key.
        std::string encryptedKey{};
        /// Base URL the key was saved for.
        std::string keyDestination{};

        [[nodiscard]] bool hasKey() const noexcept { return !encryptedKey.empty() && keyDestination == baseUrl; }

        auto operator<=>(const AiProviderSettings&) const = default;
    };

    /// A parsed and accepted endpoint.
    struct ProviderEndpoint
    {
        std::string scheme; // "https", or "http" on loopback only
        std::string host;   // lower case, brackets kept for IPv6 ("[::1]")
        std::uint16_t port = 0;
        std::string path;   // without the trailing '/'
        bool loopback = false;

        /// "host[:port]" as shown to the user.
        [[nodiscard]] std::string authority() const
        {
            const bool defaultPort = port == 0 || (scheme == "https" && port == 443) || (scheme == "http" && port == 80);
            return defaultPort ? host : host + ":" + std::to_string(port);
        }

        /// Base URL + `suffix` (which starts with '/').
        [[nodiscard]] std::string urlWith(const std::string_view suffix) const
        {
            return scheme + "://" + authority() + path + std::string(suffix);
        }

        /// URL of the chat completions call: base URL + "/chat/completions".
        [[nodiscard]] std::string chatCompletionsUrl() const { return urlWith("/chat/completions"); }

        auto operator<=>(const ProviderEndpoint&) const = default;
    };

    /// One HTTP POST, built by the core and carried by an IHttpTransport. Never logged.
    struct HttpRequest
    {
        std::string url;
        std::vector<std::pair<std::string, std::string>> headers;
        std::string body;
        std::chrono::milliseconds timeout{60000};
        /// Responses larger than this fail (the answer of a commit message is small).
        std::size_t maxResponseBytes = 1024 * 1024;
    };

    struct HttpResponse
    {
        int status = 0;
        std::string body;
    };

    struct HttpError
    {
        enum class Kind
        {
            Timeout,
            Network,     // DNS, connection, TLS
            Redirect,    // a 3xx: requests with code or credentials never follow redirects
            TooLarge,
            Cancelled
        };

        Kind kind = Kind::Network;
        /// Short transport message (no request or response content).
        std::string message;
    };

    /// A proposed commit message. Plain text: GitFlux never renders it as rich text.
    struct CommitProposal
    {
        std::string subject;
        std::string body;

        auto operator<=>(const CommitProposal&) const = default;
    };

    /// Why a generation did not produce a proposal. In every case the user's draft stays as it is.
    struct ProviderError
    {
        enum class Kind
        {
            NotAllowed,       // AI off, repository Disabled or Local only: nothing may leave the device
            NotConfigured,    // no base URL or model, a model id the URL cannot carry, or a native provider without key
            InvalidEndpoint,  // not a URL GitFlux accepts
            InsecureEndpoint, // http:// outside loopback
            SecretsBlocked,   // findings not accepted, or the scan failed
            NotApproved,      // no approval, or the approval is for other content or another destination
            Unauthorized,     // 401 / 403
            NotFound,         // 404: wrong base URL or model
            RateLimited,      // 429
            ServerError,      // 5xx
            BadRequest,       // other 4xx (context too long, unsupported parameter...)
            Timeout,
            Network,
            Redirect,
            MalformedResponse,
            EmptyAnswer,
            Truncated,        // the answer hit the output limit (reasoning models spend it thinking)
            Refused,          // the provider's safety filters declined the request
            Cancelled
        };

        Kind kind = Kind::Network;
        int httpStatus = 0;
        /// Short detail for the user (provider error message, trimmed and capped; never the request).
        std::string detail;
    };
} // namespace gf::ai::bo
