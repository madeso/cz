#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "cz/program.h"
#include "cz/type.h"


namespace cz
{

struct ErrorHandler;
struct FunctionInfo;

struct ParameterInfo
{
    std::string name;
    Type type;
    bool is_mut;
};

struct CallSite
{
    const FunctionInfo* callee;
    Offset offset;
};

struct FunctionInfo
{
    std::string module_name;
    const FunctionDeclaration* declaration;
    std::vector<ParameterInfo> parameters;
    Type return_type;

    // from the cpp attribute
    std::vector<std::string> cpp_includes;
    std::optional<std::string> cpp_code;

    std::vector<CallSite> calls;
};

struct ConstInfo
{
    std::string module_name;
    const VarStatement* declaration;
    Type type;
};

struct VariableInfo
{
    const ConstInfo* constant; // null for local variables
    std::optional<std::size_t> narrow_id; // set if this refers to a variable narrowed by a case
};

struct SwitchCaseInfo
{
    std::size_t variant_index;
    std::optional<std::size_t> narrow_id; // set if the subject is narrowed in this case
};

struct SwitchInfo
{
    std::size_t id;
    std::vector<SwitchCaseInfo> cases;
};

/// A struct that is used as a union
struct Conversion
{
    const UnionInfo* onion;
    std::size_t variant_index;
};

using TypeInfo = std::variant<const StructInfo*, const UnionInfo*>;

/// What the checker learned about a module. The maps are from the id of a expression/statement.
struct CheckedModule
{
    std::shared_ptr<const Module> module;

    std::vector<std::unique_ptr<StructInfo>> structs;
    std::vector<std::unique_ptr<UnionInfo>> unions;
    std::vector<std::unique_ptr<ConstInfo>> consts;
    std::vector<std::unique_ptr<FunctionInfo>> functions;

    std::vector<TypeInfo> sorted_types; // a type is always after the types it contains

    std::unordered_map<u64, Type> expression_types;
    std::unordered_map<u64, VariableInfo> variables;
    std::unordered_map<u64, const FunctionInfo*> calls;
    std::unordered_map<u64, const StructInfo*> struct_literals;
    std::unordered_map<u64, Conversion> conversions;

    // from both the pipeline and its placeholders, to a id that is unique in the module
    std::unordered_map<u64, std::size_t> pipelines;

    std::unordered_map<u64, Type> variable_types;
    std::unordered_map<u64, SwitchInfo> switches;
};

struct CheckedProgram
{
    int errors = 0;
    std::vector<std::unique_ptr<CheckedModule>> modules; // same order as in the program
    const FunctionInfo* main = nullptr;
};

/// How to find functions for unnamed calls
struct SuggestionOptions
{
    bool impure = true; // suggest procs that a func can't call, and what to change to make it possible
    bool not_imported = true; // suggest functions that need to be imported
    bool sub_folders = false; // also look for not imported functions in sub folders
    bool narrow_pipelines = true; // use the next step in a pipeline to find out what type is needed
};

/// Unused things are reported as warnings, but only if there are no errors.
CheckedProgram
check_program(const Program& program, ErrorHandler* error_handler, const SuggestionOptions& options = {});

}
