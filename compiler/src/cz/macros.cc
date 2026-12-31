#include "cz/macros.h"

#include "cz/cpp_names.h"

#include <algorithm>
#include <cassert>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <fmt/format.h>

#include "cz/ast.h"
#include "cz/constant.h"
#include "cz/errorhandler.h"
#include "cz/printhandler.h"


namespace cz { namespace {


using Statements = std::vector<std::shared_ptr<Statement>>;

// macros can call themselves and loop forever, so there needs to be limits
constexpr std::size_t max_macro_depth = 40;
constexpr std::size_t max_macro_steps = 100000;


struct MacroReporter
{
    ErrorHandler* error_handler; // null to only count them
    int errors = 0;
    std::set<std::tuple<const Source*, std::size_t, std::string>> reported;

    /// Returns a description of the error. The same error is only reported once, since a macro can be used many times.
    std::string
    error(const Offset& offset, const std::string& message, const std::vector<std::pair<Offset, std::string>>& notes = {})
    {
        if(reported.insert({offset.source.get(), offset.start, message}).second)
        {
            errors += 1;
            if(error_handler == nullptr) { return describe_error(offset, hide_macro_names(message)); }
            error_handler->on_error(offset, message);
            for(const auto& [where, note]: notes)
            {
                error_handler->on_note(where, note);
            }
        }
        return describe_error(offset, hide_macro_names(message));
    }
};


/// The macros and consts that can be used in a module
struct MacroModule
{
    Module* module;
    std::map<std::string, std::pair<const MacroDeclaration*, MacroModule*>> macros;
    std::set<std::string> failed_macros; // imported, but there is a error in the import
};


std::string
base_name(const std::string& name)
{
    return name.substr(0, name.find(macro_name_separator));
}


std::string_view
type_to_string(MacroType type)
{
    switch(type)
    {
    case MacroType::int_value: return "int";
    case MacroType::bool_value: return "bool";
    case MacroType::string_value: return "string";
    case MacroType::identifier: return "Ident";
    case MacroType::expression: return "Expression";
    case MacroType::body: return "Body";
    case MacroType::bodies: return "{name: Body}";
    default: assert(false); return "???";
    }
}


struct Children;

Children
find_children(const Statement& statement);

void
for_each_child(const Statement& statement, const std::function<void(const std::shared_ptr<Expression>&)>& on_child);


/// Calls the function for each expression that is directly in this one. Some are shared, so they could be found more than once.
void
for_each_child(const Expression& expression, const std::function<void(const std::shared_ptr<Expression>&)>& on_child)
{
    const auto add = [&on_child](const std::shared_ptr<Expression>& x) { if(x != nullptr) { on_child(x); } };
    switch(expression.get_type())
    {
    case ExpressionType::binary_expression:
        add(static_cast<const BinaryExpression&>(expression).left);
        add(static_cast<const BinaryExpression&>(expression).right);
        break;
    case ExpressionType::logical_expression:
        add(static_cast<const LogicalExpression&>(expression).left);
        add(static_cast<const LogicalExpression&>(expression).right);
        break;
    case ExpressionType::unary_expression: add(static_cast<const UnaryExpression&>(expression).right); break;
    case ExpressionType::move_expression: add(static_cast<const MoveExpression&>(expression).value); break;
    case ExpressionType::dereference_expression: add(static_cast<const DereferenceExpression&>(expression).value); break;
    case ExpressionType::pipeline_expression:
        add(static_cast<const PipelineExpression&>(expression).left);
        add(static_cast<const PipelineExpression&>(expression).right);
        break;
    case ExpressionType::nullish_expression:
        {
            const auto& x = static_cast<const NullishExpression&>(expression);
            for(const auto& child: {x.left, x.has, x.present, x.right}) { add(child); }
            break;
        }
    case ExpressionType::safeaccess_expression:
        {
            const auto& x = static_cast<const SafeAccessExpression&>(expression);
            for(const auto& child: {x.object, x.has, x.rest}) { add(child); }
            break;
        }
    case ExpressionType::nullishvalue_expression: add(static_cast<const NullishValueExpression&>(expression).object); break;
    case ExpressionType::present_expression:
        add(static_cast<const PresentExpression&>(expression).value);
        add(static_cast<const PresentExpression&>(expression).get);
        break;
    case ExpressionType::grouping_expression: add(static_cast<const GroupingExpression&>(expression).expression); break;
    case ExpressionType::insert_expression: add(static_cast<const InsertExpression&>(expression).value); break;
    case ExpressionType::values_expression: add(static_cast<const ValuesExpression&>(expression).object); break;
    case ExpressionType::index_expression:
        {
            const auto& x = static_cast<const IndexExpression&>(expression);
            add(x.object);
            for(const auto& value: x.values) { add(value); }
            add(x.get);
            break;
        }
    case ExpressionType::dictionary_expression:
        for(const auto& entry: static_cast<const DictionaryExpression&>(expression).entries)
        {
            add(entry.key);
            add(entry.value);
        }
        break;
    case ExpressionType::format_expression:
        for(const auto& value: static_cast<const FormatExpression&>(expression).values)
        {
            add(value.value);
            for(const auto& x: value.format_values) { add(x); }
        }
        break;
    case ExpressionType::getproperty_expression: add(static_cast<const GetPropertyExpression&>(expression).object); break;
    case ExpressionType::call_expression:
        add(static_cast<const CallExpression&>(expression).callee);
        for(const auto& argument: static_cast<const CallExpression&>(expression).arguments) { add(argument.value); }
        break;
    case ExpressionType::unnamedcall_expression:
        for(const auto& argument: static_cast<const UnnamedCallExpression&>(expression).arguments) { add(argument.value); }
        break;
    case ExpressionType::as_expression: add(static_cast<const AsExpression&>(expression).value); break;
    case ExpressionType::generatedvalues_expression:
        for(const auto& statement: static_cast<const GeneratedValuesExpression&>(expression).statements) { for_each_child(*statement, on_child); }
        break;
    case ExpressionType::switch_expression: for_each_child(*static_cast<const SwitchExpression&>(expression).body, on_child); break;
    case ExpressionType::lambda_expression:
        for(const auto& capture: static_cast<const LambdaExpression&>(expression).captures) { add(capture.value); }
        for(const auto& statement: *static_cast<const LambdaExpression&>(expression).function->body) { for_each_child(*statement, on_child); }
        break;
    case ExpressionType::structliteral_expression:
        add(static_cast<const StructLiteralExpression&>(expression).spread);
        for(const auto& field: static_cast<const StructLiteralExpression&>(expression).fields) { add(field.value); }
        break;
    case ExpressionType::literal_expression:
    case ExpressionType::null_expression:
    case ExpressionType::undefined_expression:
    case ExpressionType::embed_expression:
    case ExpressionType::generatedindex_expression:
    case ExpressionType::placeholder_expression:
    case ExpressionType::variantname_expression:
    case ExpressionType::variable_expression:
    case ExpressionType::type_expression:
        break;
    default:
        assert(false);
        break;
    }
}


/// The statements that are in a statement, and the expressions that aren't in another statement
struct Children
{
    std::vector<const Statement*> statements;
    std::vector<std::shared_ptr<Expression>> expressions;
};

Children
find_children(const Statement& statement)
{
    Children ret;
    const auto add_all = [&ret](const Statements& statements) { for(const auto& x: statements) { ret.statements.emplace_back(x.get()); } };
    const auto add = [&ret](const std::shared_ptr<Statement>& x) { if(x != nullptr) { ret.statements.emplace_back(x.get()); } };
    const auto add_expression = [&ret](const std::shared_ptr<Expression>& x) { if(x != nullptr) { ret.expressions.emplace_back(x); } };
    switch(statement.get_type())
    {
    case StatementType::block_statement: add_all(static_cast<const BlockStatement&>(statement).statements); break;
    case StatementType::emit_statement: add_all(static_cast<const EmitStatement&>(statement).statements); break;
    case StatementType::expression_statement: add_expression(static_cast<const ExpressionStatement&>(statement).expression); break;
    case StatementType::if_statement:
        {
            const auto& x = static_cast<const IfStatement&>(statement);
            add_expression(x.condition);
            add(x.then_branch);
            add(x.else_branch);
            break;
        }
    case StatementType::return_statement: add_expression(static_cast<const ReturnStatement&>(statement).value); break;
    case StatementType::casevalue_statement: add_expression(static_cast<const CaseValueStatement&>(statement).value); break;
    case StatementType::addgenerated_statement: add_expression(static_cast<const AddGeneratedStatement&>(statement).value); break;
    case StatementType::section_statement: add(static_cast<const SectionStatement&>(statement).body); break;
    case StatementType::assert_statement:
        add_expression(static_cast<const AssertStatement&>(statement).condition);
        add_expression(static_cast<const AssertStatement&>(statement).message);
        break;
    case StatementType::var_statement: add_expression(static_cast<const VarStatement&>(statement).initializer); break;
    case StatementType::use_statement:
        {
            const auto& x = static_cast<const UseStatement&>(statement);
            add_all(x.body);
            for(const auto& variable: x.exports) { ret.statements.emplace_back(variable.get()); }
            break;
        }
    case StatementType::while_statement:
        add_expression(static_cast<const WhileStatement&>(statement).condition);
        add(static_cast<const WhileStatement&>(statement).body);
        break;
    case StatementType::for_statement:
        {
            const auto& x = static_cast<const ForStatement&>(statement);
            add(x.initializer);
            add_expression(x.condition);
            add(x.step);
            add(x.body);
            break;
        }
    case StatementType::foreach_statement:
        add_expression(static_cast<const ForEachStatement&>(statement).container);
        add(static_cast<const ForEachStatement&>(statement).body);
        break;
    case StatementType::assign_statement:
        {
            const auto& x = static_cast<const AssignStatement&>(statement);
            add_expression(x.target);
            add_expression(x.value);
            add_expression(x.set);
            break;
        }
    case StatementType::nullishassign_statement:
        // the other statements only use these
        add_expression(static_cast<const NullishAssignStatement&>(statement).target);
        add_expression(static_cast<const NullishAssignStatement&>(statement).value);
        break;
    case StatementType::switch_statement:
        add_expression(static_cast<const SwitchStatement&>(statement).subject);
        for(const auto& c: static_cast<const SwitchStatement&>(statement).cases)
        {
            for(const auto& label: c.labels) { add_expression(label.value); }
            add_all(c.body);
        }
        break;
    case StatementType::macrocall_statement:
        for(const auto& argument: static_cast<const MacroCallStatement&>(statement).arguments) { add_expression(argument.value); }
        for(const auto& body: static_cast<const MacroCallStatement&>(statement).bodies) { add_all(body.statements); }
        break;
    case StatementType::insert_statement:
        // the value runs while compiling
        for(const auto& command: static_cast<const InsertStatement&>(statement).commands) { add_all(command.body); }
        break;
    case StatementType::break_statement:
    case StatementType::continue_statement:
    case StatementType::error_statement:
        break;
    default:
        assert(false);
        break;
    }
    return ret;
}


/// Also for the expressions that are in another statement
void
for_each_child(const Statement& statement, const std::function<void(const std::shared_ptr<Expression>&)>& on_child)
{
    const auto children = find_children(statement);
    for(const auto& x: children.expressions) { on_child(x); }
    for(const auto* x: children.statements) { for_each_child(*x, on_child); }
}


// --------------------------------------------------------------------------------------------
// check the macros

/// Finds the names that are declared in the generated code, those are different variables for each call.
struct DeclaredNames
{
    MacroModule* module;
    std::set<std::string> names;
    std::set<std::string> reads = {}; // all variables that are read, not only the ones that are declared

    void
    add(const std::string& name)
    {
        if(name.empty() == false && name[0] != inserted_name_prefix && name != ignored_name)
        {
            names.insert(name);
        }
    }

    void
    find(const Statement& statement, bool is_generated)
    {
        const auto is_inside = is_generated || statement.get_type() == StatementType::emit_statement || statement.get_type() == StatementType::insert_statement;
        if(is_generated)
        {
            switch(statement.get_type())
            {
            case StatementType::var_statement:
                add(static_cast<const VarStatement&>(statement).name);
                break;
            case StatementType::foreach_statement:
                for(const auto& variable: static_cast<const ForEachStatement&>(statement).variables) { add(variable.name); }
                break;
            case StatementType::switch_statement:
                for(const auto& c: static_cast<const SwitchStatement&>(statement).cases)
                {
                    for(const auto& label: c.labels)
                    {
                        if(label.binding) { add(label.binding->name); }
                    }
                }
                break;
            case StatementType::macrocall_statement:
                add_from_call(static_cast<const MacroCallStatement&>(statement));
                break;
            default:
                break;
            }
            add_reads(statement);
        }
        const auto children = find_children(statement);
        for(const auto* child: children.statements)
        {
            find(*child, is_inside);
        }
        for(const auto& child: children.expressions)
        {
            find_in_switches(*child, is_inside);
        }
    }

    /// The cases in a switch expression could declare names, and so could a function
    void
    find_in_switches(const Expression& expression, bool is_generated)
    {
        if(expression.get_type() == ExpressionType::switch_expression)
        {
            find(*static_cast<const SwitchExpression&>(expression).body, is_generated);
            return;
        }
        if(expression.get_type() == ExpressionType::generatedvalues_expression)
        {
            for(const auto& statement: static_cast<const GeneratedValuesExpression&>(expression).statements) { find(*statement, is_generated); }
            return;
        }
        if(expression.get_type() == ExpressionType::lambda_expression)
        {
            const auto& x = static_cast<const LambdaExpression&>(expression);
            for(const auto& capture: x.captures)
            {
                if(is_generated && capture.is_default == false) { add(capture.name); }
                find_in_switches(*capture.value, is_generated);
            }
            for(const auto& parameter: x.function->parameters)
            {
                if(is_generated) { add(parameter.name); }
            }
            for(const auto& statement: *x.function->body) { find(*statement, is_generated); }
            return;
        }
        for_each_child(expression, [&](const std::shared_ptr<Expression>& x) { find_in_switches(*x, is_generated); });
    }

    void
    add_reads(const Statement& statement)
    {
        // changing a variable isn't reading it, just like in the checker
        const Expression* changed = nullptr;
        if(statement.get_type() == StatementType::assign_statement && static_cast<const AssignStatement&>(statement).set == nullptr)
        {
            changed = static_cast<const AssignStatement&>(statement).target.get();
            while(changed->get_type() == ExpressionType::getproperty_expression)
            {
                changed = static_cast<const GetPropertyExpression&>(*changed).object.get();
            }
        }
        for(const auto& x: find_children(statement).expressions) { add_reads(*x, changed); }
    }

    void
    add_reads(const Expression& expression, const Expression* changed)
    {
        if(&expression == changed)
        {
            return;
        }
        if(expression.get_type() == ExpressionType::variable_expression)
        {
            reads.insert(static_cast<const VariableExpression&>(expression).name);
        }
        for_each_child(expression, [this, changed](const std::shared_ptr<Expression>& x) { add_reads(*x, changed); });
    }

    /// The other macro could declare a variable with the name
    void
    add_from_call(const MacroCallStatement& call)
    {
        const auto found = module->macros.find(call.name);
        if(found == module->macros.end())
        {
            return;
        }
        const auto& parameters = found->second.first->parameters;
        for(std::size_t index = 0; index < call.arguments.size(); index += 1)
        {
            const auto& argument = call.arguments[index];
            const auto parameter = argument.name
                ? std::find_if(parameters.begin(), parameters.end(), [&argument](const MacroParameter& x) { return x.name == argument.name->name; })
                : index < parameters.size() ? parameters.begin() + static_cast<std::ptrdiff_t>(index) : parameters.end();
            if(parameter != parameters.end() && parameter->type == MacroType::identifier && argument.value->get_type() == ExpressionType::variable_expression)
            {
                add(static_cast<const VariableExpression&>(*argument.value).name);
            }
        }
    }
};


/// Finds errors in a macro, also if nothing uses it. The generated code is checked when the macro is used.
struct MacroChecker
{
    MacroReporter* reporter;
    MacroModule* module;
    std::set<std::string> declared; // in the generated code
    std::optional<std::string> failure = std::nullopt;

    struct Variable
    {
        MacroType type;
        Offset offset;
        bool is_mutable;
        std::string description; // for the error if it isn't used
        const MacroParameter* parameter = nullptr;
        bool is_used = false;
    };
    std::vector<std::map<std::string, Variable>> scopes = {};
    std::size_t loops = 0;

    void
    error(const Offset& offset, const std::string& message, const std::vector<std::pair<Offset, std::string>>& notes = {})
    {
        const auto description = reporter->error(offset, message, notes);
        failure = failure.value_or(description);
    }

    void
    check(const MacroDeclaration& macro)
    {
        scopes.emplace_back();
        add_parameters(macro.parameters);
        check_statements(macro.body);
        end_scope();
    }

    void
    add_parameters(const std::vector<MacroParameter>& parameters)
    {
        for(const auto& x: parameters)
        {
            declare(x.name, Variable{x.type, x.offset, false, fmt::format("The {} '{}'", x.type == MacroType::body || x.type == MacroType::bodies ? "body" : "parameter", x.name), &x});
            if(x.value_type)
            {
                check_type(*x.value_type);
            }
        }
    }

    void
    end_scope()
    {
        for(const auto& [name, variable]: scopes.back())
        {
            if(variable.is_used == false)
            {
                module->module->unused_in_macros.emplace_back(variable.description, variable.offset);
            }
        }
        scopes.pop_back();
    }

    Variable*
    find(const std::string& name)
    {
        for(auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
        {
            if(const auto found = scope->find(name); found != scope->end())
            {
                return &found->second;
            }
        }
        return nullptr;
    }

    void
    declare(const std::string& name, Variable variable)
    {
        if(name == ignored_name || name == this_name)
        {
            error(variable.offset, fmt::format("'{}' can't be used as a name here", name));
            return;
        }
        if(const auto* known = find(name); known != nullptr)
        {
            error(variable.offset, fmt::format("There is already a variable named '{}'", name), {{known->offset, "declared here"}});
            return;
        }
        scopes.back().insert({name, std::move(variable)});
    }

    // --------------------------------------------------------------------------------------------
    // what runs while compiling

    void
    check_statements(const Statements& statements)
    {
        for(const auto& x: statements) { check_statement(*x); }
    }

    void
    check_block(const Statement& statement)
    {
        scopes.emplace_back();
        check_statement(statement);
        end_scope();
    }

    void
    check_statement(const Statement& statement)
    {
        switch(statement.get_type())
        {
        case StatementType::block_statement:
            scopes.emplace_back();
            check_statements(static_cast<const BlockStatement&>(statement).statements);
            end_scope();
            break;
        case StatementType::if_statement:
            {
                const auto& x = static_cast<const IfStatement&>(statement);
                check_value(*x.condition, MacroType::bool_value);
                check_block(*x.then_branch);
                if(x.else_branch) { check_block(*x.else_branch); }
                break;
            }
        case StatementType::while_statement:
            {
                const auto& x = static_cast<const WhileStatement&>(statement);
                check_value(*x.condition, MacroType::bool_value);
                loops += 1;
                check_block(*x.body);
                loops -= 1;
                break;
            }
        case StatementType::for_statement:
            {
                const auto& x = static_cast<const ForStatement&>(statement);
                scopes.emplace_back();
                if(x.initializer) { check_statement(*x.initializer); }
                if(x.condition) { check_value(*x.condition, MacroType::bool_value); }
                loops += 1;
                check_block(*x.body);
                loops -= 1;
                if(x.step) { check_statement(*x.step); }
                end_scope();
                break;
            }
        case StatementType::var_statement:
            {
                const auto& x = static_cast<const VarStatement&>(statement);
                const auto type = check_expression(*x.initializer);
                if(x.type)
                {
                    const auto declared_type = find_value_type(*x.type);
                    if(declared_type.has_value() == false) { error(x.type->offset, "Variables in a macro can only be int, bool or string"); }
                    else if(type && *type != *declared_type) { error(x.initializer->offset, fmt::format("Expected {} but found {}", type_to_string(*declared_type), type_to_string(*type))); }
                }
                if(type)
                {
                    declare(x.name, Variable{*type, x.name_offset, x.kind == VariableKind::var_variable, fmt::format("The variable '{}'", x.name)});
                }
                break;
            }
        case StatementType::assign_statement:
            check_assign(static_cast<const AssignStatement&>(statement));
            break;
        case StatementType::break_statement:
        case StatementType::continue_statement:
            if(loops == 0)
            {
                error(statement.offset, "There is no loop here, write it in #emit to generate it");
            }
            break;
        case StatementType::return_statement:
            if(static_cast<const ReturnStatement&>(statement).value != nullptr)
            {
                error(statement.offset, "A macro has no value to return, use #emit to generate code");
            }
            break;
        case StatementType::emit_statement:
            for(const auto& x: static_cast<const EmitStatement&>(statement).statements) { check_generated(*x); }
            break;
        case StatementType::error_statement:
            failure = failure.value_or(static_cast<const ErrorStatement&>(statement).message);
            break;
        default:
            error(statement.offset, "This can't run while compiling, write it in #emit to generate it");
            break;
        }
    }

    static std::optional<MacroType>
    find_value_type(const TypeName& type)
    {
        if(type.kind != TypeNameKind::named || type.scope.empty() == false || type.arguments.empty() == false || type.pointers.empty() == false)
        {
            return std::nullopt;
        }
        if(type.name == "int" || type.name == "i64") { return MacroType::int_value; }
        if(type.name == "bool") { return MacroType::bool_value; }
        if(type.name == "string") { return MacroType::string_value; }
        return std::nullopt;
    }

    void
    check_assign(const AssignStatement& x)
    {
        const auto value = check_expression(*x.value);
        if(x.target->get_type() != ExpressionType::variable_expression)
        {
            error(x.target->offset, "Only variables can be changed while compiling");
            return;
        }
        const auto& name = static_cast<const VariableExpression&>(*x.target).name;
        const auto* variable = find(name);
        if(variable == nullptr)
        {
            error(x.target->offset, fmt::format("There is no variable named '{}' in the macro", name));
            return;
        }
        if(variable->is_mutable == false)
        {
            error(x.target->offset, fmt::format("Can't change '{}', it isn't declared with var", name));
            return;
        }
        if(value.has_value() == false)
        {
            return;
        }
        if(*value != variable->type)
        {
            error(x.value->offset, fmt::format("Expected {} but found {}", type_to_string(variable->type), type_to_string(*value)));
        }
        else if(x.op != TokenType::EQUAL && *value != MacroType::int_value && (x.op != TokenType::PLUSEQ || *value != MacroType::string_value))
        {
            error(x.offset, fmt::format("'{}' can't be used with {}", tokentype_to_string(x.op), type_to_string(*value)));
        }
    }

    void
    check_value(const Expression& expression, MacroType expected)
    {
        const auto type = check_expression(expression);
        if(type && *type != expected)
        {
            error(expression.offset, fmt::format("Expected {} but found {}", type_to_string(expected), type_to_string(*type)));
        }
    }

    /// Returns nullopt if there is a error
    std::optional<MacroType>
    check_expression(const Expression& expression)
    {
        switch(expression.get_type())
        {
        case ExpressionType::literal_expression:
            {
                const auto& value = static_cast<const LiteralExpression&>(expression).value;
                if(std::holds_alternative<bool>(value)) { return MacroType::bool_value; }
                if(std::holds_alternative<std::string>(value)) { return MacroType::string_value; }
                if(std::holds_alternative<u64>(value)) { return MacroType::int_value; }
                error(expression.offset, "Macros can only calculate with int, bool and string");
                return std::nullopt;
            }
        case ExpressionType::grouping_expression:
            return check_expression(*static_cast<const GroupingExpression&>(expression).expression);
        case ExpressionType::variable_expression:
            {
                const auto& name = static_cast<const VariableExpression&>(expression).name;
                auto* variable = find(name);
                if(variable == nullptr)
                {
                    const auto message = declared.contains(name)
                        ? fmt::format("'{}' only exists in the generated code, so its value isn't known here", name)
                        : fmt::format("There is no variable named '{}' in the macro", name);
                    error(expression.offset, message);
                    return std::nullopt;
                }
                variable->is_used = true;
                return variable->type;
            }
        case ExpressionType::getproperty_expression:
            {
                const auto& x = static_cast<const GetPropertyExpression&>(expression);
                const auto type = check_expression(*x.object);
                if(type.has_value() == false)
                {
                    return std::nullopt;
                }
                const auto* variable = x.object->get_type() == ExpressionType::variable_expression ? find(static_cast<const VariableExpression&>(*x.object).name) : nullptr;
                if(*type != MacroType::bodies || variable == nullptr || variable->parameter == nullptr)
                {
                    error(x.name_offset, fmt::format("There is nothing named '{}' in {} while compiling", x.name, type_to_string(*type)));
                    return std::nullopt;
                }
                const auto& bodies = variable->parameter->bodies;
                if(std::none_of(bodies.begin(), bodies.end(), [&x](const MacroBodyName& body) { return body.name == x.name; }))
                {
                    error(x.name_offset, fmt::format("There is no body named '{}'", x.name), {{variable->offset, "declared here"}});
                    return std::nullopt;
                }
                return MacroType::body;
            }
        case ExpressionType::unary_expression:
            {
                const auto& x = static_cast<const UnaryExpression&>(expression);
                const auto expected = x.op == TokenType::BANG ? MacroType::bool_value : MacroType::int_value;
                check_value(*x.right, expected);
                return expected;
            }
        case ExpressionType::logical_expression:
            check_value(*static_cast<const LogicalExpression&>(expression).left, MacroType::bool_value);
            check_value(*static_cast<const LogicalExpression&>(expression).right, MacroType::bool_value);
            return MacroType::bool_value;
        case ExpressionType::binary_expression:
            return check_binary(static_cast<const BinaryExpression&>(expression));
        default:
            error(expression.offset, "This can't be calculated while compiling");
            return std::nullopt;
        }
    }

    std::optional<MacroType>
    check_binary(const BinaryExpression& x)
    {
        const auto left = check_expression(*x.left);
        const auto right = check_expression(*x.right);
        if(left.has_value() == false || right.has_value() == false)
        {
            return std::nullopt;
        }
        if(*left != *right)
        {
            error(x.op_offset, fmt::format("Both sides of '{}' need to have the same type, but they are {} and {}", tokentype_to_string(x.op), type_to_string(*left), type_to_string(*right)));
            return std::nullopt;
        }
        const auto is_equality = x.op == TokenType::EQUAL_EQUAL || x.op == TokenType::BANG_EQUAL;
        const auto is_comparison = is_equality || x.op == TokenType::LESS || x.op == TokenType::LESS_EQUAL || x.op == TokenType::GREATER || x.op == TokenType::GREATER_EQUAL;
        const auto is_ok =
            *left == MacroType::int_value ||
            (*left == MacroType::string_value && (is_equality || x.op == TokenType::PLUS)) ||
            (*left == MacroType::bool_value && is_equality);
        if(is_ok == false)
        {
            error(x.op_offset, fmt::format("'{}' can't be used with {} while compiling", tokentype_to_string(x.op), type_to_string(*left)));
            return std::nullopt;
        }
        return is_comparison ? MacroType::bool_value : *left;
    }

    // --------------------------------------------------------------------------------------------
    // generated code

    void
    use_name(const std::string& name)
    {
        module->module->used_in_macros.insert(name);
    }

    /// A name that isn't after a dot
    void
    check_name(const std::string& name, const Offset& offset)
    {
        if(name == ignored_name || declared.contains(name))
        {
            return;
        }
        if(name == this_name)
        {
            error(offset, "'this' can't be used in a macro, it needs to be a argument");
            return;
        }
        if(auto* variable = find(name); variable != nullptr)
        {
            // it is used by mistake, don't also say that it's unused
            variable->is_used = true;
            error(offset, fmt::format("'{}' only exists while compiling, write #({}) to insert it", name, name), {{variable->offset, "declared here"}});
            return;
        }
        use_name(name);
    }

    /// Something that could be written as #(name), where only a name can be used
    void
    check_inserted_name(const std::string& name, const Offset& offset)
    {
        if(name.empty() || name[0] != inserted_name_prefix)
        {
            return;
        }
        const auto inserted = name.substr(1);
        auto* variable = find(inserted);
        if(variable == nullptr)
        {
            error(offset, fmt::format("There is no variable named '{}' in the macro", inserted));
            return;
        }
        variable->is_used = true;
        if(variable->type != MacroType::identifier)
        {
            error(offset, fmt::format("Expected Ident but '{}' is {}", inserted, type_to_string(variable->type)));
        }
    }

    void
    check_type(const TypeName& type)
    {
        switch(type.kind)
        {
        case TypeNameKind::tuple:
            for(const auto& argument: type.arguments) { check_type(argument); }
            break;
        case TypeNameKind::named:
            check_name(type.scope.empty() ? type.name : type.scope, type.offset);
            for(const auto& argument: type.arguments) { check_type(argument); }
            break;
        case TypeNameKind::anonymous:
        case TypeNameKind::anonymous_union:
            error(type.offset, "Types can't be declared in macros");
            break;
        case TypeNameKind::function:
            for(const auto& x: type.function->parameters) { check_type(x.type); }
            check_type(type.function->result);
            break;
        case TypeNameKind::variant:
        case TypeNameKind::automatic:
        case TypeNameKind::nothing:
            break;
        }
    }

    void
    check_generated_expression(const Expression& expression)
    {
        const auto check_arguments = [this](const std::vector<Argument>& arguments)
        {
            for(const auto& x: arguments)
            {
                if(x.name) { check_inserted_name(x.name->name, x.name->offset); }
            }
        };
        switch(expression.get_type())
        {
        case ExpressionType::insert_expression:
            {
                const auto type = check_expression(*static_cast<const InsertExpression&>(expression).value);
                if(type && (*type == MacroType::body || *type == MacroType::bodies))
                {
                    error(expression.offset, "A Body has no value, so it can only be used as a statement");
                }
                return;
            }
        case ExpressionType::variable_expression: check_name(static_cast<const VariableExpression&>(expression).name, expression.offset); break;
        case ExpressionType::type_expression: check_type(static_cast<const TypeExpression&>(expression).type); break;
        case ExpressionType::dictionary_expression: check_type(static_cast<const DictionaryExpression&>(expression).type); break;
        case ExpressionType::as_expression:
            if(const auto& type = static_cast<const AsExpression&>(expression).type) { check_type(*type); }
            break;
        case ExpressionType::getproperty_expression:
            {
                const auto& x = static_cast<const GetPropertyExpression&>(expression);
                check_inserted_name(x.name, x.name_offset);
                break;
            }
        case ExpressionType::call_expression: check_arguments(static_cast<const CallExpression&>(expression).arguments); break;
        case ExpressionType::unnamedcall_expression: check_arguments(static_cast<const UnnamedCallExpression&>(expression).arguments); break;
        case ExpressionType::switch_expression:
            {
                const auto& x = static_cast<const SwitchExpression&>(expression);
                if(x.type) { check_type(*x.type); }
                check_generated(*x.body);
                return;
            }
        case ExpressionType::generatedvalues_expression:
            for(const auto& statement: static_cast<const GeneratedValuesExpression&>(expression).statements) { check_generated(*statement); }
            return;
        case ExpressionType::lambda_expression:
            {
                const auto& x = static_cast<const LambdaExpression&>(expression);
                for(const auto& capture: x.captures)
                {
                    if(capture.is_default) { continue; }
                    check_inserted_name(capture.name, capture.offset);
                    check_generated_expression(*capture.value);
                }
                for(const auto& parameter: x.function->parameters)
                {
                    check_inserted_name(parameter.name, parameter.offset);
                    check_type(parameter.type);
                }
                if(x.function->return_type) { check_type(*x.function->return_type); }
                for(const auto& statement: *x.function->body) { check_generated(*statement); }
                return;
            }
        case ExpressionType::structliteral_expression:
            {
                const auto& x = static_cast<const StructLiteralExpression&>(expression);
                if(x.type) { check_type(*x.type); }
                for(const auto& field: x.fields) { check_inserted_name(field.name, field.name_offset); }
                break;
            }
        default:
            break;
        }
        for_each_child(expression, [this](const std::shared_ptr<Expression>& x) { check_generated_expression(*x); });
    }

    void
    check_generated(const Statement& statement)
    {
        switch(statement.get_type())
        {
        case StatementType::var_statement:
            {
                const auto& x = static_cast<const VarStatement&>(statement);
                check_inserted_name(x.name, x.name_offset);
                if(x.type) { check_type(*x.type); }
                break;
            }
        case StatementType::foreach_statement:
            for(const auto& variable: static_cast<const ForEachStatement&>(statement).variables) { check_inserted_name(variable.name, variable.offset); }
            break;
        case StatementType::use_statement:
            for(const auto& variable: static_cast<const UseStatement&>(statement).variables) { check_inserted_name(variable.name, variable.offset); }
            break;
        case StatementType::switch_statement:
            for(const auto& c: static_cast<const SwitchStatement&>(statement).cases)
            {
                for(const auto& label: c.labels)
                {
                    if(label.binding) { check_inserted_name(label.binding->name, label.binding->offset); }
                }
            }
            break;
        case StatementType::macrocall_statement:
            use_name(static_cast<const MacroCallStatement&>(statement).name);
            break;
        case StatementType::insert_statement:
            check_insert(static_cast<const InsertStatement&>(statement));
            return;
        case StatementType::error_statement:
            failure = failure.value_or(static_cast<const ErrorStatement&>(statement).message);
            break;
        default:
            break;
        }
        const auto children = find_children(statement);
        for(const auto& x: children.expressions) { check_generated_expression(*x); }
        for(const auto* x: children.statements) { check_generated(*x); }
    }

    void
    check_insert(const InsertStatement& x)
    {
        const auto type = check_expression(*x.value);
        if(type && *type != MacroType::body && *type != MacroType::expression)
        {
            error(x.value->offset, *type == MacroType::bodies
                ? "Expected Body but this has many, write the name of one after a ."
                : fmt::format("Expected Body or Expression but found {}", type_to_string(*type)));
        }
        else if(type && *type != MacroType::body && x.commands.empty() == false)
        {
            error(x.commands[0].offset, "Commands can only be used in a Body");
        }
        for(const auto& command: x.commands)
        {
            scopes.emplace_back();
            add_parameters(command.parameters);
            for(const auto& statement: command.body) { check_generated(*statement); }
            end_scope();
        }
    }
};


// --------------------------------------------------------------------------------------------
// expand

struct Environment;

/// A name written by the caller
struct Identifier
{
    std::string name; // could be from a macro
    Offset offset;
    std::size_t call; // the first macro it was a argument for, together with the parameter this is to find out if it is ignored
    const MacroParameter* parameter;
    const MacroParameter* read_only; // the first parameter that isn't mut, or null if it can be changed
};

struct ExpressionValue
{
    std::shared_ptr<Expression> expression;
    std::shared_ptr<const Environment> environment; // where it was written
    const MacroParameter* parameter;
    std::size_t call; // to find out how many times it is evaluated
    std::shared_ptr<const Environment> macro; // where the type of the parameter is written
};

struct BodyValue
{
    const MacroBody* body;
    std::shared_ptr<const Environment> environment; // where it was written
    std::size_t call;
};

using BodyValues = std::map<std::string, BodyValue>;

using Value = std::variant<i64, bool, std::string, Identifier, ExpressionValue, BodyValue, BodyValues>;


/// A macro that is running
struct Frame
{
    const MacroDeclaration* macro;
    MacroModule* module;
    std::size_t id;
    std::shared_ptr<const MacroUse> use;
    std::shared_ptr<const std::set<std::string>> declared; // in the generated code
    std::vector<std::map<std::string, Value>> scopes;

    Value*
    find(const std::string& name)
    {
        for(auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
        {
            if(const auto found = scope->find(name); found != scope->end())
            {
                return &found->second;
            }
        }
        return nullptr;
    }
};


/// A command that can be used in a body
struct Command
{
    const MacroCommand* command;
    std::shared_ptr<const Environment> environment; // where it was written
    bool is_in_loop = false; // is there a loop between the call and the macro with the command?
    bool is_in_switch = false; // the same for a switch, but that is only for a break
};


/// What a break or continue does
struct Exit
{
    enum class Kind
    {
        regular, // there is a loop for it, or the checker will say that there is none
        outside, // the loop is outside of the macro
        wrong_loop, // in a command, and the loop is in the body
        outer_switch, // the switch is in the macro
        wrong_switch, // in a command, and the switch is in the body
        command
    };
    Kind kind = Kind::regular;
    std::string name = {}; // of the macro or command that is the reason for the error
    Command command = {nullptr, nullptr};
};


/// How the names in some code are used
struct Environment
{
    std::shared_ptr<Frame> frame; // null for code that isn't in a macro
    std::vector<Command> commands = {}; // the innermost is last
    Exit on_break = {};
    Exit on_continue = {};
    bool is_in_loop = false; // in the code from the macro
    bool is_in_switch = false; // the same, but only if a break would be for the switch
};


struct Expander
{
    MacroReporter* reporter;
    MacroModule* module; // where the result ends up
    std::map<const MacroDeclaration*, std::optional<std::string>>* errors; // the macros that can't be used
    const std::map<std::string, MacroModule*>& modules;

    std::size_t next_call = 0;
    std::size_t depth = 0;
    std::size_t steps = 0;
    bool is_stopped = false; // too many steps

    struct Tag
    {
        std::size_t call;
        const MacroParameter* parameter;
        Offset offset; // in the macro
    };
    std::unordered_map<const Expression*, std::vector<Tag>> tags; // the expressions that are from a parameter
    std::vector<std::shared_ptr<Expression>> tagged; // to never use the same address again

    // what is used of the arguments (a MacroParameter) and bodies (a MacroBody) for each call, the others are ignored
    std::set<std::pair<std::size_t, const void*>> inserted;

    // some expressions are used in many places in the same statement
    using Copies = std::unordered_map<const Expression*, std::shared_ptr<Expression>>;

    template<typename T, typename... Args>
    std::shared_ptr<Statement>
    new_statement(const Offset& offset, Args&&... args)
    {
        return std::make_shared<T>(offset, StatementId{module->module->next_statement_uid++}, std::forward<Args>(args)...);
    }

    template<typename T, typename... Args>
    std::shared_ptr<Expression>
    new_expression(const Offset& offset, Args&&... args)
    {
        return std::make_shared<T>(offset, ExpressionId{module->module->next_expression_uid++}, std::forward<Args>(args)...);
    }

    /// Returns false if the macros should stop
    bool
    add_step(const Offset& offset)
    {
        steps += 1;
        if(steps > max_macro_steps && is_stopped == false)
        {
            reporter->error(offset, fmt::format("The macro was stopped after {} steps", max_macro_steps));
            is_stopped = true;
        }
        return is_stopped == false;
    }

    void
    run(std::vector<std::shared_ptr<Statement>>* body)
    {
        *body = expand_statements(*body, Environment{nullptr});
    }

    // --------------------------------------------------------------------------------------------
    // names

    static Offset
    find_offset(const Offset& offset, const Environment& environment)
    {
        auto ret = offset;
        if(environment.frame != nullptr)
        {
            ret.macro = environment.frame->use;
        }
        return ret;
    }

    /// For variables, functions and types
    std::string
    find_name(const std::string& name, const Environment& environment)
    {
        if(environment.frame == nullptr || name == ignored_name || name.empty())
        {
            return name;
        }
        if(name[0] == inserted_name_prefix)
        {
            return find_identifier(name, environment).name;
        }
        if(environment.frame->declared->contains(name))
        {
            return fmt::format("{}{}{}", name, macro_name_separator, environment.frame->id);
        }
        const auto& module_name = environment.frame->module->module->name;
        auto ret = fmt::format("{}{}~{}", name, macro_name_separator, cpp_module_name(module_name)); // hide_macro_names only knows about regular names
        module->module->macro_names.insert({ret, MacroName{module_name, name}});
        return ret;
    }

    Identifier
    find_identifier(const std::string& name, const Environment& environment)
    {
        const auto* value = environment.frame->find(name.substr(1));
        assert(value != nullptr && std::holds_alternative<Identifier>(*value));
        const auto& ret = std::get<Identifier>(*value);
        inserted.insert({ret.call, ret.parameter});
        return ret;
    }

    static bool
    is_inserted(const std::string& name)
    {
        return name.empty() == false && name[0] == inserted_name_prefix;
    }

    /// For fields, arguments and variants, they belong to something else and not to where they are written
    std::string
    find_member_name(const std::string& name, const Environment& environment)
    {
        return is_inserted(name) ? base_name(find_identifier(name, environment).name) : name;
    }

    /// For the name of a new variable. If the caller wrote it then errors about it should be there.
    Offset
    find_name_offset(const std::string& name, const Offset& offset, const Environment& environment)
    {
        if(is_inserted(name) == false) { return find_offset(offset, environment); }
        const auto ret = find_identifier(name, environment).offset;
        module->module->declared_by_macros.insert({ret.source.get(), ret.start});
        return ret;
    }

    TypeName
    copy_type(const TypeName& type, const Environment& environment)
    {
        auto ret = type;
        ret.offset = find_offset(type.offset, environment);
        if(environment.frame != nullptr && type.kind == TypeNameKind::function)
        {
            auto function = *type.function;
            for(auto& parameter: function.parameters)
            {
                parameter.offset = find_offset(parameter.offset, environment);
                parameter.type = copy_type(parameter.type, environment);
            }
            function.result = copy_type(function.result, environment);
            ret.function = std::make_shared<FunctionTypeName>(std::move(function));
            return ret;
        }
        if(environment.frame != nullptr && type.kind == TypeNameKind::tuple)
        {
            for(auto& argument: ret.arguments) { argument = copy_type(argument, environment); }
            return ret;
        }
        if(environment.frame == nullptr || type.kind != TypeNameKind::named)
        {
            return ret;
        }
        auto& main_name = type.scope.empty() ? ret.name : ret.scope;
        if(find_builtin_type(main_name).has_value() == false)
        {
            main_name = find_name(main_name, environment);
        }
        for(auto& argument: ret.arguments)
        {
            argument = copy_type(argument, environment);
        }
        return ret;
    }

    std::optional<TypeName>
    copy_type(const std::optional<TypeName>& type, const Environment& environment)
    {
        return type ? std::optional{copy_type(*type, environment)} : std::nullopt;
    }

    // --------------------------------------------------------------------------------------------
    // copy expressions

    std::shared_ptr<Expression>
    copy(const std::shared_ptr<Expression>& expression, const Environment& environment, Copies* copies)
    {
        if(expression == nullptr)
        {
            return nullptr;
        }
        if(const auto found = copies->find(expression.get()); found != copies->end())
        {
            return found->second;
        }
        auto ret = make_copy(expression, environment, copies);
        copies->insert({expression.get(), ret});
        return ret;
    }

    std::shared_ptr<Expression>
    copy(const std::shared_ptr<Expression>& expression, const Environment& environment)
    {
        Copies copies;
        return copy(expression, environment, &copies);
    }

    std::vector<Argument>
    copy_arguments(const std::vector<Argument>& arguments, const Environment& environment, Copies* copies)
    {
        std::vector<Argument> ret;
        for(const auto& x: arguments)
        {
            auto argument = x;
            if(x.name)
            {
                argument.name = ArgumentName{find_member_name(x.name->name, environment), find_offset(x.name->offset, environment)};
            }
            if(x.mut)
            {
                argument.mut = find_offset(*x.mut, environment);
            }
            argument.value = copy(x.value, environment, copies);
            ret.emplace_back(std::move(argument));
        }
        return ret;
    }

    std::shared_ptr<Expression>
    make_copy(const std::shared_ptr<Expression>& expression, const Environment& environment, Copies* copies)
    {
        const auto offset = find_offset(expression->offset, environment);
        const auto copy_child = [&](const std::shared_ptr<Expression>& x) { return copy(x, environment, copies); };
        switch(expression->get_type())
        {
        case ExpressionType::binary_expression:
            {
                const auto& x = static_cast<const BinaryExpression&>(*expression);
                auto left = copy_child(x.left);
                return new_expression<BinaryExpression>(offset, std::move(left), x.op, find_offset(x.op_offset, environment), copy_child(x.right));
            }
        case ExpressionType::logical_expression:
            {
                const auto& x = static_cast<const LogicalExpression&>(*expression);
                auto left = copy_child(x.left);
                return new_expression<LogicalExpression>(offset, std::move(left), x.op, copy_child(x.right));
            }
        case ExpressionType::unary_expression:
            {
                const auto& x = static_cast<const UnaryExpression&>(*expression);
                return new_expression<UnaryExpression>(offset, x.op, copy_child(x.right));
            }
        case ExpressionType::literal_expression: return new_expression<LiteralExpression>(offset, static_cast<const LiteralExpression&>(*expression).value);
        case ExpressionType::null_expression: return new_expression<NullExpression>(offset);
        case ExpressionType::undefined_expression: return new_expression<UndefinedExpression>(offset);
        case ExpressionType::embed_expression: return new_expression<EmbedExpression>(offset, std::shared_ptr<EmbeddedFile>{static_cast<const EmbedExpression&>(*expression).file});
        case ExpressionType::generatedindex_expression: return new_expression<GeneratedIndexExpression>(offset, static_cast<const GeneratedIndexExpression&>(*expression).values);
        case ExpressionType::placeholder_expression: return new_expression<PlaceholderExpression>(offset);
        case ExpressionType::variantname_expression: return new_expression<VariantNameExpression>(offset, static_cast<const VariantNameExpression&>(*expression).name);
        case ExpressionType::move_expression: return new_expression<MoveExpression>(offset, copy_child(static_cast<const MoveExpression&>(*expression).value));
        case ExpressionType::dereference_expression: return new_expression<DereferenceExpression>(offset, copy_child(static_cast<const DereferenceExpression&>(*expression).value));
        case ExpressionType::pipeline_expression:
            {
                const auto& x = static_cast<const PipelineExpression&>(*expression);
                auto left = copy_child(x.left);
                return new_expression<PipelineExpression>(offset, std::move(left), copy_child(x.right));
            }
        case ExpressionType::grouping_expression:
            {
                const auto& x = static_cast<const GroupingExpression&>(*expression);
                return new_expression<GroupingExpression>(offset, copy_child(x.expression), copy_type(x.expected, environment));
            }
        case ExpressionType::insert_expression: return insert_expression(static_cast<const InsertExpression&>(*expression), environment);
        case ExpressionType::variable_expression: return new_expression<VariableExpression>(offset, find_name(static_cast<const VariableExpression&>(*expression).name, environment));
        case ExpressionType::nullish_expression:
            {
                const auto& x = static_cast<const NullishExpression&>(*expression);
                auto left = copy_child(x.left);
                auto has = copy_child(x.has);
                auto present = copy_child(x.present);
                return new_expression<NullishExpression>(offset, std::move(left), find_offset(x.op_offset, environment), std::move(has), std::move(present), copy_child(x.right));
            }
        case ExpressionType::safeaccess_expression:
            {
                const auto& x = static_cast<const SafeAccessExpression&>(*expression);
                auto object = copy_child(x.object);
                auto has = copy_child(x.has);
                return new_expression<SafeAccessExpression>(offset, std::move(object), find_offset(x.op_offset, environment), std::move(has), copy_child(x.rest));
            }
        case ExpressionType::nullishvalue_expression: return new_expression<NullishValueExpression>(offset, copy_child(static_cast<const NullishValueExpression&>(*expression).object));
        case ExpressionType::present_expression:
            {
                const auto& x = static_cast<const PresentExpression&>(*expression);
                auto value = copy_child(x.value);
                return new_expression<PresentExpression>(offset, std::move(value), copy_child(x.get));
            }
        case ExpressionType::type_expression: return new_expression<TypeExpression>(offset, copy_type(static_cast<const TypeExpression&>(*expression).type, environment));
        case ExpressionType::values_expression: return new_expression<ValuesExpression>(offset, copy_child(static_cast<const ValuesExpression&>(*expression).object));
        case ExpressionType::index_expression:
            {
                const auto& x = static_cast<const IndexExpression&>(*expression);
                auto object = copy_child(x.object);
                std::vector<std::shared_ptr<Expression>> values;
                for(const auto& value: x.values) { values.emplace_back(copy_child(value)); }
                return new_expression<IndexExpression>(offset, std::move(object), std::move(values), copy_child(x.get));
            }
        case ExpressionType::dictionary_expression:
            {
                const auto& x = static_cast<const DictionaryExpression&>(*expression);
                std::vector<DictionaryEntry> entries;
                for(const auto& entry: x.entries)
                {
                    auto key = copy_child(entry.key);
                    entries.emplace_back(DictionaryEntry{std::move(key), copy_child(entry.value)});
                }
                return new_expression<DictionaryExpression>(offset, copy_type(x.type, environment), std::move(entries));
            }
        case ExpressionType::format_expression:
            {
                const auto& x = static_cast<const FormatExpression&>(*expression);
                auto values = x.values;
                for(auto& value: values)
                {
                    value.format_offset = find_offset(value.format_offset, environment);
                    const auto is_from_argument = value.value->get_type() == ExpressionType::insert_expression;
                    value.value = copy_child(value.value);
                    if(is_from_argument)
                    {
                        // show what the caller wrote, and not #(name)
                        const auto& where = value.value->offset;
                        value.source = where.source->source.substr(where.start, where.end - where.start);
                        std::erase(value.source, '\r');
                    }
                    for(auto& format_value: value.format_values) { format_value = copy_child(format_value); }
                }
                return new_expression<FormatExpression>(offset, x.is_template, x.texts, std::move(values));
            }
        case ExpressionType::getproperty_expression:
            {
                const auto& x = static_cast<const GetPropertyExpression&>(*expression);
                return new_expression<GetPropertyExpression>(offset, copy_child(x.object), find_member_name(x.name, environment), find_offset(x.name_offset, environment));
            }
        case ExpressionType::call_expression:
            {
                const auto& x = static_cast<const CallExpression&>(*expression);
                auto callee = copy_child(x.callee);
                return new_expression<CallExpression>(offset, std::move(callee), copy_arguments(x.arguments, environment, copies));
            }
        case ExpressionType::unnamedcall_expression:
            {
                const auto& x = static_cast<const UnnamedCallExpression&>(*expression);
                return new_expression<UnnamedCallExpression>(offset, x.name, copy_arguments(x.arguments, environment, copies));
            }
        case ExpressionType::as_expression:
            {
                const auto& x = static_cast<const AsExpression&>(*expression);
                return new_expression<AsExpression>(offset, copy_child(x.value), copy_type(x.type, environment), find_offset(x.type_offset, environment));
            }
        case ExpressionType::generatedvalues_expression:
            return new_expression<GeneratedValuesExpression>(offset, expand_statements(static_cast<const GeneratedValuesExpression&>(*expression).statements, environment));
        case ExpressionType::switch_expression:
            {
                const auto& x = static_cast<const SwitchExpression&>(*expression);
                Statements body;
                expand_statement(*x.body, environment, &body);
                if(body.empty())
                {
                    // there were too many steps, and that is already reported
                    return new_expression<NullExpression>(offset);
                }
                return new_expression<SwitchExpression>(offset, copy_type(x.type, environment), std::static_pointer_cast<SwitchStatement>(std::move(body[0])));
            }
        case ExpressionType::lambda_expression:
            {
                const auto& x = static_cast<const LambdaExpression&>(*expression);
                std::vector<Capture> captures;
                for(const auto& capture: x.captures)
                {
                    captures.emplace_back(Capture{capture.kind, find_name(capture.name, environment), find_name_offset(capture.name, capture.offset, environment), copy_child(capture.value), capture.is_default});
                }
                auto function = std::make_shared<FunctionDeclaration>(*x.function);
                function->offset = find_offset(function->offset, environment);
                for(auto& parameter: function->parameters)
                {
                    parameter.offset = find_name_offset(parameter.name, parameter.offset, environment);
                    parameter.name = find_name(parameter.name, environment);
                    parameter.type = copy_type(parameter.type, environment);
                }
                function->name = lambda_name(captures, *function);
                function->return_type = copy_type(function->return_type, environment);
                function->body = expand_statements(*x.function->body, in_function(environment));
                return new_expression<LambdaExpression>(offset, std::move(captures), std::move(function));
            }
        case ExpressionType::structliteral_expression:
            {
                const auto& x = static_cast<const StructLiteralExpression&>(*expression);
                auto spread = copy_child(x.spread);
                std::vector<FieldInitializer> fields;
                for(const auto& field: x.fields)
                {
                    fields.emplace_back(FieldInitializer{find_member_name(field.name, environment), find_offset(field.name_offset, environment), copy_child(field.value)});
                }
                return new_expression<StructLiteralExpression>(offset, copy_type(x.type, environment), std::move(spread), std::move(fields));
            }
        default:
            assert(false);
            return nullptr;
        }
    }

    std::shared_ptr<Expression>
    insert_expression(const InsertExpression& x, const Environment& environment)
    {
        const auto offset = find_offset(x.offset, environment);
        const auto value = evaluate(*x.value, environment.frame.get());
        if(value.has_value() == false)
        {
            // already reported, and the call is removed
            return new_expression<NullExpression>(offset);
        }
        if(const auto* number = std::get_if<i64>(&*value))
        {
            const auto is_negative = *number < 0;
            auto literal = new_expression<LiteralExpression>(offset, Literal{is_negative ? u64{0} - static_cast<u64>(*number) : static_cast<u64>(*number)});
            return is_negative ? new_expression<UnaryExpression>(offset, TokenType::MINUS, std::move(literal)) : literal;
        }
        if(const auto* boolean = std::get_if<bool>(&*value)) { return new_expression<LiteralExpression>(offset, Literal{*boolean}); }
        if(const auto* text = std::get_if<std::string>(&*value)) { return new_expression<LiteralExpression>(offset, Literal{*text}); }
        if(const auto* identifier = std::get_if<Identifier>(&*value))
        {
            inserted.insert({identifier->call, identifier->parameter});
            auto variable = new_expression<VariableExpression>(identifier->offset, identifier->name);
            if(identifier->read_only != nullptr) { add_read_only(*variable, *identifier->read_only, true); }
            return variable;
        }

        assert(std::holds_alternative<ExpressionValue>(*value));
        return insert_value(std::get<ExpressionValue>(*value), offset, true);
    }

    /// The checker knows what a change is, so it reports the error
    void
    add_read_only(const Expression& expression, const MacroParameter& parameter, bool is_name)
    {
        module->module->read_only_in_macros.insert({expression.uid.value, ReadOnlyInMacro{parameter.name, parameter.offset, is_name}});
    }

    std::shared_ptr<Expression>
    insert_value(const ExpressionValue& value, const Offset& offset, bool has_type)
    {
        inserted.insert({value.call, value.parameter});
        auto ret = copy(value.expression, *value.environment);
        if(has_type && value.parameter->value_type)
        {
            const auto where = ret->offset;
            ret = new_expression<GroupingExpression>(where, std::move(ret), std::optional{copy_type(*value.parameter->value_type, *value.macro)});
        }
        if(value.parameter->is_mutable == false) { add_read_only(*ret, *value.parameter, false); }
        tags[ret.get()].emplace_back(Tag{value.call, value.parameter, offset});
        tagged.emplace_back(ret);
        return ret;
    }

    // --------------------------------------------------------------------------------------------
    // calculate while compiling

    void
    fail(const Offset& offset, const std::string& message)
    {
        failure = reporter->error(offset, message);
    }

    /// The code in a macro. The types are already checked. Returns nullopt if there is a error.
    std::optional<Value>
    evaluate(const Expression& expression, Frame* frame)
    {
        return evaluate(expression, [frame](const Expression& x) -> std::optional<Value>
        {
            if(x.get_type() == ExpressionType::variable_expression)
            {
                const auto* value = frame->find(static_cast<const VariableExpression&>(x).name);
                return value != nullptr ? std::optional{*value} : std::nullopt;
            }
            if(x.get_type() == ExpressionType::getproperty_expression)
            {
                const auto& property = static_cast<const GetPropertyExpression&>(x);
                const auto* value = frame->find(static_cast<const VariableExpression&>(*property.object).name);
                return value != nullptr ? std::optional<Value>{std::get<BodyValues>(*value).at(property.name)} : std::nullopt;
            }
            return std::nullopt;
        });
    }

    /// Find is called for everything that isn't a calculation. If it returns nullopt then it has to report a error.
    std::optional<Value>
    evaluate(const Expression& expression, const std::function<std::optional<Value>(const Expression&)>& find)
    {
        switch(expression.get_type())
        {
        case ExpressionType::literal_expression:
            {
                const auto& value = static_cast<const LiteralExpression&>(expression).value;
                if(const auto* boolean = std::get_if<bool>(&value)) { return *boolean; }
                if(const auto* text = std::get_if<std::string>(&value)) { return *text; }
                if(const auto* number = std::get_if<u64>(&value))
                {
                    if(*number <= static_cast<u64>(std::numeric_limits<i64>::max())) { return static_cast<i64>(*number); }
                    fail(expression.offset, "The number doesn't fit in i64");
                    return std::nullopt;
                }
                return find(expression);
            }
        case ExpressionType::grouping_expression:
            return evaluate(*static_cast<const GroupingExpression&>(expression).expression, find);
        case ExpressionType::unary_expression:
            {
                const auto& x = static_cast<const UnaryExpression&>(expression);
                const auto value = evaluate(*x.right, find);
                if(value.has_value() == false) { return std::nullopt; }
                if(const auto* boolean = std::get_if<bool>(&*value); boolean != nullptr && x.op == TokenType::BANG) { return *boolean == false; }
                if(const auto* number = std::get_if<i64>(&*value); number != nullptr && x.op == TokenType::MINUS) { return calculate(TokenType::MINUS, 0, *number, x.offset); }
                fail(x.offset, fmt::format("'{}' can't be used with this", tokentype_to_string(x.op)));
                return std::nullopt;
            }
        case ExpressionType::logical_expression:
            {
                const auto& x = static_cast<const LogicalExpression&>(expression);
                const auto left = evaluate(*x.left, find);
                if(left.has_value() == false) { return std::nullopt; }
                const auto* is_left = std::get_if<bool>(&*left);
                if(is_left != nullptr && *is_left == (x.op == TokenType::OR)) { return *is_left; }
                const auto right = evaluate(*x.right, find);
                if(right.has_value() == false) { return std::nullopt; }
                if(is_left != nullptr && std::holds_alternative<bool>(*right)) { return right; }
                fail(x.offset, fmt::format("'{}' needs a bool on both sides", tokentype_to_string(x.op)));
                return std::nullopt;
            }
        case ExpressionType::binary_expression:
            {
                const auto& x = static_cast<const BinaryExpression&>(expression);
                const auto left = evaluate(*x.left, find);
                const auto right = left ? evaluate(*x.right, find) : std::nullopt;
                return right ? calculate(x.op, *left, *right, x.op_offset) : std::nullopt;
            }
        default:
            return find(expression);
        }
    }

    std::optional<Value>
    calculate(TokenType op, const Value& left, const Value& right, const Offset& offset)
    {
        if(std::holds_alternative<i64>(left) && std::holds_alternative<i64>(right))
        {
            return calculate(op, std::get<i64>(left), std::get<i64>(right), offset);
        }
        if(std::holds_alternative<std::string>(left) && std::holds_alternative<std::string>(right))
        {
            const auto& lhs = std::get<std::string>(left);
            const auto& rhs = std::get<std::string>(right);
            if(op == TokenType::PLUS)
            {
                if(lhs.size() + rhs.size() > max_macro_steps)
                {
                    fail(offset, "The string is too long");
                    return std::nullopt;
                }
                return lhs + rhs;
            }
            if(op == TokenType::EQUAL_EQUAL) { return lhs == rhs; }
            if(op == TokenType::BANG_EQUAL) { return lhs != rhs; }
        }
        if(std::holds_alternative<bool>(left) && std::holds_alternative<bool>(right))
        {
            if(op == TokenType::EQUAL_EQUAL) { return std::get<bool>(left) == std::get<bool>(right); }
            if(op == TokenType::BANG_EQUAL) { return std::get<bool>(left) != std::get<bool>(right); }
        }
        fail(offset, fmt::format("'{}' can't be used with this", tokentype_to_string(op)));
        return std::nullopt;
    }

    std::optional<Value>
    calculate(TokenType op, i64 left, i64 right, const Offset& offset)
    {
        switch(op)
        {
        case TokenType::EQUAL_EQUAL: return left == right;
        case TokenType::BANG_EQUAL: return left != right;
        case TokenType::LESS: return left < right;
        case TokenType::LESS_EQUAL: return left <= right;
        case TokenType::GREATER: return left > right;
        case TokenType::GREATER_EQUAL: return left >= right;
        case TokenType::SLASH:
            fail(offset, "'/' returns a float and those can't be calculated here, use './' to divide ints");
            return std::nullopt;
        case TokenType::DOT_SLASH: case TokenType::PERCENT:
            if(right == 0)
            {
                fail(offset, "Division by zero");
                return std::nullopt;
            }
            break;
        case TokenType::PLUS: case TokenType::MINUS: case TokenType::STAR:
            break;
        default:
            fail(offset, fmt::format("'{}' can't be used with this", tokentype_to_string(op)));
            return std::nullopt;
        }
        const auto calculated = cz::calculate(op, Integer::from(left), Integer::from(right));
        const auto ret = calculated ? calculated->to_i64() : std::nullopt;
        if(ret.has_value() == false)
        {
            fail(offset, "The result doesn't fit in i64");
            return std::nullopt;
        }
        return *ret;
    }

    /// A argument that needs to be known while compiling
    std::optional<Value>
    evaluate_argument(const Expression& expression, const Environment& environment, const std::string& name, std::size_t const_depth = 0)
    {
        return evaluate(expression, [&](const Expression& x) -> std::optional<Value>
        {
            if(x.get_type() == ExpressionType::insert_expression)
            {
                const auto value = evaluate(*static_cast<const InsertExpression&>(x).value, environment.frame.get());
                const auto* inserted = value ? std::get_if<ExpressionValue>(&*value) : nullptr;
                return inserted != nullptr ? evaluate_argument(*inserted->expression, *inserted->environment, name, const_depth) : value;
            }
            if(x.get_type() == ExpressionType::variable_expression && const_depth < max_macro_depth)
            {
                const auto& variable = static_cast<const VariableExpression&>(x).name;
                auto* const start = environment.frame != nullptr ? environment.frame->module : module;
                const auto is_local = environment.frame != nullptr && environment.frame->declared->contains(variable);
                const auto [constant, owner] = is_local ? std::pair<const VarStatement*, MacroModule*>{nullptr, nullptr} : find_const(start, variable, 0);
                if(constant != nullptr)
                {
                    if(start == module) { used_consts.insert(variable); }
                    auto in_module = Environment{nullptr};
                    auto* const old_module = std::exchange(module, owner);
                    auto ret = evaluate_argument(*constant->initializer, in_module, name, const_depth + 1);
                    module = old_module;
                    return ret;
                }
            }
            fail(find_offset(x.offset, environment), fmt::format("The value of '{}' needs to be known while compiling, so it can only be calculated from literals and consts", name));
            return std::nullopt;
        });
    }

    /// Returns null if there is none
    std::pair<const VarStatement*, MacroModule*>
    find_const(MacroModule* start, const std::string& name, std::size_t import_depth)
    {
        for(const auto& x: start->module->consts)
        {
            if(x.variable->name == name) { return {x.variable.get(), start}; }
        }
        for(const auto& import: start->module->imports)
        {
            const auto imported = std::find_if(import.names.begin(), import.names.end(), [&name](const ImportedName& x) { return x.local_name == name; });
            const auto found = imported != import.names.end() ? modules.find(import.module_name) : modules.end();
            if(found != modules.end() && import_depth < max_macro_depth)
            {
                return find_const(found->second, imported->name, import_depth + 1);
            }
        }
        return {nullptr, nullptr};
    }

    // --------------------------------------------------------------------------------------------
    // copy statements

    Statements
    expand_statements(const Statements& statements, const Environment& environment)
    {
        Statements ret;
        for(const auto& x: statements)
        {
            if(is_stopped) { break; }
            expand_statement(*x, environment, &ret);
        }
        return ret;
    }

    /// Where there only can be one statement
    std::shared_ptr<Statement>
    expand_branch(const std::shared_ptr<Statement>& statement, const Environment& environment)
    {
        if(statement == nullptr)
        {
            return nullptr;
        }
        Statements all;
        expand_statement(*statement, environment, &all);
        if(all.size() == 1 && all[0]->get_type() != StatementType::var_statement && all[0]->get_type() != StatementType::use_statement)
        {
            return all[0];
        }
        return new_statement<BlockStatement>(find_offset(statement->offset, environment), std::move(all));
    }

    static Environment
    in_loop(Environment environment)
    {
        environment.on_break = {};
        environment.on_continue = {};
        environment.is_in_loop = true;
        environment.is_in_switch = false;
        for(auto& command: environment.commands)
        {
            command.is_in_loop = true;
        }
        return environment;
    }

    /// The loops and switches are outside of the function, so they can't be left from inside of it
    static Environment
    in_function(Environment environment)
    {
        auto ret = in_loop(std::move(environment));
        ret.is_in_loop = false;
        return ret;
    }

    static Environment
    in_switch(Environment environment)
    {
        environment.on_break = {};
        environment.is_in_switch = true;
        environment.on_continue.command.is_in_switch = true;
        for(auto& command: environment.commands)
        {
            command.is_in_switch = true;
        }
        return environment;
    }

    void
    expand_statement(const Statement& statement, const Environment& environment, Statements* output)
    {
        if(add_step(statement.offset) == false)
        {
            return;
        }
        const auto offset = find_offset(statement.offset, environment);
        const auto add = [output](std::shared_ptr<Statement> x) { output->emplace_back(std::move(x)); };
        Copies copies;
        const auto copy_expression = [&](const std::shared_ptr<Expression>& x) { return copy(x, environment, &copies); };
        switch(statement.get_type())
        {
        case StatementType::block_statement:
            add(new_statement<BlockStatement>(offset, expand_statements(static_cast<const BlockStatement&>(statement).statements, environment)));
            break;
        case StatementType::expression_statement:
            add(new_statement<ExpressionStatement>(offset, copy_expression(static_cast<const ExpressionStatement&>(statement).expression)));
            break;
        case StatementType::if_statement:
            {
                const auto& x = static_cast<const IfStatement&>(statement);
                auto condition = copy_expression(x.condition);
                auto then_branch = expand_branch(x.then_branch, environment);
                add(new_statement<IfStatement>(offset, std::move(condition), std::move(then_branch), expand_branch(x.else_branch, environment)));
                break;
            }
        case StatementType::break_statement: expand_exit(statement, environment, output); break;
        case StatementType::continue_statement: expand_exit(statement, environment, output); break;
        case StatementType::return_statement:
            add(new_statement<ReturnStatement>(offset, copy_expression(static_cast<const ReturnStatement&>(statement).value)));
            break;
        case StatementType::casevalue_statement:
            add(new_statement<CaseValueStatement>(offset, copy_expression(static_cast<const CaseValueStatement&>(statement).value)));
            break;
        case StatementType::addgenerated_statement:
            add(new_statement<AddGeneratedStatement>(offset, copy_expression(static_cast<const AddGeneratedStatement&>(statement).value)));
            break;
        case StatementType::section_statement:
            {
                const auto& x = static_cast<const SectionStatement&>(statement);
                add(new_statement<SectionStatement>(offset, x.name, expand_branch(x.body, environment)));
                break;
            }
        case StatementType::assert_statement:
            {
                const auto& x = static_cast<const AssertStatement&>(statement);
                auto condition = copy_expression(x.condition);
                add(new_statement<AssertStatement>(offset, x.kind, std::move(condition), copy_expression(x.message)));
                break;
            }
        case StatementType::var_statement: add(copy_variable(static_cast<const VarStatement&>(statement), environment)); break;
        case StatementType::use_statement:
            {
                const auto& x = static_cast<const UseStatement&>(statement);
                std::vector<UsedVariable> variables;
                for(const auto& variable: x.variables)
                {
                    variables.emplace_back(UsedVariable{variable.attributes, variable.is_mutable, find_name(variable.name, environment), find_offset(variable.offset, environment)});
                }
                auto body = expand_statements(x.body, environment);
                std::vector<std::shared_ptr<VarStatement>> exports;
                for(const auto& variable: x.exports)
                {
                    auto copied = copy_variable(*variable, environment);
                    if(copied->get_type() == StatementType::var_statement)
                    {
                        exports.emplace_back(std::static_pointer_cast<VarStatement>(std::move(copied)));
                    }
                }
                add(new_statement<UseStatement>(offset, std::move(variables), std::move(body), std::move(exports)));
                break;
            }
        case StatementType::error_statement:
            add(new_statement<ErrorStatement>(offset, static_cast<const ErrorStatement&>(statement).message));
            break;
        case StatementType::while_statement:
            {
                const auto& x = static_cast<const WhileStatement&>(statement);
                auto condition = copy_expression(x.condition);
                add(new_statement<WhileStatement>(offset, std::move(condition), expand_branch(x.body, in_loop(environment))));
                break;
            }
        case StatementType::for_statement:
            {
                const auto& x = static_cast<const ForStatement&>(statement);
                const auto copy_part = [&](const std::shared_ptr<Statement>& part) -> std::shared_ptr<Statement>
                {
                    Statements all;
                    if(part != nullptr) { expand_statement(*part, environment, &all); }
                    return all.empty() ? nullptr : all[0];
                };
                auto initializer = copy_part(x.initializer);
                auto condition = copy_expression(x.condition);
                auto step = copy_part(x.step);
                add(new_statement<ForStatement>(offset, std::move(initializer), std::move(condition), std::move(step), expand_branch(x.body, in_loop(environment))));
                break;
            }
        case StatementType::foreach_statement:
            {
                const auto& x = static_cast<const ForEachStatement&>(statement);
                auto container = copy_expression(x.container);
                std::vector<LoopVariable> variables;
                for(const auto& variable: x.variables)
                {
                    variables.emplace_back(LoopVariable{find_name(variable.name, environment), find_name_offset(variable.name, variable.offset, environment)});
                }
                add(new_statement<ForEachStatement>(offset, std::move(container), std::move(variables), expand_branch(x.body, in_loop(environment))));
                break;
            }
        case StatementType::assign_statement:
            {
                const auto& x = static_cast<const AssignStatement&>(statement);
                auto target = copy_expression(x.target);
                auto value = copy_expression(x.value);
                add(new_statement<AssignStatement>(offset, std::move(target), x.op, std::move(value), copy_expression(x.set)));
                break;
            }
        case StatementType::nullishassign_statement:
            {
                const auto& x = static_cast<const NullishAssignStatement&>(statement);
                auto target = copy_expression(x.target);
                auto value = copy_expression(x.value);
                add(make_nullish_assign
                (
                    offset, std::move(target), find_offset(x.op_offset, environment), std::move(value),
                    [this]() { return ExpressionId{module->module->next_expression_uid++}; }, [this]() { return StatementId{module->module->next_statement_uid++}; }
                ));
                break;
            }
        case StatementType::switch_statement:
            {
                const auto& x = static_cast<const SwitchStatement&>(statement);
                auto subject = copy_expression(x.subject);
                std::vector<SwitchCase> cases;
                for(const auto& c: x.cases)
                {
                    auto copied = SwitchCase{};
                    for(const auto& label: c.labels)
                    {
                        copied.labels.emplace_back(SwitchLabel{label.kind, find_offset(label.offset, environment), label.value ? copy_expression(label.value) : nullptr, std::nullopt});
                        if(const auto& binding = label.binding)
                        {
                            copied.labels.back().binding = SwitchBinding{binding->attributes, find_name(binding->name, environment), find_name_offset(binding->name, binding->offset, environment)};
                        }
                    }
                    copied.body = expand_statements(c.body, in_switch(environment));
                    cases.emplace_back(std::move(copied));
                }
                add(new_statement<SwitchStatement>(offset, std::move(subject), std::move(cases)));
                break;
            }
        case StatementType::macrocall_statement: expand_call(static_cast<const MacroCallStatement&>(statement), environment, output); break;
        case StatementType::insert_statement: insert_statement(static_cast<const InsertStatement&>(statement), environment, output); break;
        default:
            assert(false);
            break;
        }
    }

    std::shared_ptr<Statement>
    copy_variable(const VarStatement& x, const Environment& environment)
    {
        const auto offset = find_offset(x.offset, environment);
        const auto name = find_name(x.name, environment);
        const auto name_offset = find_name_offset(x.name, x.name_offset, environment);
        auto value = copy(x.initializer, environment);
        if(name == ignored_name && is_inserted(x.name))
        {
            // the caller doesn't need it
            auto target = new_expression<VariableExpression>(name_offset, name);
            return new_statement<AssignStatement>(offset, std::move(target), TokenType::EQUAL, std::move(value), std::shared_ptr<Expression>{});
        }
        return new_statement<VarStatement>(offset, x.attributes, x.kind, name, name_offset, copy_type(x.type, environment), std::move(value));
    }

    void
    add_error(const Offset& offset, std::string description, Statements* output)
    {
        output->emplace_back(new_statement<ErrorStatement>(offset, std::move(description)));
    }

    /// break and continue
    void
    expand_exit(const Statement& statement, const Environment& environment, Statements* output)
    {
        const auto is_break = statement.get_type() == StatementType::break_statement;
        const auto& exit = is_break ? environment.on_break : environment.on_continue;
        const auto offset = find_offset(statement.offset, environment);
        const auto name = is_break ? "break" : "continue";
        switch(exit.kind)
        {
        case Exit::Kind::regular:
            output->emplace_back(is_break ? new_statement<BreakStatement>(offset) : new_statement<ContinueStatement>(offset));
            break;
        case Exit::Kind::outside:
            add_error(offset, reporter->error(offset, fmt::format("'{}' would be for a loop outside of {}, that has no loop for it", name, exit.name)), output);
            break;
        case Exit::Kind::wrong_loop:
            add_error(offset, reporter->error
            (
                offset, fmt::format("{} can't be used in another loop inside of the body, its '{}' would be for that loop", exit.name, name),
                environment.frame != nullptr ? std::vector<std::pair<Offset, std::string>>{{environment.frame->use->call, "used here"}} : std::vector<std::pair<Offset, std::string>>{}
            ), output);
            break;
        case Exit::Kind::outer_switch:
            add_error(offset, reporter->error(offset, fmt::format("'{}' would be for a switch in {}", name, exit.name)), output);
            break;
        case Exit::Kind::wrong_switch:
            add_error(offset, reporter->error
            (
                offset, fmt::format("{} can't be used in a switch inside of the body, its '{}' would be for the switch", exit.name, name),
                environment.frame != nullptr ? std::vector<std::pair<Offset, std::string>>{{environment.frame->use->call, "used here"}} : std::vector<std::pair<Offset, std::string>>{}
            ), output);
            break;
        case Exit::Kind::command:
            expand_command(exit.command, name, statement.offset, {}, environment, output);
            break;
        }
    }

    void
    insert_statement(const InsertStatement& x, const Environment& environment, Statements* output)
    {
        const auto offset = find_offset(x.offset, environment);
        const auto value = evaluate(*x.value, environment.frame.get());
        if(value.has_value() == false)
        {
            return;
        }
        if(const auto* expression = std::get_if<ExpressionValue>(&*value))
        {
            output->emplace_back(new_statement<ExpressionStatement>(offset, insert_value(*expression, offset, false)));
            return;
        }

        const auto& body = std::get<BodyValue>(*value);
        inserted.insert({body.call, body.body});
        auto inside = environment.is_in_loop ? in_loop(*body.environment) : *body.environment;
        inside.is_in_loop = environment.is_in_loop;
        inside.is_in_switch = false;
        if(environment.is_in_switch)
        {
            inside = in_switch(std::move(inside));
            inside.on_break = Exit{Exit::Kind::outer_switch, environment.frame->macro->name};
        }
        if(environment.is_in_loop == false)
        {
            inside.on_continue = Exit{Exit::Kind::outside, environment.frame->macro->name};
            if(environment.is_in_switch == false) { inside.on_break = inside.on_continue; }
        }

        // what the command was written in continues to change
        auto captured = environment;
        captured.frame = std::make_shared<Frame>(*environment.frame);
        const auto shared = std::make_shared<const Environment>(std::move(captured));
        for(const auto& command: x.commands)
        {
            const auto added = Command{&command, shared};
            if(command.name == "break") { inside.on_break = Exit{Exit::Kind::command, {}, added}; }
            else if(command.name == "continue") { inside.on_continue = Exit{Exit::Kind::command, {}, added}; }
            else { inside.commands.emplace_back(added); }
        }
        output->emplace_back(new_statement<BlockStatement>(find_offset(body.body->offset, *body.environment), expand_statements(body.body->statements, inside)));
    }

    // --------------------------------------------------------------------------------------------
    // calls

    void
    expand_call(const MacroCallStatement& x, const Environment& environment, Statements* output)
    {
        const auto offset = find_offset(x.offset, environment);
        const auto command_name = x.name.substr(1);
        const auto command = std::find_if(environment.commands.rbegin(), environment.commands.rend(), [&command_name](const Command& c) { return c.command->name == command_name; });
        if(command != environment.commands.rend())
        {
            expand_command(*command, x.name, x.name_offset, x, environment, output);
            return;
        }

        auto* const from = environment.frame != nullptr ? environment.frame->module : module;
        const auto found = from->macros.find(x.name);
        if(found == from->macros.end())
        {
            const auto name_offset = find_offset(x.name_offset, environment);
            add_error(offset, from->failed_macros.contains(x.name)
                ? describe_error(name_offset, "This depends on something that has a error")
                : reporter->error(name_offset, fmt::format("There is no macro named '{}'", x.name)), output);
            return;
        }
        if(environment.frame == nullptr)
        {
            module->module->used_macros.insert(x.name);
        }

        const auto& [macro, owner] = found->second;
        auto frame = std::make_shared<Frame>(Frame{macro, owner, next_call++, std::make_shared<MacroUse>(MacroUse{x.name, find_offset(x.name_offset, environment)}), nullptr, {}});
        auto names = DeclaredNames{owner, {}};
        for(const auto& statement: macro->body) { names.find(*statement, false); }
        frame->declared = std::make_shared<std::set<std::string>>(std::move(names.names));
        for(const auto& name: *frame->declared)
        {
            if(names.reads.contains(name)) { module->module->read_in_macros.insert(find_name(name, Environment{frame})); }
        }

        // a break in the macro is for the loop around the call
        auto inside = Environment{frame, {}, environment.on_break, environment.on_continue, false};
        const auto call = Call{x.name, x.arguments, x.bodies, macro->parameters, find_offset(x.name_offset, environment), macro->offset};
        if(const auto& error = errors->at(macro))
        {
            add_error(offset, *error, output);
            return;
        }
        expand(call, environment, &inside, output, [&]()
        {
            Statements generated;
            run_statements(macro->body, frame.get(), inside, &generated);
            return generated;
        });
    }

    void
    expand_command(const Command& command, const std::string& name, const Offset& name_offset, const std::optional<MacroCallStatement>& x, const Environment& environment, Statements* output)
    {
        auto inside = *command.environment;
        inside.frame = std::make_shared<Frame>(*command.environment->frame);
        inside.frame->use = std::make_shared<MacroUse>(MacroUse{name, find_offset(name_offset, environment)});
        if(command.is_in_loop)
        {
            inside.on_break = Exit{Exit::Kind::wrong_loop, name};
            inside.on_continue = inside.on_break;
            inside.is_in_loop = false;
        }
        else if(command.is_in_switch)
        {
            inside.on_break = Exit{Exit::Kind::wrong_switch, name};
            inside.is_in_switch = false;
        }
        const auto arguments = x ? x->arguments : std::vector<MacroArgument>{};
        const auto bodies = x ? x->bodies : std::vector<MacroBody>{};
        const auto call = Call{name, arguments, bodies, command.command->parameters, find_offset(name_offset, environment), command.command->offset};
        expand(call, environment, &inside, output, [&]()
        {
            // variables in it shouldn't be visible in the rest of the body
            Statements ret;
            ret.emplace_back(new_statement<BlockStatement>(find_offset(command.command->offset, inside), expand_statements(command.command->body, inside)));
            return ret;
        });
    }

    struct Call
    {
        const std::string& name;
        const std::vector<MacroArgument>& arguments;
        const std::vector<MacroBody>& bodies;
        const std::vector<MacroParameter>& parameters;
        Offset offset;
        Offset declared;
    };

    void
    expand(const Call& call, const Environment& environment, Environment* inside, Statements* output, const std::function<Statements()>& generate)
    {
        auto old_failure = std::exchange(failure, std::nullopt);
        const auto call_id = next_call++;
        inside->frame->scopes.emplace_back();
        Statements generated;
        if(depth >= max_macro_depth)
        {
            fail(call.offset, "There are too many macros inside of each other");
        }
        else if(add_arguments(call, environment, *inside, call_id))
        {
            depth += 1;
            generated = generate();
            depth -= 1;
        }
        if(failure.has_value() == false && is_stopped == false)
        {
            check_evaluated_once(call, call_id, generated);
        }

        if(failure || is_stopped)
        {
            add_error(call.offset, failure.value_or(describe_error(call.offset, "The macro was stopped")), output);
        }
        else
        {
            // it needs to be first, since the code after a return is unreachable
            add_ignored(call, inside->frame->scopes.back(), output);
            output->insert(output->end(), generated.begin(), generated.end());
        }
        failure = std::move(old_failure);
    }

    // --------------------------------------------------------------------------------------------
    // arguments and bodies that aren't in the generated code, everything in them counts as used

    void
    add_ignored(const Call& call, const std::map<std::string, Value>& values, Statements* output)
    {
        std::set<std::string> names;
        const auto add_body = [this, &names](const BodyValue& body)
        {
            if(inserted.contains({body.call, body.body}) == false)
            {
                for(const auto& x: body.body->statements) { find_ignored(*x, *body.environment, &names); }
            }
        };
        for(const auto& [_, value]: values)
        {
            if(const auto* expression = std::get_if<ExpressionValue>(&value))
            {
                if(inserted.contains({expression->call, expression->parameter}) == false) { find_ignored(*expression->expression, *expression->environment, &names); }
            }
            else if(const auto* identifier = std::get_if<Identifier>(&value))
            {
                if(inserted.contains({identifier->call, identifier->parameter}) == false) { names.insert(identifier->name); }
            }
            else if(const auto* body = std::get_if<BodyValue>(&value)) { add_body(*body); }
            else if(const auto* bodies = std::get_if<BodyValues>(&value))
            {
                for(const auto& [name, x]: *bodies) { add_body(x); }
            }
        }
        if(names.empty() == false)
        {
            // the names are for what can be used here, so the checker needs to know where this is
            auto block = new_statement<BlockStatement>(call.offset, Statements{});
            module->module->ignored_in_macros.insert({block->uid.value, std::move(names)});
            output->emplace_back(std::move(block));
        }
    }

    void
    add_ignored_name(const std::string& name, const Environment& environment, std::set<std::string>* names)
    {
        // something that is inserted belongs to another macro, that knows if it is ignored
        if(is_inserted(name) == false) { names->insert(find_name(name, environment)); }
    }

    void
    find_ignored(const TypeName& type, const Environment& environment, std::set<std::string>* names)
    {
        if(type.kind == TypeNameKind::function)
        {
            for(const auto& x: type.function->parameters) { find_ignored(x.type, environment, names); }
            find_ignored(type.function->result, environment, names);
            return;
        }
        if(type.kind != TypeNameKind::tuple) { add_ignored_name(type.scope.empty() ? type.name : type.scope, environment, names); }
        for(const auto& argument: type.arguments) { find_ignored(argument, environment, names); }
    }

    void
    find_ignored(const Expression& expression, const Environment& environment, std::set<std::string>* names)
    {
        const auto add_type = [&](const std::optional<TypeName>& type) { if(type) { find_ignored(*type, environment, names); } };
        switch(expression.get_type())
        {
        case ExpressionType::insert_expression: return;
        case ExpressionType::variable_expression: add_ignored_name(static_cast<const VariableExpression&>(expression).name, environment, names); break;
        case ExpressionType::type_expression: find_ignored(static_cast<const TypeExpression&>(expression).type, environment, names); break;
        case ExpressionType::dictionary_expression: find_ignored(static_cast<const DictionaryExpression&>(expression).type, environment, names); break;
        case ExpressionType::as_expression: add_type(static_cast<const AsExpression&>(expression).type); break;
        case ExpressionType::structliteral_expression: add_type(static_cast<const StructLiteralExpression&>(expression).type); break;
        case ExpressionType::switch_expression: add_type(static_cast<const SwitchExpression&>(expression).type); break;
        case ExpressionType::lambda_expression:
            {
                const auto& x = static_cast<const LambdaExpression&>(expression);
                for(const auto& capture: x.captures) { find_ignored(*capture.value, environment, names); }
                for(const auto& parameter: x.function->parameters) { find_ignored(parameter.type, environment, names); }
                add_type(x.function->return_type);
                for(const auto& statement: *x.function->body) { find_ignored(*statement, environment, names); }
                return;
            }
        case ExpressionType::getproperty_expression: module->module->ignored_members.insert(static_cast<const GetPropertyExpression&>(expression).name); break;
        default: break;
        }
        for_each_child(expression, [&](const std::shared_ptr<Expression>& x) { find_ignored(*x, environment, names); });
    }

    void
    find_ignored(const Statement& statement, const Environment& environment, std::set<std::string>* names)
    {
        switch(statement.get_type())
        {
        case StatementType::var_statement:
            if(const auto& type = static_cast<const VarStatement&>(statement).type) { find_ignored(*type, environment, names); }
            break;
        case StatementType::use_statement:
            for(const auto& variable: static_cast<const UseStatement&>(statement).variables) { add_ignored_name(variable.name, environment, names); }
            break;
        case StatementType::macrocall_statement:
            if(environment.frame == nullptr) { module->module->used_macros.insert(static_cast<const MacroCallStatement&>(statement).name); }
            break;
        default:
            break;
        }
        const auto children = find_children(statement);
        for(const auto& x: children.expressions) { find_ignored(*x, environment, names); }
        for(const auto* x: children.statements) { find_ignored(*x, environment, names); }
    }

    // --------------------------------------------------------------------------------------------
    // arguments

    /// Returns false if there is a error
    bool
    add_arguments(const Call& call, const Environment& environment, const Environment& inside, std::size_t call_id)
    {
        const auto written = std::make_shared<const Environment>(environment);
        const auto macro = std::make_shared<const Environment>(inside);
        const auto declared_here = std::vector<std::pair<Offset, std::string>>{{call.declared, "declared here"}};
        const auto report = [&](const Offset& offset, const std::string& message) { failure = reporter->error(find_offset(offset, environment), message, declared_here); };
        std::map<std::string, Value> values;

        for(std::size_t index = 0; index < call.arguments.size(); index += 1)
        {
            const auto& argument = call.arguments[index];
            const auto& name = argument.name;
            const auto parameter = name
                ? std::find_if(call.parameters.begin(), call.parameters.end(), [&name](const MacroParameter& x) { return x.name == name->name; })
                : index < call.parameters.size() ? call.parameters.begin() + static_cast<std::ptrdiff_t>(index) : call.parameters.end();
            const auto is_body = parameter != call.parameters.end() && (parameter->type == MacroType::body || parameter->type == MacroType::bodies);
            if(parameter == call.parameters.end() || is_body)
            {
                report(name ? name->offset : argument.value->offset,
                    name && is_body ? fmt::format("Write '{}' as a block after the )", name->name) :
                    name ? fmt::format("{} has no parameter named '{}'", call.name, name->name) :
                    fmt::format("There are too many arguments for {}", call.name));
                continue;
            }
            if(values.contains(parameter->name))
            {
                report(name ? name->offset : argument.value->offset, fmt::format("There already is a argument for '{}'", parameter->name));
                continue;
            }
            if(argument.many.has_value() != parameter->is_many)
            {
                if(argument.many) { report(*argument.many, fmt::format("'{}' isn't declared with #many, so it is never evaluated more than once", parameter->name)); }
                else { report(argument.value->offset, fmt::format("'{}' could be evaluated more than once, write #many before it if that is ok", parameter->name)); }
            }
            if(argument.mut.has_value() != parameter->is_mutable)
            {
                if(argument.mut) { report(*argument.mut, fmt::format("{} doesn't modify '{}', remove mut", call.name, parameter->name)); }
                else { report(argument.value->offset, fmt::format("{} modifies '{}', add mut before the argument", call.name, parameter->name)); }
            }
            if(auto value = make_value(argument.value, *parameter, environment, written, macro, call_id))
            {
                values.insert({parameter->name, std::move(*value)});
            }
            else
            {
                values.insert({parameter->name, false});
            }
        }

        for(const auto& parameter: call.parameters)
        {
            if(parameter.type == MacroType::body || parameter.type == MacroType::bodies)
            {
                add_bodies(call, parameter, written, call_id, report, &values);
            }
            else if(values.contains(parameter.name) == false)
            {
                failure = reporter->error(call.offset, fmt::format("There is no argument for '{}' in {}", parameter.name, call.name), {{parameter.offset, "declared here"}});
            }
        }
        const auto has_body = std::any_of(call.parameters.begin(), call.parameters.end(), [](const MacroParameter& x) { return x.type == MacroType::body || x.type == MacroType::bodies; });
        if(has_body == false && call.bodies.empty() == false)
        {
            report(call.bodies[0].offset, fmt::format("{} has no body, write ; after it", call.name));
        }
        inside.frame->scopes.back() = std::move(values);
        return failure.has_value() == false;
    }

    template<typename Report>
    void
    add_bodies(const Call& call, const MacroParameter& parameter, const std::shared_ptr<const Environment>& written, std::size_t call_id, const Report& report, std::map<std::string, Value>* values)
    {
        const auto is_named = call.bodies.empty() == false && call.bodies[0].name.empty() == false;
        if(call.bodies.empty())
        {
            failure = reporter->error(call.offset, fmt::format("{} needs a body after it", call.name), {{parameter.offset, "declared here"}});
            return;
        }
        if(parameter.type == MacroType::body)
        {
            if(is_named) { report(call.bodies[0].offset, fmt::format("The body of {} has no names", call.name)); }
            values->insert({parameter.name, BodyValue{&call.bodies[0], written, call_id}});
            return;
        }
        if(is_named == false)
        {
            report(call.bodies[0].offset, fmt::format("{} has more than one body, write their names as {{name: {{}}}}", call.name));
            return;
        }

        BodyValues bodies;
        for(const auto& body: call.bodies)
        {
            const auto is_known = std::any_of(parameter.bodies.begin(), parameter.bodies.end(), [&body](const MacroBodyName& x) { return x.name == body.name; });
            if(is_known == false) { report(body.offset, fmt::format("{} has no body named '{}'", call.name, body.name)); }
            else if(bodies.insert({body.name, BodyValue{&body, written, call_id}}).second == false) { report(body.offset, fmt::format("There already is a body named '{}'", body.name)); }
        }
        for(const auto& body: parameter.bodies)
        {
            if(bodies.contains(body.name) == false)
            {
                failure = reporter->error(call.offset, fmt::format("There is no body named '{}' after {}", body.name, call.name), {{body.offset, "declared here"}});
            }
        }
        values->insert({parameter.name, std::move(bodies)});
    }

    std::optional<Value>
    make_value
    (
        const std::shared_ptr<Expression>& argument, const MacroParameter& parameter, const Environment& environment,
        const std::shared_ptr<const Environment>& written, const std::shared_ptr<const Environment>& macro, std::size_t call_id
    )
    {
        const auto offset = find_offset(argument->offset, environment);
        if(parameter.type == MacroType::expression)
        {
            return ExpressionValue{argument, written, &parameter, call_id, macro};
        }
        if(parameter.type == MacroType::identifier)
        {
            if(argument->get_type() == ExpressionType::variable_expression)
            {
                return Identifier{find_name(static_cast<const VariableExpression&>(*argument).name, environment), offset, call_id, &parameter, parameter.is_mutable ? nullptr : &parameter};
            }
            if(argument->get_type() == ExpressionType::insert_expression)
            {
                auto value = evaluate(*static_cast<const InsertExpression&>(*argument).value, environment.frame.get());
                if(auto* identifier = value ? std::get_if<Identifier>(&*value) : nullptr)
                {
                    if(identifier->read_only == nullptr && parameter.is_mutable == false) { identifier->read_only = &parameter; }
                    return value;
                }
            }
            fail(offset, fmt::format("'{}' needs to be a name", parameter.name));
            return std::nullopt;
        }

        auto value = evaluate_argument(*argument, environment, parameter.name);
        if(value.has_value() == false)
        {
            return std::nullopt;
        }
        const auto type =
            std::holds_alternative<i64>(*value) ? MacroType::int_value :
            std::holds_alternative<bool>(*value) ? MacroType::bool_value :
            std::holds_alternative<std::string>(*value) ? MacroType::string_value :
            MacroType::identifier;
        if(type != parameter.type)
        {
            fail(offset, fmt::format("Expected {} for '{}' but found {}", type_to_string(parameter.type), parameter.name, type_to_string(type)));
            return std::nullopt;
        }
        return value;
    }

    // --------------------------------------------------------------------------------------------
    // run the code in a macro

    enum class Flow
    {
        next, left_loop, continue_loop, done
    };

    Flow
    run_statements(const Statements& statements, Frame* frame, const Environment& inside, Statements* output)
    {
        for(const auto& x: statements)
        {
            const auto flow = run_statement(*x, frame, inside, output);
            if(flow != Flow::next)
            {
                return flow;
            }
        }
        return Flow::next;
    }

    Flow
    run_block(const Statement& statement, Frame* frame, const Environment& inside, Statements* output)
    {
        frame->scopes.emplace_back();
        const auto ret = run_statement(statement, frame, inside, output);
        frame->scopes.pop_back();
        return ret;
    }

    /// Returns nullopt if there is a error
    std::optional<bool>
    run_condition(const std::shared_ptr<Expression>& condition, Frame* frame)
    {
        if(condition == nullptr)
        {
            return true;
        }
        const auto value = evaluate(*condition, frame);
        return value ? std::optional{std::get<bool>(*value)} : std::nullopt;
    }

    Flow
    run_statement(const Statement& statement, Frame* frame, const Environment& inside, Statements* output)
    {
        if(add_step(statement.offset) == false || failure)
        {
            return Flow::done;
        }
        switch(statement.get_type())
        {
        case StatementType::block_statement:
            {
                frame->scopes.emplace_back();
                const auto ret = run_statements(static_cast<const BlockStatement&>(statement).statements, frame, inside, output);
                frame->scopes.pop_back();
                return ret;
            }
        case StatementType::if_statement:
            {
                const auto& x = static_cast<const IfStatement&>(statement);
                const auto condition = run_condition(x.condition, frame);
                if(condition.has_value() == false) { return Flow::done; }
                if(*condition) { return run_block(*x.then_branch, frame, inside, output); }
                return x.else_branch ? run_block(*x.else_branch, frame, inside, output) : Flow::next;
            }
        case StatementType::while_statement:
            {
                const auto& x = static_cast<const WhileStatement&>(statement);
                return run_loop(x.condition, nullptr, *x.body, frame, inside, output);
            }
        case StatementType::for_statement:
            {
                const auto& x = static_cast<const ForStatement&>(statement);
                frame->scopes.emplace_back();
                auto ret = x.initializer ? run_statement(*x.initializer, frame, inside, output) : Flow::next;
                if(ret == Flow::next) { ret = run_loop(x.condition, x.step.get(), *x.body, frame, inside, output); }
                frame->scopes.pop_back();
                return ret;
            }
        case StatementType::var_statement:
            {
                const auto& x = static_cast<const VarStatement&>(statement);
                auto value = evaluate(*x.initializer, frame);
                if(value.has_value() == false) { return Flow::done; }
                frame->scopes.back().insert_or_assign(x.name, std::move(*value));
                return Flow::next;
            }
        case StatementType::assign_statement:
            {
                const auto& x = static_cast<const AssignStatement&>(statement);
                auto value = evaluate(*x.value, frame);
                auto* const variable = frame->find(static_cast<const VariableExpression&>(*x.target).name);
                if(value && x.op != TokenType::EQUAL)
                {
                    const auto op =
                        x.op == TokenType::PLUSEQ ? TokenType::PLUS :
                        x.op == TokenType::MINUSEQ ? TokenType::MINUS :
                        x.op == TokenType::STAREQ ? TokenType::STAR :
                        x.op == TokenType::SLASHEQ ? TokenType::SLASH :
                        x.op == TokenType::DOT_SLASHEQ ? TokenType::DOT_SLASH :
                        TokenType::PERCENT;
                    value = calculate(op, *variable, *value, x.offset);
                }
                if(value.has_value() == false) { return Flow::done; }
                *variable = std::move(*value);
                return Flow::next;
            }
        case StatementType::break_statement: return Flow::left_loop;
        case StatementType::continue_statement: return Flow::continue_loop;
        case StatementType::return_statement: return Flow::done;
        case StatementType::emit_statement:
            for(auto& x: expand_statements(static_cast<const EmitStatement&>(statement).statements, inside))
            {
                output->emplace_back(std::move(x));
            }
            return failure ? Flow::done : Flow::next;
        default:
            assert(false);
            return Flow::done;
        }
    }

    Flow
    run_loop(const std::shared_ptr<Expression>& condition, const Statement* step, const Statement& body, Frame* frame, const Environment& inside, Statements* output)
    {
        while(true)
        {
            const auto is_next = run_condition(condition, frame);
            if(is_next.has_value() == false || add_step(body.offset) == false) { return Flow::done; }
            if(*is_next == false) { return Flow::next; }

            const auto flow = run_block(body, frame, inside, output);
            if(flow == Flow::done) { return flow; }
            if(flow == Flow::left_loop) { return Flow::next; }
            if(step != nullptr && run_statement(*step, frame, inside, output) == Flow::done) { return Flow::done; }
        }
    }

    // --------------------------------------------------------------------------------------------
    // how many times is a expression evaluated?

    struct Evaluated
    {
        const Expander& expander;
        std::size_t call;
        bool is_in_loop = false;
        std::map<const MacroParameter*, Offset> excess = {}; // evaluated more than once, and where

        using Counts = std::map<const MacroParameter*, std::size_t>;
        std::optional<Counts>* after_break = nullptr; // null if a break is for a loop

        void
        add_expression(const std::shared_ptr<Expression>& expression, Counts* counts)
        {
            std::unordered_set<const Expression*> visited;
            add_expression(expression, counts, &visited);
        }

        void
        add_expression(const std::shared_ptr<Expression>& expression, Counts* counts, std::unordered_set<const Expression*>* visited)
        {
            if(expression == nullptr || visited->insert(expression.get()).second == false)
            {
                return;
            }
            if(const auto found = expander.tags.find(expression.get()); found != expander.tags.end())
            {
                for(const auto& tag: found->second)
                {
                    if(tag.call != call) { continue; }
                    auto& count = (*counts)[tag.parameter];
                    count += 1;
                    if(count > 1 || is_in_loop) { excess.insert({tag.parameter, tag.offset}); }
                }
            }
            if(expression->get_type() == ExpressionType::switch_expression)
            {
                // only one of the cases is used
                if(auto after = add_statement(*static_cast<const SwitchExpression&>(*expression).body, *counts)) { *counts = std::move(*after); }
                return;
            }
            if(expression->get_type() == ExpressionType::generatedvalues_expression)
            {
                for(const auto& x: static_cast<const GeneratedValuesExpression&>(*expression).statements)
                {
                    if(auto after = add_statement(*x, *counts)) { *counts = std::move(*after); }
                }
                return;
            }
            if(expression->get_type() == ExpressionType::lambda_expression)
            {
                // the function could be called any number of times
                const auto& x = static_cast<const LambdaExpression&>(*expression);
                for(const auto& capture: x.captures) { add_expression(capture.value, counts, visited); }
                const auto was_in_loop = std::exchange(is_in_loop, true);
                auto* const old_after_break = std::exchange(after_break, nullptr);
                add_statements(*x.function->body, *counts);
                is_in_loop = was_in_loop;
                after_break = old_after_break;
                return;
            }
            for_each_child(*expression, [&](const std::shared_ptr<Expression>& x) { add_expression(x, counts, visited); });
        }

        static void
        join(std::optional<Counts>* counts, const std::optional<Counts>& other)
        {
            if(counts->has_value() == false) { *counts = other; }
            else if(other)
            {
                for(const auto& [parameter, count]: *other) { (**counts)[parameter] = std::max((**counts)[parameter], count); }
            }
        }

        /// The counts are nullopt if the end can't be reached
        std::optional<Counts>
        add_statements(const Statements& statements, std::optional<Counts> counts)
        {
            for(const auto& x: statements)
            {
                if(counts.has_value() == false) { break; }
                counts = add_statement(*x, std::move(*counts));
            }
            return counts;
        }

        std::optional<Counts>
        add_loop(const std::vector<std::shared_ptr<Expression>>& expressions, const std::vector<const Statement*>& statements, Counts counts)
        {
            const auto was_in_loop = std::exchange(is_in_loop, true);
            auto* const old_after_break = std::exchange(after_break, nullptr);
            auto after = std::optional{counts};
            for(const auto& x: expressions) { add_expression(x, &counts); }
            for(const auto* x: statements)
            {
                if(x != nullptr) { add_statement(*x, counts); }
            }
            is_in_loop = was_in_loop;
            after_break = old_after_break;
            join(&after, counts);
            return after;
        }

        std::optional<Counts>
        add_statement(const Statement& statement, Counts counts)
        {
            switch(statement.get_type())
            {
            case StatementType::block_statement: return add_statements(static_cast<const BlockStatement&>(statement).statements, std::move(counts));
            case StatementType::if_statement:
                {
                    const auto& x = static_cast<const IfStatement&>(statement);
                    add_expression(x.condition, &counts);
                    auto ret = add_statement(*x.then_branch, counts);
                    join(&ret, x.else_branch ? add_statement(*x.else_branch, counts) : std::optional{counts});
                    return ret;
                }
            case StatementType::section_statement:
                {
                    auto ret = add_statement(*static_cast<const SectionStatement&>(statement).body, counts);
                    join(&ret, std::optional{counts});
                    return ret;
                }
            case StatementType::switch_statement:
                {
                    const auto& x = static_cast<const SwitchStatement&>(statement);
                    add_expression(x.subject, &counts);
                    std::optional<Counts> ret;
                    auto* const old_after_break = std::exchange(after_break, &ret);
                    for(const auto& c: x.cases)
                    {
                        // the conditions are evaluated until one is true
                        for(const auto& label: c.labels) { add_expression(label.value, &counts); }
                        join(&ret, add_statements(c.body, counts));
                    }
                    after_break = old_after_break;
                    return ret;
                }
            case StatementType::while_statement:
                {
                    const auto& x = static_cast<const WhileStatement&>(statement);
                    return add_loop({x.condition}, {x.body.get()}, std::move(counts));
                }
            case StatementType::for_statement:
                {
                    const auto& x = static_cast<const ForStatement&>(statement);
                    if(x.initializer) { counts = add_statement(*x.initializer, counts).value_or(counts); }
                    return add_loop({x.condition}, {x.body.get(), x.step.get()}, std::move(counts));
                }
            case StatementType::foreach_statement:
                {
                    const auto& x = static_cast<const ForEachStatement&>(statement);
                    add_expression(x.container, &counts);
                    return add_loop({}, {x.body.get()}, std::move(counts));
                }
            case StatementType::return_statement:
                add_expression(static_cast<const ReturnStatement&>(statement).value, &counts);
                return std::nullopt;
            case StatementType::casevalue_statement:
                add_expression(static_cast<const CaseValueStatement&>(statement).value, &counts);
                if(after_break != nullptr) { join(after_break, counts); }
                return std::nullopt;
            case StatementType::break_statement:
                if(after_break != nullptr) { join(after_break, counts); }
                return std::nullopt;
            case StatementType::continue_statement:
            case StatementType::error_statement:
                return std::nullopt;
            case StatementType::use_statement:
                {
                    const auto& x = static_cast<const UseStatement&>(statement);
                    auto ret = add_statements(x.body, std::move(counts));
                    for(const auto& variable: x.exports)
                    {
                        if(ret) { add_expression(variable->initializer, &*ret); }
                    }
                    return ret;
                }
            case StatementType::assign_statement:
                {
                    // the target and value are also in the call to set
                    const auto& x = static_cast<const AssignStatement&>(statement);
                    std::unordered_set<const Expression*> visited;
                    for(const auto& expression: {x.target, x.value, x.set}) { add_expression(expression, &counts, &visited); }
                    return counts;
                }
            default:
                for(const auto& x: find_children(statement).expressions) { add_expression(x, &counts); }
                return counts;
            }
        }
    };

    void
    check_evaluated_once(const Call& call, std::size_t call_id, const Statements& generated)
    {
        const auto needs_check = std::any_of(call.parameters.begin(), call.parameters.end(), [](const MacroParameter& x) { return x.type == MacroType::expression && x.is_many == false; });
        if(needs_check == false)
        {
            return;
        }
        auto evaluated = Evaluated{*this, call_id};
        evaluated.add_statements(generated, Evaluated::Counts{});
        for(const auto& parameter: call.parameters)
        {
            const auto found = parameter.is_many ? evaluated.excess.end() : evaluated.excess.find(&parameter);
            if(found != evaluated.excess.end())
            {
                failure = reporter->error
                (
                    found->second, fmt::format("'{}' could be evaluated more than once", parameter.name),
                    {{parameter.offset, fmt::format("write #many before '{}' if that is ok", parameter.name)}}
                );
            }
        }
    }

    std::optional<std::string> failure = std::nullopt; // in the macro that is running
    std::set<std::string> used_consts = {}; // from arguments in regular code
};


/// Calls the function for each function in the module, also those in structs
void
for_each_function(FunctionDeclaration* function, const std::function<void(FunctionDeclaration*)>& on_function)
{
    on_function(function);
    for(auto& structure: function->structs)
    {
        for(auto& member: structure.functions) { for_each_function(&member, on_function); }
    }
}


}}


namespace cz
{


int
expand_macros(const Program& program, ErrorHandler* error_handler)
{
    auto program_reporter = MacroReporter{error_handler};
    auto ignored_reporter = MacroReporter{nullptr};
    std::vector<std::unique_ptr<MacroModule>> all;
    std::map<std::string, MacroModule*> from_name;
    std::map<const MacroDeclaration*, std::optional<std::string>> errors;

    // the imported modules are always first
    auto modules = program.modules;
    modules.insert(modules.end(), program.not_imported.begin(), program.not_imported.end());
    for(std::size_t index = 0; index < modules.size(); index += 1)
    {
        const auto& module = modules[index];
        auto& reporter = index < program.modules.size() ? program_reporter : ignored_reporter;
        const auto old_errors = reporter.errors;
        all.emplace_back(std::make_unique<MacroModule>(MacroModule{module.get(), {}, {}}));
        auto* const x = all.back().get();
        from_name.insert({module->name, x});
        // the ones in this module and the ones that are imported by name are used before #all
        for(const auto is_all: {false, true})
        {
            for(const auto& import: module->imports)
            {
                if(import.all.has_value() != is_all) { continue; }
                const auto found = import.is_failed ? from_name.end() : from_name.find(import.module_name);
                for(const auto& name: import.names)
                {
                    if(name.name.starts_with('@') == false) { continue; }
                    const auto macro = found != from_name.end() ? found->second->macros.find(name.name) : x->macros.end();
                    if(found == from_name.end() || macro == found->second->macros.end()) { x->failed_macros.insert(name.local_name); }
                    else { x->macros.insert({name.local_name, macro->second}); }
                }
            }
            if(is_all) { break; }
            for(const auto& macro: module->macros) { x->macros.insert({macro->name, {macro.get(), x}}); }
        }
        for(const auto& macro: module->macros)
        {
            auto names = DeclaredNames{x, {}};
            for(const auto& statement: macro->body) { names.find(*statement, false); }
            auto checker = MacroChecker{&reporter, x, std::move(names.names)};
            if(macro->error.has_value() == false) { checker.check(*macro); }
            errors.insert({macro.get(), macro->error ? macro->error : checker.failure});
        }

        auto expander = Expander{&reporter, x, &errors, from_name};
        const auto expand = [&expander](FunctionDeclaration* function)
        {
            if(function->has_macro_calls && function->body)
            {
                expander.steps = 0;
                expander.is_stopped = false;
                expander.run(&*function->body);
                function->has_macro_calls = false;
            }
        };
        for(auto& function: module->functions) { for_each_function(&function, expand); }
        for(auto& structure: module->structs)
        {
            for(auto& function: structure.functions) { for_each_function(&function, expand); }
        }
        module->used_in_macros.insert(expander.used_consts.begin(), expander.used_consts.end());
        module->has_macro_errors = reporter.errors != old_errors;
    }
    return program_reporter.errors;
}


}
