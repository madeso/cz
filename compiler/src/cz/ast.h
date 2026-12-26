#pragma once

#include <string>

#include "cz/program.h"


namespace cz
{

std::string
print_ast(const Module& module);

/// Does every path through the statements end with a return, break or continue (or never end)?
/// A break or continue is always for a loop inside of the function, so for a function body it means that it returns.
bool
always_leaves(const std::vector<std::shared_ptr<Statement>>& statements);

/// Is it `_ = value;`?
bool
is_ignored(const AssignStatement& statement);

/// Removes any parentheses around the expression.
const Expression&
skip_grouping(const Expression& expression);

}
