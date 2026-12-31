#include "cz/format.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <optional>

#include <fmt/format.h>


namespace cz { namespace {


constexpr std::string_view format_types = "aAbBcdeEfFgGopsxX?";


bool
is_digit(char c)
{
    return '0' <= c && c <= '9';
}


bool
is_align(char c)
{
    return c == '<' || c == '>' || c == '^';
}


/// The number of bytes in the first utf-8 character
std::size_t
find_character_size(std::string_view text)
{
    const auto first = static_cast<unsigned char>(text[0]);
    const auto size = first >= 0xf0 ? 4u : first >= 0xe0 ? 3u : first >= 0xc0 ? 2u : 1u;
    return std::min<std::size_t>(size, text.size());
}


struct FormatParser
{
    std::string_view text;

    bool
    match(std::string_view expected)
    {
        if(text.starts_with(expected) == false) { return false; }
        text.remove_prefix(expected.size());
        return true;
    }

    /// `12` or `{}`. Returns nullopt if the number is too large.
    std::optional<bool>
    match_size()
    {
        if(match("{}")) { return true; }
        u64 value = 0;
        auto has_digits = false;
        while(text.empty() == false && is_digit(text[0]))
        {
            has_digits = true;
            value = value * 10 + static_cast<u64>(text[0] - '0');
            if(value > static_cast<u64>(std::numeric_limits<int>::max())) { return std::nullopt; }
            text.remove_prefix(1);
        }
        return has_digits;
    }
};


}}


namespace cz
{


ParsedFormat
parse_format(std::string_view text)
{
    auto parser = FormatParser{text};
    auto spec = FormatSpec{};
    const auto fail = [&spec](std::string message) { return ParsedFormat{spec, std::move(message)}; };

    if(text.empty() == false)
    {
        const auto fill_size = find_character_size(text);
        if(fill_size < text.size() && is_align(text[fill_size]) && text[0] != '{') { parser.text.remove_prefix(fill_size + 1); }
        else if(is_align(text[0])) { parser.text.remove_prefix(1); }
    }

    for(const auto* sign: {"+", "-", " "})
    {
        if(spec.sign == '\0' && parser.match(sign)) { spec.sign = sign[0]; }
    }
    spec.is_alternate = parser.match("#");
    spec.has_zero = parser.match("0");

    // a second 0 can't be the start of the width
    const auto has_width = parser.text.starts_with('0') ? std::optional{false} : parser.match_size();
    if(has_width.has_value() == false) { return fail("The width is too large"); }

    if(parser.match("."))
    {
        const auto has_precision = parser.match_size();
        if(has_precision.has_value() == false) { return fail("The precision is too large"); }
        if(*has_precision == false) { return fail("Expected a number or {value} after the . in the format"); }
        spec.has_precision = true;
    }

    spec.is_localized = parser.match("L");
    if(parser.text.empty() == false && format_types.find(parser.text[0]) != std::string_view::npos)
    {
        spec.type = parser.text[0];
        parser.text.remove_prefix(1);
    }

    if(parser.text.empty() == false)
    {
        const auto unexpected = parser.text.starts_with("{}") ? "{}" : parser.text.substr(0, find_character_size(parser.text));
        return fail(fmt::format("Unexpected '{}' in the format, it needs to be [[fill]align][sign][#][0][width][.precision][L][type]", unexpected));
    }
    return {spec, ""};
}


std::string_view
template_variant_name(TypeKind kind)
{
    switch(kind)
    {
    case TypeKind::i8: case TypeKind::i16: case TypeKind::i32: case TypeKind::i64: return "Int";
    case TypeKind::u8: case TypeKind::u16: case TypeKind::u32: case TypeKind::u64: return "UInt";
    case TypeKind::f32: return "F32";
    case TypeKind::f64: return "F64";
    case TypeKind::boolean: return "Bool";
    // there is no generic type for the steps, so it is formatted first
    case TypeKind::string: case TypeKind::fixed: return "String";
    default: assert(false); return "???";
    }
}


bool
can_format(const Type& type)
{
    return type.is_number() || type.kind == TypeKind::boolean || type.kind == TypeKind::string;
}


std::string
find_format_error(const FormatSpec& spec, const Type& type)
{
    if(type.is_fixed())
    {
        // it always has the same number of decimals
        const auto is_ok = spec.sign == '\0' && spec.is_alternate == false && spec.has_zero == false && spec.has_precision == false && spec.is_localized == false && spec.type == '\0';
        return is_ok ? "" : fmt::format("Only the width and how it is aligned can be used to format a {}, since it is a #fixed", type.to_string());
    }
    const auto is_bool = type.kind == TypeKind::boolean;
    const auto is_string = type.kind == TypeKind::string;
    const auto explain = [&type](std::string_view part, std::string_view types)
    {
        return fmt::format("{} can't be used to format a {}, only {}", part, type.to_string(), types);
    };

    if(spec.sign != '\0' && (type.is_number() == false || type.is_unsigned())) { return explain(fmt::format("The sign '{}'", spec.sign), "numbers that could be negative"); }
    for(const auto& [is_used, name]: {std::pair{spec.is_alternate, "'#'"}, std::pair{spec.has_zero, "'0' before the width"}, std::pair{spec.is_localized, "'L'"}})
    {
        if(is_used && is_string) { return explain(name, "numbers and bool"); }
    }
    if(spec.has_precision && type.is_float() == false && is_string == false) { return explain("A precision", "f32, f64 and string"); }

    const auto name = fmt::format("'{}'", spec.type);
    switch(spec.type)
    {
    case '\0':
        return "";
    case 'd': case 'x': case 'X': case 'o': case 'b': case 'B':
        return type.is_int() || is_bool ? "" : explain(name, "ints and bool");
    case 'c':
        return type.is_int() ? "" : explain(name, "ints");
    case 'a': case 'A': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
        return type.is_float() ? "" : explain(name, "f32 and f64");
    case 's':
        return is_string || is_bool ? "" : explain(name, "string and bool");
    case '?':
        return is_string ? "" : explain(name, "string");
    default:
        return "'p' is only for pointers, and they can't be formatted";
    }
}


}
