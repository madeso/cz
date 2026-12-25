#pragma once

#include <string>
#include <string_view>
#include <variant>

#include "cz/ints.h"
#include "cz/source.h"
#include "cz/tokentype.h"


namespace cz
{

/// Ints are unsigned since the minus sign is a operator.
using Literal = std::variant<std::monostate, bool, u64, double, std::string>;

struct Token
{
    TokenType type;
    std::string_view lexeme; // points to offset.source
    Literal literal;
    Offset offset;

    std::string
    to_debug_string() const;
};

/// Surround with quotes and escape special characters.
std::string
quote_string(std::string_view str);

std::string
literal_to_string(const Literal& literal);

}
