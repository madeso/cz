#include "cz/cpp_generator.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <map>
#include <set>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/ast.h"
#include "cz/cpp_names.h"
#include "cz/format.h"
#include "cz/printhandler.h"
#include "cz/test_runner.h"


namespace cz { namespace {


// --------------------------------------------------------------------------------------------
// names

std::string
namespace_name(const std::string& module_name)
{
    return "cz_" + cpp_module_name(module_name);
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
enum_name(const EnumInfo& x)
{
    return x.generated_name.empty() ? cpp_name(x.name) : x.generated_name;
}


std::string
parameter_type(const std::string& name, const Type& type, bool is_mutable, bool is_moved)
{
    // the pointers in it are what is used, so it doesn't have to change
    if(type.is_interface()) { return "const " + name + "&"; }
    return is_mutable ? name + "&" : is_moved || type.is_passed_by_value() ? name : "const " + name + "&";
}


std::string
type_name(const Type& type, DanglingPointers dangling)
{
    switch(type.kind)
    {
    case TypeKind::error:     return "std::monostate"; // never has a value that is used
    case TypeKind::nothing:   return "void";
    case TypeKind::i8:        return "std::int8_t";
    case TypeKind::i16:       return "std::int16_t";
    case TypeKind::i32:       return "std::int32_t";
    case TypeKind::i64:       return "std::int64_t";
    case TypeKind::u8:        return "std::uint8_t";
    case TypeKind::u16:       return "std::uint16_t";
    case TypeKind::u32:       return "std::uint32_t";
    case TypeKind::u64:       return "std::uint64_t";
    case TypeKind::f32:       return "float";
    case TypeKind::f64:       return "double";
    case TypeKind::fixed:     return type_name(type.underlying(), dangling);
    case TypeKind::boolean:   return "bool";
    case TypeKind::string:    return "std::string";
    case TypeKind::structure:
        {
            const auto& x = *type.structure;
            if(x.is_tuple)
            {
                std::vector<std::string> types;
                for(const auto& argument: x.arguments) { types.emplace_back(type_name(argument, dangling)); }
                return fmt::format("std::tuple<{}>", fmt::join(types, ", "));
            }
            return x.parent != nullptr
                ? fmt::format("{}::{}::{}", namespace_name(x.module_name), variant_namespace(*x.parent), struct_name(x))
                : fmt::format("{}::{}", namespace_name(x.module_name), struct_name(x));
        }
    case TypeKind::onion:     return fmt::format("{}::{}", namespace_name(type.onion->module_name), union_name(*type.onion));
    case TypeKind::enumeration: return fmt::format("{}::{}", namespace_name(type.enumeration->module_name), enum_name(*type.enumeration));
    case TypeKind::pointer:
        {
            if(type.pointer->type.is_interface())
            {
                const auto& x = *type.pointer->type.structure;
                return fmt::format("{}::cz_{}_{}", namespace_name(x.module_name), type.pointer->is_owning ? "owner" : "view", struct_name(x));
            }
            const auto pointee = type_name(type.pointer->type, dangling);
            // there is only one shared_ptr to each thing, it is used since a weak_ptr knows if it is freed
            const auto is_checked = dangling == DanglingPointers::stop;
            return type.pointer->is_owning
                ? fmt::format("std::{}<{}>", is_checked ? "shared_ptr" : "unique_ptr", pointee)
                : fmt::format("std::{}<const {}>", is_checked ? "weak_ptr" : "add_pointer_t", pointee);
        }
    case TypeKind::function:
        {
            std::vector<std::string> parameters;
            for(const auto& x: type.function->parameters)
            {
                parameters.emplace_back(parameter_type(type_name(x.type, dangling), x.type, x.is_mutable, x.is_moved));
            }
            return fmt::format("std::function<{}({})>", type_name(type.function->result, dangling), fmt::join(parameters, ", "));
        }
    default:                  assert(false); return "???";
    }
}


/// Add includes that only are needed if something is used
void
add_includes(std::string* text, std::size_t position)
{
    std::string includes;
    const auto is_using = [text](const std::string& name) { return text->find(name) != std::string::npos; };
    if((is_using("std::unique_ptr<") || is_using("std::shared_ptr<") || is_using("std::weak_ptr<")) && is_using("#include <memory>\n") == false)
    {
        includes += "#include <memory>\n";
    }
    if((is_using("std::add_pointer_t<") || is_using("std::is_same_v<") || is_using("std::is_signed_v<")) && is_using("#include <type_traits>\n") == false)
    {
        includes += "#include <type_traits>\n";
    }
    if(is_using("std::tuple<") && is_using("#include <tuple>\n") == false)
    {
        includes += "#include <tuple>\n";
    }
    if(is_using("std::optional<") && is_using("#include <optional>\n") == false)
    {
        includes += "#include <optional>\n";
    }
    if(is_using("std::function<") && is_using("#include <functional>\n") == false)
    {
        includes += "#include <functional>\n";
    }
    if(is_using("std::make_move_iterator(") && is_using("#include <iterator>\n") == false)
    {
        includes += "#include <iterator>\n";
    }
    if(is_using("::fmt::format(") && is_using("#include <fmt/format.h>\n") == false)
    {
        includes += "#include <fmt/format.h>\n";
    }
    if(is_using("std::numeric_limits<") && is_using("#include <limits>\n") == false)
    {
        includes += "#include <limits>\n";
    }
    if(is_using("std::to_chars(") && is_using("#include <charconv>\n") == false)
    {
        includes += "#include <charconv>\n";
    }
    if(text->find("std::move(") != std::string::npos && text->find("#include <utility>\n") == std::string::npos)
    {
        includes += "#include <utility>\n";
    }
    text->insert(position, includes);
}


std::string narrow_name(std::size_t id) { return fmt::format("cz_case_{}", id); }
std::string pipeline_name(std::size_t id) { return fmt::format("cz_pipe_{}", id); }
std::string nullish_name(const Expression& object) { return fmt::format("cz_nullish_{}", object.uid.value); }
std::string subject_name(std::size_t id) { return fmt::format("cz_subject_{}", id); }
std::string spread_name(std::size_t id) { return fmt::format("cz_spread_{}", id); }
std::string value_name(std::size_t id) { return fmt::format("cz_value_{}", id); }
std::string export_name(std::size_t id) { return fmt::format("cz_export_{}", id); }


std::string
c_string_literal(const std::string& value)
{
    // msvc has a limit for each literal, but not for several after each other
    constexpr std::size_t max_length = 4000;

    std::string ret = "\"";
    std::size_t length = 0;
    auto is_after_code = false;
    for(const char c: value)
    {
        // msvc also warns about a number after a code
        if(length == max_length || (is_after_code && '0' <= c && c <= '9'))
        {
            ret += "\" \"";
            length = 0;
        }
        length += 1;
        is_after_code = false;
        const auto code = static_cast<unsigned char>(c);
        if(c == '\n') { ret += "\\n"; }
        else if(c == '"' || c == '\\') { ret += '\\'; ret += c; }
        // always 3 digits so the next character can't be a part of the escape
        else if(code < 0x20 || code >= 0x7f)
        {
            ret += fmt::format("\\{:03o}", code);
            is_after_code = true;
        }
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


/// Does it need types that aren't declared yet?
bool
has_pointer(const Type& type)
{
    return type.kind == TypeKind::pointer || type.kind == TypeKind::function
        || (type.kind == TypeKind::structure && type.structure->is_tuple && std::any_of(type.structure->arguments.begin(), type.structure->arguments.end(), has_pointer));
}


/// The functions that can be called on a interface. In a generic one only those that are used are known.
std::vector<const FunctionInfo*>
find_functions_in_interface(const StructInfo& interface)
{
    std::vector<const FunctionInfo*> ret;
    for(const auto& member: interface.functions)
    {
        if(member.function != nullptr) { ret.emplace_back(member.function); }
    }
    return ret;
}


/// The lines in the code of a cpp attribute, without the indentation that all of them have and the empty lines around them.
std::vector<std::string_view>
find_code_lines(std::string_view code)
{
    // the spaces could be a part of a raw string
    if(code.find("R\"") != std::string_view::npos)
    {
        return {code};
    }

    std::vector<std::string_view> lines;
    auto indent = std::string_view::npos;
    while(true)
    {
        const auto end = code.find('\n');
        const auto line = code.substr(0, end);
        const auto first = line.find_first_not_of(" \t");
        lines.emplace_back(first == std::string_view::npos ? std::string_view{} : line);
        indent = std::min(indent, first);
        if(end == std::string_view::npos)
        {
            break;
        }
        code.remove_prefix(end + 1);
    }

    while(lines.empty() == false && lines.back().empty()) { lines.pop_back(); }
    while(lines.empty() == false && lines.front().empty()) { lines.erase(lines.begin()); }
    for(auto& line: lines)
    {
        line.remove_prefix(std::min(indent, line.size()));
    }
    return lines;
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
    const FunctionInfo* current_function = nullptr;
    const std::string& name;
    Output out;
    bool can_capture = false; // is the current expression inside of a function?
    std::size_t next_export_id = 0;
    std::size_t next_spread_id = 0;
    std::size_t next_value_id = 0;

    /// A loop around the current statement. A label is only set if there is a goto for it.
    struct Loop
    {
        bool has_step = false;
        bool is_switch = false;
        bool is_condition_chain = false; // a switch that is several ifs in C++
        std::optional<std::string> break_label; // only for those
        std::optional<std::string> continue_label;
    };
    std::vector<Loop> loops;
    std::unordered_map<u64, std::string> evaluated; // from expressions that already have a value, to the name of it
    std::vector<std::string> generated_targets; // for each `#generate(each a)`, the variable with the values
    std::vector<std::optional<std::string>> case_targets; // for each switch expression, the variable to store the value in or nullopt to return it
    std::unordered_map<u64, std::string> stored_switches; // from the switch expressions that already are evaluated, to the value
    bool has_errors = false; // is there something that fails in the source?
    DanglingPointers dangling;
    bool is_tests;
    const std::map<const std::string*, CheckedProgram::EmbeddedAs>& embedded;
    std::map<std::pair<const StructInfo*, const StructInfo*>, std::string> tables; // for each struct that is used as a interface
    Output table_functions;
    std::set<std::string> pointer_functions; // the ones that already are generated

    ModuleGenerator(const CheckedModule& m, DanglingPointers d, bool t, const std::map<const std::string*, CheckedProgram::EmbeddedAs>& e)
        : module(m)
        , code(&m.consts_code)
        , name(m.module->name)
        , dangling(d)
        , is_tests(t)
        , embedded(e)
    {
    }

    /// The tests are checked in all programs, but only generated if they are used
    bool
    is_skipped(const FunctionInfo& x) const
    {
        return x.is_duplicate || (x.declaration->test_name && is_tests == false);
    }

    /// Stop the program, or only the current test. The description is C++ code.
    void
    generate_stop(Output* to, const std::string& reason, const std::string& description) const
    {
        if(is_tests)
        {
            to->line(fmt::format("cz_test::stop(std::string{{\"{}:\\n\"}} + {});", reason, description));
            return;
        }
        to->line("std::fflush(stdout);");
        to->line(fmt::format("std::fprintf(stderr, \"{}:\\n%s\\n\", {});", reason, description));
        to->line("std::exit(EXIT_FAILURE);");
    }

    std::string
    type_name(const Type& type) const
    {
        return cz::type_name(type, dangling);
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
        const auto after_first_include = out.text.size();
        out.line("#include <string>");
        out.line("#include <variant>");
        if(is_tests) { out.line(fmt::format("#include \"{}\"", test_runner_name)); }
        out.line();

        if(module.module->imports.empty() == false || module.generic_modules.empty() == false)
        {
            std::vector<std::string> imports = module.generic_modules;
            for(const auto& import: imports)
            {
                out.line(fmt::format("#include \"{}.hpp\"", cpp_module_name(import)));
            }
            for(const auto& import: module.module->imports)
            {
                if(import.is_failed == false && std::find(imports.begin(), imports.end(), import.module_name) == imports.end())
                {
                    imports.emplace_back(import.module_name);
                    out.line(fmt::format("#include \"{}.hpp\"", cpp_module_name(import.module_name)));
                }
            }
            out.line();
        }

        out.line(fmt::format("namespace {}", namespace_name(name)));
        out.begin();

        for(const auto& x: module.enums)
        {
            generate_enum(*x);
            out.line();
        }

        const auto has_pointers = std::any_of(module.sorted_types.begin(), module.sorted_types.end(), [](const TypeInfo& type)
        {
            const auto* const* structure = std::get_if<const StructInfo*>(&type);
            return structure != nullptr && ((*structure)->collection || (*structure)->interface != nullptr || std::any_of((*structure)->fields.begin(), (*structure)->fields.end(), [](const FieldInfo& field)
            {
                return has_pointer(field.type);
            }));
        });
        if(has_pointers)
        {
            generate_type_declarations();
        }
        for(const auto& type: module.sorted_types)
        {
            if(has_pointers && std::holds_alternative<const UnionInfo*>(type))
            {
                // already declared
                continue;
            }
            std::visit([this](const auto* x) { generate_type(*x); }, type);
            out.line();
        }

        for(const auto& type: module.sorted_types)
        {
            const auto* const* structure = std::get_if<const StructInfo*>(&type);
            if(structure == nullptr || (*structure)->collection.has_value() == false) { continue; }
            for(const auto& include: (*structure)->collection->cpp_includes)
            {
                const auto line = fmt::format("#include {}\n", include);
                if(out.text.find(line) == std::string::npos)
                {
                    out.text.insert(after_first_include, line);
                }
            }
        }

        const auto before_consts = out.text.size();
        for_each_embedded([this](const EmbeddedFile& file, bool is_bytes) { out.line(fmt::format("std::string {}();", embedded_name(file, is_bytes))); });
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
            if(is_skipped(*x) == false)
            {
                out.line(generate_function_head(*x, false) + ";");
            }
        }

        out.end();
        const auto helpers = generate_pointer_functions("inline");
        out.text.insert(before_consts, helpers + (helpers.empty() ? "" : "\n"));
        add_includes(&out.text, after_first_include);
        if(helpers.find("std::fprintf") != std::string::npos)
        {
            out.text.insert(after_first_include, "#include <cstdio>\n#include <cstdlib>\n");
        }
        return std::move(out.text);
    }

    /// A pointer can be to a type that isn't sorted before it, and that could even be the type it is in.
    void
    generate_type_declarations()
    {
        for(const auto& type: module.sorted_types)
        {
            if(const auto* const* structure = std::get_if<const StructInfo*>(&type))
            {
                const auto& x = **structure;
                const auto declaration = fmt::format("struct {};", struct_name(x));
                out.line(x.parent != nullptr ? fmt::format("namespace {} {{ {} }}", variant_namespace(*x.parent), declaration) : declaration);
                if(x.interface != nullptr) { generate_interface_pointers(x); }
            }
        }
        for(const auto& type: module.sorted_types)
        {
            if(const auto* const* onion = std::get_if<const UnionInfo*>(&type))
            {
                generate_type(**onion);
            }
        }
        out.line();
    }

    /// A pointer to a interface is a pointer to a struct, without the type, and a table with the functions for that struct.
    /// None of this needs to know the types in the functions, so it can be used in all other types.
    void
    generate_interface_pointers(const StructInfo& x)
    {
        const auto interface_name = struct_name(x);
        const auto object = "cz_object_" + interface_name;
        const auto table = "cz_functions_" + interface_name;
        const auto owner = "cz_owner_" + interface_name;
        const auto view = "cz_view_" + interface_name;
        const auto is_checked = dangling == DanglingPointers::stop;

        out.line(fmt::format("struct {}; // the real struct, this is never defined", object));
        out.line(fmt::format("struct {};", table));
        out.line(fmt::format("struct {}", interface_name));
        out.begin();
        out.line(fmt::format("{}* value;", object));
        out.line(fmt::format("const {}* functions;", table));
        out.end(";");
        out.line(fmt::format("struct {};", view));

        out.line(fmt::format("struct {}", owner) + (is_checked
            ? fmt::format(" : std::shared_ptr<{}>", object)
            : fmt::format(" : std::unique_ptr<{}, void(*)({}*)>", object, object)));
        out.begin();
        out.line(fmt::format("using cz_interface = {};", interface_name));
        out.line(fmt::format("const {}* functions = nullptr;", table));
        if(is_checked)
        {
            out.line(fmt::format("{}() = default;", owner));
            out.line(fmt::format("{}(std::nullptr_t) {{}}", owner));
            out.line(fmt::format("template<typename T> {}(std::shared_ptr<T> object, const {}* table)", owner, table));
            out.line(fmt::format("    : std::shared_ptr<{}>(object, reinterpret_cast<{}*>(object.get())), functions(table) {{}}", object, object));
        }
        else
        {
            out.line(fmt::format("{}() : {}(nullptr) {{}}", owner, owner));
            out.line(fmt::format("{}(std::nullptr_t) : std::unique_ptr<{}, void(*)({}*)>(nullptr, []({}*) {{}}) {{}}", owner, object, object, object));
            out.line(fmt::format("template<typename T> {}(std::unique_ptr<T> object, const {}* table)", owner, table));
            out.line(fmt::format("    : std::unique_ptr<{}, void(*)({}*)>(reinterpret_cast<{}*>(object.release()), []({}* x) {{ delete reinterpret_cast<T*>(x); }}), functions(table) {{}}", object, object, object, object));
            out.line(fmt::format("{} get() const;", view));
            out.line(fmt::format("{}* object() const {{ return std::unique_ptr<{}, void(*)({}*)>::get(); }}", object, object, object));
        }
        out.end(";");

        out.line(fmt::format("struct {}", view) + (is_checked ? fmt::format(" : std::weak_ptr<const {}>", object) : ""));
        out.begin();
        out.line(fmt::format("using cz_interface = {};", interface_name));
        if(is_checked == false)
        {
            out.line(fmt::format("const {}* value = nullptr;", object));
        }
        out.line(fmt::format("const {}* functions = nullptr;", table));
        out.line(fmt::format("{}() = default;", view));
        if(is_checked)
        {
            out.line(fmt::format("explicit {}(const {}& owner) : std::weak_ptr<const {}>(owner), functions(owner.functions) {{}}", view, owner, object));
            out.line(fmt::format("template<typename T> {}(const std::weak_ptr<const T>& pointer, const {}* table) : functions(table)", view, table));
            out.begin();
            out.line("const auto object = pointer.lock();");
            out.line(fmt::format("std::weak_ptr<const {}>::operator=(std::shared_ptr<const {}>(object, reinterpret_cast<const {}*>(object.get())));", object, object, object));
            out.end();
        }
        else
        {
            out.line(fmt::format("{}(std::nullptr_t) {{}}", view));
            out.line(fmt::format("{}(const {}* object, const {}* table) : value(object), functions(table) {{}}", view, object, table));
            out.line(fmt::format("template<typename T> {}(const T* object, const {}* table) : value(reinterpret_cast<const {}*>(object)), functions(table) {{}}", view, table, object));
            out.line(fmt::format("const {}* object() const {{ return value; }}", object));
            out.line(fmt::format("bool operator==(const {}& other) const {{ return value == other.value; }}", view));
            out.line("bool operator==(std::nullptr_t) const { return value == nullptr; }");
        }
        out.end(";");
        if(is_checked == false)
        {
            out.line(fmt::format("inline {} {}::get() const {{ return {{object(), functions}}; }}", view, owner));
        }
    }

    void
    generate_function_table(const StructInfo& x)
    {
        out.line(fmt::format("struct cz_functions_{}", struct_name(x)));
        out.begin();
        const auto functions = find_functions_in_interface(x);
        for(std::size_t index = 0; index < functions.size(); index += 1)
        {
            out.line(fmt::format("{} (*function_{})({});", type_name(functions[index]->return_type), index, generate_table_parameters(*functions[index], false)));
        }
        out.end(";");
    }

    /// The first one is a pointer to the object
    std::string
    generate_table_parameters(const FunctionInfo& function, bool has_names) const
    {
        const auto& interface = *function.structure;
        auto ret = fmt::format("{}::cz_object_{}*{}", namespace_name(interface.module_name), struct_name(interface), has_names ? " cz_object" : "");
        for(std::size_t index = 1; index < function.parameters.size(); index += 1)
        {
            const auto& parameter = function.parameters[index];
            ret += ", " + parameter_type(type_name(parameter.type), parameter.type, parameter.is_mutable, parameter.is_moved) + (has_names ? fmt::format(" cz_argument_{}", index) : "");
        }
        return ret;
    }

    /// The arguments after the object, from something with the same parameters
    template<typename Name>
    static std::string
    generate_forwarded(const FunctionInfo& function, Name find_name)
    {
        std::string ret;
        for(std::size_t index = 1; index < function.parameters.size(); index += 1)
        {
            const auto name = find_name(index);
            ret += ", " + (function.parameters[index].is_moved ? fmt::format("std::move({})", name) : name);
        }
        return ret;
    }

    /// The name of the function that returns the table with the functions for a struct
    std::string
    find_table(const InterfaceConversion& conversion)
    {
        const auto& interface = *conversion.type.pointer->type.structure;
        const auto [found, was_added] = tables.try_emplace(std::pair{conversion.structure, &interface}, fmt::format("cz_table_{}", tables.size()));
        if(was_added == false) { return found->second; }

        const auto table = fmt::format("{}::cz_functions_{}", namespace_name(interface.module_name), struct_name(interface));
        const auto functions = find_functions_in_interface(interface);
        table_functions.indent = 1;
        table_functions.line(fmt::format("static const {}* {}()", table, found->second));
        table_functions.begin();
        table_functions.line(fmt::format("static const {} functions =", table));
        table_functions.begin();
        for(std::size_t index = 0; index < functions.size(); index += 1)
        {
            const auto& function = *conversion.functions[index];
            const auto object = fmt::format("(*reinterpret_cast<{}*>(cz_object)){}", type_name(type_from_struct(conversion.structure)), generate_path(conversion.structure->find_extended_path(function.structure)));
            table_functions.line(fmt::format
            (
                "[]({}) -> {} {{ return {}::{}({}{}); }},", generate_table_parameters(*functions[index], true), type_name(function.return_type),
                namespace_name(function.module_name), function_name(function), object, generate_forwarded(*functions[index], [](std::size_t x) { return fmt::format("cz_argument_{}", x); })
            ));
        }
        table_functions.end(";");
        table_functions.line("return &functions;");
        table_functions.end();
        return found->second;
    }

    void
    generate_type(const StructInfo& x)
    {
        if(x.interface != nullptr)
        {
            generate_function_table(x);
            return;
        }
        if(x.parent != nullptr)
        {
            out.line(fmt::format("namespace {}", variant_namespace(*x.parent)));
            out.begin();
        }

        if(x.collection && x.collection->error.has_value() == false)
        {
            generate_collection_type(x);
            return;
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

    /// The values are stored in the C++ type, and inheriting from it makes it possible to declare the type before what it contains.
    void
    generate_collection_type(const StructInfo& x)
    {
        std::vector<std::string> parameters;
        for(const auto& parameter: x.collection->type_parameters)
        {
            parameters.emplace_back("typename " + cpp_name(parameter));
        }
        if(parameters.empty() == false)
        {
            out.line(fmt::format("template<{}>", fmt::join(parameters, ", ")));
        }
        out.line(fmt::format("using cz_storage_{} = {};", struct_name(x), x.collection->cpp_type));
        out.line(fmt::format("struct {} : {}", struct_name(x), storage_name(x)));
        out.begin();
        if(x.collection->value.is_owner())
        {
            // C++ believes that all containers can be copied, but then the values also need to be
            out.line(fmt::format("{}() = default;", struct_name(x)));
            out.line(fmt::format("explicit {}({}&& storage) : {}(std::move(storage)) {{}}", struct_name(x), storage_name(x), storage_name(x)));
            out.line(fmt::format("{}({}&&) = default;", struct_name(x), struct_name(x)));
            out.line(fmt::format("{}& operator=({}&&) = default;", struct_name(x), struct_name(x)));
        }
        out.end(";");
    }

    std::string
    storage_name(const StructInfo& x) const
    {
        std::vector<std::string> arguments;
        for(const auto& argument: x.arguments)
        {
            arguments.emplace_back(type_name(argument));
        }
        const auto name_of_type = fmt::format("{}::cz_storage_{}", namespace_name(x.module_name), struct_name(x));
        return arguments.empty() ? name_of_type : fmt::format("{}<{}>", name_of_type, fmt::join(arguments, ", "));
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

    static std::string
    generate_int(const Integer& value)
    {
        const auto signed_value = value.to_i64();
        if(signed_value.has_value() == false)
        {
            return value.to_string() + "u";
        }
        // the smallest one can't be written directly, since C++ has no negative literals
        return *signed_value == std::numeric_limits<i64>::min() ? fmt::format("({} - 1)", *signed_value + 1) : value.to_string();
    }

    /// Can the result of a calculation in another type than the value be checked? This is false for the largest ints and for floats.
    static bool
    has_wider_type(const Type& type)
    {
        const auto kind = type.underlying().kind;
        return type.is_float() == false && kind != TypeKind::i64 && kind != TypeKind::u64;
    }

    /// `left op right` for types where C++ does something else. Returns nullopt if it is the same.
    /// If the type has a range then this could be a i64 that is outside of it, generate_range_check changes it back.
    std::optional<std::string>
    generate_calculation(const Type& type, const std::string& left, const Type& left_type, TokenType op, const std::string& right, const Type& right_type) const
    {
        const auto* rules = type.rules();
        const auto cpp_name_space = namespace_name(name);
        const auto is_calculated_as_i64 = rules != nullptr && rules->has_range() && has_wider_type(type);
        if(type.is_fixed() && (op == TokenType::STAR || op == TokenType::SLASH))
        {
            // a int has no steps to remove
            const auto steps = left_type.is_fixed() && right_type.is_fixed() ? rules->steps : 1;
            return fmt::format
            (
                "{}::{}<{}>({}, {}, {}u)", cpp_name_space, op == TokenType::STAR ? "cz_fixed_multiply" : "cz_fixed_divide",
                is_calculated_as_i64 ? "std::int64_t" : type_name(type), left, right, steps
            );
        }
        const auto calculation = fmt::format("static_cast<std::int64_t>({}) {} static_cast<std::int64_t>({})", left, cpp_operator(op), right);
        if(rules != nullptr && rules->modulus > 0) { return fmt::format("{}::cz_mod<{}>({}, {})", cpp_name_space, type_name(type), calculation, rules->modulus); }
        if(is_calculated_as_i64) { return fmt::format("({})", calculation); }
        return is_small_int(type.underlying()) ? std::optional{generate_wrap(type, left, op, right)} : std::nullopt;
    }

    /// Stops the program if the value isn't in the range of the type
    std::string
    generate_range_check(const Type& type, const std::string& value, const Offset& offset) const
    {
        const auto& rules = *type.rules();
        const auto storage = type.underlying();
        const auto generate_limit = [&](const std::optional<Integer>& limit, const std::optional<double>& float_limit, bool is_min) -> std::string
        {
            if(float_limit) { return float_literal(*float_limit, type.kind); }
            if(type.is_float()) { return fmt::format("{}std::numeric_limits<{}>::infinity()", is_min ? "-" : "", type_name(type)); }
            return limit ? generate_constant(*limit, storage) : fmt::format("std::numeric_limits<{}>::{}()", type_name(type), is_min ? "min" : "max");
        };
        const auto source = offset.source->source.substr(offset.start, offset.end - offset.start);
        const auto message = describe_error(offset, fmt::format("'{}' isn't in {}, which is {}", source, type.to_string(), rules.range_to_string()));
        return fmt::format
        (
            "{}::{}({}, {}, {}, {}{})", namespace_name(name), type.is_fixed() ? "cz_fixed_range" : "cz_range", value,
            generate_limit(rules.min, rules.float_min, true), generate_limit(rules.max, rules.float_max, false), c_string_literal(message),
            type.is_fixed() ? fmt::format(", {}u, {}", rules.steps, rules.decimals) : ""
        );
    }

    std::string
    generate_fixed_as_string(const Type& type, const std::string& value) const
    {
        return fmt::format("{}::cz_fixed_to_string({}, {}u, {})", namespace_name(name), value, type.rules()->steps, type.rules()->decimals);
    }

    /// C++ calculates with these as int, so the result needs to be converted back
    static bool
    is_small_int(const Type& type)
    {
        return type.kind == TypeKind::i8 || type.kind == TypeKind::i16 || type.kind == TypeKind::u8 || type.kind == TypeKind::u16;
    }

    /// `./` and `./=` are only different from `/` in CZ
    static std::string
    cpp_operator(TokenType op)
    {
        return op == TokenType::DOT_SLASH ? "/" : op == TokenType::DOT_SLASHEQ ? "/=" : std::string{tokentype_to_string(op)};
    }

    /// In a function, since C++ compilers warn if they know that the value is changed by the conversion.
    std::string
    generate_wrap(const Type& type, const std::string& left, TokenType op, const std::string& right) const
    {
        // the largest u16 * u16 doesn't fit in int
        const auto start = op == TokenType::STAR && type.is_unsigned() ? "std::uint32_t{1} * " : "";
        return fmt::format("{}::cz_wrap<{}>({}{} {} {})", namespace_name(name), type_name(type), start, left, cpp_operator(op), right);
    }

    void
    generate_enum(const EnumInfo& x)
    {
        const auto enum_type = enum_name(x);
        const auto size = type_name(type_from_kind(x.size));
        out.line(fmt::format("enum class {} : {}", enum_type, size));
        out.begin();
        for(const auto& value: x.values)
        {
            out.line(fmt::format("{} = {},", cpp_name(value.name), generate_int(value.value)));
        }
        out.end(";");
        if(x.is_bitset == false)
        {
            return;
        }

        for(const auto* op: {"|", "&", "^"})
        {
            out.line(fmt::format
            (
                "constexpr {} operator{}({} lhs, {} rhs) {{ return static_cast<{}>(static_cast<{}>(lhs) {} static_cast<{}>(rhs)); }}",
                enum_type, op, enum_type, enum_type, enum_type, size, op, size
            ));
            out.line(fmt::format("constexpr {}& operator{}=({}& lhs, {} rhs) {{ return lhs = lhs {} rhs; }}", enum_type, op, enum_type, enum_type, op));
        }
        // only the bits that have a name
        out.line(fmt::format("constexpr {} operator~({} value) {{ return static_cast<{}>(~static_cast<{}>(value) & {}{{{}}}); }}", enum_type, enum_type, enum_type, size, size, generate_int(Integer{x.mask(), false})));
    }

    std::string
    generate_function_head(const FunctionInfo& x, bool is_definition)
    {
        std::vector<std::string> parameters;
        for(const auto& parameter: x.parameters)
        {
            parameters.emplace_back(fmt::format
            (
                "{}{}{}",
                is_definition ? "[[maybe_unused]] " : "",
                parameter_type(type_name(parameter.type), parameter.type, parameter.is_mutable, parameter.is_moved),
                // the names could be the error
                x.error || parameter.name == ignored_name ? "" : " " + cpp_name(parameter.name)
            ));
        }
        const auto return_type = x.is_returning_reference() ? fmt::format("const {}&", type_name(x.return_type)) : type_name(x.return_type);
        return fmt::format("{} {}({})", return_type, function_name(x), fmt::join(parameters, ", "));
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
        out.line(fmt::format("#include \"{}.hpp\"", cpp_module_name(name)));
        out.line();
        out.line("#include <cstdlib>");
        out.line("#include <limits>");
        const auto after_includes = out.text.size();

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
            if(is_skipped(*x))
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
            current_function = x.get();
            if(x->error)
            {
                generate_error(*x->error);
            }
            else if(x->structure != nullptr && x->structure->collection && x->structure->collection->error)
            {
                generate_error(*x->structure->collection->error);
            }
            else if(x->structure != nullptr && x->structure->interface != nullptr)
            {
                const auto functions = find_functions_in_interface(*x->structure);
                const auto index = std::find(functions.begin(), functions.end(), x.get()) - functions.begin();
                const auto arguments = generate_forwarded(*x, [&x](std::size_t parameter) { return cpp_name(x->parameters[parameter].name); });
                out.line(fmt::format("return cz_this.functions->function_{}(cz_this.value{});", index, arguments));
            }
            else if(x->cpp_code)
            {
                for(std::size_t index = 0; index < x->type_arguments.size(); index += 1)
                {
                    const auto& parameter = x->declaration->type_parameters[index];
                    out.line(fmt::format("using {} [[maybe_unused]] = {};", cpp_name(parameter.name), type_name(x->type_arguments[index])));
                }
                if(x->structure != nullptr && x->structure->collection)
                {
                    const auto& names = x->structure->collection->type_parameters;
                    for(std::size_t index = 0; index < names.size(); index += 1)
                    {
                        out.line(fmt::format("using {} [[maybe_unused]] = {};", cpp_name(names[index]), type_name(x->structure->arguments[index])));
                    }
                }
                for(const auto& line: find_code_lines(*x->cpp_code))
                {
                    out.line(line);
                }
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
        for_each_embedded([this](const EmbeddedFile& file, bool is_bytes) { generate_embedded(file, is_bytes); });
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

        if(table_functions.text.empty() == false)
        {
            out.text.insert(start, std::exchange(table_functions.text, {}) + "\n");
        }
        const auto helpers = generate_pointer_functions("static") + (has_errors ? generate_error_function() : "");
        out.text.insert(start, helpers + (helpers.empty() || module.functions.empty() ? "" : "\n"));
        // what is after a call that always stops the program is unreachable if the call is inlined
        const auto can_stop = has_errors || helpers.find("[[noreturn]]") != std::string::npos;
        if(can_stop)
        {
            out.text.insert
            (
                before_namespace,
                "#ifdef _MSC_VER\n"
                "#pragma warning(disable: 4702) // unreachable code\n"
                "#endif\n"
                "\n"
            );
        }
        if(helpers.find("std::fprintf") != std::string::npos)
        {
            out.text.insert(before_namespace, "#include <cstdio>\n" + std::string{can_stop ? "" : "\n"});
        }
        add_includes(&out.text, after_includes);
        return std::move(out.text);
    }

    /// Stop the program, since the code has a error.
    void
    generate_error(const std::string& description)
    {
        has_errors = true;
        out.line(fmt::format("{}::cz_compile_error({});", namespace_name(name), c_string_literal(description)));
    }

    /// The functions that are used to check pointers, only the ones that are needed.
    /// The consts are in the header, so what they use has to be there too, and then the source can't have the same functions.
    std::string
    generate_pointer_functions(const std::string& linkage)
    {
        const auto is_needed = [this](const std::string& function)
        {
            return out.text.find("::" + function + "(") != std::string::npos && pointer_functions.insert(function).second;
        };
        Output ret;
        ret.indent = 1;
        if(is_needed("cz_is_null"))
        {
            // a pointer to something that is freed isn't null
            ret.line(fmt::format("template<typename T> {} bool cz_is_null(const std::weak_ptr<T>& pointer)", linkage));
            ret.begin();
            ret.line("const auto null = std::weak_ptr<T>{};");
            ret.line("return pointer.owner_before(null) == false && null.owner_before(pointer) == false;");
            ret.end();
        }
        generate_number_functions(&ret, linkage);
        if(out.text.find("::cz_wrap<") != std::string::npos && pointer_functions.insert("cz_wrap").second)
        {
            // C++ calculates with int for everything smaller than that
            ret.line(fmt::format("template<typename T, typename Result> {} constexpr T cz_wrap(Result result) {{ return static_cast<T>(result); }}", linkage));
        }
        if(out.text.find("::cz_undefined<") != std::string::npos && pointer_functions.insert("cz_undefined").second)
        {
            // the constructor doesn't initialize the value, and hides that from the compiler since a regular variable gives warnings
            ret.line("template<typename T> struct cz_undefined_value { T value; cz_undefined_value() {} };");
            ret.line(fmt::format("template<typename T> {} T cz_undefined() {{ auto ret = cz_undefined_value<T>{{}}; return std::move(ret.value); }}", linkage));
        }
        if(is_needed("cz_is_same"))
        {
            // also works if what they point to is freed
            ret.line(fmt::format("template<typename T> {} bool cz_is_same(const std::weak_ptr<T>& lhs, const std::weak_ptr<T>& rhs)", linkage));
            ret.begin();
            ret.line("return lhs.owner_before(rhs) == false && rhs.owner_before(lhs) == false;");
            ret.end();
        }
        if(is_needed("cz_missing_index"))
        {
            ret.line(fmt::format("[[noreturn]] {} void cz_missing_index(const char* message)", linkage));
            ret.begin();
            generate_stop(&ret, "Stopped at a index or key that doesn't exist", "message");
            ret.end();
        }
        if(is_needed("cz_assert_failed"))
        {
            ret.line(fmt::format("[[noreturn]] {} void cz_assert_failed(const std::string& message)", linkage));
            ret.begin();
            generate_stop(&ret, "Stopped at a assert that isn't true", is_tests ? "message" : "message.c_str()");
            ret.end();
        }
        if(is_needed("cz_assert_value"))
        {
            ret.line(fmt::format("template<typename T> {} std::string cz_assert_value(const T& value)", linkage));
            ret.begin();
            ret.line("if constexpr(std::is_same_v<T, bool>) { return value ? \"true\" : \"false\"; }");
            ret.line("else if constexpr(std::is_same_v<T, std::string>) { return \"\\\"\" + value + \"\\\"\"; }");
            ret.line("else");
            ret.begin();
            ret.line("char text[64];");
            ret.line("return {text, std::to_chars(text, text + sizeof(text), value).ptr};");
            ret.end();
            ret.end();
        }
        if(is_needed("cz_format_size"))
        {
            ret.line(fmt::format("{} int cz_format_size(std::int64_t size, const char* message)", linkage));
            ret.begin();
            ret.line("if(size >= 0 && size <= std::numeric_limits<std::int32_t>::max()) { return static_cast<int>(size); }");
            generate_stop(&ret, "Stopped at a width or precision that can't be used", "message");
            ret.end();
        }
        const auto needs_interface = is_needed("cz_use_interface");
        const auto needs_use = is_needed("cz_use") || (needs_interface && dangling == DanglingPointers::stop && pointer_functions.insert("cz_use").second);
        if(needs_use)
        {
            ret.line(fmt::format("[[noreturn]] {} void cz_dangling_pointer(const char* message)", linkage));
            ret.begin();
            generate_stop(&ret, "Stopped at a pointer to something that is freed or moved", "message");
            ret.end();
            ret.line(fmt::format("template<typename T> {} T& cz_use(const std::shared_ptr<T>& pointer, const char* message)", linkage));
            ret.begin();
            ret.line("if(pointer == nullptr) { cz_dangling_pointer(message); }");
            ret.line("return *pointer;");
            ret.end();
            ret.line(fmt::format("template<typename T> {} T& cz_use(const std::weak_ptr<T>& pointer, const char* message)", linkage));
            ret.begin();
            ret.line("return cz_use(pointer.lock(), message);");
            ret.end();
        }
        if(needs_interface)
        {
            const auto is_checked = dangling == DanglingPointers::stop;
            ret.line(fmt::format("template<typename T> {} typename T::cz_interface cz_use_interface(const T& pointer{})", linkage, is_checked ? ", const char* message" : ""));
            ret.begin();
            // a view can't call something that changes the object, the checker has already checked that
            ret.line("using Object = decltype(T::cz_interface::value);");
            ret.line(fmt::format("return {{const_cast<Object>({}), pointer.functions}};", is_checked ? "&cz_use(pointer, message)" : "pointer.object()"));
            ret.end();
        }
        return std::move(ret.text);
    }

    /// The functions for types with #range, #mod and #fixed
    void
    generate_number_functions(Output* to, const std::string& linkage)
    {
        auto& ret = *to;
        const auto is_used = [this](const std::string& function) { return out.text.find("::" + function) != std::string::npos; };
        const auto add = [this](const std::string& function, bool is_needed) { return is_needed && pointer_functions.insert(function).second; };

        const auto has_multiply = is_used("cz_fixed_multiply<");
        const auto has_divide = is_used("cz_fixed_divide<");
        const auto has_convert = is_used("cz_fixed_convert<");
        const auto has_range = is_used("cz_range(");
        const auto has_fixed_range = is_used("cz_fixed_range(");
        const auto has_string = is_used("cz_fixed_to_string(") || has_fixed_range;
        if(add("cz_magnitude", has_multiply || has_divide || has_convert || has_string))
        {
            ret.line(fmt::format("template<typename T> {} constexpr bool cz_is_negative(T value)", linkage));
            ret.begin();
            ret.line("if constexpr(std::is_signed_v<T>) { return value < 0; }");
            ret.line("else { static_cast<void>(value); return false; }");
            ret.end();
            ret.line(fmt::format("template<typename T> {} constexpr std::uint64_t cz_magnitude(T value)", linkage));
            ret.begin();
            ret.line("return cz_is_negative(value) ? std::uint64_t{0} - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);");
            ret.end();
        }
        if(add("cz_from_magnitude", has_multiply || has_divide || has_convert))
        {
            ret.line(fmt::format("template<typename T> {} constexpr T cz_from_magnitude(std::uint64_t value, bool is_negative)", linkage));
            ret.begin();
            ret.line("return static_cast<T>(is_negative ? std::uint64_t{0} - value : value);");
            ret.end();
        }
        if(add("cz_fixed_multiply", has_multiply))
        {
            // the result is rounded, and nothing in it is larger than the result
            ret.line(fmt::format("template<typename T, typename Left, typename Right> {} constexpr T cz_fixed_multiply(Left left, Right right, std::uint64_t steps)", linkage));
            ret.begin();
            ret.line("const auto a = cz_magnitude(left);");
            ret.line("const auto b = cz_magnitude(right);");
            ret.line("const auto rest = ((a % steps) * (b % steps) + steps / 2) / steps;");
            ret.line("return cz_from_magnitude<T>(a / steps * b + (a % steps) * (b / steps) + rest, cz_is_negative(left) != cz_is_negative(right));");
            ret.end();
        }
        if(add("cz_fixed_divide", has_divide))
        {
            // left * steps could be too large, so the last part is calculated one bit at a time
            ret.line(fmt::format("template<typename T, typename Left, typename Right> {} constexpr T cz_fixed_divide(Left left, Right right, std::uint64_t steps)", linkage));
            ret.begin();
            ret.line("const auto b = cz_magnitude(right);");
            ret.line("const auto whole = cz_magnitude(left) / b;");
            ret.line("const auto left_rest = cz_magnitude(left) % b;");
            ret.line("std::uint64_t result = 0;");
            ret.line("std::uint64_t rest = 0;");
            ret.line("const auto add = [&](std::uint64_t value)");
            ret.begin();
            ret.line("const auto is_next = rest >= b - value;");
            ret.line("rest = is_next ? rest - (b - value) : rest + value;");
            ret.line("result += is_next ? 1u : 0u;");
            ret.indent -= 1;
            ret.line("};");
            ret.line("for(int bit = 31; bit >= 0; bit -= 1)");
            ret.begin();
            ret.line("result *= 2;");
            ret.line("add(rest);");
            ret.line("if((steps >> bit) % 2 == 1) { add(left_rest); }");
            ret.end();
            ret.line("if(rest >= b - rest) { result += 1; }");
            ret.line("return cz_from_magnitude<T>(whole * steps + result, cz_is_negative(left) != cz_is_negative(right));");
            ret.end();
        }
        if(add("cz_fixed_to_string", has_string))
        {
            ret.line(fmt::format("template<typename T> {} std::string cz_fixed_to_string(T value, std::uint64_t steps, int decimals)", linkage));
            ret.begin();
            ret.line("const auto magnitude = cz_magnitude(value);");
            ret.line("auto text = (cz_is_negative(value) ? \"-\" : \"\") + std::to_string(magnitude / steps);");
            ret.line("if(decimals > 0) { text += \".\"; }");
            ret.line("auto rest = magnitude % steps;");
            ret.line("for(int index = 0; index < decimals; index += 1)");
            ret.begin();
            ret.line("rest *= 10;");
            ret.line("text += static_cast<char>('0' + rest / steps);");
            ret.line("rest %= steps;");
            ret.end();
            ret.line("return text;");
            ret.end();
        }
        if(add("cz_mod", is_used("cz_mod<")))
        {
            ret.line(fmt::format("template<typename T> {} constexpr T cz_mod(std::int64_t value, std::int64_t modulus)", linkage));
            ret.begin();
            ret.line("const auto rest = value % modulus;");
            ret.line("return static_cast<T>(rest < 0 ? rest + modulus : rest);");
            ret.end();
        }
        if(add("cz_outside_range", has_range || has_fixed_range || has_convert))
        {
            ret.line(fmt::format("[[noreturn]] {} void cz_outside_range(const std::string& message)", linkage));
            ret.begin();
            generate_stop(&ret, "Stopped at a value that is outside of its range", is_tests ? "message" : "message.c_str()");
            ret.end();
        }
        if(add("cz_fixed_convert", has_convert))
        {
            // decimals that don't fit are removed
            ret.line(fmt::format("template<typename T, typename Value> {} T cz_fixed_convert(Value value, std::uint64_t from, std::uint64_t to, const char* message)", linkage));
            ret.begin();
            ret.line("const auto is_negative = cz_is_negative(value);");
            ret.line("const auto magnitude = cz_magnitude(value);");
            ret.line("const auto max = cz_magnitude(is_negative ? std::numeric_limits<T>::min() : std::numeric_limits<T>::max());");
            ret.line("const auto rest = magnitude % from * to / from;");
            ret.line("if(rest > max || magnitude / from > (max - rest) / to) { cz_outside_range(message); }");
            ret.line("return cz_from_magnitude<T>(magnitude / from * to + rest, is_negative);");
            ret.end();
        }
        if(add("cz_range", has_range))
        {
            // the value could be a larger type of int than the result
            ret.line(fmt::format("template<typename Value, typename T> {} T cz_range(Value value, T min, T max, const char* message)", linkage));
            ret.begin();
            ret.line("if(value >= min && value <= max) { return static_cast<T>(value); }");
            ret.line("char text[64];");
            ret.line("const auto end = std::to_chars(text, text + sizeof(text), value).ptr;");
            ret.line("cz_outside_range(message + (\", the value is \" + std::string{text, end}));");
            ret.end();
        }
        if(add("cz_fixed_range", has_fixed_range))
        {
            ret.line(fmt::format("template<typename Value, typename T> {} T cz_fixed_range(Value value, T min, T max, const char* message, std::uint64_t steps, int decimals)", linkage));
            ret.begin();
            ret.line("if(value >= min && value <= max) { return static_cast<T>(value); }");
            ret.line("cz_outside_range(message + (\", the value is \" + cz_fixed_to_string(value, steps, decimals)));");
            ret.end();
        }
    }

    std::string
    generate_error_function() const
    {
        Output ret;
        ret.indent = 1;
        ret.line("[[noreturn]] static void cz_compile_error(const char* message)");
        ret.begin();
        generate_stop(&ret, "Stopped at code with a compile error", "message");
        ret.end();
        return std::move(ret.text);
    }

    // --------------------------------------------------------------------------------------------
    // statements

    /// returns false if there was a statement with a error, the rest isn't generated
    bool
    generate_statements(const std::vector<std::shared_ptr<Statement>>& statements)
    {
        for(std::size_t index = 0; index < statements.size(); index += 1)
        {
            const auto& statement = *statements[index];
            if(statement.get_type() == StatementType::section_statement && code->failed_statements.contains(statement.uid.value) == false)
            {
                index = generate_sections(statements, index) - 1;
                continue;
            }
            if(generate_statement(statement) == false)
            {
                // The rest can't be reached, and could use a variable that doesn't exist.
                return false;
            }
        }
        return true;
    }

    /// The test runs once for each section that is next to each other. Returns the index after the last one
    std::size_t
    generate_sections(const std::vector<std::shared_ptr<Statement>>& statements, std::size_t first)
    {
        std::vector<const SectionStatement*> sections;
        std::vector<std::string> names;
        for(auto index = first; index < statements.size() && statements[index]->get_type() == StatementType::section_statement; index += 1)
        {
            const auto& section = static_cast<const SectionStatement&>(*statements[index]);
            sections.emplace_back(&section);
            names.emplace_back(c_string_literal(fmt::format("{} ({})", section.name.empty() ? "a section without a name" : section.name, location_to_string(section.offset))));
        }
        const auto call = fmt::format("cz_test::section({{{}}});", fmt::join(names, ", "));
        if(sections.size() == 1)
        {
            out.line(call);
            generate_body(*sections[0]->body);
            return first + 1;
        }
        const auto variable = fmt::format("cz_section_{}", next_value_id++);
        out.line(fmt::format("const auto {} = {}", variable, call));
        for(std::size_t index = 0; index < sections.size(); index += 1)
        {
            // the last one is a else, so C++ also knows that one of them runs
            const auto is_last = index + 1 == sections.size();
            out.line(is_last ? "else" : fmt::format("{}if({} == {})", index == 0 ? "" : "else ", variable, index));
            generate_body(*sections[index]->body);
        }
        return first + sections.size();
    }

    void
    on_section_statement(const SectionStatement&) override
    {
        assert(false && "should be in generate_sections");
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

    void on_macrocall_statement(const MacroCallStatement&) override { assert(false && "macros are already expanded"); }
    void on_emit_statement(const EmitStatement&) override { assert(false && "macros are already expanded"); }
    void on_insert_statement(const InsertStatement&) override { assert(false && "macros are already expanded"); }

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
        if(is_ok && always_leaves(x.body) == false)
        {
            for(std::size_t index = 0; index < x.exports.size(); index += 1)
            {
                out.line(fmt::format("{} = {};", export_name(first_id + index), generate(*x.exports[index]->initializer)));
            }
        }
        out.end();

        for(std::size_t index = 0; index < x.exports.size(); index += 1)
        {
            const auto is_owner = code->variable_types.at(x.exports[index]->uid.value).is_owner();
            out.line(fmt::format("[[maybe_unused]] {}auto& {} = {};", is_owner ? "" : "const ", cpp_name(x.exports[index]->name), export_name(first_id + index)));
        }
    }

    void
    on_expression_statement(const ExpressionStatement& x) override
    {
        generate_unused(*x.expression);
    }

    void
    generate_unused(const Expression& expression)
    {
        if(expression.get_type() == ExpressionType::safeaccess_expression)
        {
            out.line(fmt::format("{{ {} }}", generate_if_present(expression, [this](const Expression& value) { return generate(value) + ";"; })));
            return;
        }
        out.line(generate(expression) + ";");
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
    on_assert_statement(const AssertStatement& x) override
    {
        const auto& condition = skip_grouping(*x.condition);
        const auto source = x.condition->offset.source->source.substr(x.condition->offset.start, x.condition->offset.end - x.condition->offset.start);
        const auto is_check = x.kind != AssertKind::assert;
        const auto expected = x.kind != AssertKind::check_false;
        const auto description = describe_error(x.condition->offset, always_fails(x) ? "This should never be reached" : fmt::format("'{}' is {}", source, expected == false));
        if(is_check) { out.line("cz_test::get_state().checks += 1;"); }
        const auto fail = [&](const std::string& values)
        {
            // the message is only evaluated if it is needed
            out.line(fmt::format
            (
                "{}({}{}{});", is_check ? "cz_test::fail" : fmt::format("{}::cz_assert_failed", namespace_name(name)), c_string_literal(description), values,
                x.message ? fmt::format(" + std::string{{\"\\n\"}} + {}", generate(*x.message)) : ""
            ));
        };
        if(always_fails(x))
        {
            fail("");
            return;
        }

        const auto* comparison = find_shown_comparison(condition);
        if(comparison == nullptr)
        {
            out.line(fmt::format("if({} == {})", generate(condition), expected == false));
            out.begin();
            fail("");
            out.end();
        }
        else
        {
            out.begin();
            const auto add_value = [&](std::string_view variable, const Expression& value)
            {
                // a calculation could be outside of the range of the type
                const auto type = code->expression_types.at(value.uid.value);
                out.line(fmt::format("const {} {} = {};", type.rules() != nullptr ? "auto" : type_name(type), variable, generate(value)));
            };
            const auto op = tokentype_to_string(comparison->op);
            add_value("cz_left", *comparison->left);
            add_value("cz_right", *comparison->right);
            out.line(fmt::format("if((cz_left {} cz_right) == {})", op, expected == false));
            out.begin();
            const auto show = [&](const std::string& variable, const Expression& value)
            {
                const auto type = code->expression_types.at(value.uid.value);
                return type.is_fixed() ? generate_fixed_as_string(type, variable) : fmt::format("{}::cz_assert_value({})", namespace_name(name), variable);
            };
            fail(fmt::format(" + (\", \" + {} + \" {} \" + {})", show("cz_left", *comparison->left), op, show("cz_right", *comparison->right)));
            out.end();
            out.end();
        }
    }

    /// A comparison where the values can be a part of the message when it is false
    const BinaryExpression*
    find_shown_comparison(const Expression& condition) const
    {
        if(condition.get_type() != ExpressionType::binary_expression || code->variant_tests.contains(condition.uid.value))
        {
            return nullptr;
        }
        const auto& ret = static_cast<const BinaryExpression&>(condition);
        const auto is_shown = [this](const Expression& value)
        {
            const auto type = code->expression_types.find(value.uid.value);
            return type != code->expression_types.end()
                && (type->second.is_int() || type->second.is_fixed() || type->second.is_float() || type->second.kind == TypeKind::boolean || type->second.kind == TypeKind::string);
        };
        return is_shown(*ret.left) && is_shown(*ret.right) ? &ret : nullptr;
    }

    void
    on_while_statement(const WhileStatement& x) override
    {
        out.line(fmt::format("while({})", generate(*x.condition)));
        loops.emplace_back();
        generate_body(*x.body);
        loops.pop_back();
    }

    void
    on_break_statement(const BreakStatement&) override
    {
        auto& loop = loops.back();
        if(loop.is_condition_chain == false)
        {
            out.line("break;");
            return;
        }
        // a break in C++ would leave what is around the ifs
        if(loop.break_label.has_value() == false)
        {
            loop.break_label = fmt::format("cz_break_{}", next_value_id++);
        }
        out.line(fmt::format("goto {};", *loop.break_label));
    }

    void
    on_continue_statement(const ContinueStatement&) override
    {
        auto& loop = *std::find_if(loops.rbegin(), loops.rend(), [](const Loop& x) { return x.is_switch == false; });
        if(loop.has_step == false)
        {
            out.line("continue;");
            return;
        }
        // a continue in C++ would skip the step
        if(loop.continue_label.has_value() == false)
        {
            loop.continue_label = fmt::format("cz_continue_{}", next_value_id++);
        }
        out.line(fmt::format("goto {};", *loop.continue_label));
    }

    void
    on_for_statement(const ForStatement& x) override
    {
        // the parts could need more than what fits in a for in C++
        out.begin();
        if(x.initializer == nullptr || generate_statement(*x.initializer))
        {
            out.line(x.condition ? fmt::format("while({})", generate(*x.condition)) : "while(true)");
            out.begin();
            loops.emplace_back(Loop{x.step != nullptr});
            generate_body(*x.body);
            const auto& label = loops.back().continue_label;
            if(label)
            {
                out.line(fmt::format("{}:;", *label));
            }
            if(x.step && (label || always_leaves({x.body}) == false))
            {
                generate_statement(*x.step);
            }
            out.end();
            loops.pop_back();
        }
        out.end();
    }

    /// The struct can't change in the loop, so the size is always the same
    void
    generate_loop_with_get(const ForEachStatement& x, const LoopInfo& info, const std::string& container, std::size_t id)
    {
        const auto size = fmt::format("cz_size_{}", id);
        const auto index = fmt::format("cz_index_{}", id);
        const auto generate_call_to = [&](const FunctionInfo& function, const std::string& argument)
        {
            // the function could be in a extended struct
            const auto object = container + generate_path(info.structure->find_extended_path(function.structure));
            return fmt::format("{}::{}({}{})", namespace_name(function.module_name), function_name(function), object, argument);
        };

        out.begin();
        out.line(fmt::format("const {}{} {} = {};", type_name(type_from_struct(info.structure)), info.is_reference ? "&" : "", container, generate(*x.container)));
        out.line(fmt::format("const std::int64_t {} = {};", size, generate_call_to(*info.size, "")));
        out.line(fmt::format("for(std::int64_t {} = 0; {} < {}; {} += 1)", index, index, size, index));
        out.begin();
        if(const auto& variable = x.variables[0].name; variable != ignored_name)
        {
            out.line(fmt::format("[[maybe_unused]] {}{} {} = {};", info.value.is_owner() ? "" : "const ", type_name(info.value), cpp_name(variable), generate_call_to(*info.get, ", " + index)));
        }
        loops.emplace_back();
        generate_body(*x.body);
        out.end();
        loops.pop_back();
        out.end();
    }

    /// The container is a copy, since next changes it
    void
    generate_loop_with_next(const ForEachStatement& x, const LoopInfo& info, const std::string& container, std::size_t id)
    {
        const auto item = fmt::format("cz_item_{}", id);
        const auto& item_type = info.next->return_type;
        const auto generate_call_to = [&](const FunctionInfo& function, const StructInfo& structure, const std::string& object)
        {
            return fmt::format("{}::{}({}{})", namespace_name(function.module_name), function_name(function), object, generate_path(structure.find_extended_path(function.structure)));
        };

        out.begin();
        out.line(fmt::format("{} {} = {};", type_name(type_from_struct(info.structure)), container, generate(*x.container)));
        out.line("while(true)");
        out.begin();
        const auto is_missing =
            info.has_value != nullptr ? generate_call_to(*info.has_value, *item_type.structure, item) + " == false" :
            dangling == DanglingPointers::stop && item_type.is_view() ? fmt::format("{}::cz_is_null({})", namespace_name(name), item) :
            item + " == nullptr";
        out.line(fmt::format("{}{} {} = {};", item_type.is_owner() ? "" : "const ", type_name(item_type), item, generate_call_to(*info.next, *info.structure, container)));
        out.line(fmt::format("if({}) {{ break; }}", is_missing));
        if(const auto& variable = x.variables[0].name; variable != ignored_name)
        {
            out.line(fmt::format
            (
                "[[maybe_unused]] {}{} {} = {};",
                info.value.is_owner() ? "" : "const ", type_name(info.value), cpp_name(variable),
                info.get == nullptr ? (item_type.is_owner() ? fmt::format("std::move({})", item) : item) : generate_call_to(*info.get, *item_type.structure, item)
            ));
        }
        loops.emplace_back();
        generate_body(*x.body);
        out.end();
        loops.pop_back();
        out.end();
    }

    void
    on_foreach_statement(const ForEachStatement& x) override
    {
        const auto& info = code->loops.at(x.uid.value);
        const auto id = next_value_id++;
        const auto container = fmt::format("cz_loop_{}", id);
        if(info.next != nullptr)
        {
            generate_loop_with_next(x, info, container, id);
            return;
        }
        if(info.get != nullptr)
        {
            generate_loop_with_get(x, info, container, id);
            return;
        }
        const auto& collection = *info.structure->collection;
        const auto item = fmt::format("cz_item_{}", id);
        const auto constant = info.is_owning ? "" : "const ";

        out.begin();
        out.line(fmt::format("{}{}{} {} = {};", constant, type_name(type_from_struct(info.structure)), info.is_reference ? "&" : "", container, generate(*x.container)));
        out.line(fmt::format("for([[maybe_unused]] {}auto& {}: {})", constant, item, container));
        out.begin();
        const auto is_dictionary = info.structure->kind == StructKind::dictionary;
        for(std::size_t index = 0; index < x.variables.size(); index += 1)
        {
            const auto is_key = is_dictionary && index == 0;
            if(x.variables[index].name != ignored_name)
            {
                out.line(fmt::format
                (
                    "[[maybe_unused]] {}{}& {} = {}{};",
                    is_key ? "const " : constant, type_name(is_key ? collection.key : collection.value), cpp_name(x.variables[index].name),
                    item, is_key ? ".first" : is_dictionary ? ".second" : ""
                ));
            }
        }
        loops.emplace_back();
        generate_body(*x.body);
        out.end();
        loops.pop_back();
        out.end();
    }

    void
    on_return_statement(const ReturnStatement& x) override
    {
        if(x.value && current_function->return_type.kind == TypeKind::nothing)
        {
            // `=> value` in a function that returns nothing
            generate_unused(*x.value);
            out.line("return;");
            return;
        }
        if(x.value) { evaluate_switch(*x.value); }
        out.line(x.value ? fmt::format("return {};", generate(*x.value)) : "return;");
    }

    void
    on_var_statement(const VarStatement& x) override
    {
        // C++ can't move something that is const
        const auto& type = code->variable_types.at(x.uid.value);
        evaluate_switch(*x.initializer);
        out.line(fmt::format
        (
            "[[maybe_unused]] {}{} {} = {};",
            x.kind == VariableKind::var_variable || type.is_owner() ? "" : "const ",
            type_name(type), cpp_name(x.name), generate(*x.initializer)
        ));
    }

    void
    on_assign_statement(const AssignStatement& x) override
    {
        if(x.set == nullptr)
        {
            evaluate_switch(*x.value);
        }
        if(is_ignored(x))
        {
            out.line(fmt::format("static_cast<void>({});", generate(*x.value)));
            return;
        }
        if(x.set != nullptr)
        {
            generate_index_assign(x);
            return;
        }
        const auto type = code->expression_types.find(x.target->uid.value);
        if(x.op != TokenType::EQUAL && type != code->expression_types.end() && (is_small_int(type->second) || type->second.rules() != nullptr))
        {
            // the value is evaluated first, the same as for a regular assignment
            const auto value = value_name(next_value_id++);
            const auto target = value_name(next_value_id++);
            out.begin();
            out.line(fmt::format("const auto {} = {};", value, generate(*x.value)));
            out.line(fmt::format("auto& {} = {};", target, generate(*x.target)));
            const auto op = without_assign(x.op);
            auto result = generate_calculation(type->second, target, type->second, op, value, code->expression_types.at(x.value->uid.value))
                .value_or(fmt::format("{} {} {}", target, cpp_operator(op), value));
            const auto* rules = type->second.rules();
            if(rules != nullptr && rules->has_range() && rules->modulus == 0)
            {
                auto offset = x.target->offset;
                offset.end = x.value->offset.end;
                result = generate_range_check(type->second, result, offset);
            }
            out.line(fmt::format("{} = {};", target, result));
            out.end();
            return;
        }
        out.line(fmt::format("{} {} {};", generate(*x.target), cpp_operator(x.op), generate(*x.value)));
    }

    /// `+` for `+=`
    static TokenType
    without_assign(TokenType op)
    {
        switch(op)
        {
        case TokenType::PLUSEQ: return TokenType::PLUS;
        case TokenType::MINUSEQ: return TokenType::MINUS;
        case TokenType::STAREQ: return TokenType::STAR;
        case TokenType::DOT_SLASHEQ: return TokenType::DOT_SLASH;
        case TokenType::SLASHEQ: return TokenType::SLASH;
        case TokenType::PERCENTEQ: return TokenType::PERCENT;
        default: assert(false && "unhandled operator"); return op;
        }
    }

    void
    on_nullishassign_statement(const NullishAssignStatement& x) override
    {
        generate_statement(code->struct_assigns.contains(x.uid.value) ? *x.for_struct : *x.for_pointer);
    }

    void
    on_switch_statement(const SwitchStatement& x) override
    {
        const auto& info = code->switches.at(x.uid.value);
        const auto& type = code->expression_types.at(x.subject->uid.value);
        const auto has_label = [&x](SwitchLabelKind kind)
        {
            return std::any_of(x.cases.begin(), x.cases.end(), [kind](const SwitchCase& c) { return c.has_label(kind); });
        };
        const auto can_be_switch = type.kind == TypeKind::onion || type.kind == TypeKind::enumeration || type.is_int();
        if(can_be_switch == false || has_label(SwitchLabelKind::condition) || has_label(SwitchLabelKind::value) == false)
        {
            generate_condition_chain(x, info, type);
            return;
        }

        // avoid evaluating the subject more than once
        const auto is_variable = x.subject->get_type() == ExpressionType::variable_expression;
        const auto needs_variable = is_variable == false && type.kind == TypeKind::onion;
        const auto subject = needs_variable ? subject_name(info.id) : generate(*x.subject);
        if(needs_variable)
        {
            out.begin();
            // it is always in a variable if it can't be copied
            out.line(fmt::format("const auto{} {} = {};", type.is_owner() ? "&" : "", subject, generate(*x.subject)));
        }

        // a combination isn't one of the values in the enum, and C++ compilers warn about those
        const auto value_type = type.is_bitset() ? type_from_kind(type.enumeration->size) : type;
        out.line
        (
            type.kind == TypeKind::onion ? fmt::format("switch({}.index())", subject) :
            type.is_bitset() ? fmt::format("switch(static_cast<{}>({}))", type_name(value_type), subject) :
            fmt::format("switch({})", subject)
        );
        out.begin();
        for(std::size_t index = 0; index < x.cases.size(); index += 1)
        {
            const auto& c = x.cases[index];
            const auto& case_info = info.cases[index];
            for(std::size_t label = 0; label < c.labels.size(); label += 1)
            {
                const auto& label_info = case_info.labels[label];
                out.line
                (
                    c.labels[label].kind == SwitchLabelKind::fallback ? "default:" :
                    type.kind == TypeKind::onion ? fmt::format("case {}: // {}", label_info.variant_index, type.onion->variants[label_info.variant_index]->name) :
                    fmt::format("case {}:", generate_constant(label_info.value.value(), value_type))
                );
            }
            out.begin();
            generate_case_variable(c, case_info, subject);
            loops.emplace_back(Loop{false, true});
            generate_statements(c.body);
            loops.pop_back();
            out.end();
        }
        if(has_label(SwitchLabelKind::fallback) == false)
        {
            out.line("default:");
            out.line("    std::abort();");
        }
        out.end();

        if(needs_variable)
        {
            out.end();
        }
    }

    /// The variant with the name from the case, or as the variable in the switch
    void
    generate_case_variable(const SwitchCase& c, const SwitchCaseInfo& case_info, const std::string& subject)
    {
        const auto& binding = c.labels[0].binding;
        const auto value = fmt::format("std::get<{}>({})", case_info.labels[0].variant_index, subject);
        if(binding && binding->name != ignored_name)
        {
            out.line(fmt::format("[[maybe_unused]] const auto {} = {};", cpp_name(binding->name), value));
        }
        else if(case_info.narrow_id)
        {
            out.line(fmt::format("[[maybe_unused]] auto& {} = {};", narrow_name(*case_info.narrow_id), value));
        }
    }

    /// C++ can only have ints and enums in a switch, and only compare with constants
    void
    generate_condition_chain(const SwitchStatement& x, const SwitchInfo& info, const Type& type)
    {
        const auto subject = pipeline_name(info.pipeline_id);
        out.begin();
        out.line(fmt::format("[[maybe_unused]] const {}{} {} = {};", type_name(type), type.is_owner() ? "&" : "", subject, generate(*x.subject)));

        const auto generate_condition = [&](const SwitchLabel& label, const SwitchLabelInfo& label_info)
        {
            if(label.kind == SwitchLabelKind::condition) { return generate(*label.value); }
            if(type.kind == TypeKind::onion) { return fmt::format("{}.index() == {}", subject, label_info.variant_index); }
            if(const auto* is_true = std::get_if<bool>(&*label_info.value)) { return (*is_true ? "" : "!") + subject; }
            if(const auto* text = std::get_if<std::string>(&*label_info.value); text != nullptr && text->find('\0') == std::string::npos)
            {
                return fmt::format("{} == {}", subject, c_string_literal(*text));
            }
            return fmt::format("{} == {}", subject, generate_constant(label_info.value.value(), type));
        };

        std::optional<std::string> break_label;
        for(std::size_t index = 0; index < x.cases.size(); index += 1)
        {
            const auto& c = x.cases[index];
            const auto& case_info = info.cases[index];
            const std::string before = index == 0 ? "" : "else ";
            if(c.has_label(SwitchLabelKind::fallback))
            {
                if(index > 0) { out.line("else"); }
            }
            else
            {
                std::vector<std::string> conditions;
                for(std::size_t label = 0; label < c.labels.size(); label += 1)
                {
                    conditions.emplace_back(generate_condition(c.labels[label], case_info.labels[label]));
                }
                out.line(fmt::format("{}if({})", before, fmt::join(conditions, " || ")));
            }

            out.begin();
            generate_case_variable(c, case_info, subject);
            loops.emplace_back(Loop{false, true, true, break_label});
            // there is nothing after the ifs, so a break at the end isn't needed
            const auto& body = c.body;
            const auto has_last_break = body.empty() == false && body.back()->get_type() == StatementType::break_statement
                && code->failed_statements.contains(body.back()->uid.value) == false;
            generate_statements(has_last_break ? std::vector(body.begin(), body.end() - 1) : body);
            break_label = loops.back().break_label;
            loops.pop_back();
            out.end();
        }
        if(x.cases.empty() || x.cases.back().has_label(SwitchLabelKind::fallback) == false)
        {
            out.line(x.cases.empty() ? "" : "else");
            out.begin();
            out.line("std::abort();");
            out.end();
        }
        if(break_label)
        {
            out.line(fmt::format("{}:;", *break_label));
        }
        out.end();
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

        auto value = x.accept(this);
        if(code->range_checks.contains(x.uid.value))
        {
            value = generate_range_check(code->expression_types.at(x.uid.value), value, x.offset);
        }
        if(code->copied_arguments.contains(x.uid.value))
        {
            value = fmt::format("{}({})", type_name(code->expression_types.at(x.uid.value)), value);
        }
        if(const auto decay = code->decays.find(x.uid.value); decay != code->decays.end())
        {
            value = dangling == DanglingPointers::stop ? fmt::format("{}({})", type_name(decay->second), value) : value + ".get()";
            if(code->interfaces.contains(x.uid.value) == false) { return value; }
        }
        if(const auto conversion = code->interfaces.find(x.uid.value); conversion != code->interfaces.end())
        {
            return fmt::format("{}({}, {}::{}())", type_name(conversion->second.type), value, namespace_name(name), find_table(conversion->second));
        }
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

    /// The code for what a pointer points to
    std::string
    generate_pointee(const Expression& pointer)
    {
        const auto value = generate(pointer);
        const auto is_interface = code->expression_types.at(pointer.uid.value).pointer->type.is_interface();
        if(dangling == DanglingPointers::ignore)
        {
            if(is_interface) { return fmt::format("{}::cz_use_interface({})", namespace_name(name), value); }
            return fmt::format("(*{})", value);
        }
        const auto& offset = pointer.offset;
        const auto source = offset.source->source.substr(offset.start, offset.end - offset.start);
        const auto message = describe_error(offset, fmt::format("What '{}' points to doesn't exist any more", source));
        return fmt::format("{}::{}({}, {})", namespace_name(name), is_interface ? "cz_use_interface" : "cz_use", value, c_string_literal(message));
    }

    /// Does a new variable with the value own something?
    bool
    is_owner(const Expression& expression) const
    {
        return code->decays.contains(expression.uid.value) == false && code->expression_types.at(expression.uid.value).is_owner();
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
        case ExpressionType::null_expression:
        case ExpressionType::undefined_expression:
        case ExpressionType::embed_expression:
        case ExpressionType::variable_expression:
        case ExpressionType::variantname_expression:
        case ExpressionType::type_expression:
        case ExpressionType::values_expression:
            return false;
        case ExpressionType::generatedindex_expression:
        case ExpressionType::generatedvalues_expression:
            return true;
        case ExpressionType::lambda_expression:
            {
                const auto& captures = code->lambdas.at(expression.uid.value).captures;
                return std::any_of(captures.begin(), captures.end(), [this](const CaptureInfo& x) { return has_effect(*x.declaration->value); });
            }
        case ExpressionType::placeholder_expression:
            return code->moved_placeholders.contains(expression.uid.value);
        case ExpressionType::move_expression:
            return true;
        case ExpressionType::dereference_expression:
            return has_effect(*static_cast<const DereferenceExpression&>(expression).value);
        case ExpressionType::grouping_expression:
            return has_effect(*static_cast<const GroupingExpression&>(expression).expression);
        case ExpressionType::as_expression:
            return has_effect(*static_cast<const AsExpression&>(expression).value);
        case ExpressionType::unary_expression:
            return has_effect(*static_cast<const UnaryExpression&>(expression).right);
        case ExpressionType::index_expression:
            {
                const auto& x = static_cast<const IndexExpression&>(expression);
                return (code->collections.contains(x.uid.value) == false && has_effect(*x.object))
                    || std::any_of(x.values.begin(), x.values.end(), [this](const auto& value) { return has_effect(*value); });
            }
        case ExpressionType::dictionary_expression:
            {
                const auto& entries = static_cast<const DictionaryExpression&>(expression).entries;
                return std::any_of(entries.begin(), entries.end(), [this](const DictionaryEntry& entry) { return has_effect(*entry.key) || has_effect(*entry.value); });
            }
        case ExpressionType::format_expression:
            {
                const auto& values = static_cast<const FormatExpression&>(expression).values;
                return std::any_of(values.begin(), values.end(), [this](const FormatValue& x)
                {
                    return has_effect(*x.value) || std::any_of(x.format_values.begin(), x.format_values.end(), [this](const auto& value) { return has_effect(*value); });
                });
            }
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
        case ExpressionType::nullish_expression:
            {
                const auto& x = static_cast<const NullishExpression&>(expression);
                return has_effect(*x.left) || has_effect(*x.right);
            }
        case ExpressionType::safeaccess_expression:
            {
                const auto& x = static_cast<const SafeAccessExpression&>(expression);
                return has_effect(*x.object) || has_effect(*x.rest);
            }
        case ExpressionType::nullishvalue_expression:
            return code->moved_nullish.contains(expression.uid.value);
        case ExpressionType::present_expression:
            return has_effect(find_present(static_cast<const PresentExpression&>(expression)));
        case ExpressionType::switch_expression:
            {
                const auto& body = *static_cast<const SwitchExpression&>(expression).body;
                return has_effect(*body.subject) || std::any_of(body.cases.begin(), body.cases.end(), [this](const SwitchCase& c)
                {
                    const auto is_condition = [this](const SwitchLabel& label) { return label.kind == SwitchLabelKind::condition && has_effect(*label.value); };
                    return std::any_of(c.labels.begin(), c.labels.end(), is_condition) || std::any_of(c.body.begin(), c.body.end(), [this](const auto& statement)
                    {
                        // a return can only be in a switch that isn't evaluated together with something else
                        return statement->get_type() == StatementType::casevalue_statement && code->failed_statements.contains(statement->uid.value) == false
                            && has_effect(*static_cast<const CaseValueStatement&>(*statement).value);
                    });
                });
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
                const auto& called = *code->calls.at(x.uid.value);
                // a func can also call a function that changes something
                const auto has_function = std::any_of(called.parameters.begin(), called.parameters.end(), [](const ParameterInfo& parameter) { return parameter.type.has_function(); });
                return called.declaration->kind == FunctionKind::proc || has_function || has_effect(*x.callee) || is_any_argument(x.arguments);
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
            case ExpressionType::null_expression:
            case ExpressionType::undefined_expression:
            case ExpressionType::embed_expression:
                return true;
            case ExpressionType::dereference_expression:
                x = static_cast<const DereferenceExpression*>(x)->value.get();
                break;
            case ExpressionType::variable_expression:
            case ExpressionType::placeholder_expression:
                return code->moved_placeholders.contains(x->uid.value) == false && code->changed_after.contains(expression.uid.value) == false;
            case ExpressionType::nullishvalue_expression:
                return code->moved_nullish.contains(x->uid.value) == false && code->changed_after.contains(expression.uid.value) == false;
            case ExpressionType::present_expression:
                x = &find_present(*static_cast<const PresentExpression*>(x));
                break;
            case ExpressionType::grouping_expression:
                x = static_cast<const GroupingExpression*>(x)->expression.get();
                break;
            case ExpressionType::as_expression:
                x = static_cast<const AsExpression*>(x)->value.get();
                if(code->decays.contains(x->uid.value))
                {
                    return false;
                }
                break;
            case ExpressionType::getproperty_expression:
                x = static_cast<const GetPropertyExpression*>(x)->object.get();
                break;
            default:
                return false;
            }
        }
    }

    /// Is it something that still is in a #array or #dictionary, or a part of it?
    bool
    is_in_collection(const Expression& expression) const
    {
        const auto* x = &expression;
        while(true)
        {
            switch(x->get_type())
            {
            case ExpressionType::grouping_expression: x = static_cast<const GroupingExpression*>(x)->expression.get(); break;
            case ExpressionType::as_expression: x = static_cast<const AsExpression*>(x)->value.get(); break;
            case ExpressionType::getproperty_expression: x = static_cast<const GetPropertyExpression*>(x)->object.get(); break;
            case ExpressionType::dereference_expression: x = static_cast<const DereferenceExpression*>(x)->value.get(); break;
            case ExpressionType::index_expression:
                if(code->collections.contains(x->uid.value)) { return false; }
                x = static_cast<const IndexExpression*>(x)->get.get();
                break;
            case ExpressionType::nullishvalue_expression: x = &skip_to_rest(*static_cast<const NullishValueExpression*>(x)->object); break;
            case ExpressionType::present_expression: x = &find_present(*static_cast<const PresentExpression*>(x)); break;
            case ExpressionType::call_expression: return code->calls.at(x->uid.value)->is_returning_reference();
            default: return false;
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
            // it can't be copied, but then it isn't changed by the other values
            const auto is_reference = is_owner(*value) && is_in_collection(*value);
            const auto is_moved = is_owner(*value) && is_reference == false;
            declarations += fmt::format("{}auto{} {} = {}; ", is_moved ? "" : "const ", is_reference ? "&" : "", evaluated_name, generate(*value));
            evaluated.insert({value->uid.value, is_moved ? fmt::format("std::move({})", evaluated_name) : evaluated_name});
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
        for(const auto& [value, other]: {std::pair{x.left.get(), x.right.get()}, std::pair{x.right.get(), x.left.get()}})
        {
            if(other->get_type() == ExpressionType::null_expression && dangling == DanglingPointers::stop && code->expression_types.at(value->uid.value).is_view())
            {
                return fmt::format("({}{}::cz_is_null({}))", x.op == TokenType::EQUAL_EQUAL ? "" : "!", namespace_name(name), generate(*value));
            }
        }
        const auto is_view = [this](const Expression& value)
        {
            return code->decays.contains(value.uid.value) || code->expression_types.at(value.uid.value).is_view();
        };
        const auto is_same_test = dangling == DanglingPointers::stop && (x.op == TokenType::EQUAL_EQUAL || x.op == TokenType::BANG_EQUAL)
            && is_view(*x.left) && is_view(*x.right);
        return generate_in_order({x.left.get(), x.right.get()}, [&]()
        {
            if(is_same_test)
            {
                return fmt::format("({}{}::cz_is_same({}, {}))", x.op == TokenType::EQUAL_EQUAL ? "" : "!", namespace_name(name), generate(*x.left), generate(*x.right));
            }
            const auto type = code->expression_types.at(x.uid.value);
            const auto left_type = code->expression_types.at(x.left->uid.value);
            const auto right_type = code->expression_types.at(x.right->uid.value);
            const auto left = generate(*x.left);
            const auto right = generate(*x.right);
            if(type.is_number())
            {
                if(auto calculation = generate_calculation(type, left, left_type, x.op, right, right_type)) { return std::move(*calculation); }
            }
            if(x.op == TokenType::SLASH && left_type.is_float() == false)
            {
                // a f32 has no room for all ints, so this is only rounded once
                const auto scale = left_type.is_fixed() && right_type.is_fixed() == false ? fmt::format(" / {}.0", left_type.rules()->steps) : "";
                const auto division = fmt::format("static_cast<double>({}) / static_cast<double>({}){}", left, right, scale);
                return type.kind == TypeKind::f64 ? fmt::format("({})", division) : fmt::format("static_cast<{}>({})", type_name(type), division);
            }
            return fmt::format("({} {} {})", left, cpp_operator(x.op), right);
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
            const auto& literal = static_cast<const LiteralExpression&>(*x.right).value;
            const auto* value = std::get_if<u64>(&literal);
            const auto type = code->expression_types.at(x.uid.value);
            if(type.is_fixed()) { return generate_constant(fixed_from_literal(literal, true, *type.rules()).value_or(Integer{}), type); }
            if(value != nullptr && type.is_int() && *value > max_int(type.kind))
            {
                return fmt::format("std::numeric_limits<{}>::min()", type_name(type));
            }
            if(value != nullptr && (is_small_int(type) || type.is_unsigned()))
            {
                return generate_constant(Integer{*value, true}, type);
            }
        }
        const auto type = code->expression_types.at(x.uid.value);
        if(const auto* rules = type.rules(); x.op == TokenType::MINUS && rules != nullptr && rules->has_range() && type.is_float() == false)
        {
            const auto value = has_wider_type(type) ? fmt::format("static_cast<std::int64_t>({})", generate(*x.right)) : generate(*x.right);
            return rules->modulus > 0 ? fmt::format("{}::cz_mod<{}>(-{}, {})", namespace_name(name), type_name(type), value, rules->modulus) : fmt::format("(-{})", value);
        }
        if(is_small_int(type.underlying()))
        {
            return fmt::format("{}::cz_wrap<{}>(-{})", namespace_name(name), type_name(type), generate(*x.right));
        }

        return fmt::format("({}{})", tokentype_to_string(x.op), generate(*x.right));
    }

    std::string
    on_as_expression(const AsExpression& x) override
    {
        const auto& type = code->expression_types.at(x.uid.value);
        const auto& value_type = code->expression_types.at(x.value->uid.value);
        auto value = generate(*x.value);
        if(value_type.kind == TypeKind::enumeration && type.kind != TypeKind::enumeration)
        {
            value = fmt::format("static_cast<{}>({})", type_name(type), value);
        }
        const auto from = steps_in_one(value_type);
        const auto to = steps_in_one(type);
        if(from != to && type.is_number())
        {
            const auto source = x.offset.source->source.substr(x.offset.start, x.offset.end - x.offset.start);
            const auto message = describe_error(x.offset, fmt::format("The value of '{}' doesn't fit in {}", source, type.to_string()));
            return fmt::format("{}::cz_fixed_convert<{}>({}, {}u, {}u, {})", namespace_name(name), type_name(type), value, from, to, c_string_literal(message));
        }
        // other strong typedefs only exist in the checker
        return value;
    }

    std::string
    on_literal_expression(const LiteralExpression& x) override
    {
        if(const auto* b = std::get_if<bool>(&x.value)) { return *b ? "true" : "false"; }
        if(const auto* s = std::get_if<std::string>(&x.value)) { return string_literal(*s); }

        const auto kind = code->expression_types.at(x.uid.value).kind;
        if(kind == TypeKind::fixed)
        {
            const auto& type = code->expression_types.at(x.uid.value);
            return generate_constant(fixed_from_literal(x.value, false, *type.rules()).value_or(Integer{}), type);
        }
        if(const auto* f = std::get_if<double>(&x.value)) { return float_literal(*f, kind); }

        const auto i = std::get<u64>(x.value);
        switch(kind)
        {
        case TypeKind::i32: return fmt::format("{}", i);
        case TypeKind::f32: case TypeKind::f64: return float_literal(static_cast<double>(i), kind);
        default: return generate_constant(Integer{i, false}, code->expression_types.at(x.uid.value));
        }
    }

    static std::string
    embedded_name(const EmbeddedFile& file, bool is_bytes)
    {
        return fmt::format("cz_embedded_{}_{}", file.id, is_bytes ? "bytes" : "text");
    }

    std::string
    on_embed_expression(const EmbedExpression& x) override
    {
        // the code can be in another module than the file if it is from a macro, a default value or something generic
        const auto found = code->collections.find(x.uid.value);
        const auto call = fmt::format("{}::{}()", namespace_name(x.file->module_name), embedded_name(*x.file, found != code->collections.end()));
        if(found == code->collections.end()) { return call; }
        const auto& structure = *found->second;
        const auto type = type_name(type_from_struct(&structure));
        if(structure.collection->error) { return type + "{}"; }
        return fmt::format
        (
            "[]() {{ const auto cz_bytes = {}; return {}{{{}(cz_bytes.begin(), cz_bytes.end())}}; }}()",
            call, type, storage_name(structure)
        );
    }

    /// Call a function for each embedded file in this module that the program uses
    template<typename F>
    void
    for_each_embedded(const F& on_file) const
    {
        std::set<std::size_t> done;
        for(const auto& file: module.module->embedded)
        {
            const auto found = embedded.find(file->content.get());
            if(found == embedded.end() || done.insert(file->id).second == false) { continue; }
            if(found->second.is_text) { on_file(*file, false); }
            if(found->second.is_bytes) { on_file(*file, true); }
        }
    }

    /// A function that returns everything in the file. It is a function since the consts in headers use it before other variables have a value.
    void
    generate_embedded(const EmbeddedFile& file, bool is_bytes)
    {
        const auto content = is_bytes ? *file.content : *text_from_bytes(*file.content);
        // msvc has a limit for how long a string can be, and it is a lot slower with a number for each byte
        constexpr std::size_t part_size = 4000;
        out.line();
        out.line(fmt::format("// {}", c_string_literal(file.name)));
        out.line("std::string");
        out.line(fmt::format("{}()", embedded_name(file, is_bytes)));
        out.begin();
        if(content.empty()) { out.line("return {};"); }
        else
        {
            out.line("static const char* const parts[] =");
            out.begin();
            for(std::size_t index = 0; index < content.size(); index += part_size) { out.line(c_string_literal(content.substr(index, part_size)) + ","); }
            out.end(";");
            out.line("std::string ret;");
            out.line(fmt::format("ret.reserve({});", content.size()));
            out.line(fmt::format("for(const char* part: parts) {{ ret.append(part, {0} - ret.size() < {1} ? {0} - ret.size() : {1}); }}", content.size(), part_size));
            out.line("return ret;");
        }
        out.end();
    }

    std::string
    on_undefined_expression(const UndefinedExpression& x) override
    {
        return fmt::format("{}::cz_undefined<{}>()", namespace_name(name), type_name(code->expression_types.at(x.uid.value)));
    }

    std::string
    on_generatedindex_expression(const GeneratedIndexExpression& x) override
    {
        std::vector<std::string> values;
        for(const auto& value: x.values)
        {
            const auto source = value.source->source.substr(value.start, value.end - value.start);
            values.emplace_back(c_string_literal(fmt::format("{} from #generate at {}", source, location_to_string(value))));
        }
        return fmt::format("cz_test::generate({{{}}})", fmt::join(values, ", "));
    }

    std::string
    on_generatedvalues_expression(const GeneratedValuesExpression& x) override
    {
        const auto target = fmt::format("cz_values_{}", next_value_id++);
        const auto type = fmt::format("std::vector<{}>", type_name(code->expression_types.at(x.uid.value)));
        auto old_out = std::exchange(out, Output{{}, out.indent});
        generated_targets.emplace_back(target);
        out.begin();
        out.line(fmt::format("{} {};", type, target));
        if(generate_statements(x.statements)) { out.line(fmt::format("return {};", target)); }
        out.end(fmt::format("(), {})", c_string_literal(location_to_string(x.offset))));
        generated_targets.pop_back();
        auto body = std::exchange(out, std::move(old_out)).text;
        body.pop_back(); // the last line continues after this
        return fmt::format("cz_test::generate_values([&]() -> {}\n{}", type, body);
    }

    void
    on_addgenerated_statement(const AddGeneratedStatement& x) override
    {
        out.line(fmt::format("{}.push_back({});", generated_targets.back(), generate(*x.value)));
    }

    std::string
    on_null_expression(const NullExpression& x) override
    {
        const auto type = code->expression_types.find(x.uid.value);
        if(dangling == DanglingPointers::stop && type != code->expression_types.end() && type->second.is_view())
        {
            return type_name(type->second) + "{}";
        }
        return "nullptr";
    }

    std::string
    on_move_expression(const MoveExpression& x) override
    {
        const auto value = generate(*x.value);
        return code->expression_types.at(x.uid.value).is_owner() ? fmt::format("std::move({})", value) : value;
    }

    std::string
    on_dereference_expression(const DereferenceExpression& x) override
    {
        return generate_pointee(*x.value);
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
        // Something that owns can't be copied, but then the checker knows that the variable isn't changed.
        const auto type = code->expression_types.at(x.left->uid.value);
        const auto is_borrowing = code->borrowing_pipelines.contains(x.uid.value);
        const auto is_moved = type.is_owner() && is_borrowing == false;
        return fmt::format
        (
            "{}({}{}{} {}) -> {} {{ return {}; }}({})",
            capture, is_moved ? "" : "const ", type_name(type), is_borrowing ? "&" : "", pipeline_name(code->pipelines.at(x.uid.value)),
            type_name(code->expression_types.at(x.uid.value)), right, left
        );
    }

    /// The value, or for a struct the call to get
    const Expression&
    find_present(const PresentExpression& x) const
    {
        const auto& object = *static_cast<const NullishValueExpression&>(*x.value).object;
        return code->nullish_tests.at(object.uid.value) == NullishTest::structure ? *x.get : *x.value;
    }

    /// Evaluates the value once, and runs the code if there is something in it
    std::string
    generate_if_not_missing(const Expression& object, const Expression& value, const Expression& has, const std::string& inside)
    {
        const auto variable = nullish_name(object);
        const auto type = code->expression_types.at(value.uid.value);
        // something that owns can't be copied, and a function in a struct doesn't change it
        const auto* const keyword = type.is_view() ? "const auto" : "auto&&";
        auto ret = fmt::format("{} {} = {}; ", keyword, variable, generate(value));
        switch(code->nullish_tests.at(object.uid.value))
        {
        case NullishTest::none: return ret + inside;
        case NullishTest::structure: return ret + fmt::format("if({}) {{ {} }}", generate(has), inside);
        case NullishTest::pointer:
            {
                const auto is_using_function = dangling == DanglingPointers::stop && type.is_view();
                const auto test = is_using_function ? fmt::format("!{}::cz_is_null({})", namespace_name(name), variable) : fmt::format("{} != nullptr", variable);
                return ret + fmt::format("if({}) {{ {} }}", test, inside);
            }
        }
        assert(false && "unhandled test");
        return ret;
    }

    /// In `a?.b?.c` the code is for c, and it only runs if nothing is missing before it
    std::string
    generate_if_present(const Expression& expression, const std::function<std::string(const Expression&)>& generate_inside)
    {
        const auto& value = skip_grouping(expression);
        if(value.get_type() != ExpressionType::safeaccess_expression)
        {
            return generate_inside(expression);
        }
        const auto& x = static_cast<const SafeAccessExpression&>(value);
        return generate_if_not_missing(*x.object, *x.object, *x.has, generate_if_present(*x.rest, generate_inside));
    }

    /// A function that is called directly, unless it already is evaluated by evaluate_switch
    std::string
    on_switch_expression(const SwitchExpression& x) override
    {
        if(const auto found = stored_switches.find(x.uid.value); found != stored_switches.end())
        {
            return found->second;
        }
        auto old_out = std::exchange(out, Output{{}, out.indent});
        case_targets.emplace_back(std::nullopt);
        out.begin();
        on_switch_statement(*x.body);
        out.end("()");
        case_targets.pop_back();
        auto body = std::exchange(out, std::move(old_out)).text;
        body.pop_back(); // the last line continues after this
        return fmt::format("[&]() -> {}\n{}", type_name(code->expression_types.at(x.uid.value)), body);
    }

    /// A function in C++ can't return from the function around it, so a switch with a return has to be a statement before the value is used.
    void
    evaluate_switch(const Expression& value)
    {
        const auto* const x = find_switch_with_return(value);
        if(x == nullptr)
        {
            return;
        }
        const auto type = code->expression_types.at(x->uid.value);
        const auto target = value_name(next_value_id++);
        out.line(fmt::format("std::optional<{}> {};", type_name(type), target));
        case_targets.emplace_back(target);
        on_switch_statement(*x->body);
        case_targets.pop_back();
        stored_switches.insert_or_assign(x->uid.value, type.is_owner() ? fmt::format("std::move(*{})", target) : fmt::format("(*{})", target));
    }

    void
    on_casevalue_statement(const CaseValueStatement& x) override
    {
        evaluate_switch(*x.value);
        const auto& target = case_targets.back();
        if(target.has_value() == false)
        {
            out.line(fmt::format("return {};", generate(*x.value)));
            return;
        }
        out.line(fmt::format("{}.emplace({});", *target, generate(*x.value)));
        if(loops.back().is_condition_chain == false)
        {
            out.line("break;");
        }
    }

    std::string
    on_nullish_expression(const NullishExpression& x) override
    {
        const auto code_if_present = generate_if_present(*x.left, [&](const Expression& value)
        {
            return generate_if_not_missing(*x.left, value, *x.has, fmt::format("return {};", generate(*x.present)));
        });
        return fmt::format("[&]() -> {} {{ {} return {}; }}()", type_name(code->expression_types.at(x.uid.value)), code_if_present, generate(*x.right));
    }

    std::string
    on_safeaccess_expression(const SafeAccessExpression& x) override
    {
        const auto type = code->expression_types.at(x.uid.value);
        const auto rest = generate(*x.rest);
        const auto is_returning = type.kind != TypeKind::nothing;
        const auto code_if_present = generate_if_not_missing(*x.object, *x.object, *x.has, fmt::format("{}{};", is_returning ? "return " : "", rest));
        return fmt::format("[&]() -> {} {{ {}{} }}()", type_name(type), code_if_present, is_returning ? " return {};" : "");
    }

    std::string
    on_nullishvalue_expression(const NullishValueExpression& x) override
    {
        const auto variable = nullish_name(*x.object);
        return code->moved_nullish.contains(x.uid.value) ? fmt::format("std::move({})", variable) : variable;
    }

    std::string
    on_present_expression(const PresentExpression& x) override
    {
        return generate(find_present(x));
    }

    std::string
    on_variantname_expression(const VariantNameExpression& x) override
    {
        // the ones for a variant are only used in a comparison
        return generate_constant(code->enum_values.at(x.uid.value), code->expression_types.at(x.uid.value));
    }

    std::string
    on_placeholder_expression(const PlaceholderExpression& x) override
    {
        const auto value = pipeline_name(code->pipelines.at(x.uid.value));
        return code->moved_placeholders.contains(x.uid.value) ? fmt::format("std::move({})", value) : value;
    }

    std::string
    on_insert_expression(const InsertExpression&) override
    {
        assert(false && "macros are already expanded");
        return "";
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
        if(code->function_values.contains(x.uid.value)) { return generate_function_value(x); }
        const auto& info = code->variables.at(x.uid.value);
        if(info.constant != nullptr) { return global_name(info.constant->module_name, info.constant->declaration->name); }
        if(info.narrow_id) { return narrow_name(*info.narrow_id); }
        return cpp_name(x.name);
    }

    std::string
    on_getproperty_expression(const GetPropertyExpression& x) override
    {
        if(const auto found = code->enum_values.find(x.uid.value); found != code->enum_values.end())
        {
            return generate_constant(found->second, code->expression_types.at(x.uid.value));
        }
        if(code->function_values.contains(x.uid.value)) { return generate_function_value(x); }
        const auto [object, structure] = generate_object(x);
        if(structure->is_tuple) { return fmt::format("std::get<{}>({})", x.name, object); }
        return object + generate_path(structure->find_path(x.name));
    }

    /// The code for what is before the . and its type
    std::pair<std::string, const StructInfo*>
    generate_object(const GetPropertyExpression& x)
    {
        const auto type = code->expression_types.at(x.object->uid.value);
        const auto is_pointer = type.kind == TypeKind::pointer;
        const auto object = is_pointer ? generate_pointee(*x.object) : generate(*x.object);
        if(const auto access = code->variant_accesses.find(x.uid.value); access != code->variant_accesses.end())
        {
            return {fmt::format("std::get<{}>({})", access->second.variant_index, object), access->second.structure};
        }
        return {object, is_pointer ? type.pointer->type.structure : type.structure};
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

    // --------------------------------------------------------------------------------------------
    // arrays and dictionaries

    /// The values are inside of {}, so C++ evaluates them from left to right
    std::string
    generate_collection(const StructInfo& structure, const std::vector<std::string>& values)
    {
        const auto type = type_name(type_from_struct(&structure));
        const auto& collection = *structure.collection;
        if(values.empty() || collection.error)
        {
            return type + "{}";
        }
        const auto value_type = type_name(collection.value);
        if(collection.value.is_owner())
        {
            // it isn't possible to move something from a initializer list
            const auto array = value_name(next_value_id++);
            const auto item = structure.kind == StructKind::dictionary ? fmt::format("std::pair<{}, {}>", type_name(collection.key), value_type) : value_type;
            return fmt::format
            (
                "[&]() {{ {} {}[] = {{{}}}; return {}{{{}(std::make_move_iterator(std::begin({})), std::make_move_iterator(std::end({})))}}; }}()",
                item, array, fmt::join(values, ", "), type, storage_name(structure), array, array
            );
        }
        const auto stored = structure.kind == StructKind::dictionary ? fmt::format("std::pair<const {}, {}>", type_name(collection.key), value_type) : value_type;
        return fmt::format("{}{{{}(std::initializer_list<{}>{{{}}})}}", type, storage_name(structure), stored, fmt::join(values, ", "));
    }

    std::string
    on_dictionary_expression(const DictionaryExpression& x) override
    {
        const auto& structure = *code->collections.at(x.uid.value);
        std::vector<std::string> values;
        for(const auto& entry: x.entries)
        {
            auto key = generate(*entry.key);
            values.emplace_back(fmt::format("{{{}, {}}}", std::move(key), generate(*entry.value)));
        }
        return generate_collection(structure, values);
    }

    // --------------------------------------------------------------------------------------------
    // f-strings and t-strings

    static std::string
    escape_braces(const std::string& text)
    {
        std::string ret;
        for(const char c: text)
        {
            ret += c;
            if(c == '{' || c == '}') { ret += c; }
        }
        return ret;
    }

    std::string
    on_format_expression(const FormatExpression& x) override
    {
        if(x.is_template)
        {
            return generate_template(x);
        }
        if(x.values.empty())
        {
            return string_literal(x.texts[0]);
        }

        std::vector<const Expression*> values;
        auto format = escape_braces(x.texts[0]);
        for(std::size_t index = 0; index < x.values.size(); index += 1)
        {
            const auto& value = x.values[index];
            values.emplace_back(value.value.get());
            for(const auto& size: value.format_values) { values.emplace_back(size.get()); }
            // it is a string in C++, but should look like the other numbers
            const auto is_aligned = value.format.find_first_of("<>^") != std::string::npos;
            const auto align = value.format.empty() || is_aligned || code->expression_types.at(value.value->uid.value).is_fixed() == false ? "" : ">";
            format += fmt::format("{{{}{}{}}}{}", value.format.empty() ? "" : ":", align, value.format, escape_braces(x.texts[index + 1]));
        }
        return generate_in_order(values, [&]()
        {
            std::vector<std::string> arguments = {c_string_literal(format)};
            for(const auto& value: x.values)
            {
                arguments.emplace_back(generate_formatted(*value.value));
                for(const auto& size: value.format_values)
                {
                    const auto& offset = size->offset;
                    const auto source = offset.source->source.substr(offset.start, offset.end - offset.start);
                    const auto message = describe_error(offset, fmt::format("'{}' needs to be at least 0 and fit in i32", source));
                    arguments.emplace_back(fmt::format("{}::cz_format_size({}, {})", namespace_name(name), generate_size(*size), c_string_literal(message)));
                }
            }
            return fmt::format("::fmt::format({})", fmt::join(arguments, ", "));
        });
    }

    std::string
    generate_formatted(const Expression& value)
    {
        const auto type = code->expression_types.at(value.uid.value);
        return type.is_fixed() ? generate_fixed_as_string(type, generate(value)) : generate(value);
    }

    std::string
    generate_size(const Expression& size)
    {
        // one that is too large is negative instead, and that isn't allowed either
        const auto is_large = code->expression_types.at(size.uid.value).kind == TypeKind::u64;
        return is_large ? fmt::format("static_cast<std::int64_t>({})", generate(size)) : generate(size);
    }

    /// Everything is inside of {}, so C++ evaluates it from left to right
    std::string
    generate_template(const FormatExpression& x)
    {
        const auto type = code->expression_types.at(x.uid.value);
        const auto& fields = type.structure->fields;
        const auto interpolation = fields[1].type.structure->collection->value;
        const auto value_type = interpolation.structure->fields[0].type;
        const auto generate_value = [&](const FormatValue& value)
        {
            const auto variant = value_type.onion->find_variant(std::string{template_variant_name(code->expression_types.at(value.value->uid.value).kind)});
            const auto variant_type = type_name(type_from_struct(value_type.onion->variants[*variant]));
            auto stored = fmt::format("{}(std::in_place_index<{}>, {}{{{}}})", type_name(value_type), *variant, variant_type, generate_formatted(*value.value));

            std::vector<std::string> arguments = {c_string_literal(value.format)};
            for(const auto& part: value.format_values) { arguments.emplace_back(generate(*part)); }
            const auto format = value.format_values.empty() ? string_literal(value.format) : fmt::format("::fmt::format({})", fmt::join(arguments, ", "));
            return fmt::format("{}{{{}, {}, {}}}", type_name(interpolation), stored, string_literal(value.source), format);
        };

        std::vector<std::string> texts;
        for(const auto& text: x.texts) { texts.emplace_back(string_literal(text)); }
        std::vector<std::string> values;
        for(const auto& value: x.values) { values.emplace_back(generate_value(value)); }
        return fmt::format("{}{{{}, {}}}", type_name(type), generate_collection(*fields[0].type.structure, texts), generate_collection(*fields[1].type.structure, values));
    }

    std::string
    on_values_expression(const ValuesExpression& x) override
    {
        const auto& structure = *code->collections.at(x.uid.value);
        std::vector<std::string> values;
        for(const auto& value: code->tested_values.at(x.uid.value))
        {
            values.emplace_back(generate_constant(value, structure.collection->value));
        }
        return generate_collection(structure, values);
    }

    std::string
    generate_constant(const ConstantValue& value, const Type& type) const
    {
        if(const auto* boolean = std::get_if<bool>(&value)) { return *boolean ? "true" : "false"; }
        if(const auto* text = std::get_if<std::string>(&value)) { return string_literal(*text); }

        const auto& number = std::get<Integer>(value);
        if(type.kind != TypeKind::enumeration)
        {
            return fmt::format("{}{{{}}}", type_name(type), generate_int(number));
        }
        const auto* const found = type.enumeration->find_first(number);
        return found != nullptr
            ? fmt::format("{}::{}", type_name(type), cpp_name(found->name))
            : fmt::format("static_cast<{}>({})", type_name(type), generate_int(number));
    }

    std::string
    on_index_expression(const IndexExpression& x) override
    {
        if(const auto found = code->collections.find(x.uid.value); found != code->collections.end())
        {
            std::vector<std::string> values;
            for(const auto& value: x.values)
            {
                values.emplace_back(generate(*value));
            }
            return generate_collection(*found->second, values);
        }

        return generate_in_order({x.object.get(), x.values[0].get()}, [&]()
        {
            // use the index twice, but only evaluate it once
            const auto& index = *x.values[0];
            const auto known = evaluated.find(index.uid.value);
            const auto index_name = known != evaluated.end() ? known->second : value_name(next_value_id++);
            const auto declaration = known != evaluated.end() ? "" : fmt::format("const auto {} = {}; ", index_name, generate(index));
            const auto old = known != evaluated.end() ? std::nullopt : std::optional{evaluated.insert({index.uid.value, index_name}).first};

            const auto& get = static_cast<const CallExpression&>(*x.get);
            const auto& callee = static_cast<const GetPropertyExpression&>(*get.callee);
            const auto [object, structure] = generate_object(callee);
            const auto object_name = value_name(next_value_id++);
            const auto type = code->expression_types.at(x.object->uid.value);
            const auto& function = *code->calls.at(get.uid.value);
            const auto ret = fmt::format
            (
                "[&](){} {{ const auto& {} = {}; {}{} return {}::{}({}{}, {}); }}()",
                function.is_returning_reference() ? fmt::format(" -> const {}&", type_name(function.return_type)) : "", object_name, object, declaration, generate_index_check(x, object_name, structure, index_name),
                namespace_name(function.module_name), function_name(function), object_name, generate_path(structure->find_extended_path(function.structure)), index_name
            );
            if(old)
            {
                evaluated.erase(*old);
            }
            return ret;
        });
    }

    /// Stop the program if there is nothing at the index
    std::string
    generate_index_check(const IndexExpression& x, const std::string& object, const StructInfo* structure, const std::string& index)
    {
        const auto& function = *code->index_checks.at(x.uid.value);
        const auto& offset = x.object->offset;
        const auto source = offset.source->source.substr(offset.start, offset.end - offset.start);
        const auto& index_offset = x.values[0]->offset;
        const auto index_source = index_offset.source->source.substr(index_offset.start, index_offset.end - index_offset.start);
        const auto message = describe_error(x.values[0]->offset, fmt::format("There is nothing at [{}] in '{}'", index_source, source));
        return fmt::format
        (
            "if({}::{}({}{}, {}) == false) {{ {}::cz_missing_index({}); }}",
            namespace_name(function.module_name), function_name(function), object, generate_path(structure->find_extended_path(function.structure)), index,
            namespace_name(name), c_string_literal(message)
        );
    }

    /// `object[index] = value`, first the index and then the value is evaluated.
    void
    generate_index_assign(const AssignStatement& x)
    {
        const auto& target = static_cast<const IndexExpression&>(*x.target);
        const auto& set = static_cast<const CallExpression&>(*x.set);
        out.begin();
        std::vector<u64> added;
        for(const auto& argument: set.arguments)
        {
            const auto id = argument.value->uid.value;
            const auto stored_name = value_name(next_value_id++);
            const auto is_moved = is_owner(*argument.value);
            evaluate_switch(*argument.value);
            out.line(fmt::format("{}auto {} = {};", is_moved ? "" : "const ", stored_name, generate(*argument.value)));
            evaluated.insert_or_assign(id, is_moved ? fmt::format("std::move({})", stored_name) : stored_name);
            added.emplace_back(id);
        }
        if(code->index_checks.contains(target.uid.value) && x.op == TokenType::EQUAL)
        {
            const auto [object, structure] = generate_object(static_cast<const GetPropertyExpression&>(*set.callee));
            out.line(generate_index_check(target, object, structure, evaluated.at(target.values[0]->uid.value)));
        }
        out.line(generate_call(set) + ";");
        out.end();
        for(const auto id: added)
        {
            evaluated.erase(id);
        }
    }

    std::string
    on_structliteral_expression(const StructLiteralExpression& x) override
    {
        if(const auto found = code->collections.find(x.uid.value); found != code->collections.end())
        {
            return generate_collection(*found->second, {});
        }
        const auto* spread = x.spread ? code->expression_types.at(x.spread->uid.value).structure : nullptr;
        const auto* structure = code->struct_literals.at(x.uid.value);
        const auto generate_literal = [&]() { return generate_struct(x, structure, spread); };

        // the only thing that C++ evaluates from left to right is what is inside {}
        auto next_field = structure->fields.begin();
        const auto is_same_order = x.spread == nullptr && std::all_of(x.fields.begin(), x.fields.end(), [&](const FieldInitializer& initializer)
        {
            next_field = std::find_if(next_field, structure->fields.end(), [&](const FieldInfo& field) { return field.is_embedded == false && field.name == initializer.name; });
            return next_field != structure->fields.end();
        });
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

    /// Doesn't work for a field that is undefined
    std::string
    generate_default(const FieldInfo& field)
    {
        assert(field.has_default() && field.is_undefined() == false);

        // the ids could be the same as in this module
        const auto* const old_code = std::exchange(code, field.default_value->code.get());
        auto old_evaluated = std::exchange(evaluated, {});
        auto old_switches = std::exchange(stored_switches, {});
        auto ret = generate(*field.default_value->value);
        stored_switches = std::move(old_switches);
        evaluated = std::move(old_evaluated);
        code = old_code;
        return ret;
    }

    /// The structure is either what the literal creates or something it extends.
    std::string
    generate_struct(const StructLiteralExpression& x, const StructInfo* structure, const StructInfo* spread)
    {
        if(structure == spread)
        {
            return generate_spread(x, structure);
        }

        const auto find_value = [&x](const FieldInfo& field) -> const Expression*
        {
            const auto found = std::find_if(x.fields.begin(), x.fields.end(), [&](const FieldInitializer& initializer) { return initializer.name == field.name; });
            return found != x.fields.end() ? found->value.get() : nullptr;
        };
        const auto is_undefined = [&](const FieldInfo& field) { return field.is_undefined() && find_value(field) == nullptr; };
        if(std::any_of(structure->fields.begin(), structure->fields.end(), is_undefined))
        {
            // {} would set all of the fields. see pipeline for the capture
            const auto variable = spread_name(next_spread_id++);
            const auto type = type_name(type_from_struct(structure));
            const auto capture = can_capture ? "[&]" : "[]";
            const auto could_capture = std::exchange(can_capture, true);
            std::string changes;
            for(const auto& field: structure->fields)
            {
                if(is_undefined(field)) { continue; }
                const auto* const value = find_value(field);
                changes += fmt::format("{}.{} = {}; ", variable, cpp_name(field.name),
                    field.is_embedded ? generate_struct(x, field.type.structure, spread) : value != nullptr ? generate(*value) : generate_default(field));
            }
            can_capture = could_capture;
            return fmt::format("{}() -> {} {{ {} {}; {}return {}; }}()", capture, type, type, variable, changes, variable);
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
            const auto* const value = find_value(field);
            values.emplace_back(value != nullptr ? generate(*value) : generate_default(field));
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
    on_type_expression(const TypeExpression&) override
    {
        assert(false && "isn't a value, and the function is known by the call");
        return "";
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
        if(code->calls.at(x.uid.value)->has_this())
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
        const auto* called = code->calls.at(x.uid.value);
        std::vector<std::string> arguments;
        if(called->has_this())
        {
            // the function could be in a extended struct
            const auto& callee = static_cast<const GetPropertyExpression&>(*x.callee);
            const auto [object, structure] = generate_object(callee);
            const auto value = object + generate_path(structure->find_extended_path(called->structure));
            const auto is_copied = code->copied_arguments.contains(x.callee->uid.value);
            arguments.emplace_back(is_copied ? fmt::format("{}({})", type_name(type_from_struct(called->structure)), value) : value);
        }
        for(const auto& argument: x.arguments)
        {
            arguments.emplace_back(generate(*argument.value));
        }
        const auto name_of_function = called->is_value ? generate(*x.callee) : fmt::format("{}::{}", namespace_name(called->module_name), function_name(*called));
        return fmt::format("{}({})", name_of_function, fmt::join(arguments, ", "));
    }

    /// The cast selects the right one, since the names in C++ can be the same if the number of arguments isn't
    std::string
    generate_function_value(const Expression& x)
    {
        const auto& value = *code->function_values.at(x.uid.value);
        const auto type = type_name(code->expression_types.at(x.uid.value));
        const std::string start = "std::function<";
        const auto signature = type.substr(start.size(), type.size() - start.size() - 1);
        return fmt::format("{}(static_cast<std::add_pointer_t<{}>>(&{}::{}))", type, signature, namespace_name(value.module_name), function_name(value));
    }

    std::string
    on_lambda_expression(const LambdaExpression& x) override
    {
        const auto& info = code->lambdas.at(x.uid.value);
        std::vector<std::string> captures;
        for(const auto& capture: info.captures)
        {
            const auto value = generate(*capture.declaration->value);
            const auto kind = capture.declaration->kind;
            captures.emplace_back(fmt::format
            (
                "{}{} = {}", kind == CaptureKind::copy ? "" : "&", cpp_name(capture.declaration->name),
                kind == CaptureKind::reference ? fmt::format("std::as_const({})", value) : value
            ));
        }
        std::vector<std::string> parameters;
        for(const auto& parameter: info.function->parameters)
        {
            const auto type = parameter_type(type_name(parameter.type), parameter.type, parameter.is_mutable, parameter.is_moved);
            parameters.emplace_back(fmt::format("[[maybe_unused]] {}{}", type, parameter.name == ignored_name ? "" : " " + cpp_name(parameter.name)));
        }
        const auto head = fmt::format
        (
            "{}([{}]({}) -> {}", type_name(code->expression_types.at(x.uid.value)), fmt::join(captures, ", "), fmt::join(parameters, ", "), type_name(info.function->return_type)
        );

        // everything about the current position in the function is different inside of it
        auto old_out = std::exchange(out, Output{{}, out.indent});
        const auto* const old_code = std::exchange(code, &info.function->code);
        const auto* const old_function = std::exchange(current_function, info.function.get());
        const auto old_loops = std::exchange(loops, {});
        auto old_evaluated = std::exchange(evaluated, {});
        auto old_case_targets = std::exchange(case_targets, {});
        auto old_stored_switches = std::exchange(stored_switches, {});
        const auto could_capture = std::exchange(can_capture, true);
        out.begin();
        generate_statements(*info.function->declaration->body);
        if(info.function->missing_return) { generate_error(*info.function->missing_return); }
        out.end(")");
        can_capture = could_capture;
        stored_switches = std::move(old_stored_switches);
        case_targets = std::move(old_case_targets);
        evaluated = std::move(old_evaluated);
        loops = old_loops;
        current_function = old_function;
        code = old_code;
        auto body = std::exchange(out, std::move(old_out)).text;
        body.pop_back(); // the last line continues after this
        return fmt::format("{}\n{}", head, body);
    }
};


/// The function in the random module, if it is used
std::string
find_set_seed(const CheckedProgram& program)
{
    for(const auto& checked: program.modules)
    {
        if(checked->module->name != random_module_name) { continue; }
        for(const auto& function: checked->functions)
        {
            const auto is_ok = function->declaration->name == set_seed_name && function->structure == nullptr && function->return_type.kind == TypeKind::nothing
                && function->parameters.size() == 1 && function->parameters[0].type.kind == TypeKind::i64 && function->parameters[0].is_mutable == false;
            if(is_ok) { return fmt::format("&{}::{}", namespace_name(checked->module->name), function_name(*function)); }
        }
    }
    return "nullptr";
}


/// A file of its own, since the tests can be in modules that don't import each other. The tests in the imported modules are first.
std::string
generate_test_main(const CheckedProgram& program)
{
    std::string includes = fmt::format("#include \"{}\"\n", test_runner_name);
    std::string tests;
    for(const auto& checked: program.modules)
    {
        includes += fmt::format("#include \"{}.hpp\"\n", cpp_module_name(checked->module->name));
        for(const auto& function: checked->functions)
        {
            const auto& test = function->declaration->test_name;
            if(test.has_value() == false) { continue; }
            std::string tags;
            for(const auto& tag: function->declaration->test_tags) { tags += fmt::format("[{}]", tag); }
            tests += fmt::format
            (
                "        {{{}, {}, {}, &{}::{}}},\n", c_string_literal(test->empty() ? "test without a name" : *test), c_string_literal(tags),
                c_string_literal(location_to_string(function->declaration->offset)), namespace_name(checked->module->name), function_name(*function)
            );
        }
    }
    return fmt::format
    (
        "// generated by cz_compiler --tests\n{}\nint main(int argc, char** argv)\n{{\n    return cz_test::run\n    ({{\n{}    }}, {}, argc, argv);\n}}\n",
        includes, tests, find_set_seed(program)
    );
}


}}


namespace cz
{


std::vector<GeneratedFile>
generate_cpp(const CheckedProgram& program, DanglingPointers dangling)
{
    std::vector<GeneratedFile> ret;
    if(program.is_tests)
    {
        ret.emplace_back(GeneratedFile{std::string{test_runner_name}, std::string{get_test_runner()}});
        ret.emplace_back(GeneratedFile{std::string{test_main_name}, generate_test_main(program)});
    }
    for(const auto& module: program.modules)
    {
        const auto is_main = module.get() == program.main_module;
        auto generator = ModuleGenerator{*module, dangling, program.is_tests, program.embedded};
        ret.emplace_back(GeneratedFile{cpp_module_name(module->module->name) + ".hpp", generator.generate_header()});
        ret.emplace_back(GeneratedFile{cpp_module_name(module->module->name) + ".cpp", generator.generate_source(is_main ? &program : nullptr)});
    }
    return ret;
}


}
