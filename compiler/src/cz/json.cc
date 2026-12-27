#include "cz/json.h"

#include <charconv>
#include <cmath>

#include <fmt/format.h>


namespace cz { namespace {


/// More than this is most likely something that tries to use all of the stack
constexpr std::size_t max_depth = 200;


void
add_utf8(std::string* to, unsigned int code)
{
    const auto add = [to](unsigned int byte) { *to += static_cast<char>(static_cast<unsigned char>(byte)); };
    if(code < 0x80) { add(code); }
    else if(code < 0x800) { add(0xc0 | (code >> 6)); add(0x80 | (code & 0x3f)); }
    else if(code < 0x10000) { add(0xe0 | (code >> 12)); add(0x80 | ((code >> 6) & 0x3f)); add(0x80 | (code & 0x3f)); }
    else { add(0xf0 | (code >> 18)); add(0x80 | ((code >> 12) & 0x3f)); add(0x80 | ((code >> 6) & 0x3f)); add(0x80 | (code & 0x3f)); }
}


/// Every function returns false (or nullopt) if the text isn't valid
struct JsonParser
{
    std::string_view text;
    std::size_t current = 0;

    char
    peek() const
    {
        return current < text.size() ? text[current] : '\0';
    }

    void
    skip_space()
    {
        while(peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r') { current += 1; }
    }

    bool
    match(std::string_view expected)
    {
        if(text.substr(current, expected.size()) != expected) { return false; }
        current += expected.size();
        return true;
    }

    std::optional<unsigned int>
    parse_hex()
    {
        unsigned int ret = 0;
        const auto* const start = text.data() + current;
        if(current + 4 > text.size()) { return std::nullopt; }
        const auto result = std::from_chars(start, start + 4, ret, 16);
        if(result.ec != std::errc{} || result.ptr != start + 4) { return std::nullopt; }
        current += 4;
        return ret;
    }

    bool
    parse_escape(std::string* to)
    {
        const auto c = peek();
        current += 1;
        switch(c)
        {
        case '"': case '\\': case '/': *to += c; return true;
        case 'b': *to += '\b'; return true;
        case 'f': *to += '\f'; return true;
        case 'n': *to += '\n'; return true;
        case 'r': *to += '\r'; return true;
        case 't': *to += '\t'; return true;
        case 'u': break;
        default: return false;
        }
        const auto first = parse_hex();
        if(first.has_value() == false) { return false; }
        if(*first < 0xd800 || *first > 0xdfff)
        {
            add_utf8(to, *first);
            return true;
        }
        // half of a character, the other half has to be next
        const auto second = *first < 0xdc00 && match("\\u") ? parse_hex() : std::nullopt;
        const auto is_ok = second && *second >= 0xdc00 && *second <= 0xdfff;
        add_utf8(to, is_ok ? 0x10000 + ((*first - 0xd800) << 10) + (*second - 0xdc00) : 0xfffd);
        return true;
    }

    std::optional<std::string>
    parse_string()
    {
        if(match("\"") == false) { return std::nullopt; }
        std::string ret;
        while(current < text.size())
        {
            const auto c = text[current];
            current += 1;
            if(c == '"') { return ret; }
            if(c != '\\') { ret += c; }
            else if(parse_escape(&ret) == false) { return std::nullopt; }
        }
        return std::nullopt;
    }

    std::optional<Json>
    parse_number()
    {
        double ret = 0;
        const auto* const start = text.data() + current;
        const auto result = std::from_chars(start, text.data() + text.size(), ret);
        if(result.ec != std::errc{} || std::isfinite(ret) == false) { return std::nullopt; }
        current += static_cast<std::size_t>(result.ptr - start);
        auto json = Json{};
        json.value = ret;
        return json;
    }

    std::optional<Json>
    parse_array(std::size_t depth)
    {
        Json::Array ret;
        skip_space();
        if(match("]")) { return Json{std::move(ret)}; }
        while(true)
        {
            auto value = parse_value(depth);
            if(value.has_value() == false) { return std::nullopt; }
            ret.emplace_back(std::move(*value));
            skip_space();
            if(match("]")) { return Json{std::move(ret)}; }
            if(match(",") == false) { return std::nullopt; }
        }
    }

    std::optional<Json>
    parse_object(std::size_t depth)
    {
        Json::Object ret;
        skip_space();
        if(match("}")) { return Json{std::move(ret)}; }
        while(true)
        {
            skip_space();
            auto key = parse_string();
            skip_space();
            if(key.has_value() == false || match(":") == false) { return std::nullopt; }
            auto value = parse_value(depth);
            if(value.has_value() == false) { return std::nullopt; }
            ret.emplace_back(std::move(*key), std::move(*value));
            skip_space();
            if(match("}")) { return Json{std::move(ret)}; }
            if(match(",") == false) { return std::nullopt; }
        }
    }

    std::optional<Json>
    parse_value(std::size_t depth)
    {
        if(depth >= max_depth) { return std::nullopt; }
        skip_space();
        if(match("null")) { return Json{}; }
        if(match("true")) { return Json{true}; }
        if(match("false")) { return Json{false}; }
        if(match("[")) { return parse_array(depth + 1); }
        if(match("{")) { return parse_object(depth + 1); }
        if(peek() != '"') { return parse_number(); }
        auto ret = parse_string();
        return ret ? std::optional{Json{std::move(*ret)}} : std::nullopt;
    }
};


void
write_string(std::string* to, const std::string& str)
{
    *to += '"';
    for(const char c: str)
    {
        switch(c)
        {
        case '"': *to += "\\\""; break;
        case '\\': *to += "\\\\"; break;
        case '\n': *to += "\\n"; break;
        case '\r': *to += "\\r"; break;
        case '\t': *to += "\\t"; break;
        default:
            if(static_cast<unsigned char>(c) < 0x20) { *to += fmt::format("\\u{:04x}", static_cast<unsigned int>(static_cast<unsigned char>(c))); }
            else { *to += c; }
            break;
        }
    }
    *to += '"';
}


void
write(std::string* to, const Json& json)
{
    if(json.is_null()) { *to += "null"; }
    else if(const auto* boolean = std::get_if<bool>(&json.value)) { *to += *boolean ? "true" : "false"; }
    else if(const auto* number = std::get_if<double>(&json.value))
    {
        const auto is_int = std::floor(*number) == *number && std::abs(*number) < 1e15;
        *to += is_int ? fmt::format("{}", static_cast<long long>(*number)) : fmt::format("{}", *number);
    }
    else if(const auto* str = std::get_if<std::string>(&json.value)) { write_string(to, *str); }
    else if(const auto* array = std::get_if<Json::Array>(&json.value))
    {
        *to += '[';
        for(const auto& x: *array)
        {
            if(&x != array->data()) { *to += ','; }
            write(to, x);
        }
        *to += ']';
    }
    else if(const auto* object = std::get_if<Json::Object>(&json.value))
    {
        *to += '{';
        for(const auto& x: *object)
        {
            if(&x != object->data()) { *to += ','; }
            write_string(to, x.first);
            *to += ':';
            write(to, x.second);
        }
        *to += '}';
    }
}


}}


namespace cz
{


Json
Json::object(std::initializer_list<std::pair<std::string, Json>> values)
{
    return Json{Object{values}};
}


Json
Json::array(std::initializer_list<Json> values)
{
    return Json{Array{values}};
}


const Json&
Json::operator[](std::string_view key) const
{
    static const auto missing = Json{};
    if(const auto* object = std::get_if<Object>(&value))
    {
        for(const auto& [name, x]: *object)
        {
            if(name == key) { return x; }
        }
    }
    return missing;
}


void
Json::set(std::string key, Json x)
{
    if(std::holds_alternative<Object>(value) == false) { value = Object{}; }
    std::get<Object>(value).emplace_back(std::move(key), std::move(x));
}


void
Json::add(Json x)
{
    if(std::holds_alternative<Array>(value) == false) { value = Array{}; }
    std::get<Array>(value).emplace_back(std::move(x));
}


const Json::Array&
Json::items() const
{
    static const auto empty = Array{};
    const auto* array = std::get_if<Array>(&value);
    return array != nullptr ? *array : empty;
}


std::string
Json::as_string() const
{
    const auto* str = std::get_if<std::string>(&value);
    return str != nullptr ? *str : "";
}


std::size_t
Json::as_size() const
{
    // larger numbers don't fit, and nothing that is asked for is that large
    constexpr auto max = 1e15;
    const auto* number = std::get_if<double>(&value);
    return number != nullptr && *number > 0 && *number < max ? static_cast<std::size_t>(*number) : 0;
}


bool
Json::as_bool() const
{
    const auto* boolean = std::get_if<bool>(&value);
    return boolean != nullptr && *boolean;
}


std::string
Json::to_string() const
{
    std::string ret;
    write(&ret, *this);
    return ret;
}


std::optional<Json>
parse_json(std::string_view text)
{
    auto parser = JsonParser{text};
    auto ret = parser.parse_value(0);
    parser.skip_space();
    return parser.current == text.size() ? ret : std::nullopt;
}


}
