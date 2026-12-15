#include "core/modules/ai/bl/openai_compatible_protocol.hpp"

#include "core/modules/plugins/bl/plugin_json_reader.hpp"

namespace gf::ai::bl
{
    namespace
    {
        using Reader = plugins::bl::detail::PluginJsonReader;
        using Kind = bo::ProviderError::Kind;

        std::unexpected<bo::ProviderError> malformed()
        {
            return std::unexpected(bo::ProviderError{.kind = Kind::MalformedResponse, .httpStatus = 200, .detail = {}});
        }

        /// Calls `onKey(key)` for every member of the object at the reader's position; `onKey` must read the value.
        template <typename OnKey>
        bool readObject(Reader& reader, OnKey&& onKey)
        {
            if (!reader.consume('{')) return false;
            if (reader.consume('}')) return true;
            do
            {
                auto key = reader.parseString();
                if (!key || !reader.consume(':')) return false;
                if (!onKey(*key)) return false;
            } while (reader.consume(','));
            return reader.consume('}');
        }

        bool skip(Reader& reader)
        {
            return reader.skipValue(0).has_value();
        }

        /// {"message":{"content":"..."}, ...}: the content of a choice
        bool readChoice(Reader& reader, std::optional<std::string>& content)
        {
            return readObject(reader, [&](const std::string& key)
            {
                if (key != "message") return skip(reader);
                return readObject(reader, [&](const std::string& field)
                {
                    if (field != "content") return skip(reader);
                    reader.skipWhitespace();
                    if (reader.peek() == 'n') return skip(reader); // null
                    auto text = reader.parseString();
                    if (!text) return false;
                    content = std::move(*text);
                    return true;
                });
            });
        }

        std::string cleanDetail(std::string_view text)
        {
            std::string out;
            for (const char c : text)
            {
                if (out.size() >= 300) break;
                out.push_back(static_cast<unsigned char>(c) < 0x20 ? ' ' : c);
            }
            return out;
        }
    } // namespace

    std::expected<std::string, bo::ProviderError> OpenAiCompatibleProtocol::parseAnswer(const std::string_view body)
    {
        Reader reader(body);
        std::optional<std::string> content;
        bool sawChoices = false;
        const bool ok = readObject(reader, [&](const std::string& key)
        {
            if (key != "choices") return skip(reader);
            sawChoices = true;
            if (!reader.consume('[')) return false;
            if (reader.consume(']')) return true;
            bool first = true;
            do
            {
                if (first)
                {
                    if (!readChoice(reader, content)) return false;
                    first = false;
                }
                else if (!skip(reader))
                {
                    return false;
                }
            } while (reader.consume(','));
            return reader.consume(']');
        });
        if (!ok || !sawChoices) return malformed();
        if (!content || content->find_first_not_of(" \t\r\n") == std::string::npos)
        {
            return std::unexpected(bo::ProviderError{.kind = Kind::EmptyAnswer, .httpStatus = 200, .detail = {}});
        }
        return std::move(*content);
    }

    bo::ProviderError OpenAiCompatibleProtocol::errorFor(const int status, const std::string_view body)
    {
        bo::ProviderError error{.kind = Kind::BadRequest, .httpStatus = status, .detail = {}};
        if (status == 401 || status == 403) error.kind = Kind::Unauthorized;
        else if (status == 404) error.kind = Kind::NotFound;
        else if (status == 408) error.kind = Kind::Timeout;
        else if (status == 429) error.kind = Kind::RateLimited;
        else if (status >= 500) error.kind = Kind::ServerError;
        else if (status >= 300 && status < 400) error.kind = Kind::Redirect;

        // {"error":{"message":"..."}} or {"error":"..."}
        Reader reader(body);
        std::string detail;
        (void)readObject(reader, [&](const std::string& key)
        {
            if (key != "error") return skip(reader);
            reader.skipWhitespace();
            if (reader.peek() == '"')
            {
                auto text = reader.parseString();
                if (text) detail = *text;
                return text.has_value();
            }
            if (reader.peek() != '{') return skip(reader);
            return readObject(reader, [&](const std::string& field)
            {
                reader.skipWhitespace();
                if (field != "message" || reader.peek() != '"') return skip(reader);
                auto text = reader.parseString();
                if (text) detail = *text;
                return text.has_value();
            });
        });
        error.detail = cleanDetail(detail);
        return error;
    }

    bo::ProviderError OpenAiCompatibleProtocol::fromTransport(const bo::HttpError& error)
    {
        Kind kind = Kind::Network;
        switch (error.kind)
        {
        case bo::HttpError::Kind::Timeout: kind = Kind::Timeout; break;
        case bo::HttpError::Kind::Network: kind = Kind::Network; break;
        case bo::HttpError::Kind::Redirect: kind = Kind::Redirect; break;
        case bo::HttpError::Kind::TooLarge: kind = Kind::MalformedResponse; break;
        case bo::HttpError::Kind::Cancelled: kind = Kind::Cancelled; break;
        }
        return bo::ProviderError{.kind = kind, .httpStatus = 0, .detail = cleanDetail(error.message)};
    }
} // namespace gf::ai::bl
