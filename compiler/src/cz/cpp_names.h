#pragma once

#include <string>


namespace cz
{

struct FunctionInfo;

/// Replace all characters that can't be in a C++ name, only needed if there are errors.
std::string
encode_name(const std::string& name);

/// Is it a keyword, or something else that can't be used as a name in the generated code?
bool
is_reserved_in_cpp(const std::string& name);

/// Rename names that mean something else in C++, no other generated name starts with cz_user_
std::string
cpp_name(const std::string& name);

/// The name of the function and its arguments, or what the cpp attribute has. It only depends on the function itself.
/// Functions in a struct are regular functions, and those in structs with the same name have different types for `this`.
std::string
function_name(const FunctionInfo& x);

}
