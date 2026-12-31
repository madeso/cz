#include "cz/ast.h"

#include <algorithm>
#include <cassert>

#include <fmt/format.h>
#include <fmt/ranges.h>


namespace cz { namespace {


std::string
parenthesize(std::string_view name, const std::vector<std::string>& children)
{
    std::string ret = fmt::format("({}", name);
    for(const auto& child: children)
    {
        ret += " ";
        ret += child;
    }
    ret += ")";
    return ret;
}


struct AstPrinter : ExpressionStringVisitor, StatementStringVisitor
{
    // --------------------------------------------------------------------------------------------
    // declarations

    std::string
    run(const Module& module)
    {
        std::vector<std::string> ret;

        if(module.documentation != nullptr)
        {
            ret.emplace_back(with_documentation(module.documentation, ""));
        }

        for(const auto& x: module.imports)
        {
            ret.emplace_back(print_import(x));
        }

        for(const auto& x: module.structs)
        {
            ret.emplace_back(print_struct(x));
        }

        for(const auto& x: module.unions)
        {
            ret.emplace_back(print_union(x));
        }

        for(const auto& x: module.typedefs)
        {
            ret.emplace_back(print_typedef(x));
        }

        for(const auto& x: module.enums)
        {
            ret.emplace_back(print_enum(x));
        }

        for(const auto& x: module.traits)
        {
            std::vector<std::string> children = {x.name + type_parameters_to_string(x.type_parameters)};
            for(const auto& function: x.functions)
            {
                children.emplace_back(print_function(function));
            }
            ret.emplace_back(with_documentation(x.documentation, print_declaration("trait", x.attributes, x.is_exported, children)));
        }

        for(const auto& x: module.consts)
        {
            const auto variable = x.variable->accept(this);
            ret.emplace_back(with_documentation(x.documentation, x.is_exported ? parenthesize("export", {variable}) : variable));
        }

        for(const auto& x: module.functions)
        {
            if(x.test_name)
            {
                auto children = print_statements(*x.body);
                if(x.test_tags.empty() == false) { children.insert(children.begin(), parenthesize("tags", x.test_tags)); }
                children.insert(children.begin(), quote_string(*x.test_name));
                ret.emplace_back(parenthesize("test", children));
                continue;
            }
            ret.emplace_back(print_function(x));
        }

        for(const auto& x: module.overloads)
        {
            std::vector<std::string> children = {x.name};
            for(const auto& function: x.functions) { children.emplace_back(function.name); }
            ret.emplace_back(with_documentation(x.documentation, print_declaration(x.kind == FunctionKind::func ? "overload func" : "overload proc", x.attributes, x.is_exported, children)));
        }

        for(const auto& x: module.macros)
        {
            ret.emplace_back(with_documentation(x->documentation, print_declaration("macro", x->attributes, x->is_exported, {x->name, parenthesize("params", print_macro_parameters(x->parameters)), parenthesize("{}", print_statements(x->body))})));
        }

        return show_inserted_names(parenthesize("module", ret));
    }

    std::string
    print_import(const ImportDeclaration& x)
    {
        std::vector<std::string> names = {x.is_file ? quote_string(x.module_name) : x.module_name};
        if(x.all)
        {
            names.emplace_back(print_attributes(x.all->attributes) + "#all" + (x.all->name.empty() ? "" : ":" + x.all->name));
            return parenthesize(x.is_export ? "export" : "import", names);
        }
        for(const auto& name: x.names)
        {
            names.emplace_back(print_attributes(name.attributes) + name.name + (name.local_name == name.name ? "" : ":" + name.local_name));
        }
        return parenthesize(x.is_export ? "export" : "import", names);
    }

    /// The declaration is the last child of the documentation, and returned as it is if there is none
    std::string
    with_documentation(const std::shared_ptr<const Documentation>& documentation, const std::string& declaration)
    {
        if(documentation == nullptr)
        {
            return declaration;
        }
        std::vector<std::string> children = {quote_string(documentation->text)};
        for(const auto& x: documentation->parameters) { children.emplace_back(parenthesize("param", {x.name, quote_string(x.text)})); }
        if(documentation->result) { children.emplace_back(parenthesize("return", {quote_string(documentation->result->text)})); }
        for(const auto& x: documentation->see) { children.emplace_back(parenthesize("see", {x.name, quote_string(x.text)})); }
        for(const auto& x: documentation->examples)
        {
            std::vector<std::string> example = {quote_string(x.title)};
            for(const auto& import: x.imports) { example.emplace_back(print_import(import)); }
            for(const auto& structure: x.function->structs) { example.emplace_back(print_struct(structure)); }
            for(auto& statement: print_statements(*x.function->body)) { example.emplace_back(std::move(statement)); }
            children.emplace_back(parenthesize("example", example));
        }
        if(declaration.empty() == false) { children.emplace_back(declaration); }
        return parenthesize(documentation->is_module ? "doc-module" : "doc", children);
    }

    /// each attribute is followed by a space
    std::string
    print_attributes(const std::vector<Attribute>& attributes)
    {
        std::string ret;
        for(const auto& attribute: attributes)
        {
            std::vector<std::string> arguments;
            for(const auto& argument: attribute.arguments)
            {
                arguments.emplace_back(fmt::format("{}:{}", argument.name, literal_to_string(argument.value)));
            }
            ret += fmt::format("[{}] ", parenthesize(attribute.name, arguments));
        }
        return ret;
    }

    /// The first child is the name
    std::string
    print_declaration(std::string_view kind, const std::vector<Attribute>& attributes, bool is_exported, std::vector<std::string> children)
    {
        children[0] = print_attributes(attributes) + children[0];
        const auto ret = parenthesize(kind, children);
        return is_exported ? parenthesize("export", {ret}) : ret;
    }

    std::string
    print_struct(const StructDeclaration& x)
    {
        std::vector<std::string> children = {x.name + type_parameters_to_string(x.type_parameters)};
        if(x.traits.empty() == false)
        {
            std::vector<std::string> traits;
            for(const auto& trait: x.traits)
            {
                traits.emplace_back(type_to_string(trait));
            }
            children.emplace_back(parenthesize("traits", traits));
        }
        add_fields(&children, x.fields);
        for(const auto& variable: x.hint_variables)
        {
            children.emplace_back(parenthesize("imply_var", {variable.name, condition_to_string(variable.condition)}));
        }
        for(const auto& function: x.functions)
        {
            children.emplace_back(print_function(function));
        }
        return with_documentation(x.documentation, print_declaration(x.is_interface ? "interface" : "struct", x.attributes, x.is_exported, children));
    }

    std::string
    print_union(const UnionDeclaration& x)
    {
        std::vector<std::string> children = {x.name + type_parameters_to_string(x.type_parameters)};
        add_variants(&children, x.variants);
        return with_documentation(x.documentation, print_declaration("union", x.attributes, x.is_exported, children));
    }

    std::string
    print_typedef(const TypedefDeclaration& x)
    {
        std::vector<std::string> children = {x.name + type_parameters_to_string(x.type_parameters), type_to_string(x.type)};
        const auto print = [this](const std::shared_ptr<Expression>& value) { return value != nullptr ? value->accept(this) : "_"; };
        if(x.rules.step) { children.emplace_back(parenthesize("#fixed", {print(x.rules.step->value)})); }
        if(x.rules.modulus) { children.emplace_back(parenthesize("#mod", {print(x.rules.modulus->value)})); }
        if(x.rules.range) { children.emplace_back(parenthesize("#range", {print(x.rules.range->min), print(x.rules.range->max)})); }
        return with_documentation(x.documentation, print_declaration(x.is_strong ? "type" : "alias", x.attributes, x.is_exported, children));
    }

    std::string
    print_enum(const EnumDeclaration& x)
    {
        std::vector<std::string> children = {x.name + (x.size ? ":" + type_to_string(*x.size) : "")};
        for(const auto& value: x.values)
        {
            children.emplace_back(with_documentation(value.documentation, value.value != nullptr ? parenthesize(value.name, {value.value->accept(this)}) : value.name));
        }
        return with_documentation(x.documentation, print_declaration(x.is_bitset ? "bitset" : "enum", x.attributes, x.is_exported, children));
    }

    void
    add_variants(std::vector<std::string>* children, const std::vector<VariantDeclaration>& variants)
    {
        for(const auto& variant: variants)
        {
            if(variant.fields.has_value())
            {
                std::vector<std::string> fields;
                add_fields(&fields, *variant.fields);
                children->emplace_back(with_documentation(variant.documentation, parenthesize(variant.name, fields)));
            }
            else
            {
                children->emplace_back(with_documentation(variant.documentation, variant.name));
            }
        }
    }

    std::string
    type_parameters_to_string(const std::vector<TypeParameter>& parameters)
    {
        std::vector<std::string> names;
        for(const auto& parameter: parameters)
        {
            auto name = parameter.name;
            for(const auto& trait: parameter.traits)
            {
                name += (name == parameter.name ? ": " : " + ") + type_to_string(trait);
            }
            names.emplace_back(std::move(name));
        }
        return names.empty() ? "" : fmt::format("<{}>", fmt::join(names, ", "));
    }

    static std::string
    condition_to_string(const HintCondition& condition)
    {
        std::vector<std::string> ret;
        for(const auto& comparison: condition.comparisons)
        {
            std::vector<std::string> path;
            for(const auto& name: comparison.path)
            {
                path.emplace_back(name.name);
            }
            const auto* variant = std::get_if<std::string>(&comparison.value);
            const auto* boolean = std::get_if<bool>(&comparison.value);
            const auto* parameter = std::get_if<HintName>(&comparison.value);
            const auto value = variant != nullptr ? "." + *variant : parameter != nullptr ? parameter->name : boolean == nullptr ? "null" : *boolean ? "true" : "false";
            ret.emplace_back(fmt::format("{}{}{}", fmt::join(path, "."), comparison.is_equal ? "==" : "!=", value));
        }
        return fmt::format("{}", fmt::join(ret, "&&"));
    }

    std::string
    type_to_string(const TypeName& type)
    {
        auto ret = type_without_pointers(type);
        for(const auto& pointer: type.pointers)
        {
            ret += pointer.is_owning ? "&" : "*";
            ret += pointer.is_nullable ? "?" : "";
        }
        return ret;
    }

    std::string
    type_without_pointers(const TypeName& type)
    {
        std::vector<std::string> arguments;
        for(const auto& argument: type.arguments)
        {
            arguments.emplace_back(type_to_string(argument));
        }
        const auto generic = arguments.empty() ? "" : fmt::format("<{}>", fmt::join(arguments, ", "));

        switch(type.kind)
        {
        case TypeNameKind::named: return type.scope.empty() ? type.name + generic : type.scope + generic + "." + type.name;
        case TypeNameKind::variant: return "." + type.name;
        case TypeNameKind::anonymous_union:
            {
                std::vector<std::string> variants;
                add_variants(&variants, type.onion->variants);
                return parenthesize("union", variants);
            }
        case TypeNameKind::automatic: return "#auto";
        case TypeNameKind::nothing: return "void";
        case TypeNameKind::tuple: return parenthesize("tuple", arguments);
        case TypeNameKind::function:
            {
                std::vector<std::string> parameters;
                for(const auto& x: type.function->parameters)
                {
                    parameters.emplace_back(fmt::format("{}{}:{}", x.is_mutable ? "mut " : x.is_moved ? "move " : "", x.name, type_to_string(x.type)));
                }
                return fmt::format("({} => {})", parenthesize("params", parameters), type_to_string(type.function->result));
            }
        case TypeNameKind::anonymous:
            {
                std::vector<std::string> fields;
                add_fields(&fields, *type.fields);
                return parenthesize("struct", fields);
            }
        default: assert(false); return "???";
        }
    }

    std::string
    default_to_string(const FieldDeclaration& field)
    {
        switch(field.default_kind)
        {
        case DefaultKind::value: return "=" + field.default_value->accept(this);
        case DefaultKind::undefined: return "=#undefined";
        default: return "";
        }
    }

    void
    add_fields(std::vector<std::string>* children, const std::vector<FieldDeclaration>& fields)
    {
        for(const auto& field: fields)
        {
            children->emplace_back(with_documentation(field.documentation, field.is_embedded
                ? parenthesize("extend", {type_to_string(field.type)})
                : fmt::format("{}{}:{}{}", field.is_let ? "let " : "", field.name, type_to_string(field.type), default_to_string(field))));
        }
    }

    std::string
    print_function(const FunctionDeclaration& x)
    {
        return with_documentation(x.documentation, print_function_only(x));
    }

    std::string
    print_function_only(const FunctionDeclaration& x)
    {
        std::vector<std::string> children = {(x.is_static ? "static " : x.is_this_mutable ? "mut " : "") + x.name + type_parameters_to_string(x.type_parameters)};

        std::vector<std::string> parameters;
        for(const auto& parameter: x.parameters)
        {
            const auto default_name = parameters.empty() || parameter.name == "_" ? "" : parameter.name;
            const auto name = parameter.argument_name.empty() ? "_" : parameter.argument_name;
            parameters.emplace_back(fmt::format
            (
                "{}{}{}{}:{}", print_attributes(parameter.attributes), parameter.is_mutable ? "mut " : parameter.is_moved ? "move " : "",
                parameter.argument_name == default_name ? "" : name + " ", parameter.name, type_to_string(parameter.type)
            ));
        }
        children.emplace_back(parenthesize("params", parameters));

        if(x.return_type)
        {
            children.emplace_back(parenthesize("returns", {type_to_string(*x.return_type)}));
        }
        for(const auto& hint: x.hints)
        {
            const auto condition = condition_to_string(hint.condition);
            switch(hint.kind)
            {
            case HintKind::require: children.emplace_back(parenthesize("imply_require", {condition})); break;
            case HintKind::result: children.emplace_back(parenthesize("imply_result", {hint.result ? "true" : "false", condition})); break;
            case HintKind::after: children.emplace_back(parenthesize("imply_after", {condition})); break;
            }
        }
        for(const auto& structure: x.structs)
        {
            children.emplace_back(print_struct(structure));
        }
        for(const auto& onion: x.unions)
        {
            children.emplace_back(print_union(onion));
        }
        for(const auto& onion: x.typedefs)
        {
            children.emplace_back(print_typedef(onion));
        }
        for(const auto& enumeration: x.enums)
        {
            children.emplace_back(print_enum(enumeration));
        }
        if(x.body)
        {
            children.emplace_back(parenthesize("{}", print_statements(*x.body)));
        }

        return print_declaration(x.kind == FunctionKind::func ? "func" : "proc", x.attributes, x.is_exported, children);
    }

    // --------------------------------------------------------------------------------------------
    // macros

    /// The names are written as #(name)
    static std::string
    show_inserted_names(const std::string& text)
    {
        std::string ret;
        for(std::size_t index = 0; index < text.size(); index += 1)
        {
            if(text[index] != inserted_name_prefix)
            {
                ret += text[index];
                continue;
            }
            ret += "#(";
            const auto is_name = [&](char x) { return x == '_' || ('0' <= x && x <= '9') || ('a' <= x && x <= 'z') || ('A' <= x && x <= 'Z'); };
            while(index + 1 < text.size() && is_name(text[index + 1]))
            {
                index += 1;
                ret += text[index];
            }
            ret += ")";
        }
        return ret;
    }

    std::vector<std::string>
    print_macro_parameters(const std::vector<MacroParameter>& parameters)
    {
        std::vector<std::string> ret;
        for(const auto& x: parameters)
        {
            std::vector<std::string> bodies;
            for(const auto& body: x.bodies) { bodies.emplace_back(body.name); }
            const auto type =
                x.type == MacroType::int_value ? "int" :
                x.type == MacroType::bool_value ? "bool" :
                x.type == MacroType::string_value ? "string" :
                x.type == MacroType::identifier ? "Ident" :
                x.type == MacroType::expression ? (x.value_type ? "Expression<" + type_to_string(*x.value_type) + ">" : "Expression") :
                x.type == MacroType::body ? "Body" :
                parenthesize("bodies", bodies);
            ret.emplace_back(fmt::format("{}{}{}:{}", x.is_many ? "#many " : "", x.is_mutable ? "mut " : "", x.name, type));
        }
        return ret;
    }

    std::string
    on_macrocall_statement(const MacroCallStatement& x) override
    {
        std::vector<std::string> children;
        for(const auto& argument: x.arguments)
        {
            children.emplace_back((argument.name ? argument.name->name + ":" : "") + (argument.many ? "#many " : "") + (argument.mut ? "mut " : "") + argument.value->accept(this));
        }
        for(const auto& body: x.bodies)
        {
            children.emplace_back((body.name.empty() ? "" : body.name + ":") + parenthesize("{}", print_statements(body.statements)));
        }
        return parenthesize(x.name, children);
    }

    std::string
    on_emit_statement(const EmitStatement& x) override
    {
        return parenthesize("#emit", print_statements(x.statements));
    }

    std::string
    on_insert_statement(const InsertStatement& x) override
    {
        std::vector<std::string> children = {x.value->accept(this)};
        for(const auto& command: x.commands)
        {
            children.emplace_back(parenthesize("command", {command.name, parenthesize("params", print_macro_parameters(command.parameters)), parenthesize("{}", print_statements(command.body))}));
        }
        return parenthesize("insert", children);
    }

    std::string
    on_insert_expression(const InsertExpression& x) override
    {
        return parenthesize("#", {x.value->accept(this)});
    }

    // --------------------------------------------------------------------------------------------
    // statements

    std::vector<std::string>
    print_statements(const std::vector<std::shared_ptr<Statement>>& statements)
    {
        std::vector<std::string> ret;
        for(const auto& statement: statements)
        {
            ret.emplace_back(statement->accept(this));
        }
        return ret;
    }

    std::string
    on_block_statement(const BlockStatement& x) override
    {
        return parenthesize("{}", print_statements(x.statements));
    }

    std::string
    on_expression_statement(const ExpressionStatement& x) override
    {
        return parenthesize("expr", {x.expression->accept(this)});
    }

    std::string
    on_if_statement(const IfStatement& x) override
    {
        std::vector<std::string> children = {x.condition->accept(this), x.then_branch->accept(this)};
        if(x.else_branch)
        {
            children.emplace_back(x.else_branch->accept(this));
        }
        return parenthesize("if", children);
    }

    std::string
    on_break_statement(const BreakStatement&) override
    {
        return "(break)";
    }

    std::string
    on_continue_statement(const ContinueStatement&) override
    {
        return "(continue)";
    }

    std::string
    on_return_statement(const ReturnStatement& x) override
    {
        if(x.value)
        {
            return parenthesize("return", {x.value->accept(this)});
        }
        return parenthesize("return", {});
    }

    std::string
    on_var_statement(const VarStatement& x) override
    {
        const auto kind =
            x.kind == VariableKind::var_variable ? "var" :
            x.kind == VariableKind::let_variable ? "let" :
            "const";
        const auto name = x.type.has_value()
            ? fmt::format("{}:{}", x.name, type_to_string(*x.type))
            : x.name;
        return parenthesize(kind, {print_attributes(x.attributes) + name, x.initializer->accept(this)});
    }

    std::string
    on_use_statement(const UseStatement& x) override
    {
        std::vector<std::string> variables;
        for(const auto& variable: x.variables)
        {
            variables.emplace_back(print_attributes(variable.attributes) + (variable.is_mutable ? "mut " : "") + variable.name);
        }
        std::vector<std::string> children = {parenthesize("variables", variables), parenthesize("{}", print_statements(x.body))};
        for(const auto& variable: x.exports)
        {
            children.emplace_back(parenthesize("export", {variable->accept(this)}));
        }
        return parenthesize("use", children);
    }

    std::string
    on_assert_statement(const AssertStatement& x) override
    {
        std::vector<std::string> children = {x.condition->accept(this)};
        if(x.message) { children.emplace_back(x.message->accept(this)); }
        return parenthesize(x.kind == AssertKind::check ? "check" : x.kind == AssertKind::check_false ? "check-false" : "assert", children);
    }

    std::string
    on_section_statement(const SectionStatement& x) override
    {
        return parenthesize("section", {quote_string(x.name), x.body->accept(this)});
    }

    std::string
    on_addgenerated_statement(const AddGeneratedStatement& x) override
    {
        return x.value->accept(this);
    }

    std::string
    on_error_statement(const ErrorStatement&) override
    {
        return "(error)";
    }

    std::string
    on_while_statement(const WhileStatement& x) override
    {
        return parenthesize("while", {x.condition->accept(this), x.body->accept(this)});
    }

    std::string
    on_for_statement(const ForStatement& x) override
    {
        return parenthesize
        (
            "for",
            {
                x.initializer ? x.initializer->accept(this) : "none",
                x.condition ? x.condition->accept(this) : "none",
                x.step ? x.step->accept(this) : "none",
                x.body->accept(this)
            }
        );
    }

    std::string
    on_foreach_statement(const ForEachStatement& x) override
    {
        std::vector<std::string> variables;
        for(const auto& variable: x.variables)
        {
            variables.emplace_back(variable.name);
        }
        return parenthesize("each", {x.container->accept(this), parenthesize("as", variables), x.body->accept(this)});
    }

    std::string
    on_nullishassign_statement(const NullishAssignStatement& x) override
    {
        return parenthesize("??=", {x.target->accept(this), x.value->accept(this)});
    }

    std::string
    on_assign_statement(const AssignStatement& x) override
    {
        return parenthesize(tokentype_to_string(x.op), {x.target->accept(this), x.value->accept(this)});
    }

    std::string
    on_casevalue_statement(const CaseValueStatement& x) override
    {
        return parenthesize("=>", {x.value->accept(this)});
    }

    std::string
    on_switch_statement(const SwitchStatement& x) override
    {
        std::vector<std::string> children = {x.subject->accept(this)};
        for(const auto& c: x.cases)
        {
            // the kind is written for all labels except for the first
            std::string kind;
            std::vector<std::string> case_children;
            for(const auto& label: c.labels)
            {
                const auto label_kind =
                    label.kind == SwitchLabelKind::value ? "case" :
                    label.kind == SwitchLabelKind::condition ? "#case" :
                    "default";
                if(kind.empty()) { kind = label_kind; }
                else { case_children.emplace_back(label_kind); }
                if(label.value != nullptr)
                {
                    case_children.emplace_back(label.value->accept(this) + (label.binding ? fmt::format("({}{})", print_attributes(label.binding->attributes), label.binding->name) : ""));
                }
            }
            for(auto& statement: print_statements(c.body))
            {
                case_children.emplace_back(std::move(statement));
            }
            children.emplace_back(parenthesize(kind, case_children));
        }
        return parenthesize("switch", children);
    }

    // --------------------------------------------------------------------------------------------
    // expressions

    std::string
    on_binary_expression(const BinaryExpression& x) override
    {
        return parenthesize(tokentype_to_string(x.op), {x.left->accept(this), x.right->accept(this)});
    }

    std::string
    on_logical_expression(const LogicalExpression& x) override
    {
        return parenthesize(tokentype_to_string(x.op), {x.left->accept(this), x.right->accept(this)});
    }

    std::string
    on_unary_expression(const UnaryExpression& x) override
    {
        return parenthesize(tokentype_to_string(x.op), {x.right->accept(this)});
    }

    std::string
    on_as_expression(const AsExpression& x) override
    {
        return parenthesize("as", {x.value->accept(this), x.type ? type_to_string(*x.type) : "#base"});
    }

    std::string
    on_literal_expression(const LiteralExpression& x) override
    {
        return literal_to_string(x.value);
    }

    std::string
    on_undefined_expression(const UndefinedExpression&) override
    {
        return "#undefined";
    }

    std::string
    on_embed_expression(const EmbedExpression& x) override
    {
        return parenthesize("#embed", {literal_to_string(x.file->name)});
    }

    std::string
    on_generatedindex_expression(const GeneratedIndexExpression&) override
    {
        return "generated-index";
    }

    std::string
    on_generatedvalues_expression(const GeneratedValuesExpression& x) override
    {
        std::vector<std::string> children;
        for(const auto& statement: x.statements)
        {
            const auto is_each = statement->get_type() == StatementType::foreach_statement;
            children.emplace_back(is_each ? parenthesize("each", {static_cast<const ForEachStatement&>(*statement).container->accept(this)}) : statement->accept(this));
        }
        return parenthesize("generate", children);
    }

    std::string
    on_null_expression(const NullExpression&) override
    {
        return "null";
    }

    std::string
    on_move_expression(const MoveExpression& x) override
    {
        return parenthesize("move", {x.value->accept(this)});
    }

    std::string
    on_dereference_expression(const DereferenceExpression& x) override
    {
        return parenthesize("deref", {x.value->accept(this)});
    }

    std::string
    on_pipeline_expression(const PipelineExpression& x) override
    {
        return parenthesize("|>", {x.left->accept(this), x.right->accept(this)});
    }

    std::string
    on_switch_expression(const SwitchExpression& x) override
    {
        std::vector<std::string> children;
        if(is_generate(x))
        {
            for(const auto& c: x.body->cases) { children.emplace_back(static_cast<const CaseValueStatement&>(*c.body[0]).value->accept(this)); }
            return parenthesize("generate", children);
        }
        if(x.type) { children.emplace_back(type_to_string(*x.type)); }
        children.emplace_back(x.body->accept(this));
        return parenthesize("value", children);
    }

    std::string
    on_lambda_expression(const LambdaExpression& x) override
    {
        std::vector<std::string> captures;
        for(const auto& capture: x.captures)
        {
            const auto kind = capture.kind == CaptureKind::reference ? "&" : capture.kind == CaptureKind::mutable_reference ? "mut " : "";
            const auto value = capture.value->accept(this);
            captures.emplace_back(fmt::format("{}{}{}{}", capture.is_default ? "?" : "", kind, capture.name, value == capture.name ? "" : "=" + value));
        }
        std::vector<std::string> parameters;
        for(const auto& parameter: x.function->parameters)
        {
            const auto type = parameter.type.kind == TypeNameKind::automatic ? "" : ":" + type_to_string(parameter.type);
            parameters.emplace_back(fmt::format("{}{}{}{}", print_attributes(parameter.attributes), parameter.is_mutable ? "mut " : parameter.is_moved ? "move " : "", parameter.name, type));
        }
        std::vector<std::string> children = {fmt::format("[{}]", fmt::join(captures, " ")), parenthesize("params", parameters)};
        if(x.function->return_type) { children.emplace_back(parenthesize("returns", {type_to_string(*x.function->return_type)})); }
        children.emplace_back(parenthesize(x.function->is_single_value ? "=>" : "{}", print_statements(*x.function->body)));
        return parenthesize("lambda", children);
    }

    std::string
    on_nullish_expression(const NullishExpression& x) override
    {
        return parenthesize("??", {x.left->accept(this), x.right->accept(this)});
    }

    std::string
    on_safeaccess_expression(const SafeAccessExpression& x) override
    {
        return parenthesize("?.", {x.object->accept(this), x.rest->accept(this)});
    }

    std::string on_nullishvalue_expression(const NullishValueExpression&) override { return "?"; }
    std::string on_present_expression(const PresentExpression&) override { return "?"; }

    std::string
    on_variantname_expression(const VariantNameExpression& x) override
    {
        return "." + x.name;
    }

    std::string
    on_placeholder_expression(const PlaceholderExpression&) override
    {
        return "$";
    }

    std::string
    on_grouping_expression(const GroupingExpression& x) override
    {
        return parenthesize("group", {x.expression->accept(this)});
    }

    std::string
    on_variable_expression(const VariableExpression& x) override
    {
        return parenthesize("get", {x.name});
    }

    std::string
    on_type_expression(const TypeExpression& x) override
    {
        return parenthesize("type", {type_to_string(x.type)});
    }

    std::string
    on_values_expression(const ValuesExpression& x) override
    {
        return parenthesize("#values", {x.object->accept(this)});
    }

    std::string
    on_index_expression(const IndexExpression& x) override
    {
        std::vector<std::string> children = {x.object->accept(this)};
        for(const auto& value: x.values)
        {
            children.emplace_back(value->accept(this));
        }
        return parenthesize("[]", children);
    }

    std::string
    on_dictionary_expression(const DictionaryExpression& x) override
    {
        std::vector<std::string> children = {type_to_string(x.type)};
        for(const auto& entry: x.entries)
        {
            children.emplace_back(parenthesize(":", {entry.key->accept(this), entry.value->accept(this)}));
        }
        return parenthesize("dictionary", children);
    }

    std::string
    on_format_expression(const FormatExpression& x) override
    {
        std::vector<std::string> children = {quote_string(x.texts[0])};
        for(std::size_t index = 0; index < x.values.size(); index += 1)
        {
            const auto& value = x.values[index];
            std::vector<std::string> parts = {value.value->accept(this)};
            if(value.format.empty() == false) { parts.emplace_back(quote_string(value.format)); }
            for(const auto& format_value: value.format_values) { parts.emplace_back(format_value->accept(this)); }
            children.emplace_back(parenthesize("{}", parts));
            children.emplace_back(quote_string(x.texts[index + 1]));
        }
        return parenthesize(x.is_template ? "t" : "f", children);
    }

    std::string
    on_getproperty_expression(const GetPropertyExpression& x) override
    {
        return parenthesize(".", {x.object->accept(this), x.name});
    }

    std::string
    on_call_expression(const CallExpression& x) override
    {
        std::vector<std::string> children = {x.callee->accept(this)};
        add_arguments(&children, x.arguments);
        return parenthesize("call", children);
    }

    std::string
    on_unnamedcall_expression(const UnnamedCallExpression& x) override
    {
        std::vector<std::string> children;
        add_arguments(&children, x.arguments);
        return parenthesize("." + x.name, children);
    }

    void
    add_arguments(std::vector<std::string>* children, const std::vector<Argument>& arguments)
    {
        for(const auto& argument: arguments)
        {
            const auto value = argument.value->accept(this);
            const auto name = argument.name ? argument.name->name + ":" : "";
            children->emplace_back(name + (argument.mut ? parenthesize("mut", {value}) : value));
        }
    }

    std::string
    on_structliteral_expression(const StructLiteralExpression& x) override
    {
        if(x.type && x.type->kind == TypeNameKind::tuple)
        {
            std::vector<std::string> values;
            for(const auto& field: x.fields) { values.emplace_back(field.value->accept(this)); }
            return parenthesize("tuple", values);
        }
        std::vector<std::string> children = {x.type ? type_to_string(*x.type) : "_"};
        if(x.spread)
        {
            children.emplace_back(parenthesize("...", {x.spread->accept(this)}));
        }
        for(const auto& field: x.fields)
        {
            children.emplace_back(parenthesize(field.name, {field.value->accept(this)}));
        }
        return parenthesize("new", children);
    }
};


/// Is there a break for the loop or switch that the statement is in?
bool
has_break(const Statement& statement)
{
    const auto is_any = [](const std::vector<std::shared_ptr<Statement>>& statements) { return cz::has_break(statements); };
    switch(statement.get_type())
    {
    case StatementType::break_statement:
        return true;
    case StatementType::block_statement:
        return is_any(static_cast<const BlockStatement&>(statement).statements);
    case StatementType::use_statement:
        return is_any(static_cast<const UseStatement&>(statement).body);
    case StatementType::if_statement:
        {
            const auto& x = static_cast<const IfStatement&>(statement);
            return has_break(*x.then_branch) || (x.else_branch != nullptr && has_break(*x.else_branch));
        }
    default:
        // a break in another loop or switch is for that one
        return false;
    }
}


bool
always_leaves(const Statement& statement)
{
    switch(statement.get_type())
    {
    case StatementType::return_statement:
    case StatementType::break_statement:
    case StatementType::continue_statement:
    case StatementType::casevalue_statement:
        return true;
    case StatementType::error_statement:
        // it could have been a return, and the program can't continue after it
        return true;
    case StatementType::block_statement:
        return cz::always_leaves(static_cast<const BlockStatement&>(statement).statements);
    case StatementType::assert_statement:
        return always_fails(static_cast<const AssertStatement&>(statement));
    case StatementType::use_statement:
        return cz::always_leaves(static_cast<const UseStatement&>(statement).body);
    case StatementType::if_statement:
        {
            const auto& x = static_cast<const IfStatement&>(statement);
            return x.else_branch != nullptr
                && always_leaves(*x.then_branch)
                && always_leaves(*x.else_branch);
        }
    case StatementType::while_statement:
        {
            // without a break, a while(true) can only be left with a return
            const auto& x = static_cast<const WhileStatement&>(statement);
            const auto& condition = skip_grouping(*x.condition);
            return has_break(*x.body) == false && condition.get_type() == ExpressionType::literal_expression
                && static_cast<const LiteralExpression&>(condition).value == Literal{true};
        }
    case StatementType::for_statement:
        {
            const auto& x = static_cast<const ForStatement&>(statement);
            const auto* condition = x.condition ? &skip_grouping(*x.condition) : nullptr;
            const auto is_forever = condition == nullptr || (condition->get_type() == ExpressionType::literal_expression
                && static_cast<const LiteralExpression&>(*condition).value == Literal{true});
            return is_forever && has_break(*x.body) == false;
        }
    case StatementType::switch_statement:
        {
            // the checker requires that all values are handled
            const auto& cases = static_cast<const SwitchStatement&>(statement).cases;
            return std::all_of(cases.begin(), cases.end(), [](const SwitchCase& c)
            {
                return cz::always_leaves(c.body) && cz::has_break(c.body) == false;
            });
        }
    default:
        return false;
    }
}


}}


namespace cz
{


std::string
print_ast(const Module& module)
{
    return AstPrinter{}.run(module);
}


bool
SwitchCase::has_label(SwitchLabelKind kind) const
{
    return std::any_of(labels.begin(), labels.end(), [kind](const SwitchLabel& x) { return x.kind == kind; });
}


bool
has_break(const std::vector<std::shared_ptr<Statement>>& statements)
{
    return std::any_of(statements.begin(), statements.end(), [](const std::shared_ptr<Statement>& x) { return has_break(*x); });
}


bool
is_generate(const SwitchExpression& x)
{
    return x.body->subject->get_type() == ExpressionType::generatedindex_expression;
}


bool
always_fails(const AssertStatement& statement)
{
    const auto& condition = skip_grouping(*statement.condition);
    return statement.kind == AssertKind::assert && condition.get_type() == ExpressionType::literal_expression && static_cast<const LiteralExpression&>(condition).value == Literal{false};
}


bool
always_leaves(const std::vector<std::shared_ptr<Statement>>& statements)
{
    return std::any_of(statements.begin(), statements.end(), [](const std::shared_ptr<Statement>& statement)
    {
        return always_leaves(*statement);
    });
}


bool
is_ignored(const AssignStatement& statement)
{
    return statement.op == TokenType::EQUAL
        && statement.target->get_type() == ExpressionType::variable_expression
        && static_cast<const VariableExpression&>(*statement.target).name == ignored_name;
}


const Expression&
skip_grouping(const Expression& expression)
{
    const Expression* ret = &expression;
    while(ret->get_type() == ExpressionType::grouping_expression)
    {
        ret = static_cast<const GroupingExpression*>(ret)->expression.get();
    }
    return *ret;
}


const SwitchExpression*
find_switch_with_return(const Expression& expression)
{
    const auto& x = skip_grouping(expression);
    if(x.get_type() != ExpressionType::switch_expression)
    {
        return nullptr;
    }
    const auto& ret = static_cast<const SwitchExpression&>(x);
    const auto is_returning = [](const std::shared_ptr<Statement>& statement)
    {
        return statement->get_type() == StatementType::return_statement
            || (statement->get_type() == StatementType::casevalue_statement && find_switch_with_return(*static_cast<const CaseValueStatement&>(*statement).value) != nullptr);
    };
    const auto& cases = ret.body->cases;
    const auto has_return = std::any_of(cases.begin(), cases.end(), [&](const SwitchCase& c) { return std::any_of(c.body.begin(), c.body.end(), is_returning); });
    return has_return ? &ret : nullptr;
}


std::string
lambda_name(const std::vector<Capture>& captures, const FunctionDeclaration& function)
{
    std::vector<std::string> names;
    for(const auto& x: captures)
    {
        if(x.is_default == false) { names.emplace_back(hide_macro_names(x.name)); }
    }
    std::vector<std::string> parameters;
    for(const auto& x: function.parameters) { parameters.emplace_back(hide_macro_names(x.name)); }
    return fmt::format("[{}]({})", fmt::join(names, ", "), fmt::join(parameters, ", "));
}


const Expression&
skip_to_rest(const Expression& expression)
{
    const auto* ret = &skip_grouping(expression);
    while(ret->get_type() == ExpressionType::safeaccess_expression)
    {
        ret = &skip_grouping(*static_cast<const SafeAccessExpression*>(ret)->rest);
    }
    return *ret;
}


std::shared_ptr<Statement>
make_nullish_assign
(
    const Offset& offset, std::shared_ptr<Expression> target, const Offset& op_offset, std::shared_ptr<Expression> value,
    const std::function<ExpressionId()>& new_expr, const std::function<StatementId()>& new_stmt
)
{
    const auto make_call = [&](const std::string& function, std::vector<Argument> arguments) -> std::shared_ptr<Expression>
    {
        auto callee = std::make_shared<GetPropertyExpression>(target->offset, new_expr(), std::shared_ptr{target}, function, op_offset);
        return std::make_shared<CallExpression>(offset, new_expr(), std::move(callee), std::move(arguments));
    };
    const auto make_if = [&](std::shared_ptr<Expression> left, std::shared_ptr<Expression> right, std::shared_ptr<Statement> then_branch) -> std::shared_ptr<Statement>
    {
        auto condition = std::make_shared<BinaryExpression>(target->offset, new_expr(), std::move(left), TokenType::EQUAL_EQUAL, op_offset, std::move(right));
        return std::make_shared<IfStatement>(offset, new_stmt(), std::move(condition), std::move(then_branch), nullptr);
    };

    auto assign = std::make_shared<AssignStatement>(offset, new_stmt(), std::shared_ptr{target}, TokenType::EQUAL, std::shared_ptr{value}, nullptr);
    auto for_pointer = make_if(std::shared_ptr{target}, std::make_shared<NullExpression>(op_offset, new_expr()), std::move(assign));

    auto set = std::make_shared<ExpressionStatement>(offset, new_stmt(), make_call("set", {Argument{std::nullopt, std::nullopt, value}}));
    auto for_struct = make_if(make_call("has_value", {}), std::make_shared<LiteralExpression>(op_offset, new_expr(), Literal{false}), std::move(set));

    return std::make_shared<NullishAssignStatement>
    (
        offset, new_stmt(), std::move(target), op_offset, std::move(value), std::move(for_pointer), std::move(for_struct)
    );
}


std::string
hide_macro_names(const std::string& text)
{
    std::string ret;
    for(std::size_t index = 0; index < text.size(); index += 1)
    {
        if(text[index] != macro_name_separator)
        {
            ret += text[index];
            continue;
        }
        const auto is_part = [&](char x) { return x == '~' || x == '_' || ('0' <= x && x <= '9') || ('a' <= x && x <= 'z') || ('A' <= x && x <= 'Z'); };
        while(index + 1 < text.size() && is_part(text[index + 1]))
        {
            index += 1;
        }
    }
    return ret;
}


}
