#include "cz/cpp_generator.h"

#include <algorithm>
#include <cassert>
#include <limits>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/ast.h"
#include "cz/cpp_names.h"


namespace cz { namespace {


// --------------------------------------------------------------------------------------------
// names

std::string
namespace_name(const std::string& module_name)
{
    return "cz_" + encode_name(module_name);
}


std::string
global_name(const std::string& module_name, const std::string& name)
{
    return fmt::format("{}::{}", namespace_name(module_name), cpp_name(name));
}


/// Structs declared in a union are in their own namespace, since there could be a regular struct with the same name.
std::string
variant_namespace(const UnionInfo& onion)
{
    return "cz_variants_" + encode_name(onion.generated_name.empty() ? onion.name : onion.generated_name);
}


std::string
struct_name(const StructInfo& x)
{
    return x.generated_name.empty() ? cpp_name(x.name) : x.generated_name;
}


std::string
union_name(const UnionInfo& x)
{
    return x.generated_name.empty() ? cpp_name(x.name) : x.generated_name;
}


std::string
type_name(const Type& type)
{
    switch(type.kind)
    {
    case TypeKind::error:     return "std::monostate"; // never has a value that is used
    case TypeKind::nothing:   return "void";
    case TypeKind::i32:       return "std::int32_t";
    case TypeKind::i64:       return "std::int64_t";
    case TypeKind::f32:       return "float";
    case TypeKind::f64:       return "double";
    case TypeKind::boolean:   return "bool";
    case TypeKind::string:    return "std::string";
    case TypeKind::structure:
        {
            const auto& x = *type.structure;
            return x.parent != nullptr
                ? fmt::format("{}::{}::{}", namespace_name(x.module_name), variant_namespace(*x.parent), struct_name(x))
                : fmt::format("{}::{}", namespace_name(x.module_name), struct_name(x));
        }
    case TypeKind::onion:     return fmt::format("{}::{}", namespace_name(type.onion->module_name), union_name(*type.onion));
    default:                  assert(false); return "???";
    }
}


std::string narrow_name(std::size_t id) { return fmt::format("cz_case_{}", id); }
std::string pipeline_name(std::size_t id) { return fmt::format("cz_pipe_{}", id); }
std::string subject_name(std::size_t id) { return fmt::format("cz_subject_{}", id); }
std::string spread_name(std::size_t id) { return fmt::format("cz_spread_{}", id); }
std::string value_name(std::size_t id) { return fmt::format("cz_value_{}", id); }
std::string export_name(std::size_t id) { return fmt::format("cz_export_{}", id); }


std::string
c_string_literal(const std::string& value)
{
    std::string ret = "\"";
    for(const char c: value)
    {
        const auto code = static_cast<unsigned char>(c);
        if(c == '\n') { ret += "\\n"; }
        else if(c == '"' || c == '\\') { ret += '\\'; ret += c; }
        // always 3 digits so the next character can't be a part of the escape
        else if(code < 0x20 || code >= 0x7f) { ret += fmt::format("\\{:03o}", code); }
        else { ret += c; }
    }
    return ret + "\"";
}


std::string
string_literal(const std::string& value)
{
    const auto ret = c_string_literal(value);

    // a \0 would end the string without the size
    return value.find('\0') == std::string::npos
        ? fmt::format("std::string({})", ret)
        : fmt::format("std::string({}, {})", ret, value.size());
}


std::string
float_literal(double value, TypeKind kind)
{
    // shortest string that is parsed as the same value
    auto ret = kind == TypeKind::f32 ? fmt::format("{}", static_cast<float>(value)) : fmt::format("{}", value);
    if(ret.find_first_of(".e") == std::string::npos)
    {
        ret += ".0";
    }
    return kind == TypeKind::f32 ? ret + "f" : ret;
}


// --------------------------------------------------------------------------------------------
// output

struct Output
{
    std::string text;
    std::size_t indent = 0;

    void
    line(std::string_view content = "")
    {
        if(content.empty() == false)
        {
            text.append(indent * 4, ' ');
            text += content;
        }
        text += '\n';
    }

    void
    begin()
    {
        line("{");
        indent += 1;
    }

    void
    end(std::string_view after = "")
    {
        assert(indent > 0);
        indent -= 1;
        line(fmt::format("}}{}", after));
    }
};


// --------------------------------------------------------------------------------------------
// generator

struct ModuleGenerator : ExpressionStringVisitor, StatementVoidVisitor
{
    const CheckedModule& module;
    const CheckedCode* code; // for the current function, or the consts
    const std::string& name;
    Output out;
    bool can_capture = false; // is the current expression inside of a function?
    std::size_t next_export_id = 0;
    std::size_t next_spread_id = 0;
    std::size_t next_value_id = 0;
    std::unordered_map<u64, std::string> evaluated; // from expressions that already have a value, to the name of it
    bool has_errors = false; // is there something that fails in the source?

    explicit ModuleGenerator(const CheckedModule& m)
        : module(m)
        , code(&m.consts_code)
        , name(m.module->name)
    {
    }

    // --------------------------------------------------------------------------------------------
    // header

    std::string
    generate_header()
    {
        out = {};
        can_capture = false;
        out.line(fmt::format("// generated from {}.cz", name));
        out.line("#pragma once");
        out.line();
        out.line("#include <cstdint>");
        out.line("#include <string>");
        out.line("#include <variant>");
        out.line();

        if(module.module->imports.empty() == false || module.generic_modules.empty() == false)
        {
            std::vector<std::string> imports = module.generic_modules;
            for(const auto& import: imports)
            {
                out.line(fmt::format("#include \"{}.hpp\"", import));
            }
            for(const auto& import: module.module->imports)
            {
                if(import.is_failed == false && std::find(imports.begin(), imports.end(), import.module_name) == imports.end())
                {
                    imports.emplace_back(import.module_name);
                    out.line(fmt::format("#include \"{}.hpp\"", import.module_name));
                }
            }
            out.line();
        }

        out.line(fmt::format("namespace {}", namespace_name(name)));
        out.begin();

        for(const auto& type: module.sorted_types)
        {
            std::visit([this](const auto* x) { generate_type(*x); }, type);
            out.line();
        }

        for(const auto& x: module.consts)
        {
            if(x->error || x->is_duplicate)
            {
                continue;
            }
            out.line(fmt::format
            (
                "inline const {} {} = {};",
                type_name(x->type), cpp_name(x->declaration->name), generate(*x->declaration->initializer)
            ));
        }
        if(module.consts.empty() == false)
        {
            out.line();
        }

        for(const auto& x: module.functions)
        {
            if(x->is_duplicate == false)
            {
                out.line(generate_function_head(*x, false) + ";");
            }
        }

        out.end();
        return std::move(out.text);
    }

    void
    generate_type(const StructInfo& x)
    {
        if(x.parent != nullptr)
        {
            out.line(fmt::format("namespace {}", variant_namespace(*x.parent)));
            out.begin();
        }

        out.line(fmt::format("struct {}", struct_name(x)));
        out.begin();
        for(const auto& field: x.fields)
        {
            out.line(fmt::format("{} {};", type_name(field.type), cpp_name(field.name)));
        }
        out.end(";");

        if(x.parent != nullptr)
        {
            out.end();
        }
    }

    void
    generate_type(const UnionInfo& x)
    {
        out.line(fmt::format("using {} = std::variant", union_name(x)));
        out.line("<");
        for(std::size_t index = 0; index < x.variants.size(); index += 1)
        {
            const auto comma = index + 1 < x.variants.size() ? "," : "";
            out.line(fmt::format("    {}{}", type_name(type_from_struct(x.variants[index])), comma));
        }
        if(x.variants.empty())
        {
            out.line("    std::monostate");
        }
        out.line(">;");
    }

    std::string
    generate_function_head(const FunctionInfo& x, bool is_definition)
    {
        std::vector<std::string> parameters;
        for(const auto& parameter: x.parameters)
        {
            const auto type = type_name(parameter.type);
            parameters.emplace_back(fmt::format
            (
                "{}{}{}",
                is_definition ? "[[maybe_unused]] " : "",
                parameter.is_mutable ? type + "&" :
                parameter.type.is_passed_by_value() ? type :
                "const " + type + "&",
                // the names could be the error
                x.error || parameter.name == ignored_name ? "" : " " + cpp_name(parameter.name)
            ));
        }
        return fmt::format("{} {}({})", type_name(x.return_type), function_name(x), fmt::join(parameters, ", "));
    }

    // --------------------------------------------------------------------------------------------
    // source

    /// program is null if this isn't the main module
    std::string
    generate_source(const CheckedProgram* program)
    {
        out = {};
        can_capture = true;
        has_errors = false;
        out.line(fmt::format("// generated from {}.cz", name));
        out.line(fmt::format("#include \"{}.hpp\"", name));
        out.line();
        out.line("#include <cstdlib>");
        out.line("#include <limits>");

        std::vector<std::string> includes;
        for(const auto& function: module.functions)
        {
            if(function->error || function->is_duplicate)
            {
                continue;
            }
            for(const auto& include: function->cpp_includes)
            {
                if(std::find(includes.begin(), includes.end(), include) == includes.end())
                {
                    includes.emplace_back(include);
                    out.line(fmt::format("#include {}", include));
                }
            }
        }
        out.line();

        const auto before_namespace = out.text.size();
        out.line(fmt::format("namespace {}", namespace_name(name)));
        out.begin();
        const auto start = out.text.size();
        auto is_first = true;
        for(const auto& x: module.functions)
        {
            if(x->is_duplicate)
            {
                continue;
            }
            if(is_first == false)
            {
                out.line();
            }
            is_first = false;

            out.line(generate_function_head(*x, true));
            out.begin();
            code = &x->code;
            if(x->error)
            {
                generate_error(*x->error);
            }
            else if(x->cpp_code)
            {
                out.line(*x->cpp_code);
            }
            else
            {
                generate_statements(*x->declaration->body);
                if(x->missing_return)
                {
                    generate_error(*x->missing_return);
                }
            }
            out.end();
        }
        out.end();

        if(program != nullptr)
        {
            const auto* main = program->main;
            const auto call = main != nullptr ? fmt::format("{}::{}()", namespace_name(name), function_name(*main)) : "";
            out.line();
            out.line("int main()");
            out.begin();
            if(main == nullptr)
            {
                generate_error(program->main_error);
            }
            else if(main->return_type.is_int() == false)
            {
                out.line(call + ";");
                out.line("return 0;");
            }
            else
            {
                out.line(fmt::format("return static_cast<int>({});", call));
            }
            out.end();
        }

        if(has_errors)
        {
            out.text.insert(start, generate_error_function() + (module.functions.empty() ? "" : "\n"));
            out.text.insert
            (
                before_namespace,
                "#include <cstdio>\n"
                "#ifdef _MSC_VER\n"
                "#pragma warning(disable: 4702) // unreachable code\n"
                "#endif\n"
                "\n"
            );
        }
        return std::move(out.text);
    }

    /// Stop the program, since the code has a error.
    void
    generate_error(const std::string& description)
    {
        has_errors = true;
        out.line(fmt::format("{}::cz_compile_error({});", namespace_name(name), c_string_literal(description)));
    }

    static std::string
    generate_error_function()
    {
        Output ret;
        ret.indent = 1;
        ret.line("[[noreturn]] static void cz_compile_error(const char* message)");
        ret.begin();
        ret.line("std::fflush(stdout);");
        ret.line("std::fprintf(stderr, \"Stopped at code with a compile error:\\n%s\\n\", message);");
        ret.line("std::exit(EXIT_FAILURE);");
        ret.end();
        return std::move(ret.text);
    }

    // --------------------------------------------------------------------------------------------
    // statements

    /// returns false if there was a statement with a error, the rest isn't generated
    bool
    generate_statements(const std::vector<std::shared_ptr<Statement>>& statements)
    {
        for(const auto& statement: statements)
        {
            if(generate_statement(*statement) == false)
            {
                // The rest can't be reached, and could use a variable that doesn't exist.
                return false;
            }
        }
        return true;
    }

    /// returns false if the statement has a error
    bool
    generate_statement(const Statement& statement)
    {
        const auto found = code->failed_statements.find(statement.uid.value);
        if(found != code->failed_statements.end())
        {
            generate_error(found->second);
            return false;
        }
        statement.accept(this);
        return true;
    }

    void
    on_error_statement(const ErrorStatement&) override
    {
        assert(false && "should be a failed statement");
    }

    /// always adds braces
    void
    generate_body(const Statement& statement)
    {
        if(statement.get_type() == StatementType::block_statement)
        {
            statement.accept(this);
        }
        else
        {
            out.begin();
            generate_statement(statement);
            out.end();
        }
    }

    void
    on_block_statement(const BlockStatement& x) override
    {
        out.begin();
        generate_statements(x.statements);
        out.end();
    }

    void
    on_use_statement(const UseStatement& x) override
    {
        // The exports could have the same names as variables in the section, so they get their real names after it.
        const auto first_id = next_export_id;
        next_export_id += x.exports.size();
        for(std::size_t index = 0; index < x.exports.size(); index += 1)
        {
            out.line(fmt::format("{} {}{{}};", type_name(code->variable_types.at(x.exports[index]->uid.value)), export_name(first_id + index)));
        }

        out.begin();
        const auto is_ok = generate_statements(x.body);
        if(is_ok && always_returns(x.body) == false)
        {
            for(std::size_t index = 0; index < x.exports.size(); index += 1)
            {
                out.line(fmt::format("{} = {};", export_name(first_id + index), generate(*x.exports[index]->initializer)));
            }
        }
        out.end();

        for(std::size_t index = 0; index < x.exports.size(); index += 1)
        {
            out.line(fmt::format("[[maybe_unused]] const auto& {} = {};", cpp_name(x.exports[index]->name), export_name(first_id + index)));
        }
    }

    void
    on_expression_statement(const ExpressionStatement& x) override
    {
        out.line(generate(*x.expression) + ";");
    }

    void
    on_if_statement(const IfStatement& x) override
    {
        out.line(fmt::format("if({})", generate(*x.condition)));
        generate_body(*x.then_branch);
        if(x.else_branch)
        {
            out.line("else");
            generate_body(*x.else_branch);
        }
    }

    void
    on_while_statement(const WhileStatement& x) override
    {
        out.line(fmt::format("while({})", generate(*x.condition)));
        generate_body(*x.body);
    }

    void
    on_return_statement(const ReturnStatement& x) override
    {
        out.line(x.value ? fmt::format("return {};", generate(*x.value)) : "return;");
    }

    void
    on_var_statement(const VarStatement& x) override
    {
        out.line(fmt::format
        (
            "[[maybe_unused]] {}{} {} = {};",
            x.kind == VariableKind::var_variable ? "" : "const ",
            type_name(code->variable_types.at(x.uid.value)), cpp_name(x.name), generate(*x.initializer)
        ));
    }

    void
    on_assign_statement(const AssignStatement& x) override
    {
        if(is_ignored(x))
        {
            out.line(fmt::format("static_cast<void>({});", generate(*x.value)));
            return;
        }
        out.line(fmt::format("{} {} {};", generate(*x.target), tokentype_to_string(x.op), generate(*x.value)));
    }

    void
    on_switch_statement(const SwitchStatement& x) override
    {
        const auto& info = code->switches.at(x.uid.value);

        // avoid evaluating the subject more than once
        const auto is_variable = x.subject->get_type() == ExpressionType::variable_expression;
        const auto subject = is_variable ? generate(*x.subject) : subject_name(info.id);
        if(is_variable == false)
        {
            out.begin();
            out.line(fmt::format("const auto {} = {};", subject, generate(*x.subject)));
        }

        out.line(fmt::format("switch({}.index())", subject));
        out.begin();
        for(std::size_t index = 0; index < x.cases.size(); index += 1)
        {
            const auto& c = x.cases[index];
            const auto& case_info = info.cases[index];
            const auto value = fmt::format("std::get<{}>({})", case_info.variant_index, subject);

            out.line(fmt::format("case {}: // {}", case_info.variant_index, c.variant));
            out.begin();
            if(c.binding && c.binding->name == ignored_name)
            {
                // nothing to declare
            }
            else if(c.binding)
            {
                out.line(fmt::format("[[maybe_unused]] const auto {} = {};", cpp_name(c.binding->name), value));
            }
            else if(case_info.narrow_id)
            {
                out.line(fmt::format("[[maybe_unused]] auto& {} = {};", narrow_name(*case_info.narrow_id), value));
            }
            generate_statements(c.body);
            if(always_returns(c.body) == false)
            {
                out.line("break;");
            }
            out.end();
        }
        out.line("default:");
        out.line("    std::abort();");
        out.end();

        if(is_variable == false)
        {
            out.end();
        }
    }

    // --------------------------------------------------------------------------------------------
    // expressions

    std::string
    generate(const Expression& x)
    {
        if(const auto known = evaluated.find(x.uid.value); known != evaluated.end())
        {
            return known->second;
        }

        const auto value = x.accept(this);
        const auto found = code->conversions.find(x.uid.value);
        if(found == code->conversions.end())
        {
            return value;
        }
        return fmt::format
        (
            "{}(std::in_place_index<{}>, {})",
            type_name(type_from_union(found->second.onion)), found->second.variant_index, value
        );
    }

    // --------------------------------------------------------------------------------------------
    // evaluation order

    /// Only calls to a proc can change something
    bool
    has_effect(const Expression& expression) const
    {
        const auto is_any_argument = [this](const std::vector<Argument>& arguments)
        {
            return std::any_of(arguments.begin(), arguments.end(), [this](const Argument& x) { return has_effect(*x.value); });
        };

        switch(expression.get_type())
        {
        case ExpressionType::literal_expression:
        case ExpressionType::variable_expression:
        case ExpressionType::placeholder_expression:
        case ExpressionType::variantname_expression:
            return false;
        case ExpressionType::grouping_expression:
            return has_effect(*static_cast<const GroupingExpression&>(expression).expression);
        case ExpressionType::as_expression:
            return has_effect(*static_cast<const AsExpression&>(expression).value);
        case ExpressionType::unary_expression:
            return has_effect(*static_cast<const UnaryExpression&>(expression).right);
        case ExpressionType::getproperty_expression:
            return has_effect(*static_cast<const GetPropertyExpression&>(expression).object);
        case ExpressionType::binary_expression:
            {
                const auto& x = static_cast<const BinaryExpression&>(expression);
                return has_effect(*x.left) || has_effect(*x.right);
            }
        case ExpressionType::logical_expression:
            {
                const auto& x = static_cast<const LogicalExpression&>(expression);
                return has_effect(*x.left) || has_effect(*x.right);
            }
        case ExpressionType::pipeline_expression:
            {
                const auto& x = static_cast<const PipelineExpression&>(expression);
                return has_effect(*x.left) || has_effect(*x.right);
            }
        case ExpressionType::structliteral_expression:
            {
                const auto& x = static_cast<const StructLiteralExpression&>(expression);
                return (x.spread && has_effect(*x.spread))
                    || std::any_of(x.fields.begin(), x.fields.end(), [this](const FieldInitializer& field) { return has_effect(*field.value); });
            }
        case ExpressionType::unnamedcall_expression:
            return is_any_argument(static_cast<const UnnamedCallExpression&>(expression).arguments);
        case ExpressionType::call_expression:
            {
                const auto& x = static_cast<const CallExpression&>(expression);
                return code->calls.at(x.uid.value)->declaration->kind == FunctionKind::proc || has_effect(*x.callee) || is_any_argument(x.arguments);
            }
        }
        assert(false && "unhandled expression");
        return true;
    }

    /// Is the value the same if it is evaluated after all of the other values?
    bool
    can_be_last(const Expression& expression) const
    {
        const auto* x = &expression;
        while(true)
        {
            switch(x->get_type())
            {
            case ExpressionType::literal_expression:
                return true;
            case ExpressionType::variable_expression:
            case ExpressionType::placeholder_expression:
                return code->changed_after.contains(expression.uid.value) == false;
            case ExpressionType::grouping_expression:
                x = static_cast<const GroupingExpression*>(x)->expression.get();
                break;
            case ExpressionType::as_expression:
                x = static_cast<const AsExpression*>(x)->value.get();
                break;
            case ExpressionType::getproperty_expression:
                x = static_cast<const GetPropertyExpression*>(x)->object.get();
                break;
            default:
                return false;
            }
        }
    }

    /// C++ evaluates arguments and operands in any order, but here it is always from left to right. Generate can use the
    /// values as usual, if the order matters then they are evaluated before it.
    template<typename Generate>
    std::string
    generate_in_order(const std::vector<const Expression*>& values, Generate generate_expression)
    {
        std::vector<const Expression*> to_evaluate;
        auto is_using_change = false;
        auto is_changing = false;
        for(const auto* value: values)
        {
            if(can_be_last(*value) == false)
            {
                to_evaluate.emplace_back(value);
            }
            is_using_change = is_using_change || code->changed_before.contains(value->uid.value);
            is_changing = is_changing || has_effect(*value);
        }
        if(is_changing == false || (to_evaluate.size() < 2 && is_using_change == false))
        {
            return generate_expression();
        }

        std::string declarations;
        for(const auto* value: to_evaluate)
        {
            const auto evaluated_name = value_name(next_value_id++);
            declarations += fmt::format("const auto {} = {}; ", evaluated_name, generate(*value));
            evaluated.insert({value->uid.value, evaluated_name});
        }
        const auto ret = fmt::format("[&]() {{ {}return {}; }}()", declarations, generate_expression());
        for(const auto* value: to_evaluate)
        {
            evaluated.erase(value->uid.value);
        }
        return ret;
    }

    std::string
    on_binary_expression(const BinaryExpression& x) override
    {
        if(const auto test = code->variant_tests.find(x.uid.value); test != code->variant_tests.end())
        {
            const auto& value = x.left->get_type() == ExpressionType::variantname_expression ? *x.right : *x.left;
            return fmt::format("({}.index() {} {})", generate(value), tokentype_to_string(x.op), test->second);
        }
        return generate_in_order({x.left.get(), x.right.get()}, [&]()
        {
            return fmt::format("({} {} {})", generate(*x.left), tokentype_to_string(x.op), generate(*x.right));
        });
    }

    std::string
    on_logical_expression(const LogicalExpression& x) override
    {
        return fmt::format("({} {} {})", generate(*x.left), tokentype_to_string(x.op), generate(*x.right));
    }

    std::string
    on_unary_expression(const UnaryExpression& x) override
    {
        // C++ has no negative literals, so the smallest int has to be written in another way
        if(x.op == TokenType::MINUS && x.right->get_type() == ExpressionType::literal_expression)
        {
            const auto* value = std::get_if<u64>(&static_cast<const LiteralExpression&>(*x.right).value);
            const auto type = code->expression_types.at(x.uid.value);
            const auto max = type.kind == TypeKind::i32
                ? static_cast<u64>(std::numeric_limits<std::int32_t>::max())
                : static_cast<u64>(std::numeric_limits<std::int64_t>::max());
            if(value != nullptr && type.is_int() && *value > max)
            {
                return fmt::format("std::numeric_limits<{}>::min()", type_name(type));
            }
        }

        return fmt::format("({}{})", tokentype_to_string(x.op), generate(*x.right));
    }

    std::string
    on_as_expression(const AsExpression& x) override
    {
        // strong typedefs only exist in the checker
        return generate(*x.value);
    }

    std::string
    on_literal_expression(const LiteralExpression& x) override
    {
        if(const auto* b = std::get_if<bool>(&x.value)) { return *b ? "true" : "false"; }
        if(const auto* s = std::get_if<std::string>(&x.value)) { return string_literal(*s); }

        const auto kind = code->expression_types.at(x.uid.value).kind;
        if(const auto* f = std::get_if<double>(&x.value)) { return float_literal(*f, kind); }

        const auto i = std::get<u64>(x.value);
        switch(kind)
        {
        case TypeKind::i32: return fmt::format("{}", i);
        case TypeKind::i64: return fmt::format("std::int64_t{{{}}}", i);
        default: return float_literal(static_cast<double>(i), kind);
        }
    }

    std::string
    on_pipeline_expression(const PipelineExpression& x) override
    {
        const auto left = generate(*x.left);

        // C++ doesn't allow captures outside of functions, but they are fine in a lambda in a lambda
        const auto capture = can_capture ? "[&]" : "[]";
        const auto could_capture = can_capture;
        can_capture = true;
        const auto right = generate(*x.right);
        can_capture = could_capture;

        // The parameter is a copy, so the value stays the same even if the right side changes the variable it came from.
        return fmt::format
        (
            "{}(const {} {}) -> {} {{ return {}; }}({})",
            capture, type_name(code->expression_types.at(x.left->uid.value)), pipeline_name(code->pipelines.at(x.uid.value)),
            type_name(code->expression_types.at(x.uid.value)), right, left
        );
    }

    std::string
    on_variantname_expression(const VariantNameExpression&) override
    {
        assert(false && "should be a part of a comparison, or in a failed statement");
        return "";
    }

    std::string
    on_placeholder_expression(const PlaceholderExpression& x) override
    {
        return pipeline_name(code->pipelines.at(x.uid.value));
    }

    std::string
    on_grouping_expression(const GroupingExpression& x) override
    {
        // operators already add parentheses
        return generate(*x.expression);
    }

    std::string
    on_variable_expression(const VariableExpression& x) override
    {
        const auto& info = code->variables.at(x.uid.value);
        if(info.constant != nullptr) { return global_name(info.constant->module_name, x.name); }
        if(info.narrow_id) { return narrow_name(*info.narrow_id); }
        return cpp_name(x.name);
    }

    std::string
    on_getproperty_expression(const GetPropertyExpression& x) override
    {
        const auto [object, structure] = generate_object(x);
        return object + generate_path(structure->find_path(x.name));
    }

    /// The code for what is before the . and its type
    std::pair<std::string, const StructInfo*>
    generate_object(const GetPropertyExpression& x)
    {
        const auto object = generate(*x.object);
        if(const auto access = code->variant_accesses.find(x.uid.value); access != code->variant_accesses.end())
        {
            return {fmt::format("std::get<{}>({})", access->second.variant_index, object), access->second.structure};
        }
        return {object, code->expression_types.at(x.object->uid.value).structure};
    }

    static std::string
    generate_path(const FieldPath& path)
    {
        std::string ret;
        for(const auto* field: path)
        {
            ret += "." + cpp_name(field->name);
        }
        return ret;
    }

    std::string
    on_structliteral_expression(const StructLiteralExpression& x) override
    {
        const auto* spread = x.spread ? code->expression_types.at(x.spread->uid.value).structure : nullptr;
        const auto* structure = code->struct_literals.at(x.uid.value);
        const auto generate_literal = [&]() { return generate_struct(x, structure, spread); };

        // the only thing that C++ evaluates from left to right is what is inside {}
        const auto is_same_order = structure->fields.size() == x.fields.size() && std::equal
        (
            x.fields.begin(), x.fields.end(), structure->fields.begin(),
            [](const FieldInitializer& initializer, const FieldInfo& field) { return field.is_embedded == false && initializer.name == field.name; }
        );
        if(structure == spread || is_same_order)
        {
            return generate_literal();
        }

        std::vector<const Expression*> values;
        if(x.spread)
        {
            values.emplace_back(x.spread.get());
        }
        for(const auto& field: x.fields)
        {
            values.emplace_back(field.value.get());
        }
        return generate_in_order(values, generate_literal);
    }

    /// The structure is either what the literal creates or something it extends
    std::string
    generate_struct(const StructLiteralExpression& x, const StructInfo* structure, const StructInfo* spread)
    {
        if(structure == spread)
        {
            return generate_spread(x, structure);
        }

        // C++ needs the values in the same order as the fields
        std::vector<std::string> values;
        for(const auto& field: structure->fields)
        {
            if(field.is_embedded)
            {
                values.emplace_back(generate_struct(x, field.type.structure, spread));
                continue;
            }
            const auto found = std::find_if(x.fields.begin(), x.fields.end(), [&](const FieldInitializer& initializer)
            {
                return initializer.name == field.name;
            });
            assert(found != x.fields.end());
            values.emplace_back(generate(*found->value));
        }
        return fmt::format("{}{{{}}}", type_name(type_from_struct(structure)), fmt::join(values, ", "));
    }

    /// Copy the value, and change the fields that have a new value
    std::string
    generate_spread(const StructLiteralExpression& x, const StructInfo* structure)
    {
        const auto value = generate(*x.spread);
        const auto copy = spread_name(next_spread_id++);

        // see pipeline
        const auto capture = can_capture ? "[&]" : "[]";
        const auto could_capture = std::exchange(can_capture, true);
        std::string changes;
        for(const auto& field: x.fields)
        {
            const auto path = structure->find_path(field.name);
            if(path.empty() == false)
            {
                changes += fmt::format("{}{} = {}; ", copy, generate_path(path), generate(*field.value));
            }
        }
        can_capture = could_capture;

        if(changes.empty())
        {
            return value;
        }
        const auto type = type_name(type_from_struct(structure));
        return fmt::format("{}({} {}) -> {} {{ {}return {}; }}({})", capture, type, copy, type, changes, copy, value);
    }

    std::string
    on_unnamedcall_expression(const UnnamedCallExpression&) override
    {
        assert(false && "should be in a failed statement");
        return "";
    }

    std::string
    on_call_expression(const CallExpression& x) override
    {
        std::vector<const Expression*> values;
        if(code->calls.at(x.uid.value)->structure != nullptr)
        {
            values.emplace_back(static_cast<const GetPropertyExpression&>(*x.callee).object.get());
        }
        for(const auto& argument: x.arguments)
        {
            values.emplace_back(argument.value.get());
        }
        return generate_in_order(values, [&]() { return generate_call(x); });
    }

    std::string
    generate_call(const CallExpression& x)
    {
        const auto* function = code->calls.at(x.uid.value);
        std::vector<std::string> arguments;
        if(function->structure != nullptr)
        {
            // the function could be in a extended struct
            const auto& callee = static_cast<const GetPropertyExpression&>(*x.callee);
            const auto [object, structure] = generate_object(callee);
            arguments.emplace_back(object + generate_path(structure->find_extended_path(function->structure)));
        }
        for(const auto& argument: x.arguments)
        {
            arguments.emplace_back(generate(*argument.value));
        }
        return fmt::format("{}::{}({})", namespace_name(function->module_name), function_name(*function), fmt::join(arguments, ", "));
    }
};


}}


namespace cz
{


std::vector<GeneratedFile>
generate_cpp(const CheckedProgram& program)
{
    std::vector<GeneratedFile> ret;
    for(const auto& module: program.modules)
    {
        const auto is_main = module == program.modules.back();
        auto generator = ModuleGenerator{*module};
        ret.emplace_back(GeneratedFile{module->module->name + ".hpp", generator.generate_header()});
        ret.emplace_back(GeneratedFile{module->module->name + ".cpp", generator.generate_source(is_main ? &program : nullptr)});
    }
    return ret;
}


}
