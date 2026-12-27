#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "cz/program.h"


namespace cz
{

struct ErrorHandler;

/// What a name in a #see is
struct DocumentedName
{
    const Module* module;
    std::string name;
    std::string member; // of the type with the name, empty if it is the type (or something else) itself
};

/// Find `name`, `Type.name` or `@name` from a module, also if it is imported. A member of `type_name` is found by only the name.
/// Returns nullopt if there is no such name.
std::optional<DocumentedName>
find_documented(const Program& program, const Module& from, std::string_view type_name, const std::string& name);

/// Is it a link and not a name?
bool
is_link(const std::string& name);

/// Call the function for everything that is declared in the module, except for what is in functions. What is in a type gets the
/// name of the type.
void
for_each_documentation(const Module& module, const std::function<void(const std::string& type_name, const Documentation&)>& on_documentation);

/// Check the names in all documentation, and returns the error count. The text can be anything, and the examples aren't checked.
int
check_documentation(const Program& program, ErrorHandler* error_handler);

/// A program that runs all examples in the module, null if there are no examples. The examples can use everything that is exported
/// from the module without importing it.
std::shared_ptr<Module>
make_example_module(const Module& module);

}
