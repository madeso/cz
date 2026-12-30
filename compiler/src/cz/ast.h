#pragma once

#include <functional>
#include <string>

#include "cz/program.h"


namespace cz
{

std::string
print_ast(const Module& module);

/// Does every path through the statements end with a return, break or continue (or never end)?
/// A break or continue is always for a loop or switch inside of the function, so for a function body it means that it returns.
bool
always_leaves(const std::vector<std::shared_ptr<Statement>>& statements);

/// Is it `#generate(a, b)`?
bool
is_generate(const SwitchExpression& x);

/// Is it `#assert false;`? That is for a place that never should be reached.
bool
always_fails(const AssertStatement& statement);

/// Is there a break for the loop or switch that the statements are in?
bool
has_break(const std::vector<std::shared_ptr<Statement>>& statements);

/// Is it `_ = value;`?
bool
is_ignored(const AssignStatement& statement);

/// Removes any parentheses around the expression.
const Expression&
skip_grouping(const Expression& expression);

/// The switch if it is one with a `return` in it, otherwise null. Goes through parentheses and finds a return in the values too.
const SwitchExpression*
find_switch_with_return(const Expression& expression);

/// What to call a function without a name in messages, like `[b](a)`
std::string
lambda_name(const std::vector<Capture>& captures, const FunctionDeclaration& function);

/// The last part of `a?.b?.c`, that is the value if nothing is missing. Other expressions are returned as they are.
const Expression&
skip_to_rest(const Expression& expression);

/// `target ??= value`
std::shared_ptr<Statement>
make_nullish_assign
(
    const Offset& offset, std::shared_ptr<Expression> target, const Offset& op_offset, std::shared_ptr<Expression> value,
    const std::function<ExpressionId()>& new_expr, const std::function<StatementId()>& new_stmt
);

}
