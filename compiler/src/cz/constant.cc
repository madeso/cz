#include "cz/constant.h"

#include <limits>


namespace cz
{


Integer::Integer(u64 the_magnitude, bool the_is_negative)
    : magnitude(the_magnitude)
    , is_negative(the_is_negative && the_magnitude != 0)
{
}


Integer
Integer::from(i64 value)
{
    return value < 0 ? Integer{u64{0} - static_cast<u64>(value), true} : Integer{static_cast<u64>(value), false};
}


std::optional<i64>
Integer::to_i64() const
{
    constexpr auto max = static_cast<u64>(std::numeric_limits<i64>::max());
    if(is_negative)
    {
        // written like this since the smallest i64 has no positive value
        return magnitude <= max + 1 ? std::optional{-static_cast<i64>(magnitude - 1) - 1} : std::nullopt;
    }
    return magnitude <= max ? std::optional{static_cast<i64>(magnitude)} : std::nullopt;
}


std::string
Integer::to_string() const
{
    return (is_negative ? "-" : "") + std::to_string(magnitude);
}


std::strong_ordering
Integer::operator<=>(const Integer& other) const
{
    if(is_negative != other.is_negative)
    {
        return is_negative ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    return is_negative ? other.magnitude <=> magnitude : magnitude <=> other.magnitude;
}


std::optional<Integer>
calculate(TokenType op, const Integer& left, const Integer& right)
{
    constexpr auto max = std::numeric_limits<u64>::max();
    const auto calculate_if = [](bool is_ok, auto calculation) -> std::optional<Integer>
    {
        if(is_ok == false) { return std::nullopt; }
        const auto ret = calculation();
        return ret.is_negative && ret.to_i64().has_value() == false ? std::nullopt : std::optional{ret};
    };
    const auto add = [&](const Integer& lhs, const Integer& rhs) -> std::optional<Integer>
    {
        if(lhs.is_negative == rhs.is_negative)
        {
            return calculate_if(lhs.magnitude <= max - rhs.magnitude, [&]() { return Integer{lhs.magnitude + rhs.magnitude, lhs.is_negative}; });
        }
        const auto& largest = lhs.magnitude >= rhs.magnitude ? lhs : rhs;
        const auto& smallest = lhs.magnitude >= rhs.magnitude ? rhs : lhs;
        return calculate_if(true, [&]() { return Integer{largest.magnitude - smallest.magnitude, largest.is_negative}; });
    };
    const auto combine = [&](auto combine_bits) -> std::optional<Integer>
    {
        if(left.is_negative == false && right.is_negative == false)
        {
            return Integer{combine_bits(left.magnitude, right.magnitude), false};
        }
        const auto lhs = left.to_i64();
        const auto rhs = right.to_i64();
        return lhs && rhs ? std::optional{Integer::from(combine_bits(*lhs, *rhs))} : std::nullopt;
    };
    const auto has_different_signs = left.is_negative != right.is_negative;
    switch(op)
    {
    case TokenType::PLUS: return add(left, right);
    case TokenType::MINUS: return add(left, Integer{right.magnitude, right.is_negative == false});
    case TokenType::STAR:
        return calculate_if
        (
            right.magnitude == 0 || left.magnitude <= max / right.magnitude,
            [&]() { return Integer{left.magnitude * right.magnitude, has_different_signs}; }
        );
    // rounded towards zero, the same as in C++
    case TokenType::DOT_SLASH: return calculate_if(right.magnitude != 0, [&]() { return Integer{left.magnitude / right.magnitude, has_different_signs}; });
    case TokenType::PERCENT: return calculate_if(right.magnitude != 0, [&]() { return Integer{left.magnitude % right.magnitude, left.is_negative}; });
    case TokenType::BAR: return combine([](auto lhs, auto rhs) { return lhs | rhs; });
    case TokenType::AMPERSAND: return combine([](auto lhs, auto rhs) { return lhs & rhs; });
    case TokenType::CARET: return combine([](auto lhs, auto rhs) { return lhs ^ rhs; });
    case TokenType::SHIFT_LEFT:
        return calculate_if
        (
            left.is_negative == false && right.is_negative == false && right.magnitude < 64 && left.magnitude <= (max >> right.magnitude),
            [&]() { return Integer{left.magnitude << right.magnitude, false}; }
        );
    default:
        return std::nullopt;
    }
}


}
