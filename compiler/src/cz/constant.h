#pragma once

#include <optional>
#include <string>
#include <variant>

#include "cz/ints.h"
#include "cz/tokentype.h"


namespace cz
{

/// A value that is known while compiling. The value of a enum is a int.
using ConstantValue = std::variant<bool, i64, std::string>;

/// Returns nullopt if it isn't a operator with a int as the result, or if the result isn't a valid i64.
std::optional<i64>
calculate(TokenType op, i64 left, i64 right);

}
