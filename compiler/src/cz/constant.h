#pragma once

#include <compare>
#include <optional>
#include <string>
#include <variant>

#include "cz/ints.h"
#include "cz/tokentype.h"


namespace cz
{

/// Any value of any of the int types, both the smallest i64 and the largest u64.
struct Integer
{
    u64 magnitude = 0;
    bool is_negative = false; // never set for 0

    Integer() = default;
    Integer(u64 the_magnitude, bool the_is_negative);

    static Integer from(i64 value);

    /// Returns nullopt if it doesn't fit
    std::optional<i64> to_i64() const;
    std::string to_string() const;

    bool operator==(const Integer&) const = default;
    std::strong_ordering operator<=>(const Integer& other) const;
};

/// A value that is known while compiling. The value of a enum is a int.
using ConstantValue = std::variant<bool, Integer, std::string>;

/// Returns nullopt if it isn't a operator with a int as the result, or if the result doesn't fit in either i64 or u64.
std::optional<Integer>
calculate(TokenType op, const Integer& left, const Integer& right);

}
