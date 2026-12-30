#include "cz/cpp_names.h"

#include <algorithm>
#include <unordered_set>

#include <fmt/format.h>

#include "cz/checker.h"


namespace cz
{


std::string
encode_name(const std::string& name)
{
    std::string ret;
    for(const char c: name)
    {
        const auto is_ok = ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || ('0' <= c && c <= '9') || c == '_';
        ret += is_ok ? std::string(1, c) : fmt::format("_x{:02x}_", static_cast<unsigned char>(c));
    }
    return ret;
}


std::string
cpp_module_name(const std::string& module_name)
{
    std::string ret;
    for(const char c: module_name)
    {
        const auto is_ok = ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || ('0' <= c && c <= '9');
        ret += c == '/' ? "__" : std::string(1, is_ok ? c : '_');
    }
    return ret;
}


bool
is_reserved_in_cpp(const std::string& name)
{
    static const std::unordered_set<std::string> reserved =
    {
        "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
        "char", "char16_t", "char32_t", "char8_t", "class", "co_await", "co_return", "co_yield", "compl", "concept",
        "const", "const_cast", "consteval", "constexpr", "constinit", "continue", "decltype", "default", "delete",
        "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
        "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
        "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register", "reinterpret_cast",
        "requires", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct",
        "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename",
        "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",

        // not keywords, but the generated code depends on the namespaces
        "std", "fmt",

        // macros
        "assert", "errno", "stdin", "stdout", "stderr", "EOF", "NULL", "INFINITY", "NAN"
    };
    return reserved.contains(name);
}


std::string
cpp_name(const std::string& name)
{
    if(const auto end = name.find(macro_name_separator); end != std::string::npos)
    {
        // from a macro, so it can't be the same as another name
        return fmt::format("cz_macro_{}_{}", encode_name(name.substr(end + 1)), encode_name(name.substr(0, end)));
    }
    // these are errors, but the program could still be generated
    if(name.starts_with("cz_") || name.starts_with("#"))
    {
        return "cz_user_" + encode_name(name);
    }
    return is_reserved_in_cpp(name) ? "cz_" + name : name;
}


/// A name for the type that can be a part of another name
static std::string
name_from_type(const Type& type)
{
    if(type.strong != nullptr)
    {
        // it's the same type as another in C++, and there could be a local type with the same name in another function
        const auto position = type.strong->is_local ? fmt::format("_{}", type.strong->offset.start) : "";
        auto ret = fmt::format("{}_{}{}", cpp_module_name(type.strong->module_name), encode_name(type.strong->name), position);
        for(std::size_t index = 0; index < type.strong->arguments.size(); index += 1)
        {
            ret += (index == 0 ? "_of_" : "_and_") + name_from_type(type.strong->arguments[index]);
        }
        return ret;
    }
    switch(type.kind)
    {
    case TypeKind::pointer:
        return std::string(type.is_nullable() ? "nullable_" : "") + (type.is_view() ? "pointer_" : "owner_") + name_from_type(type.pointer->type);
    case TypeKind::structure:
        {
            const auto& x = *type.structure;
            if(x.is_tuple)
            {
                std::string ret = "tuple";
                for(const auto& argument: x.arguments) { ret += (ret == "tuple" ? "_of_" : "_and_") + name_from_type(argument); }
                return ret;
            }
            const auto scope = x.parent != nullptr ? name_from_type(type_from_union(x.parent)) : cpp_module_name(x.module_name);
            return scope + "_" + encode_name(x.generated_name.empty() ? x.name : x.generated_name);
        }
    case TypeKind::onion:
        return cpp_module_name(type.onion->module_name) + "_" + encode_name(type.onion->generated_name.empty() ? type.onion->name : type.onion->generated_name);
    case TypeKind::enumeration:
        return cpp_module_name(type.enumeration->module_name) + "_" + encode_name(type.enumeration->generated_name.empty() ? type.enumeration->name : type.enumeration->generated_name);
    case TypeKind::function:
        {
            std::string ret = "function";
            for(const auto& x: type.function->parameters)
            {
                ret += (ret == "function" ? "_from_" : "_and_") + std::string{x.is_mutable ? "mut_" : x.is_moved ? "move_" : ""} + name_from_type(x.type);
            }
            return ret + "_to_" + name_from_type(type.function->result);
        }
    default:
        return encode_name(type.to_string());
    }
}


std::string
function_name(const FunctionInfo& x)
{
    if(x.cpp_name)
    {
        return *x.cpp_name;
    }

    const auto& declaration = *x.declaration;
    auto ret = x.structure != nullptr
        ? fmt::format("cz_{}_{}_{}", declaration.is_static ? "static" : "method", encode_name(x.structure->name), encode_name(declaration.name))
        : x.type_arguments.empty() == false ? "cz_generic_" + encode_name(declaration.name)
        : cpp_name(declaration.name);

    // the first arguments usually have no name, and C++ knows the difference if there is another number of arguments
    const auto first = std::find_if(declaration.parameters.begin(), declaration.parameters.end(), [](const ParameterDeclaration& parameter)
    {
        return parameter.argument_name.empty() == false;
    });
    for(auto parameter = first; parameter != declaration.parameters.end(); ++parameter)
    {
        ret += "__" + encode_name(parameter->argument_name);
    }
    if(x.structure != nullptr && declaration.is_static)
    {
        // without a this there could be nothing else that is different
        for(const auto& type: x.structure->arguments) { ret += "__" + name_from_type(type); }
        if(x.structure->is_local()) { ret += "__" + encode_name(x.structure->generated_name); }
    }
    for(const auto& type: x.type_arguments)
    {
        ret += "__" + name_from_type(type);
    }
    return ret;
}


}
