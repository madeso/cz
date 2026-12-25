#pragma once

#include <string>

#include "cz/program.h"


namespace cz
{

std::string
print_ast(const Module& module);

/// Does every path through the statements end with a return (or never end)?
bool
always_returns(const std::vector<std::shared_ptr<Statement>>& statements);

/// Is it `_ = value;`?
bool
is_ignored(const AssignStatement& statement);

/// Removes any parentheses around the expression.
const Expression&
skip_grouping(const Expression& expression);

}
