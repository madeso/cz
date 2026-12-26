#include "cz/constant.h"

#include <limits>


namespace cz
{


std::optional<i64>
calculate(TokenType op, i64 left, i64 right)
{
    constexpr auto max = std::numeric_limits<i64>::max();
    constexpr auto min = std::numeric_limits<i64>::min();
    const auto calculate_if = [](bool is_ok, auto calculation) { return is_ok ? std::optional<i64>{calculation()} : std::nullopt; };
    switch(op)
    {
    case TokenType::PLUS:
        return calculate_if(right > 0 ? left <= max - right : left >= min - right, [&]() { return left + right; });
    case TokenType::MINUS:
        return calculate_if(right < 0 ? left <= max + right : left >= min + right, [&]() { return left - right; });
    case TokenType::STAR:
        {
            const auto magnitude = [](i64 x) { return x < 0 ? u64{0} - static_cast<u64>(x) : static_cast<u64>(x); };
            const auto is_negative = (left < 0) != (right < 0);
            const auto limit = static_cast<u64>(max) + (is_negative ? 1 : 0);
            return calculate_if
            (
                left == 0 || right == 0 || magnitude(left) <= limit / magnitude(right),
                [&]() { return static_cast<i64>(static_cast<u64>(left) * static_cast<u64>(right)); }
            );
        }
    case TokenType::SLASH:
        return calculate_if(right != 0 && (left != min || right != -1), [&]() { return left / right; });
    case TokenType::PERCENT:
        return calculate_if(right != 0 && (left != min || right != -1), [&]() { return left % right; });
    case TokenType::BAR: return left | right;
    case TokenType::AMPERSAND: return left & right;
    case TokenType::CARET: return left ^ right;
    case TokenType::SHIFT_LEFT:
        return calculate_if(left >= 0 && right >= 0 && right < 63 && left <= (max >> right), [&]() { return left << right; });
    default:
        return std::nullopt;
    }
}


}
