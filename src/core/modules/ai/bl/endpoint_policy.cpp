#include "core/modules/ai/bl/endpoint_policy.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string>

namespace gf::ai::bl
{
    namespace
    {
        std::unexpected<bo::ProviderError> invalid(std::string detail)
        {
            return std::unexpected(bo::ProviderError{.kind = bo::ProviderError::Kind::InvalidEndpoint, .httpStatus = 0,
                                                     .detail = std::move(detail)});
        }

        std::string lower(std::string_view text)
        {
            std::string out(text);
            std::ranges::transform(out, out.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        bool isIpv4Loopback(const std::string_view host)
        {
            // Four decimal octets, the first one 127
            int parts = 0;
            std::size_t start = 0;
            while (start <= host.size())
            {
                const std::size_t end = std::min(host.find('.', start), host.size());
                const std::string_view part = host.substr(start, end - start);
                unsigned value = 256;
                if (part.empty() || part.size() > 3
                    || std::from_chars(part.data(), part.data() + part.size(), value).ptr != part.data() + part.size()
                    || value > 255)
                {
                    return false;
                }
                if (parts == 0 && value != 127) return false;
                ++parts;
                start = end + 1;
                if (end == host.size()) break;
            }
            return parts == 4;
        }
    } // namespace

    bool EndpointPolicy::isLoopbackHost(const std::string_view host) noexcept
    {
        return host == "localhost" || host == "[::1]" || isIpv4Loopback(host);
    }

    std::expected<bo::ProviderEndpoint, bo::ProviderError> EndpointPolicy::parse(std::string_view url)
    {
        while (!url.empty() && (url.front() == ' ' || url.front() == '\t')) url.remove_prefix(1);
        while (!url.empty() && (url.back() == ' ' || url.back() == '\t')) url.remove_suffix(1);
        if (url.empty()) return std::unexpected(bo::ProviderError{.kind = bo::ProviderError::Kind::NotConfigured,
                                                                  .httpStatus = 0, .detail = {}});
        if (std::ranges::any_of(url, [](const unsigned char c) { return c <= 0x20 || c == 0x7f || c == '\\'; }))
        {
            return invalid("The URL contains spaces or control characters.");
        }

        bo::ProviderEndpoint endpoint;
        const auto schemeEnd = url.find("://");
        if (schemeEnd == std::string_view::npos) return invalid("The URL must start with https://.");
        endpoint.scheme = lower(url.substr(0, schemeEnd));
        if (endpoint.scheme != "https" && endpoint.scheme != "http") return invalid("Only https:// and http:// URLs are supported.");
        std::string_view rest = url.substr(schemeEnd + 3);
        if (rest.find_first_of("?#") != std::string_view::npos) return invalid("The URL must not have a query or a fragment.");

        const auto pathStart = rest.find('/');
        const std::string_view authority = rest.substr(0, pathStart);
        std::string_view path = pathStart == std::string_view::npos ? std::string_view() : rest.substr(pathStart);
        if (authority.find('@') != std::string_view::npos) return invalid("Put the API key in its own field, not in the URL.");

        std::string_view hostPart = authority;
        std::string_view portPart;
        if (authority.starts_with('['))
        {
            const auto close = authority.find(']');
            if (close == std::string_view::npos) return invalid("The IPv6 address is not closed.");
            hostPart = authority.substr(0, close + 1);
            const std::string_view after = authority.substr(close + 1);
            if (!after.empty())
            {
                if (!after.starts_with(':')) return invalid("Unexpected text after the host.");
                portPart = after.substr(1);
            }
            if (!std::ranges::all_of(hostPart.substr(1, hostPart.size() - 2),
                                     [](const unsigned char c) { return std::isxdigit(c) || c == ':' || c == '.'; }))
            {
                return invalid("The IPv6 address is not valid.");
            }
        }
        else
        {
            const auto colon = authority.find(':');
            hostPart = authority.substr(0, colon);
            if (colon != std::string_view::npos) portPart = authority.substr(colon + 1);
            if (!std::ranges::all_of(hostPart, [](const unsigned char c) { return std::isalnum(c) || c == '.' || c == '-'; }))
            {
                return invalid("The host name is not valid.");
            }
        }
        if (hostPart.empty() || hostPart == "[]") return invalid("The URL has no host.");
        endpoint.host = lower(hostPart);
        if (!portPart.empty() || authority.ends_with(':'))
        {
            unsigned port = 0;
            if (portPart.empty()
                || std::from_chars(portPart.data(), portPart.data() + portPart.size(), port).ptr != portPart.data() + portPart.size()
                || port == 0 || port > 65535)
            {
                return invalid("The port is not valid.");
            }
            endpoint.port = static_cast<std::uint16_t>(port);
        }

        while (path.ends_with('/')) path.remove_suffix(1);
        for (std::size_t start = 0; start < path.size();)
        {
            const std::size_t end = std::min(path.find('/', start + 1), path.size());
            const std::string_view segment = path.substr(start + 1, end - start - 1);
            if (segment == ".." || segment == ".") return invalid("The URL path must not contain '.' or '..'.");
            start = end;
        }
        endpoint.path = std::string(path);
        endpoint.loopback = isLoopbackHost(endpoint.host);
        if (endpoint.scheme == "http" && !endpoint.loopback)
        {
            return std::unexpected(bo::ProviderError{.kind = bo::ProviderError::Kind::InsecureEndpoint, .httpStatus = 0,
                                                     .detail = "http:// is accepted only on this computer (localhost, 127.0.0.1, [::1])."});
        }
        return endpoint;
    }
} // namespace gf::ai::bl
