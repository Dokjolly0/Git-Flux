#pragma once

#include "core/modules/plugins/bl/plugin_json_reader.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gf::ai::bl::detail
{
    /// A small JSON tree for provider answers. Answers are capped by the transport (1 MiB) and nested at most
    /// 32 levels; the members of an object keep their order, so the reading never depends on key order.
    struct JsonValue
    {
        enum class Type
        {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object
        };

        // Defined after the class, where JsonValue is complete: clang instantiates the vector destructors at
        // the default member initializers otherwise, while the pair's JsonValue is still incomplete
        JsonValue() noexcept;
        ~JsonValue();
        JsonValue(const JsonValue&);
        JsonValue(JsonValue&&) noexcept;
        JsonValue& operator=(const JsonValue&);
        JsonValue& operator=(JsonValue&&) noexcept;

        Type type = Type::Null;
        bool boolean = false;
        double number = 0.0;
        std::string text{};
        std::vector<JsonValue> items{};
        std::vector<std::pair<std::string, JsonValue>> members{};

        [[nodiscard]] bool isObject() const noexcept { return type == Type::Object; }
        [[nodiscard]] bool isArray() const noexcept { return type == Type::Array; }
        [[nodiscard]] bool isString() const noexcept { return type == Type::String; }

        /// The member `key` of an object, or nullptr.
        [[nodiscard]] const JsonValue* find(const std::string_view key) const noexcept
        {
            if (type != Type::Object) return nullptr;
            for (const auto& [name, value] : members)
            {
                if (name == key) return &value;
            }
            return nullptr;
        }

        /// The string member `key`, or empty when it is missing or not a string.
        [[nodiscard]] std::string_view stringAt(const std::string_view key) const noexcept
        {
            const JsonValue* value = find(key);
            return value != nullptr && value->isString() ? std::string_view(value->text) : std::string_view{};
        }

        [[nodiscard]] bool trueAt(const std::string_view key) const noexcept
        {
            const JsonValue* value = find(key);
            return value != nullptr && value->type == Type::Bool && value->boolean;
        }
    };

    inline JsonValue::JsonValue() noexcept = default;
    inline JsonValue::~JsonValue() = default;
    inline JsonValue::JsonValue(const JsonValue&) = default;
    inline JsonValue::JsonValue(JsonValue&&) noexcept = default;
    inline JsonValue& JsonValue::operator=(const JsonValue&) = default;
    inline JsonValue& JsonValue::operator=(JsonValue&&) noexcept = default;

    namespace json_internal
    {
        using Reader = plugins::bl::detail::PluginJsonReader;

        inline bool parseValue(Reader& reader, JsonValue& out, const int depth)
        {
            if (depth > 32) return false;
            reader.skipWhitespace();
            const char c = reader.peek();
            if (c == '{')
            {
                out.type = JsonValue::Type::Object;
                (void)reader.consume('{');
                if (reader.consume('}')) return true;
                do
                {
                    auto key = reader.parseString();
                    if (!key || !reader.consume(':')) return false;
                    JsonValue member;
                    if (!parseValue(reader, member, depth + 1)) return false;
                    out.members.emplace_back(std::move(*key), std::move(member));
                } while (reader.consume(','));
                return reader.consume('}');
            }
            if (c == '[')
            {
                out.type = JsonValue::Type::Array;
                (void)reader.consume('[');
                if (reader.consume(']')) return true;
                do
                {
                    JsonValue item;
                    if (!parseValue(reader, item, depth + 1)) return false;
                    out.items.push_back(std::move(item));
                } while (reader.consume(','));
                return reader.consume(']');
            }
            if (c == '"')
            {
                auto text = reader.parseString();
                if (!text) return false;
                out.type = JsonValue::Type::String;
                out.text = std::move(*text);
                return true;
            }
            if (c == 't' || c == 'f' || c == 'n')
            {
                out.type = c == 'n' ? JsonValue::Type::Null : JsonValue::Type::Bool;
                out.boolean = c == 't';
                return reader.skipValue(depth).has_value();
            }
            auto number = reader.parseNumber();
            if (!number) return false;
            out.type = JsonValue::Type::Number;
            out.number = *number;
            return true;
        }
    } // namespace json_internal

    /// The document, or nothing when it is not valid JSON (trailing text included).
    [[nodiscard]] inline std::optional<JsonValue> parseJson(const std::string_view text)
    {
        json_internal::Reader reader(text);
        JsonValue root;
        if (!json_internal::parseValue(reader, root, 0)) return std::nullopt;
        reader.skipWhitespace();
        if (!reader.eof()) return std::nullopt;
        return root;
    }
} // namespace gf::ai::bl::detail
