#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

#include "cz/constant.h"
#include "cz/program.h"
#include "cz/type.h"


namespace cz
{

struct CheckListener;
struct ErrorHandler;
struct FunctionInfo;

struct ParameterInfo
{
    std::string name;
    Type type;
    bool is_mutable;
    std::string argument_name; // empty if there is no name
    bool is_moved = false; // the function takes over the value
    bool needs_empty = false; // from [owns_nothing], what it points to can't own something
    std::optional<Offset> kept = std::nullopt; // only for functions, where the value could be stored somewhere so it is used after the call
};

struct CallSite
{
    const FunctionInfo* callee;
    Offset offset;
    std::optional<u64> statement; // where the call is
};

struct ConstInfo
{
    std::string module_name;
    const VarStatement* declaration;
    Type type;
    std::optional<std::string> error; // it has no value
    std::optional<ConstantValue> value = std::nullopt; // if it is a bool, int, string or enum
    bool is_duplicate = false;
};

struct VariableInfo
{
    const ConstInfo* constant; // null for local variables
    std::optional<std::size_t> narrow_id; // set if this refers to a variable narrowed by a case
};

struct SwitchLabelInfo
{
    std::size_t variant_index = 0; // if the subject is a union
    std::optional<ConstantValue> value = std::nullopt; // for other cases with a value
};

struct SwitchCaseInfo
{
    std::vector<SwitchLabelInfo> labels;
    std::optional<std::size_t> narrow_id; // set if the subject is narrowed in this case
};

struct SwitchInfo
{
    std::size_t id;
    std::size_t pipeline_id; // for the $ in the conditions
    std::vector<SwitchCaseInfo> cases;
};

/// A loop over all values in a #array or #dictionary, or in a struct with `size` and `get` or with `next`
struct LoopInfo
{
    const StructInfo* structure;
    bool is_owning; // are the values moved out of the container?
    bool is_reference; // otherwise it is a copy or a new value

    // null for a #array or #dictionary
    const FunctionInfo* size = nullptr;
    const FunctionInfo* get = nullptr; // called on what next returns if there is a next
    Type value = {}; // from get, or what next returns if that is a pointer

    // only if there is no size
    const FunctionInfo* next = nullptr;
    const FunctionInfo* has_value = nullptr; // null if next returns a pointer
};

/// A struct that is used as a union
struct Conversion
{
    const UnionInfo* onion;
    std::size_t variant_index;
};

/// A field in a union, that can be used since it is known what variant the union has
struct VariantAccess
{
    const StructInfo* structure;
    std::size_t variant_index;
};

/// Used instead of the index of a parameter, for what the function returns
constexpr std::size_t returned_value = static_cast<std::size_t>(-1);

/// Something in a argument, that is a union with a variant, a bool with a value or a pointer that is null or not.
struct ResolvedComparison
{
    std::size_t parameter; // index, or returned_value
    std::vector<std::string> path; // from the parameter
    std::size_t value; // index of the variant, or 0 for false and null and 1 for true and not null
    std::size_t value_count; // how many values there are
    bool is_equal;
    std::optional<std::size_t> same_as = std::nullopt; // index of a parameter, then it isn't compared with a value
};

struct ResolvedHint
{
    std::vector<ResolvedComparison> comparisons;
    const FunctionHint* declaration;
};

/// Something that a function without a name captures
struct CaptureInfo
{
    const Capture* declaration;
    Type type;
};

/// A function that is created by a expression
struct LambdaInfo
{
    std::shared_ptr<FunctionInfo> function;
    std::vector<CaptureInfo> captures; // without the names from [=] and [&] that aren't variables
};

/// How to know if there is something in a value that is used with `??` or `?.`
enum class NullishTest
{
    pointer, // it isn't null
    structure, // `has_value()` returns true
    none // it is after a `?.`, and there always is a value if that isn't missing
};

/// What the checker learned about a function, or all consts in a module. The maps are from the id of a expression/statement.
/// Use a pointer to a struct as a pointer to a interface
struct InterfaceConversion
{
    const StructInfo* structure;
    Type type; // the pointer to the interface
    std::vector<const FunctionInfo*> functions; // the ones to call, in the same order as in the interface
};

struct CheckedCode
{
    std::unordered_map<u64, Type> expression_types;
    std::unordered_map<u64, VariableInfo> variables;
    std::unordered_map<u64, const FunctionInfo*> calls;
    std::unordered_map<u64, LambdaInfo> lambdas;
    std::unordered_map<u64, const FunctionInfo*> function_values; // functions with a name that are used as a value
    std::unordered_map<u64, const StructInfo*> struct_literals;
    std::unordered_map<u64, Conversion> conversions;
    std::unordered_map<u64, VariantAccess> variant_accesses; // from a.b, where a is the union
    std::unordered_map<u64, Integer> enum_values; // from `Enum.Name` and `.Name`
    std::unordered_map<u64, std::vector<ConstantValue>> tested_values; // from #values, the type is in collections
    std::unordered_map<u64, std::size_t> variant_tests; // from a == .Variant to the index of the variant

    // Values are always evaluated from left to right. These are variables and fields in a list of values, like arguments,
    // that are changed by a value to the left or to the right.
    std::unordered_set<u64> changed_before;
    std::unordered_set<u64> changed_after;

    // from both the pipeline and its placeholders, to a id that is unique in the module
    std::unordered_map<u64, std::size_t> pipelines;

    // only for values that could own something
    std::unordered_set<u64> borrowing_pipelines; // the value still belongs to a variable
    std::unordered_set<u64> moved_placeholders; // that give the value away

    /// Calculations and #as where the value is checked with NumberRules::has_range while the program runs. The values in a larger
    /// calculation aren't checked, only the result.
    std::unordered_set<u64> range_checks;

    std::unordered_map<u64, NullishTest> nullish_tests; // from the object in a nullish value
    std::unordered_set<u64> moved_nullish; // the nullish values that are given away
    std::unordered_set<u64> struct_assigns; // the `??=` that are for a struct

    /// Owning pointers that are used as a pointer that doesn't own anything, with the new type
    std::unordered_map<u64, Type> decays;

    /// Pointers to a struct that are used as a pointer to a interface, after they have decayed
    std::unordered_map<u64, InterfaceConversion> interfaces;

    /// Arguments that need to be copied since the function could change or free them. For `this` it is the id of the callee.
    std::unordered_set<u64> copied_arguments;

    std::unordered_map<u64, const StructInfo*> collections; // for expressions that create a #array or #dictionary
    std::unordered_map<u64, const FunctionInfo*> index_checks; // for `a[index]`, the function that knows if the index exists

    std::unordered_map<u64, Type> variable_types;
    std::unordered_map<u64, SwitchInfo> switches;
    std::unordered_map<u64, LoopInfo> loops;

    std::unordered_map<u64, std::string> failed_statements; // that have a error, but not in a statement inside of it
};

struct FunctionInfo
{
    std::string module_name;
    const FunctionDeclaration* declaration;
    const StructInfo* structure = nullptr; // set if it is declared in a struct
    std::vector<Type> type_arguments = {}; // only if this is made from a generic function
    std::vector<ParameterInfo> parameters;
    Type return_type;

    // from the cpp attribute
    std::vector<std::string> cpp_includes;
    std::optional<std::string> cpp_code;
    bool is_cpp_pure = false; // a proc in C++ that only changes its arguments, so a func can call it
    std::optional<std::string> cpp_name; // set if it isn't the default name

    std::vector<ResolvedHint> hints;

    std::vector<CallSite> calls;
    CheckedCode code; // a function in a generic type has one for each type it is used with

    // Only if there are errors. The messages are for when the program is running.
    std::optional<std::string> error; // the function can't be called
    std::optional<std::string> missing_return; // the end of the function can be reached
    bool is_duplicate = false; // the name is used by something else

    bool is_value = false; // it isn't known what function this is, only what type it has
    bool is_return_inferred = false; // a lambda without a return type, where it isn't known from how it is used

    /// Is it called on a value? Then the first parameter is `this`.
    bool has_this() const { return structure != nullptr && declaration->is_static == false; }

    /// Values that own something can't be copied, so `get` in a #array or #dictionary returns a reference to them.
    bool is_returning_reference() const;
};

/// The name and the names of the arguments, like `move(_:to:)`. This is what makes a function unique, the types are not a part of it.
std::string
signature_to_string(const FunctionDeclaration& function);

/// The name to use in messages, it has the name of the struct if there is one.
std::string
function_to_string(const FunctionInfo& function);

/// How to call a value with this type, there is only one for each type.
struct FunctionValueInfo : FunctionTypeInfo
{
    explicit FunctionValueInfo(FunctionDeclaration d) : declaration(std::move(d)) {}

    FunctionDeclaration declaration;
    FunctionInfo call;
};

using TypeInfo = std::variant<const StructInfo*, const UnionInfo*>;

/// What the checker learned about a module.
struct CheckedModule
{
    std::shared_ptr<const Module> module;

    std::vector<std::unique_ptr<StructInfo>> structs;
    std::vector<std::unique_ptr<UnionInfo>> unions;
    std::vector<std::unique_ptr<TypedefInfo>> typedefs;
    std::vector<std::unique_ptr<EnumInfo>> enums;
    std::vector<std::unique_ptr<ConstInfo>> consts;
    std::vector<std::unique_ptr<FunctionInfo>> functions;

    std::vector<TypeInfo> sorted_types; // a type is always after the types it contains

    CheckedCode consts_code;
    std::vector<std::string> generic_modules; // modules with the generic types that some types in this module are made from
};

struct CheckedProgram
{
    int errors = 0;
    std::vector<std::unique_ptr<PointerInfo>> pointers; // used by the types in all modules
    std::vector<std::unique_ptr<FunctionValueInfo>> function_types; // the same
    std::vector<std::unique_ptr<StructInfo>> tuples; // the same
    std::vector<std::unique_ptr<CheckedModule>> modules; // same order as in the program
    std::unique_ptr<CheckedModule> placeholders; // generic code that is checked without knowing the types, there is nothing to generate for it
    const CheckedModule* main_module = nullptr; // where the program starts, null if it doesn't need a main function
    const FunctionInfo* main = nullptr;
    std::string main_error; // if main is null

    struct EmbeddedAs
    {
        bool is_text = false;
        bool is_bytes = false;
    };
    std::map<const std::string*, EmbeddedAs> embedded; // from the content of a `EmbeddedFile`, only the ones that are used
    bool is_tests = false; // it runs the tests instead of main
};

/// How to find functions for unnamed calls
struct SuggestionOptions
{
    bool impure = true; // suggest procs that a func can't call, and what to change to make it possible
    bool not_imported = true; // suggest functions that need to be imported
    bool sub_folders = false; // also look for not imported functions in sub folders
    bool narrow_pipelines = true; // use the next step in a pipeline to find out what type is needed
};

/// If there are errors, then everything that is affected by one is marked so the program still can be generated.
/// Unused things are only reported if there are no other errors. Unused variables are errors, the rest are warnings.
/// With a listener, all generic code is checked even if nothing uses it, but errors in that are ignored. Then the main module
/// doesn't need to have a main function either.
CheckedProgram
check_program(const Program& program, ErrorHandler* error_handler, const SuggestionOptions& options = {}, CheckListener* listener = nullptr);

}
