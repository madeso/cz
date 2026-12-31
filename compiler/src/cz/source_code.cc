#include "cz/source_code.h"

#include <vector>

#include <fmt/format.h>
#include <fmt/ranges.h>


namespace cz { namespace {


/// A function with more than this is written with a parameter on each line
constexpr std::size_t max_line_length = 100;


std::string
type_without_pointers(const TypeName& type)
{
    std::vector<std::string> arguments;
    for(const auto& x: type.arguments) { arguments.emplace_back(type_to_source(x)); }
    const auto generic = arguments.empty() ? "" : fmt::format("<{}>", fmt::join(arguments, ", "));

    std::vector<std::string> parts;
    switch(type.kind)
    {
    case TypeNameKind::named: return type.scope.empty() ? type.name + generic : fmt::format("{}{}.{}", type.scope, generic, type.name);
    case TypeNameKind::variant: return "." + type.name;
    case TypeNameKind::automatic: return "#auto";
    case TypeNameKind::nothing: return "void";
    case TypeNameKind::anonymous:
        for(const auto& x: *type.fields) { parts.emplace_back(field_to_source(x) + "; "); }
        return fmt::format("struct {{ {}}}", fmt::join(parts, ""));
    case TypeNameKind::anonymous_union:
        for(const auto& x: type.onion->variants) { parts.emplace_back(variant_to_source(x)); }
        return fmt::format("enum union {{ {} }}", fmt::join(parts, ", "));
    case TypeNameKind::tuple: return fmt::format("({})", fmt::join(arguments, ", "));
    case TypeNameKind::function:
        for(const auto& x: type.function->parameters)
        {
            parts.emplace_back(fmt::format("{}{}: {}", x.is_mutable ? "mut " : x.is_moved ? "move " : "", x.name, type_to_source(x.type)));
        }
        return fmt::format("({}) => {}", fmt::join(parts, ", "), type_to_source(type.function->result));
    }
    return "";
}


std::string
block_to_source(const std::string& head, const std::vector<std::string>& lines)
{
    return lines.empty() ? head : fmt::format("{}\n{{\n    {}\n}}", head, fmt::join(lines, "\n    "));
}


}}


namespace cz
{


std::string
source_from_offset(const Offset& offset)
{
    return offset.source->source.substr(offset.start, offset.end - offset.start);
}


std::string
field_to_source(const FieldDeclaration& field)
{
    const auto value =
        field.default_kind == DefaultKind::value ? " = " + source_from_offset(field.default_value->offset) :
        field.default_kind == DefaultKind::undefined ? " = #undefined" : "";
    return fmt::format("{}{}: {}{}", field.is_let ? "let " : "", field.name, type_to_source(field.type), value);
}


std::string
variant_to_source(const VariantDeclaration& variant)
{
    if(variant.fields.has_value() == false) { return variant.name; }
    std::vector<std::string> fields;
    for(const auto& x: *variant.fields) { fields.emplace_back(field_to_source(x)); }
    return fields.empty() ? variant.name + " {}" : fmt::format("{} {{ {} }}", variant.name, fmt::join(fields, ", "));
}


std::string
type_to_source(const TypeName& type)
{
    auto ret = type_without_pointers(type);
    if(type.kind == TypeNameKind::function && type.pointers.empty() == false) { ret = "(" + ret + ")"; }
    for(const auto& x: type.pointers) { ret += fmt::format("{}{}", x.is_owning ? "&" : "*", x.is_nullable ? "?" : ""); }
    return ret;
}


std::string
type_parameters_to_source(const std::vector<TypeParameter>& parameters)
{
    std::vector<std::string> ret;
    for(const auto& x: parameters)
    {
        std::vector<std::string> traits;
        for(const auto& trait: x.traits) { traits.emplace_back(type_to_source(trait)); }
        ret.emplace_back(traits.empty() ? x.name : fmt::format("{}: {}", x.name, fmt::join(traits, " + ")));
    }
    return ret.empty() ? "" : fmt::format("<{}>", fmt::join(ret, ", "));
}


std::string
function_head_to_source(const FunctionDeclaration& x)
{
    std::vector<std::string> parameters;
    for(const auto& parameter: x.parameters)
    {
        const auto default_name = parameters.empty() || parameter.name == "_" ? "" : parameter.name;
        const auto argument_name = parameter.argument_name == default_name ? "" : (parameter.argument_name.empty() ? "_" : parameter.argument_name) + " ";
        parameters.emplace_back(fmt::format
        (
            "{}{}{}: {}", parameter.is_mutable ? "mut " : parameter.is_moved ? "move " : "", argument_name, parameter.name, type_to_source(parameter.type)
        ));
    }
    const auto start = fmt::format
    (
        "{}{} {}{}{}(", x.is_static ? "static " : "", x.kind == FunctionKind::func ? "func" : "proc", x.is_this_mutable ? "mut " : "", x.name,
        type_parameters_to_source(x.type_parameters)
    );
    const auto end = x.return_type ? "): " + type_to_source(*x.return_type) : ")";
    const auto line = fmt::format("{}{}{}", start, fmt::join(parameters, ", "), end);
    return line.size() <= max_line_length ? line : fmt::format("{}\n    {}\n{}", start, fmt::join(parameters, ",\n    "), end);
}


std::string
function_to_source(const FunctionDeclaration& x)
{
    auto ret = function_head_to_source(x);
    for(const auto& hint: x.hints) { ret += "\n    " + source_from_offset(hint.offset); }
    return ret;
}


std::string
struct_to_source(const StructDeclaration& x)
{
    const auto kind = x.kind == StructKind::array ? "#array " : x.kind == StructKind::dictionary ? "#dictionary " : "";
    std::string traits;
    std::string extended;
    std::vector<std::string> lines;
    for(const auto& trait: x.traits) { traits += (traits.empty() ? ": " : ", ") + type_to_source(trait); }
    for(const auto& field: x.fields)
    {
        if(field.is_embedded) { extended = " #extend " + type_to_source(field.type); }
        else { lines.emplace_back(field_to_source(field) + ";"); }
    }
    if(x.is_interface)
    {
        for(const auto& function: x.functions) { lines.emplace_back(function_head_to_source(function) + ";"); }
    }
    return block_to_source(fmt::format("{} {}{}{}{}{}", x.is_interface ? "interface" : "struct", kind, x.name, type_parameters_to_source(x.type_parameters), traits, extended), lines);
}


std::string
union_to_source(const UnionDeclaration& x)
{
    std::vector<std::string> lines;
    for(const auto& variant: x.variants) { lines.emplace_back(variant_to_source(variant) + (&variant == &x.variants.back() ? "" : ",")); }
    return block_to_source(fmt::format("enum union {}{}", x.name, type_parameters_to_source(x.type_parameters)), lines);
}


std::string
enum_to_source(const EnumDeclaration& x)
{
    std::vector<std::string> lines;
    for(const auto& value: x.values)
    {
        const auto number = value.value != nullptr ? " = " + source_from_offset(value.value->offset) : "";
        lines.emplace_back(value.name + number + (&value == &x.values.back() ? "" : ","));
    }
    return block_to_source(fmt::format("enum {}{}{}", x.is_bitset ? "#bitset " : "", x.name, x.size ? ": " + type_to_source(*x.size) : ""), lines);
}


std::string
number_rules_to_source(const NumberRulesDeclaration& x)
{
    const auto to_source = [](const std::shared_ptr<Expression>& value) { return value != nullptr ? source_from_offset(value->offset) : ""; };
    std::string ret;
    if(x.step) { ret += " #fixed " + to_source(x.step->value); }
    if(x.modulus) { ret += " #mod " + to_source(x.modulus->value); }
    if(x.range) { ret += " #range " + to_source(x.range->min) + "..." + to_source(x.range->max); }
    return ret;
}


std::string
overload_to_source(const OverloadDeclaration& x, const std::vector<FunctionDeclaration>& functions)
{
    std::vector<std::string> lines;
    for(const auto& name: x.functions)
    {
        auto is_known = false;
        for(const auto& function: functions)
        {
            if(function.name != name.name) { continue; }
            auto described = function_head_to_source(function);
            for(std::size_t index = described.find('\n'); index != std::string::npos; index = described.find('\n', index + 1)) { described.insert(index + 1, "    // "); }
            lines.emplace_back(is_known ? "// " + described : fmt::format("{}, // {}", name.name, described));
            is_known = true;
        }
        if(is_known == false) { lines.emplace_back(name.name + ","); }
    }
    return block_to_source(fmt::format("#overload {} {}", x.kind == FunctionKind::func ? "func" : "proc", x.name), lines) + ";";
}


std::string
typedef_to_source(const TypedefDeclaration& x)
{
    return fmt::format("{} {}{} = {}{};", x.is_strong ? "type" : "alias", x.name, type_parameters_to_source(x.type_parameters), type_to_source(x.type), number_rules_to_source(x.rules));
}


std::string
const_to_source(const ConstDeclaration& x)
{
    const auto type = x.variable->type ? ": " + type_to_source(*x.variable->type) : "";
    return fmt::format("const {}{} = {};", x.variable->name, type, source_from_offset(x.variable->initializer->offset));
}


std::string
macro_to_source(const MacroDeclaration& x)
{
    std::vector<std::string> parameters;
    for(const auto& parameter: x.parameters)
    {
        for(const auto& body: parameter.bodies) { parameters.emplace_back(fmt::format("#body {}: Body", body.name)); }
        if(parameter.bodies.empty() == false) { continue; }
        const auto type =
            parameter.type == MacroType::int_value ? "int" :
            parameter.type == MacroType::bool_value ? "bool" :
            parameter.type == MacroType::string_value ? "string" :
            parameter.type == MacroType::identifier ? "Ident" :
            parameter.type == MacroType::body ? "Body" :
            parameter.value_type ? fmt::format("Expression<{}>", type_to_source(*parameter.value_type)) :
            "Expression";
        parameters.emplace_back(fmt::format
        (
            "{}{}{}{}: {}", parameter.is_many ? "#many " : "", parameter.is_mutable ? "mut " : "", parameter.type == MacroType::body ? "#body " : "", parameter.name, type
        ));
    }
    return fmt::format("#define {}({}): Body", x.name, fmt::join(parameters, ", "));
}


}
