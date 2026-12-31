#include "cz/constant.h"

#include <algorithm>
#include <charconv>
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


namespace
{

constexpr int max_decimals = 19; // the largest power of 10 in a u64

u64
power_of_10(int exponent)
{
    u64 ret = 1;
    for(int index = 0; index < exponent; index += 1) { ret *= 10; }
    return ret;
}

Decimal
remove_zeros(Integer value, int decimals)
{
    while(decimals > 0 && value.magnitude % 10 == 0)
    {
        value.magnitude /= 10;
        decimals -= 1;
    }
    return {value, decimals};
}

}


std::string
Decimal::to_string() const
{
    auto digits = std::to_string(value.magnitude);
    if(decimals > 0)
    {
        const auto count = static_cast<std::size_t>(decimals);
        if(digits.size() <= count) { digits.insert(0, count + 1 - digits.size(), '0'); }
        digits.insert(digits.size() - count, ".");
    }
    return (value.is_negative ? "-" : "") + digits;
}


double
Decimal::to_double() const
{
    const auto text = to_string();
    double ret = 0;
    std::from_chars(text.data(), text.data() + text.size(), ret);
    return ret;
}


std::optional<Decimal>
decimal_from_double(double value)
{
    // this is the shortest text for the same value, and that is always what was written if there are at most 15 digits
    char text[512];
    const auto end = std::to_chars(text, text + sizeof(text), value, std::chars_format::fixed).ptr;
    u64 digits = 0;
    int decimals = 0;
    auto is_after_dot = false;
    for(const auto* c = text; c != end; c += 1)
    {
        if(*c == '-') { continue; }
        if(*c == '.') { is_after_dot = true; continue; }
        digits = digits * 10 + static_cast<u64>(*c - '0');
        if(digits > 999'999'999'999'999) { return std::nullopt; }
        if(is_after_dot) { decimals += 1; }
    }
    return decimals <= max_decimals ? std::optional{remove_zeros(Integer{digits, value < 0}, decimals)} : std::nullopt;
}


std::optional<Decimal>
calculate(TokenType op, const Decimal& left, const Decimal& right)
{
    if(op == TokenType::STAR)
    {
        const auto ret = calculate(op, left.value, right.value);
        const auto decimals = left.decimals + right.decimals;
        return ret && decimals <= max_decimals ? std::optional{remove_zeros(*ret, decimals)} : std::nullopt;
    }
    if(op != TokenType::PLUS && op != TokenType::MINUS && (left.decimals > 0 || right.decimals > 0)) { return std::nullopt; }
    const auto decimals = std::max(left.decimals, right.decimals);
    const auto scale = [&](const Decimal& x) { return calculate(TokenType::STAR, x.value, Integer{power_of_10(decimals - x.decimals), false}); };
    const auto lhs = scale(left);
    const auto rhs = scale(right);
    const auto ret = lhs && rhs ? calculate(op, *lhs, *rhs) : std::nullopt;
    return ret ? std::optional{remove_zeros(*ret, decimals)} : std::nullopt;
}


}
