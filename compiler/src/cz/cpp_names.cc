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

        // not keywords, but the generated code depends on the namespace
        "std",

        // macros
        "assert", "errno", "stdin", "stdout", "stderr", "EOF", "NULL", "INFINITY", "NAN"
    };
    return reserved.contains(name);
}


std::string
cpp_name(const std::string& name)
{
    // these are errors, but the program could still be generated
    if(name.starts_with("cz_") || name.starts_with("#"))
    {
        return "cz_user_" + encode_name(name);
    }
    return is_reserved_in_cpp(name) ? "cz_" + name : name;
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
        ? fmt::format("cz_method_{}_{}", encode_name(x.structure->name), encode_name(declaration.name))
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
    return ret;
}


}
