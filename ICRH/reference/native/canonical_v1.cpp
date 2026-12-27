#include <algorithm>
#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

constexpr std::int64_t kMaxSafeInteger = 9007199254740991LL;

std::vector<std::uint32_t> decode_utf8(const std::string& value) {
    std::vector<std::uint32_t> codepoints;
    for (std::size_t i = 0; i < value.size();) {
        const auto first = static_cast<unsigned char>(value[i]);
        std::uint32_t codepoint = 0;
        std::size_t length = 0;
        if (first <= 0x7F) {
            codepoint = first;
            length = 1;
        } else if (first >= 0xC2 && first <= 0xDF) {
            codepoint = first & 0x1F;
            length = 2;
        } else if (first >= 0xE0 && first <= 0xEF) {
            codepoint = first & 0x0F;
            length = 3;
        } else if (first >= 0xF0 && first <= 0xF4) {
            codepoint = first & 0x07;
            length = 4;
        } else {
            throw std::invalid_argument("invalid UTF-8 leading byte");
        }
        if (i + length > value.size()) {
            throw std::invalid_argument("truncated UTF-8 sequence");
        }
        for (std::size_t offset = 1; offset < length; ++offset) {
            const auto next = static_cast<unsigned char>(value[i + offset]);
            if ((next & 0xC0) != 0x80) {
                throw std::invalid_argument("invalid UTF-8 continuation byte");
            }
            codepoint = (codepoint << 6) | (next & 0x3F);
        }
        if ((length == 2 && codepoint < 0x80) ||
            (length == 3 && codepoint < 0x800) ||
            (length == 4 && codepoint < 0x10000) ||
            (codepoint >= 0xD800 && codepoint <= 0xDFFF) ||
            codepoint > 0x10FFFF) {
            throw std::invalid_argument("invalid Unicode scalar value");
        }
        codepoints.push_back(codepoint);
        i += length;
    }
    return codepoints;
}

struct UnicodeScalarLess {
    bool operator()(const std::string& left, const std::string& right) const {
        const auto left_points = decode_utf8(left);
        const auto right_points = decode_utf8(right);
        return std::lexicographical_compare(
            left_points.begin(), left_points.end(),
            right_points.begin(), right_points.end());
    }
};

struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, UnicodeScalarLess>;
    using Storage = std::variant<std::nullptr_t, bool, std::int64_t,
                                 std::string, Array, Object>;
    Storage value;

    JsonValue(std::nullptr_t) : value(nullptr) {}
    JsonValue(bool item) : value(item) {}
    JsonValue(std::int64_t item) : value(item) {}
    JsonValue(double) = delete;
    JsonValue(const char* item) : value(std::string(item)) {}
    JsonValue(std::string item) : value(std::move(item)) {}
    JsonValue(Array item) : value(std::move(item)) {}
    JsonValue(Object item) : value(std::move(item)) {}
};

static_assert(!std::is_constructible<JsonValue, double>::value,
              "canonical JSON v1 must not represent floating-point values");

void append_escaped_string(const std::string& value, std::string& output) {
    (void)decode_utf8(value);
    output.push_back('"');
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char byte : value) {
        switch (byte) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (byte < 0x20) {
                    output += "\\u00";
                    output.push_back(hex[(byte >> 4) & 0x0F]);
                    output.push_back(hex[byte & 0x0F]);
                } else {
                    output.push_back(static_cast<char>(byte));
                }
        }
    }
    output.push_back('"');
}

void append_json(const JsonValue& item, std::string& output) {
    if (std::holds_alternative<std::nullptr_t>(item.value)) {
        output += "null";
    } else if (const auto* boolean = std::get_if<bool>(&item.value)) {
        output += *boolean ? "true" : "false";
    } else if (const auto* integer = std::get_if<std::int64_t>(&item.value)) {
        if (*integer < -kMaxSafeInteger || *integer > kMaxSafeInteger) {
            throw std::invalid_argument("integer outside canonical JSON v1 safe range");
        }
        output += std::to_string(*integer);
    } else if (const auto* string = std::get_if<std::string>(&item.value)) {
        append_escaped_string(*string, output);
    } else if (const auto* array = std::get_if<JsonValue::Array>(&item.value)) {
        output.push_back('[');
        bool first = true;
        for (const auto& child : *array) {
            if (!first) output.push_back(',');
            first = false;
            append_json(child, output);
        }
        output.push_back(']');
    } else {
        const auto& object = std::get<JsonValue::Object>(item.value);
        output.push_back('{');
        bool first = true;
        for (const auto& pair : object) {
            if (!first) output.push_back(',');
            first = false;
            append_escaped_string(pair.first, output);
            output.push_back(':');
            append_json(pair.second, output);
        }
        output.push_back('}');
    }
}

std::string canonical(const JsonValue& value) {
    std::string output;
    append_json(value, output);
    return output;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || std::string(argv[1]).size() != 64) return 2;
    try {
        const std::string event_hash(argv[1]);
        const JsonValue::Object nested{
            {"alpha", JsonValue(std::string("\xCE\xA9"))},
            {"z", JsonValue("last")},
        };
        const JsonValue::Object payload{
            {"claim", JsonValue("Golden vector")},
            {"count", JsonValue(std::int64_t{3})},
            {"enabled", JsonValue(true)},
            {"nested", JsonValue(nested)},
        };
        const JsonValue::Object actor{
            {"id", JsonValue("founder-1")},
            {"kind", JsonValue("human")},
        };
        const JsonValue event(JsonValue::Object{
            {"actor", JsonValue(actor)},
            {"event_id", JsonValue("11111111-1111-4111-8111-111111111111")},
            {"event_type", JsonValue("claim.recorded")},
            {"evidence_refs", JsonValue(JsonValue::Array{JsonValue("evidence:fixture-001")})},
            {"links", JsonValue(JsonValue::Array{})},
            {"occurred_at", JsonValue("2026-12-27T00:00:00+00:00")},
            {"payload", JsonValue(payload)},
            {"provenance", JsonValue("founder-provided")},
            {"schema_version", JsonValue("1")},
        });
        const JsonValue chain_body(JsonValue::Object{
            {"event", event},
            {"previous_hash", JsonValue("GENESIS")},
        });
        const JsonValue chain_item(JsonValue::Object{
            {"event", event},
            {"event_hash", JsonValue(event_hash)},
            {"previous_hash", JsonValue("GENESIS")},
        });
        const JsonValue package_body(JsonValue::Object{
            {"created_at", JsonValue("2026-12-27T00:00:01+00:00")},
            {"event_count", JsonValue(std::int64_t{1})},
            {"events", JsonValue(JsonValue::Array{chain_item})},
            {"format_version", JsonValue("icrh-package/1")},
            {"head_hash", JsonValue(event_hash)},
        });
        const JsonValue bounds(JsonValue::Object{
            {"max", JsonValue(std::int64_t{9007199254740991LL})},
            {"min", JsonValue(std::int64_t{-9007199254740991LL})},
        });
        const JsonValue unicode_keys(JsonValue::Object{
            {"\xF0\x90\x80\x80", JsonValue(std::int64_t{2})},
            {"\xEE\x80\x80", JsonValue(std::int64_t{1})},
        });
        const JsonValue escaped_string(JsonValue::Object{
            {"escaped", JsonValue(std::string("quote\" slash\\ line\n tab\t control\x01"))},
        });

        bool rejected_large_integer = false;
        try {
            (void)canonical(JsonValue(std::int64_t{9007199254740992LL}));
        } catch (const std::invalid_argument&) {
            rejected_large_integer = true;
        }
        bool rejected_invalid_utf8 = false;
        try {
            (void)canonical(JsonValue(std::string("\xED\xA0\x80", 3)));
        } catch (const std::invalid_argument&) {
            rejected_invalid_utf8 = true;
        }
        if (!rejected_large_integer || !rejected_invalid_utf8) return 3;

        std::cout << canonical(event) << '\n'
                  << canonical(chain_body) << '\n'
                  << canonical(package_body) << '\n'
                  << canonical(bounds) << '\n'
                  << canonical(unicode_keys) << '\n'
                  << canonical(escaped_string) << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
