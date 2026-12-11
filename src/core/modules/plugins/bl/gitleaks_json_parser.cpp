#include "core/modules/plugins/bl/gitleaks_json_parser.hpp"
#include "core/modules/plugins/bl/plugin_json_reader.hpp"
#include "core/shared/string_utils.hpp"

namespace gf::plugins::bl
{
    namespace
    {
        using detail::PluginJsonReader;

        [[nodiscard]] std::expected<bo::SecretFinding, bo::PluginError>
        parseFindingObject(PluginJsonReader& reader, const bool maskSecrets)
        {
            if (!reader.consume('{')) return PluginJsonReader::fail("Expected JSON object in Gitleaks report.");

            bo::SecretFinding f;
            std::string secret;
            reader.skipWhitespace();
            if (reader.consume('}')) return f;

            while (true)
            {
                auto key = reader.parseString();
                if (!key) return std::unexpected(key.error());
                if (!reader.consume(':')) return PluginJsonReader::fail("Expected ':' in Gitleaks finding object.");

                if (*key == "RuleID")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.ruleId = std::move(*v);
                }
                else if (*key == "Description")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.description = std::move(*v);
                }
                else if (*key == "File")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.file = std::move(*v);
                }
                else if (*key == "StartLine")
                {
                    auto v = reader.parseUint64();
                    if (!v) return std::unexpected(v.error());
                    f.startLine = *v;
                }
                else if (*key == "EndLine")
                {
                    auto v = reader.parseUint64();
                    if (!v) return std::unexpected(v.error());
                    f.endLine = *v;
                }
                else if (*key == "Secret")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    secret = std::move(*v);
                }
                else if (*key == "Match")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.matchedText = std::move(*v);
                }
                else if (*key == "Commit")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.commit = std::move(*v);
                }
                else if (*key == "Author")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.author = std::move(*v);
                }
                else if (*key == "Date")
                {
                    auto v = reader.parseString();
                    if (!v) return std::unexpected(v.error());
                    f.date = std::move(*v);
                }
                else if (*key == "Entropy")
                {
                    auto v = reader.parseNumber();
                    if (!v) return std::unexpected(v.error());
                    f.entropy = *v;
                }
                else
                {
                    if (auto skipped = reader.skipValue(2); !skipped) return std::unexpected(skipped.error());
                }

                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume('}')) break;
                return PluginJsonReader::fail("Expected ',' or '}' in Gitleaks finding object.");
            }
            if (!maskSecrets)
            {
                f.secretPreview = std::move(secret);
                return f;
            }

            f.secretPreview = GitleaksJsonParser::maskSecret(secret);
            constexpr std::string_view redacted = "REDACTED";
            auto position = secret.empty() ? std::string::npos : f.matchedText.find(secret);
            if (position == std::string::npos)
            {
                f.matchedText.clear();
            }
            else if (secret != redacted)
            {
                do
                {
                    f.matchedText.replace(position, secret.size(), redacted);
                    position = f.matchedText.find(secret, position + redacted.size());
                } while (position != std::string::npos);
            }
            return f;
        }
    } // namespace

    std::string GitleaksJsonParser::maskSecret(const std::string_view raw)
    {
        if (raw.empty()) return {};
        if (raw == "REDACTED") return "REDACTED";
        if (raw.size() <= 8) return "********";
        std::string masked;
        masked.reserve(12);
        masked.append(raw.substr(0, 3));
        masked.append("••••••");
        masked.append(raw.substr(raw.size() - 3));
        return masked;
    }

    std::expected<std::vector<bo::SecretFinding>, bo::PluginError>
    GitleaksJsonParser::parse(const std::string_view jsonText, const bool maskSecrets)
    {
        const std::string_view trimmed = core::trim(jsonText);
        if (trimmed.empty() || trimmed == "null")
        {
            return std::vector<bo::SecretFinding>{};
        }

        PluginJsonReader reader(trimmed);
        if (!reader.consume('['))
        {
            return PluginJsonReader::fail("Gitleaks report did not start with a JSON array.");
        }

        std::vector<bo::SecretFinding> findings;
        reader.skipWhitespace();
        if (!reader.consume(']'))
        {
            while (true)
            {
                auto item = parseFindingObject(reader, maskSecrets);
                if (!item) return std::unexpected(item.error());
                findings.push_back(std::move(*item));

                reader.skipWhitespace();
                if (reader.consume(',')) continue;
                if (reader.consume(']')) break;
                return PluginJsonReader::fail("Expected ',' or ']' in Gitleaks JSON report.");
            }
        }

        reader.skipWhitespace();
        if (!reader.eof())
        {
            return PluginJsonReader::fail("Unexpected trailing characters in Gitleaks JSON report.");
        }
        return findings;
    }
} // namespace gf::plugins::bl
