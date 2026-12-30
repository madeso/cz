#pragma once

// Calls to functions that aren't decided yet: `.(a, b)` and `.name(a, b)`

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cz/checker.h"


namespace cz
{

enum class LiteralNumber
{
    none, only_ints, has_float
};

struct UnnamedArgument
{
    Type type;
    LiteralNumber literal; // a literal can be used as more than one type
    bool is_mutable;
    std::string text; // the argument in the source
    std::string name; // suggested parameter name, or empty
    std::string argument_name; // from `name: value`, or empty
};

struct UnnamedCall
{
    std::string name; // empty if only a dot is used
    Offset offset;
    const FunctionInfo* caller;
    std::vector<UnnamedArgument> arguments;
    bool is_value_used;
    std::vector<Type> expected; // the result needs to work as all of these
};

struct UnnamedCallsInModule
{
    const Module* module;
    std::vector<UnnamedCall> calls;
    std::unordered_map<const FunctionInfo*, std::string> usable; // declared or imported, and what it or the struct it is in is called there
};

/// Everything that is searched for suggestions
struct SearchArea
{
    std::vector<const CheckedModule*> modules;
    std::unordered_set<const FunctionInfo*> impure;
};

/// Report a error for each unnamed function, with notes about the functions that could be used instead.
/// Returns the number of errors.
int
report_unnamed_calls
(
    const UnnamedCallsInModule& unnamed,
    const SearchArea& area,
    const SuggestionOptions& options,
    ErrorHandler* error_handler
);

}
