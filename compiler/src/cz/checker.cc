#include "cz/checker.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <unordered_set>
#include <utility>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/ast.h"
#include "cz/cpp_names.h"
#include "cz/documentation.h"
#include "cz/errorhandler.h"
#include "cz/format.h"
#include "cz/listener.h"
#include "cz/macros.h"
#include "cz/printhandler.h"
#include "cz/unnamed.h"
#include "cz/source_code.h"


namespace cz { namespace {


struct ModuleChecker;

/// A generic type isn't a type until it has arguments. Then a new type is made, that is checked in the module with the generic type.
struct GenericInfo
{
    std::string name;
    Offset offset;
    ModuleChecker* checker; // for the module it is declared in

    // all except for one are null
    const StructDeclaration* structure;
    const UnionDeclaration* onion;
    const TypedefDeclaration* definition = nullptr;

    std::vector<std::pair<std::vector<Type>, Type>> types = {}; // that are made so far, with their arguments

    /// A typedef that is used while finding out what it is
    struct Resolving
    {
        std::vector<Type> arguments;
        TypedefInfo* info;
        std::size_t count;
    };
    std::vector<std::shared_ptr<Resolving>> resolving = {};

    const std::vector<TypeParameter>&
    parameters() const
    {
        return structure != nullptr ? structure->type_parameters : onion != nullptr ? onion->type_parameters : definition->type_parameters;
    }
};


struct FunctionSymbol
{
    const FunctionInfo* function;
    Offset offset; // where it was declared or imported
};

/// A generic function isn't a function until it has types. Then a new function is made, that is checked in the module with the generic function.
struct GenericFunction
{
    FunctionInfo info; // only has the declaration, for the symbol table
    ModuleChecker* checker; // for the module it is declared in
    std::vector<std::pair<std::vector<Type>, const FunctionInfo*>> functions; // that are made so far, with their types
};


struct TraitInfo
{
    std::string name;
    Offset offset;
    ModuleChecker* checker; // for the module it is declared in
    const TraitDeclaration* declaration;
};


/// Several functions with other names. The types of the arguments decide which one a call uses, so nothing is generated for it.
struct OverloadInfo
{
    std::string name;
    Offset offset;
    const OverloadDeclaration* declaration;
    std::vector<const FunctionInfo*> functions = {}; // also the ones that are from another overload
};

/// Functions with the same name, but with different argument names
using FunctionSymbols = std::vector<FunctionSymbol>;

using Symbol = std::variant<const StructInfo*, const UnionInfo*, const EnumInfo*, const TypedefInfo*, const ConstInfo*, FunctionSymbols, GenericInfo*, const TraitInfo*, const MacroDeclaration*, const OverloadInfo*, const ImportedAll*>; // the last is for the name in `#all : name`

struct SymbolEntry
{
    Symbol symbol;
    Offset offset;
    bool is_from_all = false; // imported with #all, so it is replaced by anything else with the same name
    std::string module_name = {}; // only if it is from #all
    std::string other_module = {}; // if there is something else with the same name in another #all, then neither of them can be used
};

using SymbolTable = std::map<std::string, SymbolEntry>;

const SymbolEntry*
find_entry(const SymbolTable& table, const std::string& name)
{
    const auto found = table.find(name);
    return found != table.end() ? &found->second : nullptr;
}

bool
has_same_signature(const FunctionDeclaration& lhs, const FunctionDeclaration& rhs)
{
    return lhs.name == rhs.name && std::equal
    (
        lhs.parameters.begin(), lhs.parameters.end(), rhs.parameters.begin(), rhs.parameters.end(),
        [](const ParameterDeclaration& x, const ParameterDeclaration& y) { return x.argument_name == y.argument_name; }
    );
}

/// The function that a call uses. The types aren't used, so it is always known from only the call.
std::optional<std::size_t>
select_function(const std::vector<const FunctionDeclaration*>& functions, const std::vector<Argument>& arguments)
{
    const auto find = [&](bool is_implicit_any) -> std::optional<std::size_t>
    {
        std::optional<std::size_t> ret;
        for(std::size_t index = 0; index < functions.size(); index += 1)
        {
            const auto& parameters = functions[index]->parameters;
            const auto is_match = std::equal
            (
                arguments.begin(), arguments.end(), parameters.begin(), parameters.end(),
                [&](const Argument& argument, const ParameterDeclaration& parameter)
                {
                    return (argument.is_implicit && is_implicit_any) || (argument.name ? argument.name->name : "") == parameter.argument_name;
                }
            );
            if(is_match == false || (ret && has_same_signature(*functions[*ret], *functions[index])))
            {
                // if they are the same then there already is a error, so use the first
                continue;
            }
            if(ret)
            {
                // `value |> function` could be any of them
                return std::nullopt;
            }
            ret = index;
        }
        return ret;
    };

    const auto ret = find(false);
    return ret ? ret : find(true);
}

/// How a call would be declared
std::string
call_to_string(const std::string& name, const std::vector<Argument>& arguments)
{
    std::string ret = name + "(";
    for(const auto& argument: arguments)
    {
        ret += (argument.name ? argument.name->name : "_") + ":";
    }
    return ret + ")";
}

struct ModuleExports
{
    SymbolTable symbols;
    SymbolTable not_exported; // to explain why something can't be imported
    std::map<std::string, Offset> renamed; // where the new name is written, for the ones that are exported with another name
};

/// Something that should be used
struct Usage
{
    std::string description; // for the warning
    Offset offset;
    bool is_used = false;
    bool is_variable = false; // it is a error if it isn't used
    bool is_assigned = false; // only for variables
};


/// Adds where a macro is used, and hides what is added to the names in it
struct ExplainMacros : ErrorHandler
{
    ErrorHandler* error_handler;

    explicit ExplainMacros(ErrorHandler* eh) : error_handler(eh) {}

    static std::vector<std::string>
    clean(std::vector<std::string> messages)
    {
        for(auto& message: messages) { message = hide_macro_names(message); }
        return messages;
    }

    void
    explain(const Offset& where)
    {
        constexpr std::size_t max_notes = 5;
        auto macro = where.macro;
        for(std::size_t count = 0; macro != nullptr && count < max_notes; count += 1)
        {
            error_handler->on_note(macro->call, fmt::format("in '{}' that is used here", macro->name));
            macro = macro->call.macro;
        }
    }

    void
    on_errors(const Offset& where, const std::vector<std::string>& messages) override
    {
        error_handler->on_errors(where, clean(messages));
        explain(where);
    }

    void
    on_warnings(const Offset& where, const std::vector<std::string>& messages) override
    {
        error_handler->on_warnings(where, clean(messages));
        explain(where);
    }

    void
    on_notes(const Offset& where, const std::vector<std::string>& messages) override
    {
        error_handler->on_notes(where, clean(messages));
    }
};


struct Reporter
{
    ErrorHandler* error_handler;
    int errors = 0;

    /// Set to the first error in what is being checked, null if it doesn't stop anything from being generated.
    std::optional<std::string>* failure = nullptr;

    struct Context
    {
        std::string type;
        Offset offset; // where the type is used
    };
    std::vector<Context> contexts; // the types made from generic types that are being checked

    // the same code in a generic type can be checked many times
    std::set<std::tuple<const Source*, std::size_t, std::string>> reported;
    bool is_repeated = false; // is the last error already reported?

    /// Something can't be generated, because of a error that already is reported.
    void
    mark_as_failed(const std::string& description)
    {
        if(failure != nullptr && failure->has_value() == false)
        {
            *failure = hide_macro_names(description);
        }
    }

    void
    error(const Offset& where, const std::string& message)
    {
        mark_as_failed(describe_error(where, message));
        is_repeated = reported.insert({where.source.get(), where.start, message}).second == false;
        if(is_repeated)
        {
            return;
        }
        errors += 1;
        error_handler->on_error(where, message);
        if(contexts.empty() == false)
        {
            note(contexts.back().offset, fmt::format("in '{}' that is used here", contexts.back().type));
        }
    }

    void
    note(const Offset& where, const std::string& message)
    {
        if(is_repeated == false)
        {
            error_handler->on_note(where, message);
        }
    }
};


using TypeArguments = std::map<std::string, Type>;

/// Where the types and functions that are checked end up. For generic types it could be another module than the one with the code.
struct ModuleOutput
{
    CheckedModule* checked;
    std::size_t order; // a module can only use modules with a lower order

    enum class SortStatus { sorting, sorted };
    std::map<TypeInfo, SortStatus> sort_status;

    std::size_t next_type_id = 0; // for types that need a generated name
    bool can_sort_types = false; // is everything that a new type could contain already sorted?
};

/// Everything that is declared outside of functions, it's more than one for functions with the same name
std::vector<Offset>
find_declared(const Symbol& symbol)
{
    return std::visit([](const auto& x) -> std::vector<Offset>
    {
        using T = std::decay_t<decltype(x)>;
        if constexpr(std::is_same_v<T, FunctionSymbols>)
        {
            std::vector<Offset> ret;
            for(const auto& function: x) { ret.emplace_back(function.function->declaration->offset); }
            return ret;
        }
        else if constexpr(std::is_same_v<T, const ConstInfo*>) { return {x->declaration->name_offset}; }
        else if constexpr(std::is_same_v<T, const ImportedAll*>) { return {x->name_offset}; }
        else { return {x->offset}; }
    }, symbol);
}

/// How to check something that is made from a generic type
struct GenericContext
{
    ModuleChecker* checker;
    ModuleOutput* output;
    TypeArguments arguments;
    Reporter::Context description;
    const GenericInfo* generic; // null for functions
    bool is_placeholder = false; // only used to check the code, so nothing is using it
    bool is_only_declared = false; // don't check what is in the functions
};

/// How `ArrayLike<int>` is used
struct UsedTrait
{
    const TraitInfo* info;
    TypeArguments arguments; // could be errors, if they aren't known
    std::string name;
};

/// Why something doesn't have a trait
struct TraitProblem
{
    Offset offset;
    std::string message;
};

/// The name in a trait of the type that has it
const std::string self_type_name = "Self";

/// The module with everything that is made from placeholders. Nothing is generated for it.
const std::string placeholder_module_name = "#placeholders";

/// Shared by all modules
struct GenericState
{
    std::map<std::string, ModuleOutput*> outputs;
    std::map<std::string, ModuleChecker*> checkers; // the last with the name
    std::size_t depth = 0; // how many types are being made
    std::vector<std::pair<ModuleOutput*, TypeInfo>> unsorted; // made since depth was 0
    std::unordered_map<const StructInfo*, std::shared_ptr<GenericContext>> structs;
    std::unordered_map<const FunctionInfo*, std::shared_ptr<GenericContext>> functions;
    std::unordered_map<const FunctionInfo*, GenericFunction*> generic_functions; // from the info in it
    std::vector<std::unique_ptr<PointerInfo>>* pointers;
    std::vector<std::unique_ptr<FunctionValueInfo>>* function_types;
    std::vector<std::unique_ptr<StructInfo>>* tuples;
    std::map<const std::string*, CheckedProgram::EmbeddedAs>* embedded;
    bool is_tests = false; // the tests are a part of the program

    /// A interface can be used in the same places as a trait
    struct Interface
    {
        TraitDeclaration declaration;
        TraitInfo info;
    };
    std::unordered_map<const StructDeclaration*, std::unique_ptr<Interface>> interfaces;
    CheckListener* listener = nullptr; // null if there is none

    /// A function parameter that is used as a argument for another function
    struct PassedFunction
    {
        const FunctionInfo* from;
        std::size_t from_parameter;
        const FunctionInfo* to;
        std::size_t to_parameter;
        Offset offset;
    };
    std::vector<PassedFunction> passed_functions;
    std::vector<std::shared_ptr<FunctionInfo>> lambdas; // the ones above could point to them, even if the code is checked again

    /// A argument that refers to a variable, so it can't be used after the call
    struct PassedReference
    {
        const FunctionInfo* to;
        std::size_t parameter;
        std::string name;
        Offset offset;
        FunctionInfo* caller;
        std::optional<u64> statement; // where the call is
    };
    std::vector<PassedReference> passed_references;

    // things to do later
    std::vector<FunctionInfo*> unchecked_functions;
    std::vector<const StructInfo*> unchecked_structs;
    std::vector<std::shared_ptr<FieldDefault>> unchecked_defaults;

    struct UncheckedArguments
    {
        const GenericInfo* generic;
        std::vector<Type> arguments;
        Offset offset;
        std::vector<Reporter::Context> contexts;
    };
    std::vector<UncheckedArguments> unchecked_arguments; // all functions need to be declared to know what traits a type has
    std::unordered_map<const StructInfo*, std::string> structs_without_traits; // the arguments don't have them, so errors in the functions are expected

    ModuleOutput* placeholders;

    /// Functions where a type parameter has traits are checked once with a placeholder, that only has what is in the traits.
    /// If there are errors in it then the ones for the real types aren't checked.
    struct PlaceholderFunction
    {
        FunctionInfo* function;
        ModuleChecker* checker;
        std::optional<std::string> error;
    };
    std::map<const FunctionDeclaration*, PlaceholderFunction> placeholder_functions;
};

/// Types can be made while making types, so there needs to be a limit
constexpr std::size_t max_type_depth = 10;

std::size_t
find_type_depth(const Type& type)
{
    std::size_t ret = 0;
    const auto add = [&ret](const std::vector<Type>& arguments)
    {
        for(const auto& argument: arguments)
        {
            ret = std::max(ret, find_type_depth(argument) + 1);
        }
    };
    if(type.strong != nullptr) { add(type.strong->arguments); }
    if(type.structure != nullptr) { add(type.structure->arguments); }
    if(type.onion != nullptr) { add(type.onion->arguments); }
    if(type.pointer != nullptr) { add({type.pointer->type}); }
    if(type.function != nullptr)
    {
        add({type.function->result});
        for(const auto& x: type.function->parameters) { add({x.type}); }
    }
    return ret;
}


std::string
describe_function(const FunctionInfo& function)
{
    const auto kind = function.declaration->kind == FunctionKind::func ? "func" : "proc";
    return fmt::format("{} '{}'", kind, function_to_string(function));
}


enum class LocalKind
{
    var_variable, let_variable, const_variable, parameter, case_binding, this_parameter, pipeline_value, loop_value
};

struct Local
{
    LocalKind kind;
    Type type;
    Offset offset;
    bool is_mutable;
    std::optional<std::size_t> narrow_id;
    std::optional<std::size_t> usage; // index of the usage, a narrowed variable shares it with the original
    std::optional<std::size_t> listed_usage = std::nullopt; // for the name in the innermost use section
    bool is_read_only_in_use = false; // it could be mutable outside of the use section
    bool is_moved_here = false; // is it a parameter that belongs to the function, or a value that belongs to the pipeline?
    std::optional<ConstantValue> value = std::nullopt; // only for a const
    bool is_captured = false; // from [a] before a function without a name

    struct FunctionParameter
    {
        FunctionInfo* function;
        std::size_t index;
    };
    std::optional<FunctionParameter> function_parameter = std::nullopt; // set if it is a parameter with a function, or a reference to one

    /// Is it a reference to something in the function that called this one?
    bool is_mutable_argument() const { return is_mutable && (kind == LocalKind::parameter || kind == LocalKind::this_parameter); }
};

/// A variable, or a field in one.
struct Place
{
    const Local* root;
    std::string name;
    std::vector<std::string> path;
};


/// The function in a #array or #dictionary that is used by [], and decides what the types are
bool
is_get_function(const FunctionDeclaration& x)
{
    return x.name == "get" && x.is_static == false && x.parameters.size() == 1 && x.parameters[0].argument_name.empty();
}


/// Is one of the places a part of the other?
bool
is_overlapping(const Place& lhs, const Place& rhs)
{
    if(lhs.root != rhs.root)
    {
        return false;
    }
    const auto size = std::min(lhs.path.size(), rhs.path.size());
    return std::equal(lhs.path.begin(), lhs.path.begin() + static_cast<std::ptrdiff_t>(size), rhs.path.begin());
}


/// The operators that can be used with a bitset
bool
is_bit_operator(TokenType op)
{
    return op == TokenType::BAR || op == TokenType::AMPERSAND || op == TokenType::CARET;
}


/// Can the expression be used as a strong string or bool?
bool
is_string_or_bool_literal(const Expression& expression)
{
    const auto& x = skip_grouping(expression);
    if(x.get_type() == ExpressionType::binary_expression)
    {
        const auto& binary = static_cast<const BinaryExpression&>(x);
        return binary.op == TokenType::PLUS && is_string_or_bool_literal(*binary.left) && is_string_or_bool_literal(*binary.right);
    }
    if(x.get_type() != ExpressionType::literal_expression)
    {
        return false;
    }
    const auto& value = static_cast<const LiteralExpression&>(x).value;
    return std::holds_alternative<bool>(value) || std::holds_alternative<std::string>(value);
}


/// Is it a value like `.Name`, or a calculation with only those? Then the enum has to be known from somewhere else.
bool
needs_enum(const Expression& expression)
{
    const auto& x = skip_grouping(expression);
    switch(x.get_type())
    {
    case ExpressionType::variantname_expression:
        return true;
    case ExpressionType::unary_expression:
        return static_cast<const UnaryExpression&>(x).op == TokenType::TILDE && needs_enum(*static_cast<const UnaryExpression&>(x).right);
    case ExpressionType::binary_expression:
        {
            const auto& binary = static_cast<const BinaryExpression&>(x);
            return is_bit_operator(binary.op) && needs_enum(*binary.left) && needs_enum(*binary.right);
        }
    default:
        return false;
    }
}


/// Number literals, and calculations with them, take the type from the context.
LiteralNumber
find_literal_number(const Expression& expression)
{
    const auto& x = skip_grouping(expression);
    switch(x.get_type())
    {
    case ExpressionType::literal_expression:
        {
            const auto& value = static_cast<const LiteralExpression&>(x).value;
            if(std::holds_alternative<u64>(value)) { return LiteralNumber::only_ints; }
            if(std::holds_alternative<double>(value)) { return LiteralNumber::has_float; }
            return LiteralNumber::none;
        }
    case ExpressionType::unary_expression:
        {
            const auto& unary = static_cast<const UnaryExpression&>(x);
            return unary.op == TokenType::MINUS ? find_literal_number(*unary.right) : LiteralNumber::none;
        }
    case ExpressionType::binary_expression:
        {
            const auto& binary = static_cast<const BinaryExpression&>(x);
            switch(binary.op)
            {
            case TokenType::PLUS: case TokenType::MINUS: case TokenType::STAR: case TokenType::SLASH: case TokenType::DOT_SLASH: case TokenType::PERCENT:
                {
                    const auto left = find_literal_number(*binary.left);
                    const auto right = find_literal_number(*binary.right);
                    if(left == LiteralNumber::none || right == LiteralNumber::none) { return LiteralNumber::none; }
                    return left == LiteralNumber::has_float || binary.op == TokenType::SLASH ? LiteralNumber::has_float : right;
                }
            default:
                return LiteralNumber::none;
            }
        }
    default:
        return LiteralNumber::none;
    }
}


// --------------------------------------------------------------------------------------------
// state

/// A variable and the fields in it, like {"a", "b", "c"} for a.b.c
using StatePath = std::vector<std::string>;

/// The step from a pointer to what it points to. If it doesn't own it, then there are other ways to change the same thing.
const std::string pointee_step = "*";
const std::string view_step = "@";

/// The step from a #array or #dictionary to a value in it. Nothing is known about those, since it could be any of them.
const std::string element_step = "[]";

const std::string&
step_from(const Type& pointer)
{
    return pointer.is_view() ? view_step : pointee_step;
}

/// The values a pointer could have, they are used like the variants of a union
constexpr std::size_t null_value = 0;
constexpr std::size_t not_null_value = 1;
constexpr std::size_t pointer_value_count = 2;

bool
is_from_view(const StatePath& path)
{
    return std::find(path.begin(), path.end(), view_step) != path.end();
}


bool
is_in_collection(const StatePath& path)
{
    return std::find(path.begin(), path.end(), element_step) != path.end();
}


bool
is_starting_with(const StatePath& path, const StatePath& start)
{
    return path.size() >= start.size() && std::equal(start.begin(), start.end(), path.begin());
}


/// What is known about the variables at some point in a function.
struct State
{
    /// The variants a union could have, or the values a bool could have. Everything is possible if it isn't here.
    std::map<StatePath, std::set<std::size_t>> possible;

    struct Moved
    {
        Offset offset;
        bool is_always; // otherwise it could still own something
        Type type;
    };
    std::map<StatePath, Moved> moved; // variables, and parts of them, that can't be used until they get a new value

    bool is_unreachable = false;

    void
    learn(const StatePath& path, std::size_t value, std::size_t value_count, bool is_equal)
    {
        if(is_in_collection(path))
        {
            return;
        }
        auto found = possible.find(path);
        if(found == possible.end())
        {
            std::set<std::size_t> all;
            for(std::size_t index = 0; index < value_count; index += 1)
            {
                all.insert(index);
            }
            found = possible.insert({path, std::move(all)}).first;
        }

        auto& values = found->second;
        const auto could_be_value = values.contains(value);
        if(is_equal)
        {
            // even if it is impossible, then the code can't be reached but is still checked
            values = {value};
            is_unreachable = is_unreachable || could_be_value == false;
        }
        else
        {
            values.erase(value);
        }
        if(values.empty())
        {
            is_unreachable = true;
            possible.erase(found);
        }
    }

    /// The value has changed. If it only is a part of something then we still know what the rest is.
    void
    forget(const StatePath& path)
    {
        std::erase_if(possible, [&path](const auto& x) { return is_starting_with(x.first, path); });
    }

    /// Something on the heap has changed, and any pointer could point to it.
    void
    forget_views()
    {
        std::erase_if(possible, [](const auto& x) { return is_from_view(x.first); });
    }

    /// It has a new value, or doesn't exist any more
    void
    forget_moved(const StatePath& path)
    {
        std::erase_if(moved, [&path](const auto& x) { return is_starting_with(x.first, path); });
    }

    /// Is it moved, or a part of something that is moved?
    bool
    is_moved(const StatePath& path) const
    {
        return is_unreachable == false && std::any_of(moved.begin(), moved.end(), [&path](const auto& x) { return is_starting_with(path, x.first); });
    }

    std::optional<std::size_t>
    find_only_value(const StatePath& path) const
    {
        const auto found = possible.find(path);
        return found != possible.end() && found->second.size() == 1 ? std::optional{*found->second.begin()} : std::nullopt;
    }

    bool
    is_known(const StatePath& path, std::size_t value, bool is_equal) const
    {
        if(is_unreachable)
        {
            return true;
        }
        const auto found = possible.find(path);
        return found != possible.end()
            && (is_equal ? found->second == std::set<std::size_t>{value} : found->second.contains(value) == false);
    }
};


/// What #values needs to know about a switch
struct SwitchValues
{
    Type type; // of the subject
    bool is_default; // is this in the default case?
    bool has_condition; // is there a #case?
    const std::vector<ConstantValue>* tested;
};


/// A loop or switch around the current statement
struct Loop
{
    std::size_t first_scope; // the first scope that ends when the body does
    std::optional<Offset> owning; // the container, if the loop owns the values in it
    State after_break;
    State after_continue; // never used for a switch
    std::optional<SwitchValues> switch_values = std::nullopt; // only for a switch
};


/// What is known if either of them could be the state
State
join(const State& lhs, const State& rhs)
{
    if(lhs.is_unreachable) { return rhs; }
    if(rhs.is_unreachable) { return lhs; }

    State ret;
    for(const auto& [path, values]: lhs.possible)
    {
        const auto other = rhs.possible.find(path);
        if(other != rhs.possible.end())
        {
            auto both = values;
            both.insert(other->second.begin(), other->second.end());
            ret.possible.insert({path, std::move(both)});
        }
    }
    return ret;
}


/// Find something that isn't known to be null, in a value of the type. Returns nullopt if the value owns nothing.
std::optional<StatePath>
find_owned(const State& state, const StatePath& path, const Type& type)
{
    for(const auto& [other, moved]: state.moved)
    {
        if(is_starting_with(path, other) && (moved.is_always || path == other))
        {
            return moved.is_always ? std::nullopt : std::optional{path};
        }
    }
    switch(type.kind)
    {
    case TypeKind::pointer:
        if(type.is_view()) { return std::nullopt; }
        return state.is_known(path, null_value, true) ? std::nullopt : std::optional{path};
    case TypeKind::structure:
        if(type.structure->collection)
        {
            // it isn't known how many values there are
            return type.is_owner() ? std::optional{path} : std::nullopt;
        }
        for(const auto& field: type.structure->fields)
        {
            auto field_path = path;
            field_path.emplace_back(field.name);
            if(auto found = find_owned(state, field_path, field.type))
            {
                return found;
            }
        }
        return std::nullopt;
    case TypeKind::onion:
        for(std::size_t index = 0; index < type.onion->variants.size(); index += 1)
        {
            if(state.is_known(path, index, false) == false)
            {
                if(auto found = find_owned(state, path, type_from_struct(type.onion->variants[index])))
                {
                    return found;
                }
            }
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}


/// The value of a pipeline has a name in the state, that can't be the same as a variable
std::string
pipeline_state_name(std::size_t id)
{
    return fmt::format("${}", id);
}


/// The name to use in messages
std::string
state_path_to_string(const StatePath& path)
{
    std::string ret;
    for(const auto& step: path)
    {
        if(step == element_step)
        {
            ret += step;
        }
        else if(step != pointee_step && step != view_step)
        {
            ret += (ret.empty() ? "" : ".") + (step.starts_with('$') ? "$" : step);
        }
    }
    return ret;
}


/// The state after a bool expression, depending on its value
struct Outcome
{
    State when_true;
    State when_false;
};


/// A argument, operand or field in a struct literal
struct OrderedValue
{
    const Expression* expression;
    bool is_mutable; // then it is a reference, and not a value
};


struct ModuleChecker : ExpressionTypeVisitor, StatementVoidVisitor
{
    Reporter* reporter;
    const std::map<std::string, ModuleExports>& exports_from_module;
    CheckedModule* result;
    CheckedCode* code; // for the current function, or the consts
    const Module& module;

    SymbolTable symbols; // everything that can be used in this module
    ModuleExports exports; // everything that other modules can import from this module
    bool is_main_module;

    std::vector<Usage> usages;
    std::map<std::string, std::size_t> usage_from_symbol; // symbols that should be used in this module, except for functions
    std::unordered_map<const FunctionInfo*, std::vector<std::size_t>> usage_from_function; // functions that should be used in this module, can be imported several times
    std::map<std::string, Offset> renamed; // where the names that are something else than in the declaration are written
    std::vector<std::pair<const FunctionInfo*, std::size_t>> usage_from_member; // functions in structs, can be used by other modules

    std::vector<std::map<std::string, Local>> scopes;
    std::size_t first_visible_scope = 0; // the variables before it can't be used in the current use section
    FunctionInfo* current_function = nullptr;
    std::optional<u64> current_statement;
    std::optional<Type> expected_type; // input to the expression visitors
    std::vector<Loop> loops; // the loops around the current statement

    State state; // what is known now
    std::vector<StatePath>* written_paths = nullptr; // if set, forget_changes only finds what is changed
    std::unordered_map<u64, Outcome> outcomes; // from expression, only those that say something about the state
    std::unordered_map<u64, State> known_values; // from expression, what is known about a value that isn't in a variable
    const Expression* assigned_target = nullptr; // that gets a new value, so it could be moved
    const Expression* cast_value = nullptr; // the value of the last #as, where the expected type is only a suggestion
    const Expression* empty_argument = nullptr; // for a parameter with [owns_nothing], so parts of it could be moved
    const Expression* partly_moved = nullptr; // the variable in empty_argument
    bool is_checking_object = false; // is the next expression only used to find something in it?
    int errors_before = 0; // the current function
    int ownership_errors = 0; // things that aren't moved or freed

    struct EarlyArgument
    {
        Type type;
        State known;
        bool is_checked = false; // also by the call
    };
    std::unordered_map<u64, EarlyArgument> early_arguments; // checked before the call, to find the types for a generic function
    std::size_t next_narrow_id = 0;
    std::size_t next_switch_id = 0;

    struct Pipeline
    {
        std::size_t id;
        Type type; // of the placeholder
        bool is_used;
        std::optional<std::size_t> unnamed; // the unnamed call that the value is from
        std::shared_ptr<const Local> local = nullptr; // only if the value could own something, then it is tracked like a variable
    };
    std::vector<Pipeline> pipelines; // the innermost is last

    // for ?? and ?.
    std::unordered_map<u64, Type> nullish_types; // from the object, the type when there is a value
    std::map<std::string, Local> nullish_locals; // the structs that aren't in a variable
    std::unordered_map<u64, Outcome> safe_outcomes; // from `a?.b`, true is when nothing is missing
    std::unordered_set<const Expression*> changed_nullish; // a `a?.b` that should be changed, but there might be nothing to change
    const Expression* missing_allowed = nullptr; // a `a?.b` that can have any type, since it is known what to do if it is missing

    std::size_t next_pipeline_id = 0;

    UnnamedCallsInModule unnamed;
    std::unordered_map<u64, std::size_t> unnamed_from_expression; // from unnamed calls and placeholders to index
    bool narrow_pipelines;
    const Expression* unused_value = nullptr; // a call that is used as a statement
    const Expression* direct_function = nullptr; // a argument that can refer to variables, or a function that is called directly
    const GetPropertyExpression* called_field = nullptr; // set if the callee is a field and not a function in the struct

    // for functions without a name
    std::vector<const std::vector<std::map<std::string, Local>>*> outer_scopes; // the functions around it, the innermost is last
    FunctionInfo* root_function = nullptr; // the outermost function, that has everything that is called in the others
    std::optional<u64> root_statement; // the statement in it, only set in a function without a name

    const Expression* return_allowed = nullptr; // a switch that is all of the value in a statement, so it can return from the function

    /// The value of a switch expression
    struct CaseValues
    {
        std::optional<Type> expected; // nullopt if the first value decides the type
        std::optional<Type> suggested;
        Type type = {}; // a error if it isn't known yet
        std::optional<Offset> decided_by = std::nullopt; // the value that decided the type
        bool is_generate = false; // is it for a `#generate(a, b)`?
        bool has_error = false;
    };
    std::vector<CaseValues> case_values; // the innermost is last

    GenericState* generic_state;
    ModuleOutput own_output;
    ModuleOutput* output = &own_output; // always for the same module as result
    TypeArguments type_arguments; // for the generic type that is being checked
    std::vector<std::unique_ptr<GenericInfo>> generics; // declared in this module
    std::unordered_map<const FunctionDeclaration*, std::size_t> usage_from_generic_function;
    std::vector<std::unique_ptr<GenericFunction>> generic_functions; // declared in this module
    std::vector<std::unique_ptr<OverloadInfo>> overloads; // declared in this module
    std::map<const OverloadInfo*, OverloadInfo*> unresolved_overloads; // null if it is being resolved
    std::vector<std::unique_ptr<TraitInfo>> traits; // declared in this module
    bool is_done = false; // can't make more types
    bool is_checking_consts = false; // a const can only use the ones before it
    bool is_checking_default = false; // is it the default value of a field, or a regular const?
    bool is_only_for_suggestions = false;

    // for #section
    const std::vector<std::shared_ptr<Statement>>* section_block = nullptr; // the code in a #test or #section, until it is checked
    struct SectionPlace
    {
        bool is_allowed = false;
        std::optional<Offset> previous = std::nullopt; // a section that isn't next to it
    };
    SectionPlace section_place; // only set for the next statement

    struct LocalType
    {
        SymbolEntry entry;
        std::optional<std::size_t> usage;
    };
    std::map<std::string, LocalType> local_types; // declared in the current function
    std::unordered_map<const FunctionInfo*, std::map<std::string, LocalType>> local_types_from_member; // for functions in local structs

    enum class CheckStatus { checking, checked };
    std::unordered_map<const FunctionInfo*, CheckStatus> function_status;

    /// What is known about the type of a function that returns #auto
    struct AutoReturn
    {
        Type type; // error if it isn't known yet
        std::optional<Offset> offset; // the return that decided the type
        bool has_error = false;
    };
    AutoReturn auto_return; // for the current function


    explicit ModuleChecker(Reporter* r, const std::map<std::string, ModuleExports>& e, CheckedModule* m, bool is_main, bool narrow, GenericState* g)
        : reporter(r)
        , exports_from_module(e)
        , result(m)
        , code(&m->consts_code)
        , module(*m->module)
        , is_main_module(is_main)
        , unnamed{&module, {}, {}}
        , narrow_pipelines(narrow)
        , generic_state(g)
        , own_output{m, g->outputs.size(), {}}
    {
        generic_state->outputs.insert({module.name, &own_output});
        generic_state->checkers.insert_or_assign(module.name, this);
    }

    // other checkers and the output point to it
    ModuleChecker(const ModuleChecker&) = delete;
    ModuleChecker& operator=(const ModuleChecker&) = delete;

    void
    run()
    {
        import_symbols();
        declare_types();
        resolve_types();
        sort_types();
        check_consts();
        declare_functions();
        declare_macros();
        if(is_only_for_suggestions == false)
        {
            check_declared_traits();
            check_with_placeholders();
        }
        check_functions();
    }


    // --------------------------------------------------------------------------------------------
    // listener

    CheckListener*
    find_listener() const
    {
        return is_only_for_suggestions ? nullptr : generic_state->listener;
    }

    void
    tell_name(const std::string& name, const Offset& where, const Offset& declaration, bool is_member = false) const
    {
        // the fields in a tuple aren't declared, and neither is the variable for `let (a, b) = tuple`
        const auto is_from_tuple = name.starts_with('(') || (name.empty() == false && '0' <= name[0] && name[0] <= '9');
        auto* listener = find_listener();
        if(listener == nullptr || is_from_tuple) { return; }
        const auto shown = hide_macro_names(name);
        // `module.name`
        const auto dot = is_member ? std::string::npos : shown.find('.');
        const auto last = dot == std::string::npos ? shown : shown.substr(dot + 1);
        const auto is_same = std::string_view{declaration.source->source}.substr(declaration.start).starts_with(last);
        const auto other = is_same || is_member ? renamed.end() : renamed.find(name);
        listener->on_name(last, where, other != renamed.end() ? other->second : declaration, is_member || dot != std::string::npos);
    }

    /// A type, function or anything else that isn't a variable or in something. Does nothing if there is no such name.
    void
    tell_symbol(const std::string& name, const Offset& where) const
    {
        if(type_arguments.contains(name) == false && local_types.contains(name) == false) { report_if_ambiguous(name, where); }
        auto* listener = find_listener();
        if(listener == nullptr) { return; }
        if(type_arguments.contains(name))
        {
            listener->on_type_parameter(hide_macro_names(name), where);
            return;
        }
        const auto local = local_types.find(name);
        const auto* entry = local != local_types.end() ? &local->second.entry : find_entry(symbols, name);
        if(entry == nullptr) { return; }
        for(const auto& declaration: find_declared(entry->symbol)) { tell_name(name, where, declaration); }
    }

    void
    report_if_ambiguous(const std::string& name, const Offset& where) const
    {
        const auto* entry = find_entry(symbols, name);
        if(entry == nullptr || entry->other_module.empty()) { return; }
        reporter->error(where, fmt::format("'{}' is in both '{}' and '{}', import it by name from one of them", name, entry->module_name, entry->other_module));
    }

    void
    tell_expected(const Offset& where, const Type& type) const
    {
        if(auto* listener = find_listener()) { listener->on_expected(where, type); }
    }

    void
    tell_unknown(UnknownName::Kind kind, const std::string& name, const Offset& offset, const Type& owner = {}, bool is_field = false) const
    {
        auto* listener = find_listener();
        if(listener == nullptr) { return; }
        auto unknown = UnknownName{kind, hide_macro_names(name), offset, owner};
        unknown.is_field = is_field;
        for(const auto& [type_name, type]: type_arguments) { unknown.local_types.emplace_back(type_name); }
        for(const auto& [type_name, type]: local_types) { unknown.local_types.emplace_back(type_name); }
        for(auto index = first_visible_scope; index < scopes.size(); index += 1)
        {
            for(const auto& [variable, local]: scopes[index])
            {
                // the ones in a macro can't be used
                if(variable.find(macro_name_separator) == std::string::npos) { unknown.variables.emplace_back(VisibleVariable{variable, local.type}); }
            }
        }
        listener->on_unknown(unknown);
    }


    // --------------------------------------------------------------------------------------------
    // attributes and usage

    /// Reports all attributes that can't be used, except for cpp if it is allowed.
    /// Returns true if there is a unused attribute.
    bool
    check_attributes(const std::vector<Attribute>& attributes, bool is_cpp_allowed = false, bool can_need_empty = false)
    {
        auto is_unused = false;
        for(const auto& attribute: attributes)
        {
            if(attribute.name == "unused")
            {
                is_unused = true;
                if(attribute.arguments.empty() == false)
                {
                    reporter->error(attribute.arguments[0].offset, "unused has no arguments");
                }
            }
            else if(attribute.name == "owns_nothing")
            {
                if(can_need_empty == false)
                {
                    reporter->error(attribute.offset, "owns_nothing can only be used on parameters, and on functions that are called on a struct");
                }
            }
            else if(attribute.name != "cpp")
            {
                reporter->error(attribute.offset, fmt::format("Unknown attribute '{}'", attribute.name));
            }
            else if(is_cpp_allowed == false)
            {
                reporter->error(attribute.offset, "cpp can only be used on functions, and on a #array or #dictionary");
            }
        }
        return is_unused;
    }

    std::size_t
    add_usage(std::string description, const Offset& offset, bool is_variable = false)
    {
        usages.emplace_back(Usage{hide_macro_names(description), offset, false, is_variable});
        return usages.size() - 1;
    }

    void
    mark_symbol_as_used(const std::string& name)
    {
        if(const auto found = usage_from_symbol.find(name); found != usage_from_symbol.end())
        {
            usages[found->second].is_used = true;
        }
    }

    void
    mark_members_as_used(const std::unordered_set<const FunctionInfo*>& called, const std::set<std::string>& ignored)
    {
        for(const auto& [function, usage]: usage_from_member)
        {
            if(called.contains(function) || ignored.contains(function->declaration->name))
            {
                usages[usage].is_used = true;
            }
        }
    }

    void
    report_unused() const
    {
        auto sorted = usages;
        std::stable_sort(sorted.begin(), sorted.end(), [](const Usage& lhs, const Usage& rhs)
        {
            return lhs.offset.start < rhs.offset.start;
        });

        // code in a generic type is checked once for each type it is used with
        std::set<std::pair<std::size_t, std::string>> handled;
        for(const auto& usage: usages)
        {
            if(usage.is_used)
            {
                handled.insert({usage.offset.start, usage.description});
            }
        }

        for(const auto& usage: sorted)
        {
            if(usage.is_used == false && handled.insert({usage.offset.start, usage.description}).second)
            {
                const auto message = fmt::format("{} is {}", usage.description, usage.is_assigned ? "assigned but never read" : "never used");
                if(usage.is_variable)
                {
                    reporter->error(usage.offset, message);
                }
                else
                {
                    reporter->error_handler->on_warning(usage.offset, message);
                }
            }
        }
    }


    // --------------------------------------------------------------------------------------------
    // macros

    void
    mark_function_as_used(const FunctionInfo* function)
    {
        const auto found = usage_from_function.find(function);
        if(found == usage_from_function.end()) { return; }
        for(const auto usage: found->second) { usages[usage].is_used = true; }
    }

    /// Something in this module, that could be functions
    void
    mark_name_as_used(const std::string& name)
    {
        mark_symbol_as_used(name);
        if(const auto* functions = find_function_symbols(name))
        {
            for(const auto& x: *functions)
            {
                mark_function_as_used(x.function);
            }
        }
    }

    /// The calls are already expanded, but the macros can still be imported and be unused.
    void
    declare_macros()
    {
        for(const auto& macro: module.macros)
        {
            const MacroDeclaration* x = macro.get();
            declare_symbol("macro", x->name, x->offset, x, x->is_exported, check_attributes(x->attributes));
        }
        for(const auto& name: module.used_macros)
        {
            mark_symbol_as_used(name);
        }
        for(const auto& name: module.imports_in_documentation)
        {
            mark_name_as_used(name);
        }
        for(const auto& name: module.used_in_generic)
        {
            mark_name_as_used(name);
        }
        for(const auto& name: module.used_in_macros)
        {
            mark_name_as_used(name);
        }
        for(const auto& [description, offset]: module.unused_in_macros)
        {
            add_usage(description, offset, true);
        }

        // what the expanded code uses from the module with the macro, that could be private or imported there
        for(const auto& [name, original]: module.macro_names)
        {
            const auto& other = generic_state->checkers.at(original.module_name)->symbols;
            if(const auto* entry = find_entry(other, original.name))
            {
                const auto copied = *entry;
                symbols.insert({name, copied});
            }
        }
    }


    // --------------------------------------------------------------------------------------------
    // symbols

    void
    check_name(const std::string& name, const Offset& offset)
    {
        if(name.starts_with("cz_"))
        {
            reporter->error(offset, "Names starting with 'cz_' are reserved for the compiler");
        }
        if(name.find('.') != std::string::npos)
        {
            reporter->error(offset, fmt::format("'{}' is in another module, so it can't be declared here", name));
        }
        if(name == ignored_name)
        {
            reporter->error(offset, "'_' can't be used as a name here, it is only for things that are ignored");
        }
        if(name == this_name)
        {
            reporter->error(offset, "'this' can't be used as a name, it is the struct that a function is called on");
        }
    }

    /// Returns false if the name is used by something else. The action is only for the error.
    bool
    add_symbol(SymbolTable* table, const std::string& name, const Offset& offset, const Symbol& symbol, std::string_view action = "declared")
    {
        const auto [found, was_added] = table->try_emplace(name, SymbolEntry{symbol, offset});
        if(was_added)
        {
            return true;
        }
        if(found->second.is_from_all)
        {
            found->second = SymbolEntry{symbol, offset};
            if(table == &symbols)
            {
                usage_from_symbol.erase(name);
                renamed.erase(name);
            }
            return true;
        }

        const auto* added = std::get_if<FunctionSymbols>(&symbol);
        auto* known = std::get_if<FunctionSymbols>(&found->second.symbol);
        if(added == nullptr || known == nullptr)
        {
            reporter->error(offset, fmt::format("'{}' is already {}", name, action));
            reporter->note(found->second.offset, fmt::format("{} here", action));
            return false;
        }

        auto is_ok = true;
        for(const auto& x: *added)
        {
            const auto same = std::find_if(known->begin(), known->end(), [&x](const FunctionSymbol& other)
            {
                return has_same_signature(*x.function->declaration, *other.function->declaration);
            });
            if(same == known->end())
            {
                known->emplace_back(x);
                continue;
            }
            report_same_signature(*x.function->declaration, offset, "", action);
            reporter->note(same->offset, fmt::format("{} here", action));
            is_ok = false;
        }
        return is_ok;
    }

    /// The same as add_symbol for a name from #all. There are no errors until it is used, since a new name in one of the modules could otherwise
    /// be a error in every program that uses it. Returns false if something else has the name.
    bool
    add_symbol_from_all(const std::string& name, const Offset& offset, const Symbol& symbol, const std::string& module_name)
    {
        const auto [found, was_added] = symbols.try_emplace(name, SymbolEntry{symbol, offset, true, module_name});
        if(was_added) { return true; }
        auto& known = found->second;
        if(known.is_from_all == false) { return false; }
        const auto* added = std::get_if<FunctionSymbols>(&symbol);
        auto* functions = std::get_if<FunctionSymbols>(&known.symbol);
        if(added == nullptr || functions == nullptr)
        {
            // it could be the same thing that is exported from both
            const auto before = find_declared(known.symbol);
            const auto after = find_declared(symbol);
            const auto is_same = std::equal(before.begin(), before.end(), after.begin(), after.end(), [](const Offset& lhs, const Offset& rhs) { return lhs.source == rhs.source && lhs.start == rhs.start; });
            if(is_same == false) { known.other_module = module_name; }
            return true;
        }
        for(const auto& x: *added)
        {
            const auto same = std::find_if(functions->begin(), functions->end(), [&x](const FunctionSymbol& other) { return has_same_signature(*x.function->declaration, *other.function->declaration); });
            if(same == functions->end()) { functions->emplace_back(x); }
            else if(same->function != x.function) { known.other_module = module_name; }
        }
        return true;
    }

    void
    report_same_signature(const FunctionDeclaration& function, const Offset& offset, const std::string& where, std::string_view action = "declared")
    {
        const auto help = function.parameters.empty() ? "" : ", functions with the same name need different argument names";
        reporter->error(offset, fmt::format("'{}' is already {}{}{}", signature_to_string(function), action, where, help));
    }

    /// returns false if the name is used by something else
    bool
    declare_symbol
    (
        std::string_view kind, const std::string& name, const Offset& offset, Symbol symbol,
        bool is_exported, bool is_unused
    )
    {
        check_name(name, offset);
        if(add_symbol(&symbols, name, offset, symbol) == false)
        {
            return false;
        }

        if(is_exported)
        {
            export_symbol(name, offset, symbol);
            return true;
        }

        add_symbol(&exports.not_exported, name, offset, symbol);
        const auto* functions = std::get_if<FunctionSymbols>(&symbol);
        const auto is_main = is_main_module && name == "main" && functions != nullptr && functions->front().function->parameters.empty();
        if(is_unused == false && is_main == false)
        {
            add_symbol_usage(name, symbol, add_usage(fmt::format("The {} '{}'", kind, name), offset));
        }
        return true;
    }

    void
    export_symbol(const std::string& name, const Offset& offset, const Symbol& symbol)
    {
        add_symbol(&exports.symbols, name, offset, symbol, "exported");
    }

    void
    add_symbol_usage(const std::string& name, const Symbol& symbol, std::size_t usage)
    {
        if(const auto* functions = std::get_if<FunctionSymbols>(&symbol))
        {
            for(const auto& x: *functions)
            {
                usage_from_function[x.function].emplace_back(usage);
            }
            return;
        }
        usage_from_symbol.insert_or_assign(name, usage);
    }

    /// Returns null if the name isn't a function
    const FunctionSymbols*
    find_function_symbols(const std::string& name) const
    {
        const auto* entry = local_types.contains(name) ? nullptr : find_entry(symbols, name);
        return entry != nullptr ? std::get_if<FunctionSymbols>(&entry->symbol) : nullptr;
    }

    template<typename T>
    std::conditional_t<std::is_same_v<T, GenericInfo>, T*, const T*>
    find_symbol(const std::string& name)
    {
        if(const auto local = local_types.find(name); local != local_types.end())
        {
            using Pointer = std::conditional_t<std::is_same_v<T, GenericInfo>, T*, const T*>;
            const auto* type = std::get_if<Pointer>(&local->second.entry.symbol);
            if(type == nullptr)
            {
                return nullptr;
            }
            if(local->second.usage)
            {
                usages[*local->second.usage].is_used = true;
            }
            return *type;
        }

        const auto found = symbols.find(name);
        if(found == symbols.end())
        {
            return nullptr;
        }
        using Pointer = std::conditional_t<std::is_same_v<T, GenericInfo>, T*, const T*>;
        const auto* symbol = std::get_if<Pointer>(&found->second.symbol);
        if(symbol == nullptr)
        {
            return nullptr;
        }

        mark_symbol_as_used(name);
        return *symbol;
    }

    static Symbol
    imported_symbol(const SymbolEntry& entry, const Offset& offset)
    {
        auto ret = entry.symbol;
        if(auto* functions = std::get_if<FunctionSymbols>(&ret))
        {
            for(auto& x: *functions)
            {
                x.offset = offset;
            }
        }
        return ret;
    }

    void
    import_symbols()
    {
        for(const auto& import: module.imports)
        {
            if(import.is_failed)
            {
                continue;
            }
            const auto& exported = exports_from_module.at(import.module_name);
            if(import.all) { import_all(import, exported); }
            else { import_names(import, exported); }
        }
    }

    void
    import_all(const ImportDeclaration& import, const ModuleExports& exported)
    {
        const auto& all = *import.all;
        const auto is_unused = check_attributes(all.attributes);
        if(all.name.empty() == false)
        {
            check_name(all.name, all.name_offset);
            if(add_symbol(&symbols, all.name, all.name_offset, &all) == false) { return; }
        }
        const auto usage = is_unused || import.is_export ? std::nullopt : std::optional{add_usage(fmt::format("The import '{}'", all.name.empty() ? "#all" : all.name), all.name_offset)};
        for(const auto& name: import.names)
        {
            const auto* entry = find_entry(exported.symbols, name.name);
            if(entry == nullptr) { continue; } // it is already reported
            const auto symbol = imported_symbol(*entry, name.offset);
            if(import.is_export)
            {
                export_symbol(name.local_name, name.offset, symbol);
                continue;
            }
            const auto is_added = all.name.empty() ? add_symbol_from_all(name.local_name, name.offset, symbol, import.module_name) : add_symbol(&symbols, name.local_name, name.offset, symbol);
            if(is_added == false) { continue; }
            if(const auto other = exported.renamed.find(name.name); other != exported.renamed.end()) { renamed.insert({name.local_name, other->second}); }
            if(usage) { add_symbol_usage(name.local_name, symbol, *usage); }
        }
    }

    void
    import_names(const ImportDeclaration& import, const ModuleExports& exported)
    {
        for(const auto& name: import.names)
        {
            const auto is_unused = check_attributes(name.attributes);
            const auto* entry = find_entry(exported.symbols, name.name);
            if(entry == nullptr)
            {
                // use it even if it isn't exported, to not get more errors about a unknown name
                entry = find_entry(exported.not_exported, name.name);
                if(entry != nullptr)
                {
                    reporter->error(name.offset, fmt::format("'{}' isn't exported from module '{}'", name.name, import.module_name));
                    reporter->note(entry->offset, "add export here");
                }
            }
            if(entry == nullptr)
            {
                reporter->error(name.offset, fmt::format("There is no '{}' in module '{}'", name.name, import.module_name));
                continue;
            }

            const auto is_renamed = name.local_name != name.name;
            if(is_renamed) { check_new_name(name); }
            const auto other = exported.renamed.find(name.name);
            const auto declared = other != exported.renamed.end() ? std::vector{other->second} : find_declared(entry->symbol);
            for(const auto& declaration: declared) { tell_name(name.name, name.offset, declaration); }
            const auto new_name = is_renamed ? std::optional{name.local_offset} : other != exported.renamed.end() ? std::optional{other->second} : std::nullopt;

            const auto symbol = imported_symbol(*entry, name.local_offset);
            if(import.is_export)
            {
                export_symbol(name.local_name, name.local_offset, symbol);
                if(new_name) { exports.renamed.insert({name.local_name, *new_name}); }
            }
            else if(add_symbol(&symbols, name.local_name, name.local_offset, symbol))
            {
                if(new_name) { renamed.insert({name.local_name, *new_name}); }
                if(is_unused == false) { add_symbol_usage(name.local_name, symbol, add_usage(fmt::format("The import '{}'", name.local_name), name.local_offset)); }
            }
        }
    }

    void
    check_new_name(const ImportedName& name)
    {
        check_name(name.local_name, name.local_offset);
        if(find_builtin_type(name.local_name)) { reporter->error(name.local_offset, fmt::format("'{}' is a built in type", name.local_name)); }
    }


    // --------------------------------------------------------------------------------------------
    // types

    /// returns false if the name is used by something else
    bool
    declare_type(std::string_view kind, const std::string& name, const Offset& offset, Symbol symbol, bool is_exported, bool is_unused)
    {
        if(find_builtin_type(name))
        {
            reporter->error(offset, fmt::format("'{}' is a built in type", name));
        }
        return declare_symbol(kind, name, offset, symbol, is_exported, is_unused);
    }

    StructInfo*
    add_struct(const std::string& name, const Offset& offset, const UnionInfo* parent, std::string generated_name = "")
    {
        result->structs.emplace_back(std::make_unique<StructInfo>(StructInfo{result->module->name, name, offset, parent, std::move(generated_name), {}}));
        return result->structs.back().get();
    }

    UnionInfo*
    add_union(const std::string& name, const Offset& offset, std::string generated_name = "")
    {
        result->unions.emplace_back(std::make_unique<UnionInfo>(UnionInfo{result->module->name, name, offset, std::move(generated_name), {}}));
        return result->unions.back().get();
    }

    // --------------------------------------------------------------------------------------------
    // enums

    EnumInfo*
    add_enum(const EnumDeclaration& x, std::string generated_name = "")
    {
        result->enums.emplace_back(std::make_unique<EnumInfo>(EnumInfo
        {
            result->module->name, x.name, x.offset, std::move(generated_name), x.is_bitset, x.is_bitset ? TypeKind::u64 : TypeKind::i64
        }));
        auto* info = result->enums.back().get();

        if(x.size)
        {
            const auto size = find_builtin_type(x.size->name);
            if(size.has_value() == false || size->is_int() == false)
            {
                reporter->error(x.size->offset, fmt::format("The values in a enum can only be a type of int, not {}", x.size->name));
            }
            else if(x.is_bitset && size->is_unsigned() == false)
            {
                const auto suggestion = x.size->name == "int" ? std::string{"uint"} : find_unsigned(size->kind).to_string();
                reporter->error(x.size->offset, fmt::format("The values in a bitset have to be unsigned, use {} instead of {}", suggestion, x.size->name));
            }
            else
            {
                info->size = size->kind;
            }
        }
        if(x.values.empty())
        {
            reporter->error(x.offset, "A enum needs to have at least one value");
        }

        for(const auto& value: x.values)
        {
            if(const auto* other = info->find_value(value.name))
            {
                reporter->error(value.offset, fmt::format("There is already a value named '{}'", value.name));
                reporter->note(other->offset, "declared here");
                continue;
            }
            // something that is wrong still has to be possible to use
            info->values.emplace_back(EnumValueInfo{value.name, value.offset, find_enum_value(value, *info).value_or(Integer{})});
        }
        return info;
    }

    /// The type of the same size
    static Type
    find_unsigned(TypeKind size)
    {
        switch(size)
        {
        case TypeKind::i8: return type_from_kind(TypeKind::u8);
        case TypeKind::i16: return type_from_kind(TypeKind::u16);
        case TypeKind::i32: return type_from_kind(TypeKind::u32);
        case TypeKind::i64: return type_from_kind(TypeKind::u64);
        default: return type_from_kind(size);
        }
    }

    /// Reports the error if there is one
    std::optional<Integer>
    find_enum_value(const EnumValueDeclaration& x, const EnumInfo& info)
    {
        const auto& offset = x.value != nullptr ? x.value->offset : x.offset;
        const auto ret = x.value != nullptr ? evaluate_enum_value(*x.value, info) : count_enum_value(info);
        if(ret.has_value() == false)
        {
            if(x.value == nullptr) { reporter->error(offset, fmt::format("There is no value after the one before it that fits in {}", type_from_kind(info.size).to_string())); }
            return std::nullopt;
        }
        if(is_in_range(*ret, info.size) == false)
        {
            reporter->error(offset, fmt::format("{} doesn't fit in {}", ret->to_string(), type_from_kind(info.size).to_string()));
            return std::nullopt;
        }
        return ret;
    }

    /// One more than the last value, or the first bit after all bits that are used so far.
    static std::optional<Integer>
    count_enum_value(const EnumInfo& info)
    {
        if(info.is_bitset == false)
        {
            return info.values.empty() ? Integer{} : calculate(TokenType::PLUS, info.values.back().value, Integer::from(1));
        }
        u64 steps = 0;
        for(auto rest = info.mask(); rest > 0; rest >>= 1)
        {
            steps += 1;
        }
        const auto ret = calculate(TokenType::SHIFT_LEFT, Integer::from(1), Integer{steps, false});
        return ret && is_in_range(*ret, info.size) ? ret : std::nullopt;
    }

    std::optional<Integer>
    evaluate_enum_value(const Expression& expression, const EnumInfo& info)
    {
        switch(expression.get_type())
        {
        case ExpressionType::grouping_expression:
            return evaluate_enum_value(*static_cast<const GroupingExpression&>(expression).expression, info);
        case ExpressionType::literal_expression:
            if(const auto* value = std::get_if<u64>(&static_cast<const LiteralExpression&>(expression).value))
            {
                return Integer{*value, false};
            }
            break;
        case ExpressionType::variable_expression:
            {
                const auto& name = static_cast<const VariableExpression&>(expression).name;
                if(const auto* value = info.find_value(name))
                {
                    tell_name(name, expression.offset, value->offset);
                    return value->value;
                }
                reporter->error(expression.offset, fmt::format("There is no value named '{}' before this in '{}'", name, info.name));
                return std::nullopt;
            }
        case ExpressionType::unary_expression:
            {
                const auto& x = static_cast<const UnaryExpression&>(expression);
                if(x.op == TokenType::BANG) { break; }
                const auto value = evaluate_enum_value(*x.right, info);
                if(value.has_value() == false) { return std::nullopt; }
                if(x.op == TokenType::MINUS) { return calculate_enum_value(TokenType::MINUS, Integer{}, *value, x.offset, info); }
                // all of the bits, except for the ones in the value
                const auto all = type_from_kind(info.size).is_unsigned() ? Integer{max_int(info.size), false} : Integer::from(-1);
                return calculate_enum_value(TokenType::CARET, all, *value, x.offset, info);
            }
        case ExpressionType::binary_expression:
            {
                const auto& x = static_cast<const BinaryExpression&>(expression);
                const auto left = evaluate_enum_value(*x.left, info);
                const auto right = left ? evaluate_enum_value(*x.right, info) : std::nullopt;
                return right ? calculate_enum_value(x.op, *left, *right, x.op_offset, info) : std::nullopt;
            }
        default:
            break;
        }
        reporter->error(expression.offset, "Only ints and the names of values before this can be used here");
        return std::nullopt;
    }

    std::optional<Integer>
    calculate_enum_value(TokenType op, const Integer& left, const Integer& right, const Offset& offset, const EnumInfo& info)
    {
        const auto ret = calculate(op, left, right);
        if(ret.has_value() == false)
        {
            const auto is_comparison = op == TokenType::EQUAL_EQUAL || op == TokenType::BANG_EQUAL || op == TokenType::LESS
                || op == TokenType::LESS_EQUAL || op == TokenType::GREATER || op == TokenType::GREATER_EQUAL;
            const auto name = tokentype_to_string(op);
            reporter->error(offset, is_comparison ? fmt::format("'{}' doesn't return a int", name) : fmt::format("The result of '{}' isn't a int that fits in {}", name, type_from_kind(info.size).to_string()));
        }
        return ret;
    }

    // the infos that belong to the declarations in the module
    std::vector<std::pair<StructInfo*, const StructDeclaration*>> declared_structs;
    std::vector<std::pair<UnionInfo*, const UnionDeclaration*>> declared_unions;

    // These are resolved when they are used, since they can be declared in any order.
    struct UnresolvedTypedef
    {
        TypedefInfo* info;
        const TypedefDeclaration* declaration;
        bool is_resolving;
    };
    std::map<const TypedefInfo*, UnresolvedTypedef> unresolved_typedefs;

    TypedefInfo*
    add_typedef(const TypedefDeclaration& x, bool is_local)
    {
        result->typedefs.emplace_back(std::make_unique<TypedefInfo>(TypedefInfo{result->module->name, x.name, x.offset, x.is_strong, is_local, {}}));
        auto* info = result->typedefs.back().get();
        unresolved_typedefs.insert({info, UnresolvedTypedef{info, &x, false}});
        return info;
    }

    static std::string_view
    typedef_kind(const TypedefDeclaration& x)
    {
        return x.is_strong ? "type" : "alias";
    }

    /// The offset is where it is used
    Type
    resolve_typedef(const TypedefInfo* info, const Offset& offset)
    {
        const auto found = unresolved_typedefs.find(info);
        if(found == unresolved_typedefs.end())
        {
            return type_from_typedef(info);
        }

        auto& unresolved = found->second;
        if(unresolved.is_resolving)
        {
            reporter->error(offset, fmt::format("'{}' is declared as itself", info->name));
            return {};
        }

        unresolved.is_resolving = true;
        auto old_arguments = info->is_local ? type_arguments : std::exchange(type_arguments, {});
        unresolved.info->type = resolve_or_declare_type(unresolved.declaration->type, info->name);
        resolve_number_rules(unresolved.info, *unresolved.declaration);
        type_arguments = std::move(old_arguments);
        unresolved_typedefs.erase(info);
        return type_from_typedef(info);
    }

    std::set<std::string> consts_in_types; // consts in this module that are used before they are declared

    /// The value of a limit, that is needed before the consts are checked. Returns nullopt if there was a error.
    std::optional<Decimal>
    evaluate_limit(const Expression& expression, std::vector<std::string>* used)
    {
        const auto fail = [&](const std::string& message) -> std::optional<Decimal>
        {
            reporter->error(expression.offset, message);
            return std::nullopt;
        };
        switch(expression.get_type())
        {
        case ExpressionType::grouping_expression:
            return evaluate_limit(*static_cast<const GroupingExpression&>(expression).expression, used);
        case ExpressionType::literal_expression:
            {
                const auto& value = static_cast<const LiteralExpression&>(expression).value;
                if(const auto* number = std::get_if<u64>(&value)) { return Decimal{Integer{*number, false}}; }
                if(const auto* number = std::get_if<double>(&value))
                {
                    const auto ret = decimal_from_double(*number);
                    return ret ? ret : fail("This number has more digits than what can be used here, at most 15 is possible");
                }
                break;
            }
        case ExpressionType::unary_expression:
            {
                const auto& x = static_cast<const UnaryExpression&>(expression);
                if(x.op != TokenType::MINUS) { break; }
                const auto value = evaluate_limit(*x.right, used);
                return value ? std::optional{Decimal{Integer{value->value.magnitude, value->value.is_negative == false}, value->decimals}} : std::nullopt;
            }
        case ExpressionType::binary_expression:
            {
                const auto& x = static_cast<const BinaryExpression&>(expression);
                const auto left = evaluate_limit(*x.left, used);
                const auto right = left ? evaluate_limit(*x.right, used) : std::nullopt;
                if(right.has_value() == false) { return std::nullopt; }
                const auto ret = calculate(x.op, *left, *right);
                return ret ? ret : fail(fmt::format("'{}' can't be used for these values here", tokentype_to_string(x.op)));
            }
        case ExpressionType::variable_expression:
            {
                const auto& name = static_cast<const VariableExpression&>(expression).name;
                const auto from_value = [&](const std::optional<ConstantValue>& value, const Type& type) -> std::optional<Decimal>
                {
                    const auto* number = value && type.is_number() ? std::get_if<Integer>(&*value) : nullptr;
                    if(number == nullptr) { return fail(fmt::format("The value of '{}' isn't a number that is known here", name)); }
                    if(type.is_fixed() == false) { return Decimal{*number}; }
                    const auto& rules = type.strong->rules;
                    // a step is always a decimal number, so this only is too large if the value is
                    u64 scale = 1;
                    for(int index = 0; index < rules.decimals; index += 1) { scale *= 10; }
                    const auto digits = calculate(TokenType::STAR, *number, Integer{scale / rules.steps, false});
                    return digits ? std::optional{Decimal{*digits, rules.decimals}} : fail(fmt::format("The value of '{}' is too large to be used here", name));
                };
                const auto declaration = std::find_if(module.consts.begin(), module.consts.end(), [&](const auto& x) { return x.variable->name == name; });
                if(declaration != module.consts.end())
                {
                    if(std::find(used->begin(), used->end(), name) != used->end()) { return fail(fmt::format("'{}' is declared as itself", name)); }
                    tell_name(name, expression.offset, declaration->variable->name_offset);
                    consts_in_types.insert(name);
                    mark_symbol_as_used(name);
                    used->emplace_back(name);
                    const auto ret = evaluate_limit(*declaration->variable->initializer, used);
                    used->pop_back();
                    return ret;
                }
                if(const auto* constant = find_symbol<ConstInfo>(name))
                {
                    tell_symbol(name, expression.offset);
                    const auto* value = &skip_grouping(*constant->declaration->initializer);
                    const auto is_negative = value->get_type() == ExpressionType::unary_expression && static_cast<const UnaryExpression*>(value)->op == TokenType::MINUS;
                    if(is_negative) { value = &skip_grouping(*static_cast<const UnaryExpression*>(value)->right); }
                    const auto* number = constant->type.is_float() && value->get_type() == ExpressionType::literal_expression
                        ? std::get_if<double>(&static_cast<const LiteralExpression*>(value)->value) : nullptr;
                    const auto decimal = number != nullptr ? decimal_from_double(is_negative ? -*number : *number) : std::nullopt;
                    return decimal ? decimal : from_value(constant->value, constant->type);
                }
                return fail(fmt::format("There is no const named '{}' outside of the functions", name));
            }
        default:
            break;
        }
        return fail("Only numbers and consts can be used here");
    }

    std::optional<Decimal>
    evaluate_limit(const Expression& expression)
    {
        std::vector<std::string> used;
        return evaluate_limit(expression, &used);
    }

    /// `#range`, `#mod` and `#fixed` after a type, together with the ones from the type
    void
    resolve_number_rules(TypedefInfo* info, const TypedefDeclaration& declaration)
    {
        const auto& type = info->type;
        const auto& added = declaration.rules;
        auto rules = type.rules() != nullptr ? *type.rules() : NumberRules{};
        info->rules = rules;
        if(added.is_empty() || type.is_error())
        {
            return;
        }

        const auto& first = added.step ? added.step->offset : added.modulus ? added.modulus->offset : added.range->offset;
        if(info->is_strong == false)
        {
            reporter->error(first, fmt::format("'{}' needs a new type, write type {} instead of alias {}", source_from_offset(first), info->name, info->name));
            return;
        }
        if(type.is_number() == false)
        {
            reporter->error(first, fmt::format("'{}' can only be used with numbers, but this is {}", source_from_offset(first), type.to_string()));
            return;
        }
        if(added.modulus && (added.range || added.step || rules.is_empty() == false))
        {
            reporter->error(added.modulus->offset, "#mod can't be used together with #range or #fixed, or with a type that already has one of them");
            return;
        }

        if(added.step)
        {
            if(type.is_int() == false || rules.is_empty() == false)
            {
                reporter->error(added.step->offset, fmt::format("#fixed needs a type of int to store the value in, without #range or #mod, but this is {}", type.to_string()));
                return;
            }
            const auto step = evaluate_limit(*added.step->value);
            if(step.has_value() == false) { return; }
            u64 scale = 1;
            for(int index = 0; index < std::min(step->decimals, 9); index += 1) { scale *= 10; }
            const auto& size = step->value;
            if(step->decimals > 9 || size.is_negative || size.magnitude == 0 || scale % size.magnitude != 0)
            {
                reporter->error(added.step->value->offset, fmt::format("{} can't be a step, it needs to be 1 divided by a int, like 0.01 or 0.25, with at most 9 decimals", step->to_string()));
                return;
            }
            rules.storage = type.kind;
            rules.steps = scale / size.magnitude;
            rules.decimals = step->decimals;
        }

        // the limits are in the type that the values are stored in
        const auto storage = rules.steps > 0 ? rules.storage : type.kind;
        if(added.modulus)
        {
            const auto modulus = evaluate_limit(*added.modulus->value);
            if(modulus.has_value() == false) { return; }
            const auto& value = modulus->value;
            const auto is_ok = modulus->decimals == 0 && type.is_int() && value.is_negative == false && value.magnitude > 0 && value.magnitude <= max_int(TypeKind::i32);
            if(is_ok == false || value.magnitude - 1 > max_int(storage))
            {
                reporter->error
                (
                    added.modulus->value->offset,
                    type.is_int() == false ? fmt::format("#mod can only be used with ints, but this is {}", type.to_string()) :
                    is_ok ? fmt::format("{} doesn't fit in {}", value.magnitude - 1, type.to_string()) :
                    fmt::format("{} can't be used here, #mod needs a int from 1 to {}", modulus->to_string(), max_int(TypeKind::i32))
                );
                return;
            }
            rules.modulus = value.magnitude;
            rules.min = Integer{};
            rules.max = Integer{value.magnitude - 1, false};
        }
        if(added.range)
        {
            const auto old = rules;
            const auto add_limit = [&](const std::shared_ptr<Expression>& expression, std::optional<Integer>* limit, std::optional<double>* float_limit)
            {
                if(expression == nullptr) { return true; }
                const auto decimal = evaluate_limit(*expression);
                if(decimal.has_value() == false) { return false; }
                if(type.is_float())
                {
                    *float_limit = decimal->to_double();
                    if(old.is_inside(**float_limit, type.kind) && (type.kind == TypeKind::f64 || std::abs(**float_limit) <= static_cast<double>(std::numeric_limits<float>::max()))) { return true; }
                }
                else
                {
                    const auto value = rules.to_value(*decimal);
                    if(value.has_value() == false && decimal->decimals > 0)
                    {
                        reporter->error(expression->offset, rules.steps == 0
                            ? fmt::format("{} isn't a int, and the values are {}", decimal->to_string(), type.to_string())
                            : fmt::format("{} isn't a multiple of {}", decimal->to_string(), rules.step_to_string()));
                        return false;
                    }
                    *limit = value;
                    if(value && is_in_range(*value, storage) && old.is_inside(*value)) { return true; }
                }
                const auto is_outside = old.has_range();
                reporter->error(expression->offset, is_outside
                    ? fmt::format("{} isn't in {}, which is {}", decimal->to_string(), type.to_string(), old.range_to_string())
                    : fmt::format("{} doesn't fit in {}", decimal->to_string(), type.to_string()));
                return false;
            };
            if(add_limit(added.range->min, &rules.min, &rules.float_min) == false || add_limit(added.range->max, &rules.max, &rules.float_max) == false)
            {
                return;
            }
            if((rules.min && rules.max && *rules.min > *rules.max) || (rules.float_min && rules.float_max && *rules.float_min > *rules.float_max))
            {
                reporter->error(added.range->offset, "There are no values in this range, the smallest one is first");
                return;
            }
        }
        // the largest ints are left out, since a value can't be outside of those
        if(rules.has_range() && type.is_float() == false && storage != TypeKind::i64 && storage != TypeKind::u64)
        {
            const auto is_unsigned = type_from_kind(storage).is_unsigned();
            if(rules.min.has_value() == false) { rules.min = is_unsigned ? Integer{} : Integer{max_int(storage) + 1, true}; }
            if(rules.max.has_value() == false) { rules.max = Integer{max_int(storage), false}; }
        }
        info->rules = rules;
    }

    void
    resolve_typedefs()
    {
        // in the order they are declared, so the result always is the same
        // more could be added by generic types
        for(std::size_t index = 0; index < result->typedefs.size(); index += 1)
        {
            const auto* info = result->typedefs[index].get();
            resolve_typedef(info, info->offset);
        }
    }

    void
    declare_types()
    {
        for(const auto& x: module.structs)
        {
            const auto* const kind = x.is_interface ? "interface" : "struct";
            if(x.is_interface) { add_interface(x); }
            if(x.type_parameters.empty() == false)
            {
                declare_generic(kind, x.attributes, x.is_exported, GenericInfo{x.name, x.offset, this, &x, nullptr});
                continue;
            }
            auto* info = add_struct(x.name, x.offset, nullptr);
            info->hint_variables = &x.hint_variables;
            info->kind = x.kind;
            info->interface = x.is_interface ? &x : nullptr;
            declared_structs.emplace_back(info, &x);
            if(declare_type(kind, x.name, x.offset, info, x.is_exported, check_attributes(x.attributes, x.kind != StructKind::regular)) == false)
            {
                info->generated_name = new_type_name("struct", x.name);
            }
        }

        for(const auto& x: module.unions)
        {
            if(x.type_parameters.empty() == false)
            {
                declare_generic("union", x.attributes, x.is_exported, GenericInfo{x.name, x.offset, this, nullptr, &x});
                continue;
            }
            auto* info = add_union(x.name, x.offset);
            declared_unions.emplace_back(info, &x);
            if(declare_type("union", x.name, x.offset, info, x.is_exported, check_attributes(x.attributes)) == false)
            {
                info->generated_name = new_type_name("union", x.name);
            }
        }

        for(const auto& x: module.typedefs)
        {
            if(x.type_parameters.empty() == false)
            {
                declare_generic(typedef_kind(x), x.attributes, x.is_exported, GenericInfo{x.name, x.offset, this, nullptr, nullptr, &x});
                continue;
            }
            declare_type(typedef_kind(x), x.name, x.offset, add_typedef(x, false), x.is_exported, check_attributes(x.attributes));
        }

        for(const auto& x: module.enums)
        {
            auto* info = add_enum(x);
            if(declare_type("enum", x.name, x.offset, info, x.is_exported, check_attributes(x.attributes)) == false)
            {
                info->generated_name = new_type_name("enum", x.name);
            }
        }

        for(const auto& x: module.traits)
        {
            traits.emplace_back(std::make_unique<TraitInfo>(TraitInfo{x.name, x.offset, this, &x}));
            declare_type("trait", x.name, x.offset, traits.back().get(), x.is_exported, check_attributes(x.attributes));
        }

        // all other names need to be known
        for(const auto& generic: generics)
        {
            check_type_parameters(generic->parameters());
        }
        for(const auto& trait: traits)
        {
            check_type_parameters(trait->declaration->type_parameters);
        }
    }

    void
    declare_generic(std::string_view kind, const std::vector<Attribute>& attributes, bool is_exported, GenericInfo generic)
    {
        generics.emplace_back(std::make_unique<GenericInfo>(std::move(generic)));
        auto* info = generics.back().get();
        const auto is_unused = check_attributes(attributes, info->structure != nullptr && info->structure->kind != StructKind::regular);
        declare_type(kind, info->name, info->offset, info, is_exported, is_unused);

        if(info->structure == nullptr || is_exported || is_unused)
        {
            return;
        }
        for(const auto& x: info->structure->functions)
        {
            const auto is_function_unused = std::any_of(x.attributes.begin(), x.attributes.end(), [](const Attribute& attribute)
            {
                return attribute.name == "unused";
            });
            if(is_function_unused == false)
            {
                const auto function_kind = x.kind == FunctionKind::func ? "func" : "proc";
                usage_from_generic_function.insert({&x, add_usage(fmt::format("The {} '{}.{}'", function_kind, info->name, x.name), x.offset)});
            }
        }
    }

    void
    check_type_parameters(const std::vector<TypeParameter>& parameters)
    {
        std::map<std::string, Offset> names;
        for(const auto& parameter: parameters)
        {
            check_name(parameter.name, parameter.offset);
            if(find_builtin_type(parameter.name))
            {
                reporter->error(parameter.offset, fmt::format("'{}' is a built in type", parameter.name));
            }

            const auto [other, was_added] = names.insert({parameter.name, parameter.offset});
            const auto* symbol = find_entry(symbols, parameter.name);
            if(was_added == false || (symbol != nullptr && symbol->is_from_all == false))
            {
                reporter->error(parameter.offset, fmt::format("'{}' is already declared", parameter.name));
                reporter->note(was_added ? symbol->offset : other->second, "declared here");
            }
            for(const auto& trait: parameter.traits)
            {
                find_trait(trait);
            }
        }
    }


    // --------------------------------------------------------------------------------------------
    // generic types

    /// The module with the type, or 0 if it can be used everywhere
    std::size_t
    find_order(const Type& type) const
    {
        if(type.is_error())
        {
            // a type parameter without traits, when the others are placeholders
            return generic_state->placeholders->order;
        }
        std::size_t ret = 0;
        const auto add = [&](const std::string& name) { ret = std::max(ret, generic_state->outputs.at(name)->order); };
        if(type.strong != nullptr) { add(type.strong->module_name); }
        if(type.structure != nullptr && type.structure->is_tuple)
        {
            for(const auto& argument: type.structure->arguments) { ret = std::max(ret, find_order(argument)); }
        }
        else if(type.structure != nullptr) { add(type.structure->module_name); }
        if(type.onion != nullptr) { add(type.onion->module_name); }
        if(type.enumeration != nullptr) { add(type.enumeration->module_name); }
        if(type.function != nullptr)
        {
            ret = std::max(ret, find_order(type.function->result));
            for(const auto& x: type.function->parameters) { ret = std::max(ret, find_order(x.type)); }
        }
        return type.pointer != nullptr ? std::max(ret, find_order(type.pointer->type)) : ret;
    }

    Type
    make_pointer(const Type& type, bool is_owning, bool is_nullable)
    {
        if(type.is_error())
        {
            return {};
        }
        auto& pointers = *generic_state->pointers;
        const auto found = std::find_if(pointers.begin(), pointers.end(), [&](const auto& x) { return x->type == type && x->is_owning == is_owning && x->is_nullable == is_nullable; });
        if(found != pointers.end())
        {
            return type_from_pointer(found->get());
        }
        pointers.emplace_back(std::make_unique<PointerInfo>(PointerInfo{type, is_owning, is_nullable}));
        return type_from_pointer(pointers.back().get());
    }

    /// The types could be errors if they aren't known yet
    Type
    make_function_type(std::vector<FunctionTypeInfo::Parameter> parameters, const Type& result_type)
    {
        auto& types = *generic_state->function_types;
        const auto found = std::find_if(types.begin(), types.end(), [&](const auto& x) { return x->parameters == parameters && x->result == result_type; });
        if(found != types.end())
        {
            return type_from_function(found->get());
        }
        auto info = std::make_unique<FunctionValueInfo>
        (
            FunctionDeclaration{{}, false, FunctionKind::proc, "function", Offset{module.source, 0}, {}, std::nullopt, std::nullopt, {}, {}, {}, {}}
        );
        info->call.declaration = &info->declaration;
        info->call.is_value = true;
        info->call.return_type = result_type;
        for(const auto& x: parameters)
        {
            info->call.parameters.emplace_back(ParameterInfo{fmt::format("argument {}", info->call.parameters.size() + 1), x.type, x.is_mutable, "", x.is_moved});
        }
        info->parameters = std::move(parameters);
        info->result = result_type;
        types.emplace_back(std::move(info));
        return type_from_function(types.back().get());
    }

    const StructInfo*
    make_tuple(const std::vector<Type>& types)
    {
        auto& tuples = *generic_state->tuples;
        const auto found = std::find_if(tuples.begin(), tuples.end(), [&](const auto& x) { return x->arguments == types; });
        if(found != tuples.end())
        {
            return found->get();
        }
        auto info = std::make_unique<StructInfo>(StructInfo{"", "", Offset{module.source, 0}, nullptr, "", {}});
        info->is_tuple = true;
        info->arguments = types;
        for(const auto& type: types)
        {
            info->fields.emplace_back(FieldInfo{std::to_string(info->fields.size()), type, info->offset});
        }
        tuples.emplace_back(std::move(info));
        return tuples.back().get();
    }

    static const FunctionInfo*
    function_from_type(const Type& type)
    {
        return &static_cast<const FunctionValueInfo*>(type.function)->call;
    }

    Type
    add_pointers(Type type, const std::vector<PointerName>& pointers)
    {
        for(const auto& pointer: pointers)
        {
            type = make_pointer(type, pointer.is_owning, pointer.is_nullable);
        }
        return type;
    }

    /// Other modules could make the same thing, so it needs to be in the first module that knows all of the arguments
    ModuleOutput*
    find_target(const std::vector<Type>& arguments) const
    {
        auto order = own_output.order;
        for(const auto& argument: arguments)
        {
            order = std::max(order, find_order(argument));
        }
        const auto target = std::find_if(generic_state->outputs.begin(), generic_state->outputs.end(), [order](const auto& x)
        {
            return x.second->order == order;
        });
        assert(target != generic_state->outputs.end());
        return target->second;
    }

    /// The target has to include this module, and the modules with the arguments since it might not import them.
    void
    add_generic_modules(ModuleOutput* target, const std::vector<Type>& arguments) const
    {
        auto& modules = target->checked->generic_modules;
        const auto add = [&](const std::string& name)
        {
            if(target != generic_state->outputs.at(name) && std::find(modules.begin(), modules.end(), name) == modules.end())
            {
                modules.emplace_back(name);
            }
        };
        add(module.name);
        const std::function<void(const Type&)> add_type = [&](const Type& type)
        {
            if(type.pointer != nullptr) { add_type(type.pointer->type); }
            if(type.structure != nullptr && type.structure->is_tuple)
            {
                for(const auto& argument: type.structure->arguments) { add_type(argument); }
            }
            else if(type.structure != nullptr) { add(type.structure->module_name); }
            if(type.onion != nullptr) { add(type.onion->module_name); }
            if(type.function != nullptr)
            {
                add_type(type.function->result);
                for(const auto& x: type.function->parameters) { add_type(x.type); }
            }
        };
        for(const auto& argument: arguments)
        {
            add_type(argument);
        }
    }

    /// Get the type for a generic type with arguments, and make it if this is the first time it is used.
    Type
    find_or_make_type(GenericInfo* generic, const std::vector<TypeName>& argument_names, const Offset& offset)
    {
        std::vector<Type> arguments;
        auto has_error = false;
        for(const auto& name: argument_names)
        {
            // `Ref<Shape>` is ok if it only has pointers to it
            arguments.emplace_back(name.pointers.empty() ? resolve_type_without_pointers(name) : resolve_type(name));
            has_error = has_error || arguments.back().is_error();
        }

        const auto expected = generic->parameters().size();
        if(arguments.size() != expected)
        {
            reporter->error(offset, fmt::format("'{}' needs {} type argument(s) but got {}", generic->name, expected, arguments.size()));
            return {};
        }
        if(has_error)
        {
            reporter->mark_as_failed(describe_error(offset, "This depends on something that has a error"));
            return {};
        }
        return find_or_make_type(generic, std::move(arguments), offset);
    }

    Type
    find_or_make_type(GenericInfo* generic, std::vector<Type> arguments, const Offset& offset)
    {
        for(const auto& [known, type]: generic->types)
        {
            if(known == arguments)
            {
                return type;
            }
        }

        for(const auto& argument: arguments)
        {
            if(find_type_depth(argument) >= max_type_depth)
            {
                reporter->error(offset, fmt::format("There are too many types inside of each other in the arguments for '{}'", generic->name));
                return {};
            }
        }
        if(generic->checker->is_done)
        {
            // only for suggestions, the program isn't allowed to change
            reporter->error(offset, "This type isn't used by the program");
            return {};
        }
        if(has_traits(generic->parameters()))
        {
            generic_state->unchecked_arguments.emplace_back(GenericState::UncheckedArguments{generic, arguments, offset, reporter->contexts});
        }
        const auto ret = generic->checker->make_type(generic, std::move(arguments), offset);
        if(ret.is_error())
        {
            reporter->mark_as_failed(describe_error(offset, "This depends on something that has a error"));
        }
        return ret;
    }

    Type
    make_type(GenericInfo* generic, std::vector<Type> arguments, const Offset& offset, bool is_placeholder = false, bool is_only_declared = false)
    {
        if(generic->definition != nullptr)
        {
            return make_typedef(generic, std::move(arguments), offset, is_placeholder);
        }
        auto* target = find_target(arguments);
        auto context = std::make_shared<GenericContext>(GenericContext{this, target, {}, {"", offset}, generic, is_placeholder, is_only_declared});
        for(std::size_t index = 0; index < arguments.size(); index += 1)
        {
            context->arguments.insert({generic->parameters()[index].name, arguments[index]});
        }

        auto ret = Type{};
        use_context(context.get(), [&]()
        {
            generic_state->depth += 1;
            Structs structs;
            if(generic->structure != nullptr)
            {
                const auto& declaration = *generic->structure;
                auto* info = add_struct(declaration.name, declaration.offset, nullptr, new_type_name("generic", declaration.name));
                info->arguments = arguments;
                info->hint_variables = &declaration.hint_variables;
                info->kind = declaration.kind;
                info->interface = declaration.is_interface ? &declaration : nullptr;
                info->is_nullish = is_declared_as_nullish(declaration);
                for(const auto& function: declaration.functions)
                {
                    info->functions.emplace_back(MemberFunction{function.name, &function, nullptr, function.offset});
                }
                ret = type_from_struct(info);
                structs.emplace_back(info, &declaration.fields);
                generic_state->structs.insert({info, context});
                generic_state->unchecked_structs.emplace_back(info);
                generic_state->unsorted.emplace_back(output, info);
            }
            else
            {
                const auto& declaration = *generic->onion;
                auto* info = add_union(declaration.name, declaration.offset, new_type_name("generic", declaration.name));
                info->arguments = arguments;
                ret = type_from_union(info);
                generic_state->unsorted.emplace_back(output, info);
            }

            // it could be used in its own fields
            generic->types.emplace_back(arguments, ret);
            context->description.type = ret.to_string();
            if(is_placeholder == false)
            {
                reporter->contexts.back().type = ret.to_string();
            }

            if(ret.onion != nullptr)
            {
                resolve_variants(result->unions.back().get(), *generic->onion, &structs);
            }
            for(const auto& [info, fields]: structs)
            {
                resolve_fields(info, *fields);
            }
            if(generic->structure != nullptr)
            {
                resolve_collection(const_cast<StructInfo*>(ret.structure), *generic->structure);
            }
            generic_state->depth -= 1;
        });

        add_generic_modules(target, arguments);
        sort_made_types();
        return ret;
    }

    Type
    make_typedef(GenericInfo* generic, std::vector<Type> arguments, const Offset& offset, bool is_placeholder)
    {
        const auto& declaration = *generic->definition;
        auto* target = find_target(arguments);
        auto& all = generic->resolving;
        const auto known = std::find_if(all.begin(), all.end(), [&arguments](const auto& x) { return x->arguments == arguments; });
        auto resolving = known != all.end() ? *known : nullptr;
        if(resolving == nullptr)
        {
            const auto is_local = std::any_of(arguments.begin(), arguments.end(), [](const Type& x) { return x.is_local(); });
            auto& typedefs = target->checked->typedefs;
            typedefs.emplace_back(std::make_unique<TypedefInfo>(TypedefInfo
            {
                target->checked->module->name, declaration.name, declaration.offset, declaration.is_strong, is_local, {}, arguments
            }));
            resolving = std::make_shared<GenericInfo::Resolving>(GenericInfo::Resolving{arguments, typedefs.back().get(), 0});
            all.emplace_back(resolving);
        }

        // A struct in it could use the typedef in a field. The struct is known the second time, so more than that means that it never ends.
        if(resolving->count == 2)
        {
            reporter->error(offset, fmt::format("'{}' is declared as itself", declaration.name));
            return {};
        }

        auto context = GenericContext{this, target, {}, {"", offset}, nullptr, is_placeholder};
        for(std::size_t index = 0; index < arguments.size(); index += 1)
        {
            context.arguments.insert({declaration.type_parameters[index].name, arguments[index]});
            context.description.type += (index == 0 ? declaration.name + "<" : ", ") + arguments[index].to_string();
        }
        context.description.type += ">";

        resolving->count += 1;
        use_context(&context, [&]()
        {
            resolving->info->type = resolve_or_declare_type(declaration.type, declaration.name);
            resolve_number_rules(resolving->info, declaration);
        });
        resolving->count -= 1;
        if(resolving->count == 0)
        {
            std::erase(all, resolving);
        }

        const auto ret = type_from_typedef(resolving->info);
        const auto is_known = std::any_of(generic->types.begin(), generic->types.end(), [&arguments](const auto& x) { return x.first == arguments; });
        if(ret.is_error() == false && is_known == false)
        {
            if(declaration.type.kind != TypeNameKind::named)
            {
                // it declares a new type in the target
                add_generic_modules(target, arguments);
            }
            generic->types.emplace_back(std::move(arguments), ret);
        }
        return ret;
    }

    /// Types can only be sorted when everything they contain is known
    void
    sort_made_types()
    {
        if(generic_state->depth > 0)
        {
            return;
        }
        const auto unsorted = std::exchange(generic_state->unsorted, {});
        for(const auto& [target, type]: unsorted)
        {
            if(target->can_sort_types)
            {
                auto* const old_output = std::exchange(output, target);
                auto* const old_result = std::exchange(result, target->checked);
                sort_type(type);
                result = old_result;
                output = old_output;
            }
            // otherwise it is sorted together with the other types in that module
        }
    }

    /// Run the function as if we were in the generic type, or in no generic type if the context is null
    template<typename TFunction>
    void
    use_context(const GenericContext* context, TFunction&& function)
    {
        auto* const old_output = std::exchange(output, context != nullptr ? context->output : &own_output);
        auto* const old_result = std::exchange(result, output->checked);
        auto old_arguments = std::exchange(type_arguments, context != nullptr ? context->arguments : TypeArguments{});
        auto old_local_types = std::exchange(local_types, {});
        auto old_contexts = std::exchange(reporter->contexts, {});
        if(context != nullptr && context->is_placeholder == false)
        {
            reporter->contexts.emplace_back(context->description);
        }
        auto* const old_failure = std::exchange(reporter->failure, nullptr);

        function();

        reporter->failure = old_failure;
        reporter->contexts = std::move(old_contexts);
        local_types = std::move(old_local_types);
        type_arguments = std::move(old_arguments);
        result = old_result;
        output = old_output;
    }

    /// Returns null if it isn't in a generic type
    std::shared_ptr<GenericContext>
    find_context(const FunctionInfo* function) const
    {
        const auto found = generic_state->functions.find(function);
        return found != generic_state->functions.end() ? found->second : nullptr;
    }

    /// Functions in generic types are only declared if they are called, since they don't need to work for all types.
    const FunctionInfo*
    declare_generic_function(const StructInfo* structure, const FunctionDeclaration& declaration)
    {
        const auto context = generic_state->structs.at(structure);
        if(context->checker->is_done)
        {
            // only for suggestions, see find_or_make_type
            reporter->error(structure->offset, "This function isn't used by the program");
            return nullptr;
        }
        if(context->checker != this)
        {
            return context->checker->declare_generic_function(structure, declaration);
        }

        if(const auto found = usage_from_generic_function.find(&declaration); found != usage_from_generic_function.end() && context->is_placeholder == false)
        {
            usages[found->second].is_used = true;
        }

        FunctionInfo* info = nullptr;
        use_context(context.get(), [&]()
        {
            info = add_function(declaration, structure);
            reporter->failure = &info->error;
            check_attributes(declaration.attributes, true, declaration.is_static == false);
        });
        for(auto& member: const_cast<StructInfo*>(structure)->functions)
        {
            if(member.declaration == &declaration && member.function == nullptr)
            {
                member.function = info;
                break;
            }
        }
        generic_state->functions.insert({info, context});
        if(context->is_only_declared == false)
        {
            generic_state->unchecked_functions.emplace_back(info);
        }
        return info;
    }

    /// Is something in the type decided by the types that aren't known?
    static bool
    is_using_unknown(const std::vector<TypeParameter>& parameters, const TypeName& type, const TypeArguments& known)
    {
        if(type.kind == TypeNameKind::function)
        {
            return is_using_unknown(parameters, type.function->result, known) || std::any_of
            (
                type.function->parameters.begin(), type.function->parameters.end(), [&](const FunctionTypeParameter& x) { return is_using_unknown(parameters, x.type, known); }
            );
        }
        if(type.kind == TypeNameKind::nothing)
        {
            return false;
        }
        if(type.kind == TypeNameKind::tuple)
        {
            return std::any_of(type.arguments.begin(), type.arguments.end(), [&](const TypeName& x) { return is_using_unknown(parameters, x, known); });
        }
        if(type.kind != TypeNameKind::named)
        {
            // a new type each time it is resolved
            return true;
        }
        const auto is_unknown = type.scope.empty() && known.contains(type.name) == false && std::any_of
        (
            parameters.begin(), parameters.end(), [&type](const TypeParameter& x) { return x.name == type.name; }
        );
        return is_unknown
            || std::any_of(type.arguments.begin(), type.arguments.end(), [&](const TypeName& x) { return is_using_unknown(parameters, x, known); });
    }

    /// Compare a type in the declaration of a function with a real type, to find out what the type parameters are.
    void
    find_type_arguments(const std::vector<TypeParameter>& parameters, const TypeName& name, Type type, TypeArguments* known)
    {
        for(std::size_t index = 0; index < name.pointers.size(); index += 1)
        {
            if(type.kind != TypeKind::pointer)
            {
                return;
            }
            type = type.pointer->type;
        }
        if(name.kind == TypeNameKind::function && type.kind == TypeKind::function)
        {
            for(std::size_t index = 0; index < std::min(name.function->parameters.size(), type.function->parameters.size()); index += 1)
            {
                find_type_arguments(parameters, name.function->parameters[index].type, type.function->parameters[index].type, known);
            }
            find_type_arguments(parameters, name.function->result, type.function->result, known);
            return;
        }
        if(name.kind == TypeNameKind::tuple && type.kind == TypeKind::structure && type.structure->is_tuple)
        {
            for(std::size_t index = 0; index < std::min(name.arguments.size(), type.structure->arguments.size()); index += 1)
            {
                find_type_arguments(parameters, name.arguments[index], type.structure->arguments[index], known);
            }
            return;
        }
        if(type.is_error() || type.kind == TypeKind::nothing || name.kind != TypeNameKind::named)
        {
            return;
        }

        if(name.scope.empty() && name.arguments.empty())
        {
            const auto is_parameter = std::any_of
            (
                parameters.begin(), parameters.end(), [&name](const TypeParameter& x) { return x.name == name.name; }
            );
            if(is_parameter)
            {
                known->insert({name.name, type});
            }
            return;
        }

        if(name.scope.empty() == false)
        {
            if(type.kind != TypeKind::structure || type.structure->parent == nullptr)
            {
                return;
            }
            type = type_from_union(type.structure->parent);
        }
        const auto* generic = name.arguments.empty() ? nullptr : find_symbol<GenericInfo>(name.scope.empty() ? name.name : name.scope);
        if(generic == nullptr)
        {
            return;
        }
        if(generic->definition != nullptr && generic->definition->is_strong == false
            && (generic->definition->type.kind == TypeNameKind::named || generic->definition->type.kind == TypeNameKind::function || generic->definition->type.kind == TypeNameKind::tuple))
        {
            // the type only knows what it is, and not that it is from a alias
            TypeArguments in_alias;
            generic->checker->find_type_arguments(generic->parameters(), generic->definition->type, type, &in_alias);
            for(std::size_t index = 0; index < std::min(name.arguments.size(), generic->parameters().size()); index += 1)
            {
                if(const auto found = in_alias.find(generic->parameters()[index].name); found != in_alias.end())
                {
                    find_type_arguments(parameters, name.arguments[index], found->second, known);
                }
            }
            return;
        }
        for(const auto& [arguments, made]: generic->types)
        {
            if(made == type)
            {
                for(std::size_t index = 0; index < std::min(arguments.size(), name.arguments.size()); index += 1)
                {
                    find_type_arguments(parameters, name.arguments[index], arguments[index], known);
                }
                return;
            }
        }
    }

    /// The type of a parameter in a generic function, when all types in it are known
    Type
    resolve_parameter_type(const std::string& name_of_generic, const TypeName& name, const TypeArguments& known, const Offset& call)
    {
        auto ret = Type{};
        const auto context = GenericContext{this, &own_output, known, {name_of_generic, call}, nullptr};
        use_context(&context, [&]() { ret = resolve_type(name); });
        return ret;
    }

    /// The type of a function parameter, where the types that aren't known are errors. Returns nullopt for other parameters.
    std::optional<Type>
    resolve_known_in_function_type(const std::vector<TypeParameter>& type_parameters, const std::string& name_of_generic, const TypeName& name, const TypeArguments& known, const Offset& call)
    {
        if(name.kind != TypeNameKind::function || name.pointers.empty() == false)
        {
            return std::nullopt;
        }
        const auto resolve = [&](const TypeName& x) { return is_using_unknown(type_parameters, x, known) ? Type{} : resolve_parameter_type(name_of_generic, x, known, call); };
        std::vector<FunctionTypeInfo::Parameter> parameters;
        for(const auto& x: name.function->parameters)
        {
            parameters.emplace_back(FunctionTypeInfo::Parameter{resolve(x.type), x.is_mutable, x.is_moved});
        }
        return make_function_type(std::move(parameters), resolve(name.function->result));
    }

    /// Does the function need to know what the types of its parameters are, and could another argument decide them?
    static bool
    is_waiting_for_types(const Expression& value, const TypeName& name, const std::vector<TypeParameter>& type_parameters, const TypeArguments& known)
    {
        const auto& x = skip_grouping(value);
        if(x.get_type() != ExpressionType::lambda_expression || name.kind != TypeNameKind::function)
        {
            return false;
        }
        const auto& parameters = static_cast<const LambdaExpression&>(x).function->parameters;
        for(std::size_t index = 0; index < std::min(parameters.size(), name.function->parameters.size()); index += 1)
        {
            if(parameters[index].type.kind == TypeNameKind::automatic && is_using_unknown(type_parameters, name.function->parameters[index].type, known))
            {
                return true;
            }
        }
        return false;
    }

    /// Find the types to use in a call when they aren't written. They are from the arguments, and from what the result is used as.
    /// This checks the arguments, so check only returns what was found here. Returns nullopt if there is a error.
    std::optional<std::vector<Type>>
    find_types_for_call
    (
        ModuleChecker& owner, const FunctionDeclaration& declaration, const std::vector<TypeParameter>& parameters,
        const CallExpression& x, const std::optional<Type>& expected
    )
    {
        std::vector<ValueWithType> values;
        for(std::size_t index = 0; index < x.arguments.size(); index += 1)
        {
            const auto* parameter = index < declaration.parameters.size() ? &declaration.parameters[index] : nullptr;
            values.emplace_back(ValueWithType{x.arguments[index].value.get(), parameter != nullptr ? &parameter->type : nullptr, parameter});
        }
        const auto hint = declaration.is_static ? std::optional{std::pair{x.callee->offset, std::string{"or add the type arguments before the ."}}} : std::nullopt;
        return find_types_for_values(owner, declaration.name, "arguments", parameters, declaration.return_type, values, x, expected, hint);
    }

    struct ValueWithType
    {
        const Expression* value;
        const TypeName* type; // how it is declared, null if there is a error
        const ParameterDeclaration* parameter; // null if it isn't a argument
    };

    std::optional<std::vector<Type>>
    find_types_for_values
    (
        ModuleChecker& owner, const std::string& name_of_generic, std::string_view kind, const std::vector<TypeParameter>& parameters, const std::optional<TypeName>& return_type,
        const std::vector<ValueWithType>& values, const Expression& x, const std::optional<Type>& expected,
        const std::optional<std::pair<Offset, std::string>>& hint // what else could be done if the types can't be found
    )
    {
        TypeArguments known;
        TypeArguments suggested; // from a #as, the arguments decide if they have another type
        if(expected && return_type)
        {
            owner.find_type_arguments(parameters, *return_type, *expected, cast_value == &x ? &suggested : &known);
        }
        // `let a: Shape& = new(circle)` is a pointer to the circle that is converted, and not a new Shape
        TypeArguments interfaces;
        std::erase_if(known, [&interfaces](const auto& x)
        {
            if(x.second.is_interface()) { interfaces.insert(x); }
            return x.second.is_interface();
        });

        auto has_error = false;
        std::vector<std::size_t> order;
        for(std::size_t index = 0; index < values.size(); index += 1) { order.emplace_back(index); }
        for(std::size_t next = 0; next < order.size(); next += 1)
        {
            const auto index = order[next];
            const auto& value = *values[index].value;
            const auto* const name = values[index].type;
            if(next < values.size() && name != nullptr && is_waiting_for_types(value, *name, parameters, known))
            {
                // the rest of the arguments could decide what it is
                order.emplace_back(index);
                continue;
            }
            const auto is_known = name != nullptr && is_using_unknown(parameters, *name, known) == false;
            auto known_or_suggested = known;
            known_or_suggested.insert(suggested.begin(), suggested.end());
            const auto has_wanted = name != nullptr && is_using_unknown(parameters, *name, known_or_suggested) == false;
            const auto wanted = has_wanted ? std::optional{owner.resolve_parameter_type(name_of_generic, *name, known_or_suggested, x.offset)} :
                name == nullptr ? std::nullopt :
                has_error && is_waiting_for_types(value, *name, parameters, known_or_suggested) ? std::optional{Type{}} :
                owner.resolve_known_in_function_type(parameters, name_of_generic, *name, known_or_suggested, x.offset);
            const auto* const parameter = values[index].parameter;
            if(parameter != nullptr && needs_empty(parameter->attributes))
            {
                empty_argument = &skip_grouping(value);
            }
            direct_function = parameter != nullptr && parameter->is_moved == false ? &skip_grouping(value) : nullptr;
            const auto is_checked = early_arguments.contains(value.uid.value); // to find a function in a overload
            const auto type = check(value, wanted);
            has_error = has_error || type.is_error();
            if(parameter != nullptr && parameter->is_moved)
            {
                // before the other arguments are checked, since they can't use it
                check_not_copied(value);
            }

            if(is_checked == false)
            {
                auto early = EarlyArgument{type, {}};
                find_known_in_value(value, {}, &early.known);
                early_arguments.insert_or_assign(value.uid.value, std::move(early));
            }
            else { early_arguments.at(value.uid.value).is_checked = false; }
            if(is_known == false && name != nullptr)
            {
                const auto is_converted = wanted &&
                (
                    type.can_decay_to(*wanted) ||
                    (type.strong == nullptr && type.kind == TypeKind::structure && wanted->kind == TypeKind::onion && wanted->onion->find_variant(type.structure).has_value())
                );
                owner.find_type_arguments(parameters, *name, is_converted ? *wanted : type, &known);
            }
            has_error = owner.find_types_from_traits(parameters, x.offset, &known) == false || has_error;
        }
        known.insert(suggested.begin(), suggested.end());
        known.insert(interfaces.begin(), interfaces.end());
        if(check_argument_traits(owner, name_of_generic, parameters, known, values, x.offset) == false)
        {
            return std::nullopt;
        }

        std::vector<Type> arguments;
        for(const auto& parameter: parameters)
        {
            const auto found = known.find(parameter.name);
            if(found != known.end())
            {
                arguments.emplace_back(found->second);
                continue;
            }
            if(has_error)
            {
                mark_as_dependent(x);
                return std::nullopt;
            }
            reporter->error(x.offset, fmt::format("Can't find out what '{}' is in '{}' from the {}, or from how the result is used", parameter.name, name_of_generic, kind));
            reporter->note(parameter.offset, "declared here");
            if(hint)
            {
                reporter->note(hint->first, hint->second);
            }
            return std::nullopt;
        }
        return arguments;
    }

    /// Get the function to call when a generic function is used. Returns null if there is a error.
    const FunctionInfo*
    find_or_make_function(GenericFunction* generic, const CallExpression& x, const std::optional<Type>& expected)
    {
        const auto& declaration = *generic->info.declaration;
        auto& owner = *generic->checker;
        auto found = find_types_for_call(owner, declaration, declaration.type_parameters, x, expected);
        if(found.has_value() == false)
        {
            return nullptr;
        }

        auto& arguments = *found;
        for(const auto& [types, function]: generic->functions)
        {
            if(types == arguments)
            {
                return function;
            }
        }
        if(std::any_of(arguments.begin(), arguments.end(), [](const Type& type) { return find_type_depth(type) >= max_type_depth; }))
        {
            reporter->error(x.offset, fmt::format("There are too many types inside of each other in the types for '{}'", declaration.name));
            return nullptr;
        }
        if(owner.is_done)
        {
            // only for suggestions, see find_or_make_type
            reporter->error(x.offset, "This function isn't used by the program");
            return nullptr;
        }
        return owner.make_function(generic, std::move(arguments), x.offset);
    }

    const FunctionInfo*
    make_function(GenericFunction* generic, std::vector<Type> arguments, const Offset& offset, bool is_placeholder = false)
    {
        const auto& declaration = *generic->info.declaration;
        auto* target = find_target(arguments);
        auto context = std::make_shared<GenericContext>(GenericContext{this, target, {}, {"", offset}, nullptr, is_placeholder});
        for(std::size_t index = 0; index < arguments.size(); index += 1)
        {
            context->arguments.insert({declaration.type_parameters[index].name, arguments[index]});
            context->description.type += (index == 0 ? declaration.name + "<" : ", ") + arguments[index].to_string();
        }
        context->description.type += ">";

        FunctionInfo* info = nullptr;
        use_context(context.get(), [&]() { info = add_function(declaration, nullptr, arguments); });
        add_generic_modules(target, arguments);
        generic->functions.emplace_back(std::move(arguments), info);
        generic_state->functions.insert({info, context});
        generic_state->unchecked_functions.emplace_back(info);
        return info;
    }



    // --------------------------------------------------------------------------------------------
    // traits

    void
    explain_placeholder(const Type& type, const Offset& offset)
    {
        if(type.kind == TypeKind::structure && type.structure->is_placeholder)
        {
            reporter->note(offset, fmt::format("only the functions in the traits of {} can be used", type.to_string()));
        }
    }

    static bool
    has_traits(const std::vector<TypeParameter>& parameters)
    {
        return std::any_of(parameters.begin(), parameters.end(), [](const TypeParameter& x) { return x.traits.empty() == false; });
    }

    void
    add_interface(const StructDeclaration& x)
    {
        auto declaration = TraitDeclaration{{}, x.is_exported, x.name, x.offset, x.functions, x.type_parameters};
        auto added = std::make_unique<GenericState::Interface>(GenericState::Interface{std::move(declaration), TraitInfo{x.name, x.offset, this, nullptr}});
        added->info.declaration = &added->declaration;
        generic_state->interfaces.insert({&x, std::move(added)});
    }

    /// Returns null if it isn't the name of a interface
    const TraitInfo*
    find_interface(const std::string& name)
    {
        const auto* structure = find_symbol<StructInfo>(name);
        const auto* generic = structure == nullptr ? find_symbol<GenericInfo>(name) : nullptr;
        const auto* declaration = structure != nullptr ? structure->interface : generic != nullptr ? generic->structure : nullptr;
        return declaration != nullptr && declaration->is_interface ? &generic_state->interfaces.at(declaration)->info : nullptr;
    }

    /// The functions that a struct needs to be used as the interface
    UsedTrait
    find_trait_of_interface(const StructInfo& interface) const
    {
        const auto& info = generic_state->interfaces.at(interface.interface)->info;
        auto ret = UsedTrait{&info, {}, type_from_struct(&interface).to_string()};
        for(std::size_t index = 0; index < interface.arguments.size(); index += 1)
        {
            ret.arguments.insert({info.declaration->type_parameters[index].name, interface.arguments[index]});
        }
        return ret;
    }

    /// Reports a error and returns null if it can't be used
    const TraitInfo*
    find_trait(const TypeName& name)
    {
        const auto* info = find_symbol<TraitInfo>(name.name);
        if(info == nullptr) { info = find_interface(name.name); }
        tell_symbol(name.name, name.offset);
        if(info == nullptr)
        {
            tell_unknown(UnknownName::Kind::trait, name.name, name.offset);
            const auto is_known = symbols.contains(name.name) || find_builtin_type(name.name);
            reporter->error(name.offset, is_known ? fmt::format("'{}' isn't a trait", name.name) : fmt::format("There is no trait named '{}'", name.name));
            return nullptr;
        }
        const auto expected = info->declaration->type_parameters.size();
        if(name.arguments.size() != expected)
        {
            reporter->error(name.offset, fmt::format("'{}' needs {} type argument(s) but got {}", name.name, expected, name.arguments.size()));
            return nullptr;
        }
        return info;
    }

    /// The types in known are used in the arguments. The ones that aren't known could be anything.
    std::optional<UsedTrait>
    resolve_trait(const TypeName& name, const std::vector<TypeParameter>& parameters, const TypeArguments& known, const Offset& offset)
    {
        const auto* info = find_trait(name);
        if(info == nullptr)
        {
            return std::nullopt;
        }
        auto ret = UsedTrait{info, {}, name.name};
        for(std::size_t index = 0; index < name.arguments.size(); index += 1)
        {
            const auto& argument = name.arguments[index];
            const auto type = is_using_unknown(parameters, argument, known) ? Type{} : resolve_parameter_type(name.name, argument, known, offset);
            ret.arguments.insert({info->declaration->type_parameters[index].name, type});
            ret.name += (index == 0 ? "<" : ", ") + (type.is_error() ? argument.name : type.to_string());
        }
        ret.name += name.arguments.empty() ? "" : ">";
        return ret;
    }

    /// The trait that structs need to be used with `??` and `?.`
    static bool
    is_nullish_trait(const TraitInfo& info)
    {
        return info.checker->module.name == nullish_module_name && info.name == nullish_trait_name;
    }

    /// Is the trait written after the name of the struct?
    bool
    is_declared_as_nullish(const StructDeclaration& declaration)
    {
        return std::any_of(declaration.traits.begin(), declaration.traits.end(), [this](const TypeName& name)
        {
            const auto* info = find_symbol<TraitInfo>(name.name);
            return info != nullptr && is_nullish_trait(*info);
        });
    }

    static bool
    is_nullish(const StructInfo& structure)
    {
        const auto* embedded = structure.find_embedded();
        return structure.is_nullish || (embedded != nullptr && embedded->type.structure != nullptr && is_nullish(*embedded->type.structure));
    }

    /// The function with the same name and argument names as in the trait
    FoundFunction
    find_same_function(const StructInfo& structure, const FunctionDeclaration& declaration) const
    {
        for(const auto& found: declaration.is_static ? find_static_functions(structure, declaration.name) : find_methods(structure, declaration.name))
        {
            if(has_same_signature(*found.member->declaration, declaration))
            {
                return found;
            }
        }
        return {};
    }

    /// Returns null if there is a error
    const FunctionInfo*
    get_function(const FoundFunction& found)
    {
        return found.member->function != nullptr ? found.member->function : declare_generic_function(found.structure, *found.member->declaration);
    }

    /// In `T: ArrayLike<U>` the functions in T says what U is. Returns false if something could be found if there weren't any errors.
    bool
    find_types_from_traits(const std::vector<TypeParameter>& parameters, const Offset& offset, TypeArguments* known)
    {
        auto is_ok = true;
        for(const auto& parameter: parameters)
        {
            const auto type = known->find(parameter.name);
            if(type == known->end() || type->second.kind != TypeKind::structure)
            {
                continue;
            }
            const auto& structure = *type->second.structure;
            for(const auto& name: parameter.traits)
            {
                const auto is_known = std::none_of(name.arguments.begin(), name.arguments.end(), [&](const TypeName& x) { return is_using_unknown(parameters, x, *known); });
                const auto* trait = is_known ? nullptr : find_trait(name);
                if(trait == nullptr)
                {
                    continue;
                }

                const auto& declaration = *trait->declaration;
                TypeArguments from_trait;
                const auto compare = [&](const TypeName& declared, const Type& actual)
                {
                    is_ok = is_ok && actual.is_error() == false;
                    trait->checker->find_type_arguments(declaration.type_parameters, declared, actual, &from_trait);
                };
                for(const auto& function: declaration.functions)
                {
                    const auto found = find_same_function(structure, function);
                    const auto* actual = found.member != nullptr ? get_function(found) : nullptr;
                    if(actual == nullptr)
                    {
                        continue;
                    }
                    const std::size_t first_parameter = actual->has_this() ? 1 : 0;
                    for(std::size_t index = 0; index < function.parameters.size(); index += 1)
                    {
                        compare(function.parameters[index].type, actual->parameters[first_parameter + index].type);
                    }
                    if(function.return_type)
                    {
                        compare(*function.return_type, find_return_type(actual, offset));
                    }
                }
                for(std::size_t index = 0; index < name.arguments.size(); index += 1)
                {
                    if(const auto found = from_trait.find(declaration.type_parameters[index].name); found != from_trait.end())
                    {
                        find_type_arguments(parameters, name.arguments[index], found->second, known);
                    }
                }
            }
        }
        return is_ok;
    }

    /// Everything that needs to change before the type has the trait. It is empty if the type has it.
    std::vector<TraitProblem>
    find_trait_problems(const Type& type, const UsedTrait& trait, const Offset& offset)
    {
        const auto& functions = trait.info->declaration->functions;
        if(type.is_error() || functions.empty())
        {
            return {};
        }
        if(type.kind != TypeKind::structure)
        {
            const auto is_pointer = type.kind == TypeKind::pointer;
            if(is_pointer && type.pointer->type.is_interface()) { return {{offset, "it is a pointer, and what it points to can't be used without one"}}; }
            return {{offset, is_pointer ? "it is a pointer, write * before the value to use what it points to" : "only structs have functions"}};
        }

        std::vector<TraitProblem> ret;
        auto types = trait.arguments;
        types.insert({self_type_name, type});
        const auto resolve = [&](const TypeName& name) { return trait.info->checker->resolve_parameter_type(trait.name, name, types, offset); };
        const auto is_same = [](const Type& lhs, const Type& rhs) { return lhs.is_error() || rhs.is_error() || lhs == rhs; };
        for(const auto& expected: functions)
        {
            const auto signature = signature_to_string(expected);
            const auto found = find_same_function(*type.structure, expected);
            if(found.member == nullptr)
            {
                const auto kind = expected.is_static ? "static " : "";
                const auto others = type.structure->find_functions(expected.name);
                const auto other = std::find_if(others.begin(), others.end(), [&](const FoundFunction& x) { return has_same_signature(*x.member->declaration, expected); });
                if(other != others.end())
                {
                    ret.emplace_back(TraitProblem{other->member->offset, fmt::format("'{}' {}", signature, expected.is_static ? "needs to be static" : "can't be static")});
                }
                else if(others.empty() == false)
                {
                    ret.emplace_back(TraitProblem{others[0].member->offset, fmt::format("'{}' needs to be '{}'", signature_to_string(*others[0].member->declaration), signature)});
                }
                else
                {
                    ret.emplace_back(TraitProblem{expected.offset, fmt::format("there is no {}{} '{}'", kind, expected.kind == FunctionKind::func ? "func" : "proc", signature)});
                }
                continue;
            }

            if(auto* listener = find_listener()) { listener->on_implements(found.member->offset, expected.offset); }
            const auto* function = get_function(found);
            if(function == nullptr)
            {
                continue;
            }
            const auto& actual = *function->declaration;
            const auto add = [&](const Offset& where, const std::string& message) { ret.emplace_back(TraitProblem{where, fmt::format("'{}' {}", signature, message)}); };
            if(expected.kind == FunctionKind::func && actual.kind == FunctionKind::proc)
            {
                add(actual.offset, "needs to be a func");
            }
            if(actual.is_this_mutable && expected.is_this_mutable == false)
            {
                add(actual.offset, "can't be mut");
            }
            if(function->is_returning_reference())
            {
                add(actual.offset, fmt::format("returns a value that {} still owns", type.to_string()));
            }

            const std::size_t first_parameter = function->has_this() ? 1 : 0;
            for(std::size_t index = 0; index < expected.parameters.size(); index += 1)
            {
                const auto& parameter = expected.parameters[index];
                const auto& actual_parameter = function->parameters[first_parameter + index];
                const auto& where = actual.parameters[index].offset;
                const auto parameter_type = resolve(parameter.type);
                if(is_same(parameter_type, actual_parameter.type) == false)
                {
                    add(where, fmt::format("needs to have {} as the type of '{}', but it is {}", parameter_type.to_string(), actual_parameter.name, actual_parameter.type.to_string()));
                }
                const auto kind = parameter.is_mutable ? "mut" : parameter.is_moved ? "move" : "";
                const auto actual_kind = actual_parameter.is_mutable ? "mut" : actual_parameter.is_moved ? "move" : "";
                if(std::string_view{kind} != actual_kind)
                {
                    add(where, std::string_view{kind}.empty()
                        ? fmt::format("can't have {} before '{}'", actual_kind, actual_parameter.name)
                        : fmt::format("needs to have {} before '{}'", kind, actual_parameter.name));
                }
            }

            const auto actual_return_type = find_return_type(function, offset);
            if(is_returning_auto(expected))
            {
                if(actual_return_type.kind == TypeKind::nothing) { add(actual.offset, "needs to return something"); }
                continue;
            }
            const auto return_type = expected.return_type ? resolve(*expected.return_type) : type_from_kind(TypeKind::nothing);
            if(is_same(return_type, actual_return_type) == false)
            {
                const auto describe = [](const Type& x) { return x.kind == TypeKind::nothing ? std::string{"nothing"} : x.to_string(); };
                add(actual.offset, fmt::format("needs to return {}, but it returns {}", describe(return_type), describe(actual_return_type)));
            }
        }
        return ret;
    }

    /// Returns false, and reports a error, if there are any problems
    bool
    report_trait_problems(const Offset& offset, const std::string& message, const std::vector<TraitProblem>& problems)
    {
        if(problems.empty())
        {
            return true;
        }
        reporter->error(offset, message);
        for(const auto& problem: problems)
        {
            reporter->note(problem.offset, problem.message);
        }
        return false;
    }

    /// Do the types that are found for a call have the traits they need?
    bool
    check_argument_traits
    (
        ModuleChecker& owner, const std::string& name_of_generic, const std::vector<TypeParameter>& parameters, const TypeArguments& known,
        const std::vector<ValueWithType>& values, const Offset& offset
    )
    {
        auto is_ok = true;
        for(const auto& parameter: parameters)
        {
            const auto type = known.find(parameter.name);
            if(type == known.end())
            {
                continue;
            }
            const auto value = std::find_if(values.begin(), values.end(), [&parameter](const ValueWithType& x)
            {
                return x.type != nullptr && x.type->kind == TypeNameKind::named && x.type->scope.empty() && x.type->name == parameter.name && x.type->pointers.empty();
            });
            const auto& where = value != values.end() ? value->value->offset : offset;
            const auto type_name = type->second.to_string();
            const auto description = value != values.end()
                ? fmt::format("Can't pass '{}' to '{}', since {}", source_of(*value->value), name_of_generic, type_name)
                : fmt::format("Can't use {} as '{}' in '{}', since it", type_name, parameter.name, name_of_generic);
            for(const auto& name: parameter.traits)
            {
                if(const auto trait = owner.resolve_trait(name, parameters, known, offset))
                {
                    const auto message = fmt::format("{} doesn't satisfy {}", description, trait->name);
                    is_ok = report_trait_problems(where, message, find_trait_problems(type->second, *trait, where)) && is_ok;
                }
            }
        }
        return is_ok;
    }

    /// For types with written arguments, like `Set<Ship>`
    void
    check_type_argument_traits(const GenericState::UncheckedArguments& x)
    {
        const auto& parameters = x.generic->parameters();
        TypeArguments known;
        for(std::size_t index = 0; index < parameters.size(); index += 1)
        {
            known.insert({parameters[index].name, x.arguments[index]});
        }
        use_context(nullptr, [&]()
        {
            reporter->contexts = x.contexts;
            if(check_argument_traits(*this, x.generic->name, parameters, known, {}, x.offset))
            {
                return;
            }
            const auto made = std::find_if(x.generic->types.begin(), x.generic->types.end(), [&x](const auto& type) { return type.first == x.arguments; });
            if(made != x.generic->types.end() && made->second.structure != nullptr)
            {
                generic_state->structs_without_traits.insert({made->second.structure, describe_error(x.offset, "A type argument doesn't have the traits it needs")});
            }
        });
    }

    void
    check_all_type_arguments()
    {
        for(const auto& x: std::exchange(generic_state->unchecked_arguments, {}))
        {
            x.generic->checker->check_type_argument_traits(x);
        }
    }

    /// For `struct Name: Trait {}`
    void
    check_traits_of_struct(const StructInfo& structure, const StructDeclaration& declaration)
    {
        for(const auto& name: declaration.traits)
        {
            const auto trait = resolve_trait(name, declaration.type_parameters, type_arguments, name.offset);
            if(trait.has_value() == false)
            {
                continue;
            }
            const auto type = type_from_struct(&structure);
            const auto is_unknown = std::any_of(structure.arguments.begin(), structure.arguments.end(), [](const Type& x) { return x.is_error(); });
            const auto type_name = is_unknown ? structure.name : type.to_string();
            report_trait_problems(name.offset, fmt::format("{} doesn't satisfy {}", type_name, trait->name), find_trait_problems(type, *trait, name.offset));

            // they can't be removed, so they are used
            for(const auto& expected: trait->info->declaration->functions)
            {
                const auto found = find_same_function(structure, expected);
                for(const auto& [function, usage]: usage_from_member)
                {
                    if(found.member != nullptr && found.member->function == function)
                    {
                        usages[usage].is_used = true;
                    }
                }
            }
        }
    }

    void
    check_declared_traits()
    {
        for(const auto& [structure, declaration]: declared_structs)
        {
            check_traits_of_struct(*structure, *declaration);
        }
    }

    /// A struct that only has the functions in the traits. The other types are used in the arguments of the traits.
    void
    add_trait_functions(StructInfo* structure, const std::vector<UsedTrait>& used)
    {
        for(const auto& trait: used)
        {
            auto context = GenericContext{trait.info->checker, generic_state->placeholders, trait.arguments, {"", structure->offset}, nullptr, true};
            context.arguments.insert({self_type_name, type_from_struct(structure)});
            for(const auto& function: trait.info->declaration->functions)
            {
                // more than one trait could have the same function
                if(find_same_function(*structure, function).member != nullptr)
                {
                    continue;
                }
                trait.info->checker->use_context(&context, [&]()
                {
                    const auto* info = trait.info->checker->add_function(function, structure);
                    structure->functions.emplace_back(MemberFunction{function.name, &function, info, function.offset});
                });
            }
        }
    }

    StructInfo*
    add_placeholder(const std::string& name, const Offset& offset)
    {
        auto& structs = generic_state->placeholders->checked->structs;
        structs.emplace_back(std::make_unique<StructInfo>(StructInfo{placeholder_module_name, name, offset, nullptr, "", {}}));
        structs.back()->is_placeholder = true;
        generic_state->unsorted.emplace_back(generic_state->placeholders, structs.back().get());
        return structs.back().get();
    }

    /// Types to check something generic with. They are errors if the type parameter has no traits, since then it could be used for anything.
    /// Unless it always should be known, then there are more errors but also more that is known about the code.
    std::vector<Type>
    make_placeholders(const std::vector<TypeParameter>& parameters, bool is_always_known = false)
    {
        TypeArguments known;
        std::vector<std::pair<StructInfo*, const TypeParameter*>> structs;
        for(const auto& parameter: parameters)
        {
            auto type = Type{};
            if(parameter.traits.empty() == false || is_always_known)
            {
                structs.emplace_back(add_placeholder(parameter.name, parameter.offset), &parameter);
                type = type_from_struct(structs.back().first);
            }
            known.insert({parameter.name, type});
        }
        for(const auto& [structure, parameter]: structs)
        {
            std::vector<UsedTrait> used;
            for(const auto& name: parameter->traits)
            {
                if(const auto trait = resolve_trait(name, parameters, known, parameter->offset))
                {
                    used.emplace_back(*trait);
                }
            }
            structure->is_nullish = std::any_of(used.begin(), used.end(), [](const UsedTrait& x) { return is_nullish_trait(*x.info); });
            add_trait_functions(structure, used);
        }

        std::vector<Type> ret;
        for(const auto& parameter: parameters)
        {
            ret.emplace_back(known.at(parameter.name));
        }
        return ret;
    }

    /// Generic code is checked for each type it is used with, but if there are traits then it is also checked that it only uses them.
    void
    check_with_placeholders()
    {
        for(const auto& trait: traits)
        {
            for(const auto& function: trait->declaration->functions)
            {
                check_name(function.name, function.offset);
                const auto first = std::find_if(trait->declaration->functions.begin(), trait->declaration->functions.end(), [&function](const FunctionDeclaration& other)
                {
                    return has_same_signature(other, function);
                });
                if(&*first != &function)
                {
                    report_same_signature(function, function.offset, fmt::format(" in '{}'", trait->name));
                    reporter->note(first->offset, "declared here");
                }
            }
            auto used = UsedTrait{trait.get(), {}, trait->name};
            for(const auto& parameter: trait->declaration->type_parameters)
            {
                used.arguments.insert({parameter.name, Type{}});
            }
            add_trait_functions(add_placeholder(self_type_name, trait->offset), {used});
        }

        const auto add_function = [this](const FunctionInfo* function)
        {
            generic_state->placeholder_functions.insert({function->declaration, GenericState::PlaceholderFunction{const_cast<FunctionInfo*>(function), this, std::nullopt}});
        };
        for(const auto& generic: generic_functions)
        {
            const auto& declaration = *generic->info.declaration;
            if(has_traits(declaration.type_parameters))
            {
                add_function(make_function(generic.get(), make_placeholders(declaration.type_parameters), declaration.offset, true));
            }
        }
        for(const auto& generic: generics)
        {
            const auto has_types = has_traits(generic->parameters());
            const auto has_declared = generic->structure != nullptr && generic->structure->traits.empty() == false;
            if(has_types == false && has_declared == false && generic->definition == nullptr)
            {
                continue;
            }
            const auto type = make_type(generic.get(), make_placeholders(generic->parameters()), generic->offset, true, has_types == false);
            if(generic->structure == nullptr || has_types == false)
            {
                continue;
            }
            for(const auto& member: type.structure->functions)
            {
                if(member.function == nullptr)
                {
                    declare_generic_function(type.structure, *member.declaration);
                }
                add_function(member.function);
            }
        }
    }

    /// Generic code is only checked for the types that are used, and then nothing is known if there are none.
    void
    check_all_generic()
    {
        const auto first_usage = usages.size();
        for(const auto& generic: generic_functions)
        {
            const auto& declaration = *generic->info.declaration;
            make_function(generic.get(), make_placeholders(declaration.type_parameters, true), declaration.offset, true);
        }
        for(const auto& generic: generics)
        {
            const auto type = make_type(generic.get(), make_placeholders(generic->parameters(), true), generic->offset, true);
            if(type.structure == nullptr) { continue; }
            for(const auto& member: type.structure->functions)
            {
                if(member.function == nullptr) { declare_generic_function(type.structure, *member.declaration); }
            }
        }
        check_generic_types();
        // because of a error it might not be known what uses a variable, but it is known what is used
        for(auto index = first_usage; index < usages.size(); index += 1) { usages[index].is_used = true; }
    }

    void
    check_generic_types()
    {
        while(generic_state->unchecked_functions.empty() == false || generic_state->unchecked_structs.empty() == false || generic_state->unchecked_arguments.empty() == false
            || generic_state->unchecked_defaults.empty() == false)
        {
            check_defaults();
            check_all_type_arguments();
            for(const auto* structure: std::exchange(generic_state->unchecked_structs, {}))
            {
                const auto context = generic_state->structs.at(structure);
                context->checker->use_context(context.get(), [&]() { context->checker->check_generic_struct(*structure); });
            }
            for(auto* function: std::exchange(generic_state->unchecked_functions, {}))
            {
                check_function_once(function);
            }
        }
    }

    void
    check_generic_struct(const StructInfo& structure)
    {
        for(const auto& member: structure.functions)
        {
            check_name(member.name, member.offset);
            // finds itself if there are no others
            const auto first = std::find_if(structure.functions.begin(), structure.functions.end(), [&member](const MemberFunction& other)
            {
                return has_same_signature(*other.declaration, *member.declaration);
            });
            if(&*first != &member)
            {
                report_same_signature(*member.declaration, member.offset, fmt::format(" in '{}'", structure.name));
                reporter->note(first->offset, "declared here");
            }
        }
        check_struct_function_names(structure);
        if(is_only_for_suggestions == false)
        {
            check_traits_of_struct(structure, *generic_state->structs.at(&structure)->generic->structure);
        }
    }

    /// it could be checked already, if it returns #auto
    void
    check_function_once(FunctionInfo* info)
    {
        const auto context = find_context(info);
        auto* checker = context != nullptr ? context->checker : this;
        if(checker->function_status.contains(info) == false)
        {
            checker->check_function(info);
        }
    }

    void
    resolve_types()
    {
        Structs structs;
        for(const auto& [info, declaration]: declared_structs)
        {
            structs.emplace_back(info, &declaration->fields);
        }
        Unions unions;
        for(const auto& [info, declaration]: declared_unions)
        {
            unions.emplace_back(info, declaration);
        }
        resolve_structs_and_unions(std::move(structs), unions);
        for(const auto& [info, declaration]: declared_structs)
        {
            resolve_collection(info, *declaration);
        }
    }

    using Structs = std::vector<std::pair<StructInfo*, const std::vector<FieldDeclaration>*>>;
    using Unions = std::vector<std::pair<UnionInfo*, const UnionDeclaration*>>;

    void
    resolve_structs_and_unions(Structs structs, const Unions& unions)
    {
        // all variants need to be known before a field can refer to one
        for(const auto& [info, declaration]: unions)
        {
            resolve_variants(info, *declaration, &structs);
        }
        resolve_typedefs();
        for(const auto& [info, fields]: structs)
        {
            resolve_fields(info, *fields);
        }
    }

    /// The variants that are declared in the union are added to structs
    void
    resolve_variants(UnionInfo* info, const UnionDeclaration& declaration, Structs* structs)
    {
        if(declaration.variants.empty())
        {
            reporter->error(declaration.offset, "A union needs at least one variant");
        }

        for(const auto& variant: declaration.variants)
        {
            if(info->find_variant(variant.name))
            {
                reporter->error(variant.offset, fmt::format("There is already a variant named '{}'", variant.name));
            }
            else if(variant.fields)
            {
                check_name(variant.name, variant.offset);
                auto* structure = add_struct(variant.name, variant.offset, info);
                structs->emplace_back(structure, &*variant.fields);
                info->variants.emplace_back(structure);
            }
            else if(const auto* structure = find_symbol<StructInfo>(variant.name); structure != nullptr)
            {
                tell_symbol(variant.name, variant.offset);
                if(structure->interface != nullptr) { report_interface_as_value(type_from_struct(structure), variant.offset); }
                else { info->variants.emplace_back(structure); }
            }
            else if(find_symbol<TypedefInfo>(variant.name) != nullptr)
            {
                reporter->error(variant.offset, fmt::format("'{}' isn't a struct, variants need the real name of the struct", variant.name));
            }
            else if(find_symbol<GenericInfo>(variant.name) != nullptr || type_arguments.contains(variant.name))
            {
                reporter->error(variant.offset, fmt::format("'{}' is generic, so it can't be used as a variant", variant.name));
            }
            else
            {
                reporter->error
                (
                    variant.offset,
                    fmt::format("There is no struct named '{}', add {{}} after the name to declare it here", variant.name)
                );
            }
        }
    }

    void
    resolve_fields(StructInfo* info, const std::vector<FieldDeclaration>& fields)
    {
        for(const auto& field: fields)
        {
            check_name(field.name, field.offset);
            if(info->find_field(field.name) != nullptr)
            {
                reporter->error(field.offset, fmt::format("There is already a field named '{}'", field.name));
                continue;
            }
            auto type = resolve_or_declare_type(field.type, field.name);
            if(field.is_embedded && type.is_error() == false && (type.kind != TypeKind::structure || type.structure->is_tuple))
            {
                reporter->error(field.offset, fmt::format("Only structs can be extended, but {} isn't a struct", type.to_string()));
                type = {};
            }
            info->fields.emplace_back(FieldInfo{field.name, type, field.offset, field.is_embedded, field.is_let});
            if(field.default_kind != DefaultKind::required) { add_default(info, field); }
        }
    }

    /// The value of the last field is checked later, since all types and consts have to be declared
    void
    add_default(StructInfo* info, const FieldDeclaration& field)
    {
        auto added = std::make_shared<FieldDefault>(FieldDefault{field.default_kind, field.default_value.get(), std::make_shared<CheckedCode>()});
        info->fields.back().default_value = added;

        const auto index = info->fields.size() - 1;
        const auto has_context = reporter->contexts.empty() == false;
        auto context = GenericContext{this, output, type_arguments, has_context ? reporter->contexts.back() : Reporter::Context{"", field.offset}, nullptr, has_context == false};
        added->check = [this, info, index, x = added.get(), context, known_types = local_types]()
        {
            const auto& checked = info->fields[index];
            use_context(&context, [&]() { check_default(checked, x, known_types); });
        };
        generic_state->unchecked_defaults.emplace_back(std::move(added));
    }

    void
    check_default(const FieldInfo& field, FieldDefault* x, const std::map<std::string, LocalType>& known_types)
    {
        // it isn't in a function, but it could be used in the middle of one
        const auto declaration = FunctionDeclaration{{}, false, FunctionKind::func, "", field.offset, {}, std::nullopt, std::nullopt, {}, {}, {}, {}};
        auto info = FunctionInfo{};
        info.declaration = &declaration;
        info.return_type = type_from_kind(TypeKind::nothing);
        check_function_in_context(&info, nullptr, [&]()
        {
            current_function = nullptr;
            root_function = nullptr;
            local_types = known_types;
            code = x->code.get();
            reporter->failure = &x->error;
            if(x->kind == DefaultKind::undefined)
            {
                if(field.type.can_be_undefined() == false)
                {
                    reporter->error(field.offset, fmt::format("'{}' can't be #undefined, since {} could have a pointer or a function in it", field.name, field.type.to_string()));
                }
                return;
            }
            const auto old_is_default = std::exchange(is_checking_default, true);
            check_stored(*x->value, field.type);
            check_constant(*x->value);
            is_checking_default = old_is_default;
        });
        function_status.erase(&info);
    }

    void
    check_defaults()
    {
        while(generic_state->unchecked_defaults.empty() == false)
        {
            for(const auto& x: std::exchange(generic_state->unchecked_defaults, {})) { check_default_once(x.get()); }
        }
    }

    static void
    check_default_once(FieldDefault* x)
    {
        if(x->check == nullptr) { return; }
        const auto check = std::exchange(x->check, nullptr);
        x->is_checking = true;
        check();
        x->is_checking = false;
    }

    /// The field isn't in a struct literal, so the default value is used
    void
    use_default(const FieldInfo& field, const Offset& offset)
    {
        auto* x = field.default_value.get();
        if(x->is_checking)
        {
            reporter->error(offset, fmt::format("The default value of '{}' can't be used here, since it depends on this", field.name));
            return;
        }
        const auto errors = reporter->errors;
        check_default_once(x);
        if(reporter->errors > errors && is_checking_consts)
        {
            reporter->note(offset, "the default value is used by this const, that only can use the ones before it");
        }
        if(x->error) { reporter->mark_as_failed(describe_error(offset, "This depends on something that has a error")); }
    }

    static std::string_view
    kind_to_string(StructKind kind)
    {
        return kind == StructKind::array ? "#array" : kind == StructKind::dictionary ? "#dictionary" : "struct";
    }

    /// The function that decides what the types in a #array or #dictionary are. Returns null if there is none.
    static const FunctionDeclaration*
    find_get_function(const StructDeclaration& declaration)
    {
        const auto found = std::find_if(declaration.functions.begin(), declaration.functions.end(), is_get_function);
        return found != declaration.functions.end() ? &*found : nullptr;
    }

    /// Find out how a #array or #dictionary is stored
    void
    resolve_collection(StructInfo* info, const StructDeclaration& declaration)
    {
        if(declaration.kind == StructKind::regular)
        {
            return;
        }

        auto collection = CollectionInfo{};
        const auto kind = kind_to_string(declaration.kind);
        auto* const old_failure = std::exchange(reporter->failure, &collection.error);
        for(const auto& parameter: declaration.type_parameters)
        {
            collection.type_parameters.emplace_back(parameter.name);
        }
        for(const auto& attribute: declaration.attributes)
        {
            if(attribute.name != "cpp") { continue; }
            for(const auto& argument: attribute.arguments)
            {
                const auto* value = std::get_if<std::string>(&argument.value);
                if(argument.name != "type" && argument.name != "include")
                {
                    reporter->error(argument.offset, fmt::format("Unknown argument '{}', cpp has type and include for a {}", argument.name, kind));
                }
                else if(value == nullptr)
                {
                    reporter->error(argument.offset, fmt::format("'{}' needs to be a string", argument.name));
                }
                else if(argument.name == "type")
                {
                    collection.cpp_type = *value;
                }
                else if(value->starts_with('<') == false && value->starts_with('"') == false)
                {
                    reporter->error(argument.offset, "The include needs to be surrounded by <> or \"\"");
                }
                else
                {
                    collection.cpp_includes.emplace_back(*value);
                }
            }
        }
        if(collection.cpp_type.empty())
        {
            reporter->error(declaration.offset, fmt::format("'{}' needs a C++ type to store the values in, add [cpp(type: \"...\")] before it", declaration.name));
        }

        const auto* get = find_get_function(declaration);
        if(get == nullptr || get->return_type.has_value() == false)
        {
            reporter->error(declaration.offset, fmt::format("'{}' needs a function named get with one argument, that returns the type of the values", declaration.name));
        }
        else if(get->return_type->kind != TypeNameKind::named || get->parameters[0].type.kind != TypeNameKind::named)
        {
            reporter->error(get->offset, fmt::format("The types in get need to have names, since they are the types in the {}", kind));
        }
        else
        {
            const auto key = resolve_type(get->parameters[0].type);
            collection.value = resolve_type(*get->return_type);
            if(declaration.kind == StructKind::dictionary)
            {
                collection.key = key;
                if(key.is_error() == false && key.is_number() == false && key.kind != TypeKind::string && key.kind != TypeKind::boolean && key.kind != TypeKind::enumeration)
                {
                    reporter->error(declaration.offset, fmt::format("Only numbers, strings, bools and enums can be keys, not {}", key.to_string()));
                }
            }
            else if(key.is_error() == false && key != type_from_kind(TypeKind::i64))
            {
                reporter->error(get->parameters[0].offset, "The index in a #array needs to be a int");
            }
            if(key.is_error() || collection.value.is_error())
            {
                reporter->mark_as_failed(describe_error(declaration.offset, "This depends on something that has a error"));
            }
        }
        reporter->failure = old_failure;
        info->collection = std::move(collection);
    }

    /// For types that can be a anonymous struct. The name of what has the type is only used in the generated code.
    Type
    resolve_or_declare_type(const TypeName& type, const std::string& name, bool is_return_type = false)
    {
        if(type.kind == TypeNameKind::anonymous_union)
        {
            auto* onion = add_union("", type.offset, new_type_name("union", name));
            Structs structs;
            resolve_variants(onion, *type.onion, &structs);
            for(const auto& [info, fields]: structs)
            {
                resolve_fields(info, *fields);
            }
            sort_new_type(onion);
            return add_pointers(type_from_union(onion), type.pointers);
        }
        if(type.kind != TypeNameKind::anonymous)
        {
            return resolve_type(type);
        }

        auto* structure = add_struct("", type.offset, nullptr, is_return_type ? "cz_result_" + name : new_type_name("struct", name));
        resolve_fields(structure, *type.fields);
        sort_new_type(structure);
        return add_pointers(type_from_struct(structure), type.pointers);
    }

    void
    sort_new_type(const TypeInfo& type)
    {
        generic_state->unsorted.emplace_back(output, type);
        sort_made_types();
    }

    std::string
    new_type_name(std::string_view kind, const std::string& name)
    {
        return fmt::format("cz_{}_{}_{}", kind, output->next_type_id++, name);
    }

    Type
    resolve_type(const TypeName& type)
    {
        const auto ret = resolve_type_without_pointers(type);
        if(type.pointers.empty() && ret.is_interface())
        {
            report_interface_as_value(ret, type.offset);
            return {};
        }
        return add_pointers(ret, type.pointers);
    }

    void
    report_interface_as_value(const Type& type, const Offset& offset)
    {
        const auto name = type.to_string();
        reporter->error(offset, fmt::format("{} is a interface, so it can only be used behind a pointer. Write {}& to own it or {}* to look at it", name, name, name));
    }

    Type
    resolve_type_without_pointers(const TypeName& type)
    {
        if(type.kind == TypeNameKind::automatic)
        {
            // the parser already reported that it can't be used here
            reporter->mark_as_failed(describe_error(type.offset, "#auto can't be used here"));
            return {};
        }
        if(type.kind == TypeNameKind::nothing)
        {
            return type_from_kind(TypeKind::nothing);
        }
        if(type.kind == TypeNameKind::function)
        {
            std::vector<FunctionTypeInfo::Parameter> parameters;
            auto has_error = false;
            for(const auto& x: type.function->parameters)
            {
                parameters.emplace_back(FunctionTypeInfo::Parameter{resolve_type(x.type), x.is_mutable, x.is_moved});
                has_error = has_error || parameters.back().type.is_error();
            }
            const auto result_type = resolve_type(type.function->result);
            return has_error || result_type.is_error() ? Type{} : make_function_type(std::move(parameters), result_type);
        }
        if(type.kind == TypeNameKind::tuple)
        {
            std::vector<Type> types;
            for(const auto& x: type.arguments) { types.emplace_back(resolve_type(x)); }
            const auto has_error = std::any_of(types.begin(), types.end(), [](const Type& x) { return x.is_error(); });
            return has_error ? Type{} : type_from_struct(make_tuple(types));
        }
        assert(type.kind == TypeNameKind::named);
        const auto& main_name = type.scope.empty() ? type.name : type.scope;
        const auto argument = type_arguments.find(main_name);
        tell_symbol(main_name, type.offset);
        auto* generic = argument == type_arguments.end() ? find_symbol<GenericInfo>(main_name) : nullptr;
        auto main_type = Type{};
        if(generic != nullptr)
        {
            main_type = find_or_make_type(generic, type.arguments, type.offset);
            if(main_type.is_error())
            {
                return {};
            }
        }
        else if(type.arguments.empty() == false)
        {
            const auto is_known = argument != type_arguments.end() || find_builtin_type(main_name) || symbols.contains(main_name) || local_types.contains(main_name);
            reporter->error(type.offset, fmt::format("{} '{}'", is_known ? "Type arguments can only be used with generic types, not" : "There is no generic type named", main_name));
            return {};
        }
        else if(argument != type_arguments.end())
        {
            main_type = argument->second;
            if(main_type.is_error())
            {
                // it could be anything, see make_placeholders
                reporter->mark_as_failed(describe_error(type.offset, "This type isn't known"));
                return {};
            }
        }
        if(type.scope.empty() && main_type.is_error() == false)
        {
            return main_type;
        }

        if(type.scope.empty() == false)
        {
            const auto* onion = main_type.is_error() ? find_symbol<UnionInfo>(type.scope) : main_type.onion;
            if(const auto* info = find_symbol<TypedefInfo>(type.scope))
            {
                const auto scope = resolve_typedef(info, type.offset);
                if(scope.is_error())
                {
                    // already reported
                    reporter->mark_as_failed(describe_error(type.offset, "This depends on something that has a error"));
                    return {};
                }
                onion = scope.onion;
            }
            if(onion == nullptr)
            {
                reporter->error(type.offset, fmt::format("There is no union named '{}'", type.scope));
                return {};
            }

            const auto variant = onion->find_variant(type.name);
            if(variant.has_value() == false)
            {
                reporter->error(type.offset, fmt::format("There is no variant named '{}' in '{}'", type.name, type.scope));
                return {};
            }

            tell_name(type.name, type.offset, onion->variants[*variant]->offset, true);
            return type_from_struct(onion->variants[*variant]);
        }

        if(const auto builtin = find_builtin_type(type.name)) { return *builtin; }
        if(const auto* structure = find_symbol<StructInfo>(type.name)) { return type_from_struct(structure); }
        if(const auto* onion = find_symbol<UnionInfo>(type.name)) { return type_from_union(onion); }
        if(const auto* enumeration = find_symbol<EnumInfo>(type.name)) { return type_from_enum(enumeration); }
        if(const auto* info = find_symbol<TypedefInfo>(type.name)) { return resolve_typedef(info, type.offset); }

        if(find_symbol<TraitInfo>(type.name) != nullptr)
        {
            tell_unknown(UnknownName::Kind::type, type.name, type.offset);
            reporter->error(type.offset, fmt::format("'{}' is a trait and not a type, write <T: {}> after the name of the function and use T instead", type.name, type.name));
            return {};
        }
        tell_unknown(UnknownName::Kind::type, type.name, type.offset);
        reporter->error(type.offset, fmt::format("There is no type named '{}'", type.name));
        return {};
    }

    void
    sort_types()
    {
        for(const auto& x: result->structs) { sort_type(x.get()); }
        for(const auto& x: result->unions) { sort_type(x.get()); }
        output->can_sort_types = true;
    }

    /// The same as declaring them outside, except that only this function can use the names.
    void
    declare_local_types(const FunctionDeclaration& function)
    {
        const auto first_struct = result->structs.size();
        const auto first_union = result->unions.size();

        Structs structs;
        std::vector<std::pair<StructInfo*, const StructDeclaration*>> declared;
        for(const auto& x: function.structs)
        {
            if(can_declare_local_type(x.name, x.offset))
            {
                auto* info = add_struct(x.name, x.offset, nullptr, new_type_name("struct", x.name));
                info->hint_variables = &x.hint_variables;
                info->kind = x.kind;
                structs.emplace_back(info, &x.fields);
                declared.emplace_back(info, &x);
                add_local_type("struct", x.name, x.offset, info, check_attributes(x.attributes, x.kind != StructKind::regular));
            }
        }

        Unions unions;
        for(const auto& x: function.unions)
        {
            if(can_declare_local_type(x.name, x.offset))
            {
                auto* info = add_union(x.name, x.offset, new_type_name("union", x.name));
                unions.emplace_back(info, &x);
                add_local_type("union", x.name, x.offset, info, check_attributes(x.attributes));
            }
        }

        for(const auto& x: function.typedefs)
        {
            if(can_declare_local_type(x.name, x.offset))
            {
                add_local_type(typedef_kind(x), x.name, x.offset, add_typedef(x, true), check_attributes(x.attributes));
            }
        }

        for(const auto& x: function.enums)
        {
            if(can_declare_local_type(x.name, x.offset))
            {
                add_local_type("enum", x.name, x.offset, add_enum(x, new_type_name("enum", x.name)), check_attributes(x.attributes));
            }
        }

        // they can contain each other, so all need to be complete before they are sorted
        output->can_sort_types = false;
        resolve_structs_and_unions(std::move(structs), unions);
        for(const auto& [info, declaration]: declared)
        {
            resolve_collection(info, *declaration);
        }
        output->can_sort_types = true;

        for(std::size_t index = first_struct; index < result->structs.size(); index += 1)
        {
            sort_type(result->structs[index].get());
        }
        for(std::size_t index = first_union; index < result->unions.size(); index += 1)
        {
            sort_type(result->unions[index].get());
        }

        const auto first_function = result->functions.size();
        for(const auto& [info, declaration]: declared)
        {
            declare_struct_functions(info, *declaration, false);
        }
        for(const auto& [info, declaration]: declared)
        {
            check_struct_function_names(*info);
        }
        for(std::size_t index = first_function; index < result->functions.size(); index += 1)
        {
            auto* info = result->functions[index].get();
            local_types_from_member.insert({info, local_types});
            if(const auto context = find_context(current_function); context != nullptr)
            {
                generic_state->functions.insert({info, context});
                generic_state->unchecked_functions.emplace_back(info);
            }
        }
        for(const auto& [info, declaration]: declared)
        {
            check_traits_of_struct(*info, *declaration);
        }
    }

    bool
    can_declare_local_type(const std::string& name, const Offset& offset)
    {
        check_name(name, offset);
        if(find_builtin_type(name))
        {
            reporter->error(offset, fmt::format("'{}' is a built in type", name));
        }

        const auto local = local_types.find(name);
        const auto* found = local != local_types.end() ? &local->second.entry : find_entry(symbols, name);
        if(found != nullptr && found->is_from_all) { found = nullptr; }
        if(found != nullptr)
        {
            reporter->error(offset, fmt::format("'{}' is already declared", name));
            reporter->note(found->offset, "declared here");
        }
        return found == nullptr;
    }

    void
    add_local_type(std::string_view kind, const std::string& name, const Offset& offset, Symbol symbol, bool is_unused)
    {
        const auto usage = is_unused ? std::nullopt : std::optional{add_usage(fmt::format("The {} '{}'", kind, name), offset)};
        local_types.insert({name, LocalType{SymbolEntry{symbol, offset}, usage}});
    }

    /// The extended struct needs to be sorted, so it has no cycles.
    void
    check_extended_names(const StructInfo& structure)
    {
        const auto* embedded = structure.find_embedded();
        if(embedded == nullptr || embedded->type.structure == nullptr)
        {
            return;
        }
        for(const auto& field: structure.fields)
        {
            const auto path = embedded->type.structure->find_path(field.name);
            if(path.empty() == false)
            {
                reporter->error(field.offset, fmt::format("There is already a field named '{}' in the extended '{}'", field.name, embedded->type.to_string()));
                reporter->note(path.back()->offset, "declared here");
            }
        }
    }

    /// Sort what a field contains, and returns false if that is something that isn't finished yet
    bool
    sort_field_type(const Type& type)
    {
        if(type.kind == TypeKind::onion) { return sort_type(type.onion); }
        if(type.kind != TypeKind::structure) { return true; }
        if(type.structure->is_tuple == false) { return sort_type(type.structure); }
        auto is_ok = true;
        for(const auto& argument: type.structure->arguments) { is_ok = sort_field_type(argument) && is_ok; }
        return is_ok;
    }

    /// returns false if the type contains itself
    bool
    sort_type(const TypeInfo& type)
    {
        const auto& [module_name, name, offset] = std::visit([](const auto* x)
        {
            return std::make_tuple(x->module_name, x->name, x->offset);
        }, type);

        if(module_name != result->module->name)
        {
            // imported types can't refer to this module
            return true;
        }

        if(const auto [found, was_added] = output->sort_status.try_emplace(type, ModuleOutput::SortStatus::sorting); was_added == false)
        {
            return found->second == ModuleOutput::SortStatus::sorted;
        }

        auto is_ok = true;
        if(const auto* const* structure = std::get_if<const StructInfo*>(&type))
        {
            // the infos are owned by this checker, remove what closes a cycle so the type can be generated
            for(auto& field: const_cast<StructInfo*>(*structure)->fields)
            {
                if(sort_field_type(field.type) == false)
                {
                    field.type = {};
                    is_ok = false;
                }
            }
        }
        else
        {
            auto* onion = const_cast<UnionInfo*>(std::get<const UnionInfo*>(type));
            const auto removed = std::erase_if(onion->variants, [this](const StructInfo* variant) { return sort_type(variant) == false; });
            is_ok = removed == 0;
        }

        if(const auto* const* structure = std::get_if<const StructInfo*>(&type))
        {
            check_extended_names(**structure);
        }

        if(is_ok == false)
        {
            reporter->error(offset, name.empty() ? "This struct contains itself" : fmt::format("'{}' contains itself", name));
        }

        // only report a cycle once
        output->sort_status[type] = ModuleOutput::SortStatus::sorted;
        result->sorted_types.emplace_back(type);
        return true;
    }


    // --------------------------------------------------------------------------------------------
    // consts

    void
    check_consts()
    {
        is_checking_consts = true;
        for(const auto& declaration: module.consts)
        {
            const auto& x = *declaration.variable;
            std::optional<std::string> error;
            reporter->failure = &error;
            const auto type = check_initializer(x);
            reporter->failure = nullptr;

            result->consts.emplace_back(std::make_unique<ConstInfo>(ConstInfo{result->module->name, &x, type, std::move(error)}));
            auto* info = result->consts.back().get();
            info->value = evaluate_constant(*x.initializer);
            info->is_duplicate = declare_symbol
            (
                "const", x.name, x.name_offset, info, declaration.is_exported, check_attributes(x.attributes)
            ) == false;
        }
        is_checking_consts = false;
        for(const auto& name: consts_in_types) { mark_symbol_as_used(name); }
        check_defaults();
    }

    /// The value of a expression that already is checked, or nullopt if it isn't known while compiling.
    std::optional<ConstantValue>
    evaluate_constant(const Expression& expression)
    {
        const auto found_type = code->expression_types.find(expression.uid.value);
        const auto type = found_type != code->expression_types.end() ? found_type->second : Type{};
        const auto to_value = [&type](const std::optional<Integer>& value) -> std::optional<ConstantValue>
        {
            const auto size = type.kind == TypeKind::enumeration ? type.enumeration->size : type.underlying().kind;
            const auto* rules = type.rules();
            if(value && rules != nullptr && rules->modulus > 0)
            {
                const auto rest = value->magnitude % rules->modulus;
                return Integer{value->is_negative && rest > 0 ? rules->modulus - rest : rest, false};
            }
            const auto is_ok = value && (type.is_int() || type.is_fixed() || type.kind == TypeKind::enumeration) && is_in_range(*value, size);
            return is_ok ? std::optional<ConstantValue>{*value} : std::nullopt;
        };
        switch(expression.get_type())
        {
        case ExpressionType::grouping_expression:
            return evaluate_constant(*static_cast<const GroupingExpression&>(expression).expression);
        case ExpressionType::as_expression:
            {
                const auto& x = static_cast<const AsExpression&>(expression);
                const auto value = evaluate_constant(*x.value);
                const auto* number = value ? std::get_if<Integer>(&*value) : nullptr;
                const auto from = number != nullptr ? steps_in_one(code->expression_types.at(x.value->uid.value)) : 1;
                const auto to = steps_in_one(type);
                if(number == nullptr || from == to) { return value; }
                const auto converted = convert_steps(*number, from, to);
                return converted && is_in_range(*converted, type.underlying().kind) ? std::optional<ConstantValue>{*converted} : std::nullopt;
            }
        case ExpressionType::literal_expression:
            {
                const auto& value = static_cast<const LiteralExpression&>(expression).value;
                if(const auto* boolean = std::get_if<bool>(&value)) { return *boolean; }
                if(const auto* text = std::get_if<std::string>(&value)) { return *text; }
                if(type.is_fixed()) { return to_value(fixed_from_literal(value, false, *type.rules())); }
                const auto* number = std::get_if<u64>(&value);
                return number != nullptr ? to_value(Integer{*number, false}) : std::nullopt;
            }
        case ExpressionType::embed_expression:
            {
                const auto& content = static_cast<const EmbedExpression&>(expression).file->content;
                const auto text = content != nullptr && type.kind == TypeKind::string ? text_from_bytes(*content) : std::nullopt;
                return text ? std::optional<ConstantValue>{*text} : std::nullopt;
            }
        case ExpressionType::variantname_expression:
        case ExpressionType::getproperty_expression:
            {
                const auto found = code->enum_values.find(expression.uid.value);
                return found != code->enum_values.end() ? std::optional<ConstantValue>{found->second} : std::nullopt;
            }
        case ExpressionType::variable_expression:
            {
                const auto& name = static_cast<const VariableExpression&>(expression).name;
                if(const auto* local = find_local(name)) { return local->value; }
                const auto* constant = find_symbol<ConstInfo>(name);
                return constant != nullptr ? constant->value : std::nullopt;
            }
        case ExpressionType::unary_expression:
            {
                const auto& x = static_cast<const UnaryExpression&>(expression);
                if(x.op == TokenType::MINUS && x.right->get_type() == ExpressionType::literal_expression)
                {
                    // the smallest int doesn't fit without the minus
                    const auto& literal = static_cast<const LiteralExpression&>(*x.right).value;
                    if(type.is_fixed()) { return to_value(fixed_from_literal(literal, true, *type.rules())); }
                    const auto* number = std::get_if<u64>(&literal);
                    if(number != nullptr) { return to_value(Integer{*number, true}); }
                }
                const auto value = evaluate_constant(*x.right);
                const auto* boolean = value ? std::get_if<bool>(&*value) : nullptr;
                const auto* number = value ? std::get_if<Integer>(&*value) : nullptr;
                if(x.op == TokenType::BANG && boolean != nullptr) { return *boolean == false; }
                if(x.op == TokenType::MINUS && number != nullptr) { return to_value(calculate(TokenType::MINUS, Integer{}, *number)); }
                if(x.op == TokenType::TILDE && number != nullptr && type.is_bitset()) { return to_value(Integer{type.enumeration->mask() & ~number->magnitude, false}); }
                return std::nullopt;
            }
        case ExpressionType::binary_expression:
            {
                const auto& x = static_cast<const BinaryExpression&>(expression);
                const auto left = evaluate_constant(*x.left);
                const auto right = left ? evaluate_constant(*x.right) : std::nullopt;
                if(right.has_value() == false) { return std::nullopt; }
                if(x.op == TokenType::EQUAL_EQUAL) { return *left == *right; }
                if(x.op == TokenType::BANG_EQUAL) { return *left != *right; }
                if(const auto* text = std::get_if<std::string>(&*left); text != nullptr && x.op == TokenType::PLUS && std::holds_alternative<std::string>(*right))
                {
                    return *text + std::get<std::string>(*right);
                }
                if(std::holds_alternative<Integer>(*left) && std::holds_alternative<Integer>(*right))
                {
                    const auto lhs = std::get<Integer>(*left);
                    const auto rhs = std::get<Integer>(*right);
                    switch(x.op)
                    {
                    case TokenType::LESS: return lhs < rhs;
                    case TokenType::LESS_EQUAL: return lhs <= rhs;
                    case TokenType::GREATER: return lhs > rhs;
                    case TokenType::GREATER_EQUAL: return lhs >= rhs;
                    case TokenType::STAR: case TokenType::SLASH:
                        // the values are in steps, so the result is something else
                        if(type.is_fixed()) { return std::nullopt; }
                        [[fallthrough]];
                    default: return to_value(calculate(x.op, lhs, rhs));
                    }
                }
                return std::nullopt;
            }
        case ExpressionType::logical_expression:
            {
                const auto& x = static_cast<const LogicalExpression&>(expression);
                const auto left = evaluate_constant(*x.left);
                const auto right = left ? evaluate_constant(*x.right) : std::nullopt;
                if(right.has_value() == false || std::holds_alternative<bool>(*left) == false || std::holds_alternative<bool>(*right) == false) { return std::nullopt; }
                return x.op == TokenType::AND ? std::get<bool>(*left) && std::get<bool>(*right) : std::get<bool>(*left) || std::get<bool>(*right);
            }
        default:
            return std::nullopt;
        }
    }

    /// returns the type of the variable
    Type
    check_initializer(const VarStatement& x)
    {
        auto type = Type{};
        if(x.type && x.type->kind != TypeNameKind::automatic)
        {
            type = resolve_or_declare_type(*x.type, x.name);
            check_stored(*x.initializer, type);
        }
        else
        {
            type = check(*x.initializer, std::nullopt);
            if(type.kind == TypeKind::nothing)
            {
                reporter->error(x.initializer->offset, "This doesn't return a value");
                type = {};
            }
            check_not_copied(*x.initializer);
        }

        if(x.kind == VariableKind::const_variable)
        {
            if(type.is_owner())
            {
                reporter->error(x.name_offset, fmt::format("A const can't own something, but {} could", type.to_string()));
            }
            check_constant(*x.initializer);
        }

        return type;
    }

    /// The message is about a const, but default values have the same rules
    void
    report_not_constant(const Offset& offset, std::string message)
    {
        if(is_checking_default)
        {
            const auto start = message.find(" const");
            message.replace(start, 6, " default value");
        }
        reporter->error(offset, message);
    }

    void
    check_constant(const Expression& expression)
    {
        switch(expression.get_type())
        {
        case ExpressionType::literal_expression:
        case ExpressionType::null_expression:
        case ExpressionType::embed_expression:
            break;
        case ExpressionType::undefined_expression:
            if(is_checking_default == false) { reporter->error(expression.offset, "A const can't be #undefined"); }
            break;
        case ExpressionType::move_expression:
            check_constant(*static_cast<const MoveExpression&>(expression).value);
            break;
        case ExpressionType::dereference_expression:
            check_constant(*static_cast<const DereferenceExpression&>(expression).value);
            break;
        case ExpressionType::grouping_expression:
            check_constant(*static_cast<const GroupingExpression&>(expression).expression);
            break;
        case ExpressionType::as_expression:
            check_constant(*static_cast<const AsExpression&>(expression).value);
            break;
        case ExpressionType::unary_expression:
            check_constant(*static_cast<const UnaryExpression&>(expression).right);
            break;
        case ExpressionType::binary_expression:
            check_constant(*static_cast<const BinaryExpression&>(expression).left);
            check_constant(*static_cast<const BinaryExpression&>(expression).right);
            break;
        case ExpressionType::logical_expression:
            check_constant(*static_cast<const LogicalExpression&>(expression).left);
            check_constant(*static_cast<const LogicalExpression&>(expression).right);
            break;
        case ExpressionType::nullish_expression:
        case ExpressionType::safeaccess_expression:
        case ExpressionType::nullishvalue_expression:
        case ExpressionType::present_expression:
            report_not_constant(expression.offset, "?? and ?. can't be used in a const");
            break;
        case ExpressionType::pipeline_expression:
            // each one has a name in the generated code, that only is unique in this module
            if(is_checking_default) { reporter->error(expression.offset, "|> can't be used in a default value"); }
            check_constant(*static_cast<const PipelineExpression&>(expression).left);
            check_constant(*static_cast<const PipelineExpression&>(expression).right);
            break;
        case ExpressionType::generatedindex_expression: // reported when it is checked
        case ExpressionType::generatedvalues_expression:
        case ExpressionType::variantname_expression:
        case ExpressionType::type_expression:
        case ExpressionType::values_expression:
            break;
        case ExpressionType::index_expression:
            if(code->collections.contains(expression.uid.value) == false)
            {
                if(code->expression_types[expression.uid.value].is_error() == false)
                {
                    report_not_constant(expression.offset, "A const can't call functions");
                }
                break;
            }
            for(const auto& value: static_cast<const IndexExpression&>(expression).values)
            {
                check_constant(*value);
            }
            break;
        case ExpressionType::dictionary_expression:
            for(const auto& entry: static_cast<const DictionaryExpression&>(expression).entries)
            {
                check_constant(*entry.key);
                check_constant(*entry.value);
            }
            break;
        case ExpressionType::placeholder_expression:
            // the value is checked by the pipeline
            break;
        case ExpressionType::getproperty_expression:
            if(code->function_values.contains(expression.uid.value))
            {
                report_not_constant(expression.offset, "A function can't be used in a const");
                break;
            }
            check_constant(*static_cast<const GetPropertyExpression&>(expression).object);
            break;
        case ExpressionType::structliteral_expression:
            if(const auto& spread = static_cast<const StructLiteralExpression&>(expression).spread)
            {
                check_constant(*spread);
            }
            for(const auto& field: static_cast<const StructLiteralExpression&>(expression).fields)
            {
                check_constant(*field.value);
            }
            break;
        case ExpressionType::lambda_expression:
            report_not_constant(expression.offset, "A function can't be used in a const");
            break;
        case ExpressionType::variable_expression:
            {
                if(code->function_values.contains(expression.uid.value))
                {
                    report_not_constant(expression.offset, "A function can't be used in a const");
                    break;
                }
                const auto& name = static_cast<const VariableExpression&>(expression).name;
                const auto* local = find_local(name);
                if(local != nullptr && local->kind != LocalKind::const_variable)
                {
                    reporter->error(expression.offset, fmt::format("'{}' isn't a const, so it can't be used in one", name));
                }
            }
            break;
        case ExpressionType::call_expression:
        case ExpressionType::unnamedcall_expression:
            report_not_constant(expression.offset, "A const can't call functions");
            break;
        case ExpressionType::format_expression:
            report_not_constant(expression.offset, "Formatted strings can't be used in a const");
            break;
        case ExpressionType::switch_expression:
            // the other one is reported when it is checked
            if(is_generate(static_cast<const SwitchExpression&>(expression)) == false) { report_not_constant(expression.offset, "A switch can't be used in a const"); }
            break;
        }
    }


    // --------------------------------------------------------------------------------------------
    // functions

    void
    declare_functions()
    {
        for(const auto& [structure, declaration]: declared_structs)
        {
            declare_struct_functions(structure, *declaration, declaration->is_exported);
        }
        for(const auto& [structure, declaration]: declared_structs)
        {
            check_struct_function_names(*structure);
        }

        for(const auto& x: module.functions)
        {
            if(x.type_parameters.empty() == false)
            {
                declare_generic_function(x);
                continue;
            }
            auto* info = add_function(x, nullptr);
            if(x.test_name) { continue; } // it has no name that can be used
            auto* const old_failure = std::exchange(reporter->failure, &info->error);
            const auto is_unused = check_attributes(x.attributes, true);
            info->is_duplicate = declare_symbol
            (
                x.kind == FunctionKind::func ? "func" : "proc", x.name, x.offset, FunctionSymbols{{info, x.offset}},
                x.is_exported, is_unused
            ) == false;
            reporter->failure = old_failure;
        }
        check_cpp_names();
        declare_overloads();
    }

    void
    declare_generic_function(const FunctionDeclaration& x)
    {
        generic_functions.emplace_back(std::make_unique<GenericFunction>(GenericFunction{{}, this, {}}));
        auto* generic = generic_functions.back().get();
        generic->info.module_name = module.name;
        generic->info.declaration = &x;
        generic_state->generic_functions.insert({&generic->info, generic});
        check_type_parameters(x.type_parameters);
        declare_symbol
        (
            x.kind == FunctionKind::func ? "func" : "proc", x.name, x.offset, FunctionSymbols{{&generic->info, x.offset}},
            x.is_exported, check_attributes(x.attributes, true)
        );
    }

    /// The default names are different, except for some with many _ in them, but the names in attributes could be anything.
    void
    check_cpp_names()
    {
        struct UsedName
        {
            const FunctionInfo* function; // null if it is something else
            std::string name;
            Offset offset;
        };
        std::map<std::string, std::vector<UsedName>> used;
        const auto add_other = [&used](const std::string& name, const Offset& offset)
        {
            used[cpp_name(name)].emplace_back(UsedName{nullptr, name, offset});
        };
        for(const auto& x: result->structs)
        {
            if(x->parent == nullptr && x->generated_name.empty()) { add_other(x->name, x->offset); }
        }
        for(const auto& x: result->unions)
        {
            if(x->generated_name.empty()) { add_other(x->name, x->offset); }
        }
        for(const auto& x: result->enums)
        {
            if(x->generated_name.empty()) { add_other(x->name, x->offset); }
        }
        for(const auto& x: result->consts)
        {
            add_other(x->declaration->name, x->declaration->offset);
        }

        for(std::size_t index = 0; index < result->functions.size(); index += 1)
        {
            auto* info = result->functions[index].get();
            if(info->is_duplicate || (info->structure != nullptr && (info->structure->is_local() || info->structure->arguments.empty() == false)))
            {
                continue;
            }

            const auto name = function_name(*info);
            auto& others = used[name];
            const auto same = std::find_if(others.begin(), others.end(), [info](const UsedName& other)
            {
                // C++ allows the same name if the parameters are different
                return other.function == nullptr || info->cpp_name || other.function->cpp_name
                    || (other.function->structure == info->structure && other.function->parameters.size() == info->parameters.size());
            });
            if(same == others.end())
            {
                others.emplace_back(UsedName{info, signature_to_string(*info->declaration), info->declaration->offset});
                continue;
            }

            auto* const old_failure = std::exchange(reporter->failure, &info->error);
            reporter->error
            (
                info->declaration->offset,
                fmt::format("'{}' and '{}' are both named '{}' in C++, use [cpp(name: \"...\")] to change it", signature_to_string(*info->declaration), same->name, name)
            );
            reporter->note(same->offset, "declared here");
            reporter->failure = old_failure;
            // still has to be possible to generate
            info->cpp_name = fmt::format("cz_conflict_{}", index);
        }
    }

    void
    check_cpp_name(const std::string& name, const Offset& offset, FunctionInfo* info)
    {
        const auto is_letter = [](char x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z'); };
        const auto is_valid = name.empty() == false && is_letter(name[0]) && std::all_of(name.begin(), name.end(), [&](char x)
        {
            return is_letter(x) || x == '_' || (x >= '0' && x <= '9');
        });
        if(is_valid == false || is_reserved_in_cpp(name) || name.starts_with("cz_"))
        {
            reporter->error(offset, fmt::format("'{}' can't be used as a name in C++", name));
        }
        else if(info->cpp_name)
        {
            reporter->error(offset, "There is already a name for this function");
        }
        else if(info->type_arguments.empty() == false)
        {
            reporter->error(offset, "Generic functions can't have a C++ name, since there could be more than one of them");
        }
        else if(info->structure != nullptr && (info->structure->is_local() || info->structure->arguments.empty() == false))
        {
            reporter->error(offset, "Functions in generic and local structs can't have a C++ name, since there could be more than one of them");
        }
        else
        {
            info->cpp_name = name;
        }
    }

    void
    declare_struct_functions(StructInfo* structure, const StructDeclaration& declaration, bool is_exported)
    {
        structure->is_nullish = is_declared_as_nullish(declaration);
        for(const auto& x: declaration.functions)
        {
            auto* info = add_function(x, structure);
            auto* const old_failure = std::exchange(reporter->failure, &info->error);
            const auto is_unused = check_attributes(x.attributes, true, x.is_static == false);
            check_name(x.name, x.offset);

            const auto found = std::find_if(structure->functions.begin(), structure->functions.end(), [&x](const MemberFunction& member)
            {
                return has_same_signature(*member.declaration, x);
            });
            if(found != structure->functions.end())
            {
                info->is_duplicate = true;
                report_same_signature(x, x.offset, fmt::format(" in '{}'", structure->name));
                reporter->note(found->offset, "declared here");
            }
            else
            {
                structure->functions.emplace_back(MemberFunction{x.name, &x, info, x.offset});
                if(is_unused == false && is_exported == false && declaration.is_interface == false)
                {
                    const auto kind = x.kind == FunctionKind::func ? "func" : "proc";
                    usage_from_member.emplace_back(info, add_usage(fmt::format("The {} '{}'", kind, function_to_string(*info)), x.offset));
                }
            }
            reporter->failure = old_failure;
        }
    }

    /// The functions that can be called on a value, also in extended structs
    static std::vector<FoundFunction>
    find_methods(const StructInfo& structure, const std::string& name)
    {
        auto ret = structure.find_functions(name);
        std::erase_if(ret, [](const FoundFunction& x) { return x.member->declaration->is_static; });
        return ret;
    }

    /// The functions that are called with `Struct.name()`. The ones in extended structs belong to that type, so they aren't included.
    static std::vector<FoundFunction>
    find_static_functions(const StructInfo& structure, const std::string& name)
    {
        auto ret = structure.find_functions(name);
        std::erase_if(ret, [](const FoundFunction& x) { return x.member->declaration->is_static == false || x.path.empty() == false; });
        return ret;
    }

    /// All functions, also in the extended structs, need to be declared.
    void
    check_struct_function_names(const StructInfo& structure)
    {
        check_hint_variables(structure);
        for(const auto& member: structure.functions)
        {
            if(const auto path = structure.find_path(member.name); path.empty() == false)
            {
                reporter->error(member.offset, fmt::format("There is already a field named '{}' in '{}'", member.name, structure.name));
                reporter->note(path.back()->offset, "declared here");
            }
        }

        const auto* embedded = structure.find_embedded();
        if(embedded == nullptr || embedded->type.structure == nullptr)
        {
            return;
        }
        const auto check_extended = [&](const std::string& name, const Offset& offset)
        {
            if(const auto found = find_methods(*embedded->type.structure, name); found.empty() == false)
            {
                reporter->error(offset, fmt::format("There is already a function named '{}' in the extended '{}'", name, embedded->type.to_string()));
                reporter->note(found[0].member->offset, "declared here");
            }
        };
        for(const auto& member: structure.functions)
        {
            if(member.declaration->is_static)
            {
                continue;
            }
            for(const auto& found: find_methods(*embedded->type.structure, member.name))
            {
                if(has_same_signature(*found.member->declaration, *member.declaration))
                {
                    report_same_signature(*member.declaration, member.offset, fmt::format(" in the extended '{}'", embedded->type.to_string()));
                    reporter->note(found.member->offset, "declared here");
                }
            }
        }
        for(const auto& field: structure.fields)
        {
            check_extended(field.name, field.offset);
        }
    }

    /// The structure is null if the function isn't declared in one
    FunctionInfo*
    add_function(const FunctionDeclaration& x, const StructInfo* structure, std::vector<Type> arguments = {})
    {
        result->functions.emplace_back(std::make_unique<FunctionInfo>());
        auto* info = result->functions.back().get();
        info->module_name = result->module->name;
        info->declaration = &x;
        info->structure = structure;
        info->type_arguments = std::move(arguments);
        info->error = x.syntax_error;
        auto* const old_failure = std::exchange(reporter->failure, &info->error);
        info->return_type = resolve_return_type(x, structure != nullptr || info->type_arguments.empty() == false, structure != nullptr && structure->is_placeholder);

        const auto check_is_proc = [&](const Offset& offset)
        {
            if(x.kind == FunctionKind::func)
            {
                reporter->error(offset, fmt::format("A func can't modify its arguments, make '{}' a proc to use mut", x.name));
            }
        };

        if(info->has_this())
        {
            if(x.is_this_mutable)
            {
                check_is_proc(x.offset);
            }
            info->parameters.emplace_back(ParameterInfo{std::string{this_name}, type_from_struct(structure), x.is_this_mutable, "", false, needs_empty(x.attributes)});
        }

        for(const auto& parameter: x.parameters)
        {
            if(parameter.is_mutable)
            {
                check_is_proc(parameter.offset);
            }
            if(parameter.is_mutable && (parameter.type.kind == TypeNameKind::anonymous || parameter.type.kind == TypeNameKind::anonymous_union))
            {
                // the argument needs to be a variable of the same type
                reporter->error
                (
                    parameter.type.offset,
                    fmt::format("The {} needs a name since '{}' is mut, or there can't be a variable to call '{}' with",
                        parameter.type.kind == TypeNameKind::anonymous ? "struct" : "union", parameter.name, x.name)
                );
            }
            const auto type = resolve_or_declare_type(parameter.type, parameter.name);
            info->parameters.emplace_back(ParameterInfo{parameter.name, type, parameter.is_mutable, parameter.argument_name, parameter.is_moved, needs_empty(parameter.attributes)});
        }

        resolve_hints(x, info);
        if(structure == nullptr || (structure->is_placeholder == false && structure->interface == nullptr))
        {
            check_cpp_attribute(x, info);
        }
        reporter->failure = old_failure;
        return info;
    }


    // --------------------------------------------------------------------------------------------
    // state hints

    void
    resolve_hints(const FunctionDeclaration& x, FunctionInfo* info)
    {
        for(const auto& hint: x.hints)
        {
            if(hint.kind == HintKind::result && (x.return_type.has_value() == false || is_returning_auto(x) || info->return_type.kind != TypeKind::boolean))
            {
                if(is_returning_auto(x) || info->return_type.is_error() == false)
                {
                    reporter->error(hint.offset, fmt::format("'{}' needs to have the return type bool to use #imply_result", x.name));
                }
                continue;
            }

            auto resolved = ResolvedHint{{}, &hint};
            auto is_ok = true;
            for(const auto& comparison: hint.condition.comparisons)
            {
                is_ok = resolve_comparison(*info, hint, comparison, &resolved.comparisons) && is_ok;
            }
            if(is_ok)
            {
                info->hints.emplace_back(std::move(resolved));
            }
        }
    }

    /// The path starts with a parameter, or something in the struct
    bool
    resolve_comparison(const FunctionInfo& info, const FunctionHint& hint, const HintComparison& comparison, std::vector<ResolvedComparison>* result_comparisons)
    {
        const auto& first = comparison.path[0];
        if(first.name == "return")
        {
            if(hint.kind != HintKind::after)
            {
                reporter->error(first.offset, "What is returned can only be used in #imply_after");
                return false;
            }
            if(info.return_type.kind == TypeKind::nothing || is_returning_auto(*info.declaration))
            {
                reporter->error(first.offset, fmt::format("'{}' needs a return type to use return in the condition", info.declaration->name));
                return false;
            }
            if(const auto* same = std::get_if<HintName>(&comparison.value))
            {
                return resolve_same(info, *same, comparison, result_comparisons);
            }
            return resolve_path(info.return_type, returned_value, {}, comparison, 1, 0, result_comparisons);
        }
        const auto parameter = std::find_if(info.parameters.begin(), info.parameters.end(), [&first](const ParameterInfo& x)
        {
            return x.name == first.name;
        });
        if(parameter == info.parameters.end() && info.has_this() == false)
        {
            reporter->error(first.offset, fmt::format("There is no parameter named '{}'", first.name));
            return false;
        }

        const auto is_parameter = parameter != info.parameters.end();
        const auto index = is_parameter ? static_cast<std::size_t>(parameter - info.parameters.begin()) : 0;
        tell_hint_parameter(info, index, first);
        return resolve_path(info.parameters[index].type, index, {}, comparison, is_parameter ? 1 : 0, 0, result_comparisons);
    }

    void
    tell_hint_parameter(const FunctionInfo& info, std::size_t index, const HintName& name) const
    {
        const std::size_t first_parameter = info.has_this() ? 1 : 0;
        if(index >= first_parameter && index - first_parameter < info.declaration->parameters.size())
        {
            tell_name(name.name, name.offset, info.declaration->parameters[index - first_parameter].offset);
        }
    }

    /// `*return == parameter`
    bool
    resolve_same(const FunctionInfo& info, const HintName& name, const HintComparison& comparison, std::vector<ResolvedComparison>* result_comparisons)
    {
        const auto parameter = std::find_if(info.parameters.begin(), info.parameters.end(), [&name](const ParameterInfo& x) { return x.name == name.name; });
        if(parameter == info.parameters.end())
        {
            reporter->error(name.offset, fmt::format("There is no parameter named '{}'", name.name));
            return false;
        }
        tell_hint_parameter(info, static_cast<std::size_t>(parameter - info.parameters.begin()), name);
        const auto& type = info.return_type;
        if(type.is_error() || parameter->type.is_error())
        {
            return false;
        }
        if(info.declaration->body.has_value())
        {
            reporter->error(comparison.offset, "This can't be checked, so it can only be used on functions that are implemented in C++");
            return false;
        }
        if(parameter->is_mutable || type.kind != TypeKind::pointer || type.pointer->type != parameter->type)
        {
            reporter->error(comparison.offset, fmt::format("{} isn't a pointer to '{}'", type.to_string(), name.name));
            return false;
        }
        auto resolved = ResolvedComparison{returned_value, {step_from(type)}, 0, 0, true};
        resolved.same_as = static_cast<std::size_t>(parameter - info.parameters.begin());
        result_comparisons->emplace_back(std::move(resolved));
        return true;
    }

    bool
    resolve_path
    (
        Type type, std::size_t parameter, StatePath path, const HintComparison& comparison, std::size_t first_name, std::size_t depth,
        std::vector<ResolvedComparison>* result_comparisons
    )
    {
        for(std::size_t index = first_name; index < comparison.path.size(); index += 1)
        {
            const auto& name = comparison.path[index];
            if(type.is_error())
            {
                // already reported
                return false;
            }
            if(type.kind == TypeKind::pointer)
            {
                path.emplace_back(step_from(type));
                type = type.pointer->type;
            }

            const auto fields = type.kind == TypeKind::structure ? type.structure->find_path(name.name) : FieldPath{};
            if(fields.empty())
            {
                const auto [variable, embedded] = find_hint_variable(type, name.name);
                if(variable == nullptr)
                {
                    reporter->error(name.offset, fmt::format("There is no field or hint variable named '{}' in {}", name.name, type.to_string()));
                    return false;
                }
                if(index + 1 != comparison.path.size())
                {
                    reporter->error(name.offset, fmt::format("'{}' is a bool, so it has no fields", name.name));
                    return false;
                }
                tell_name(name.name, name.offset, variable->offset);
                path.insert(path.end(), embedded.begin(), embedded.end());
                return resolve_hint_variable(*variable, type_from_struct(find_extended(type.structure, embedded.size())), parameter, path, comparison, depth, result_comparisons);
            }

            tell_name(name.name, name.offset, fields.back()->offset);
            for(const auto* field: fields)
            {
                path.emplace_back(field->name);
            }
            type = fields.back()->type;
        }

        if(type.is_error())
        {
            return false;
        }
        if(const auto* variant = std::get_if<std::string>(&comparison.value))
        {
            const auto found = type.kind == TypeKind::onion ? type.onion->find_variant(*variant) : std::nullopt;
            if(found.has_value() == false)
            {
                reporter->error
                (
                    comparison.offset,
                    type.kind == TypeKind::onion
                        ? fmt::format("There is no variant named '{}' in {}", *variant, type.to_string())
                        : fmt::format("Only unions have variants, but this is {}", type.to_string())
                );
                return false;
            }
            tell_name(*variant, comparison.offset, type.onion->variants[*found]->offset, true);
            result_comparisons->emplace_back(ResolvedComparison{parameter, std::move(path), *found, type.onion->variants.size(), comparison.is_equal});
            return true;
        }

        if(std::holds_alternative<std::monostate>(comparison.value))
        {
            if(type.kind != TypeKind::pointer)
            {
                reporter->error(comparison.offset, fmt::format("Only pointers can be compared with null, but this is {}", type.to_string()));
                return false;
            }
            if(type.is_nullable() == false)
            {
                reporter->error(comparison.offset, fmt::format("{} can never be null", type.to_string()));
                return false;
            }
            result_comparisons->emplace_back(ResolvedComparison{parameter, std::move(path), null_value, pointer_value_count, comparison.is_equal});
            return true;
        }

        if(type.kind != TypeKind::boolean)
        {
            reporter->error(comparison.offset, fmt::format("Expected bool but found {}", type.to_string()));
            return false;
        }
        result_comparisons->emplace_back(ResolvedComparison{parameter, std::move(path), std::get<bool>(comparison.value) ? std::size_t{1} : std::size_t{0}, 2, comparison.is_equal});
        return true;
    }

    /// A variable is only another name for its condition
    bool
    resolve_hint_variable
    (
        const HintVariable& variable, const Type& type, std::size_t parameter, const StatePath& path, const HintComparison& comparison, std::size_t depth,
        std::vector<ResolvedComparison>* result_comparisons
    )
    {
        const auto* value = std::get_if<bool>(&comparison.value);
        if(value == nullptr)
        {
            reporter->error(comparison.offset, fmt::format("'{}' is a bool, so it can only be true or false", variable.name));
            return false;
        }
        if(depth > max_type_depth)
        {
            reporter->error(variable.offset, fmt::format("The condition for '{}' uses itself", variable.name));
            return false;
        }

        const auto is_true = *value == comparison.is_equal;
        const auto first = result_comparisons->size();
        for(const auto& x: variable.condition.comparisons)
        {
            const std::size_t first_name = x.path[0].name == this_name ? 1 : 0;
            if(resolve_path(type, parameter, path, x, first_name, depth + 1, result_comparisons) == false)
            {
                return false;
            }
        }
        if(is_true == false)
        {
            if(result_comparisons->size() != first + 1)
            {
                reporter->error(comparison.offset, fmt::format("'{}' has more than one condition, so nothing is known when it is false", variable.name));
                return false;
            }
            result_comparisons->back().is_equal = result_comparisons->back().is_equal == false;
        }
        return true;
    }

    /// Also returns the names of the extended structs it was found in
    static std::pair<const HintVariable*, StatePath>
    find_hint_variable(const Type& type, const std::string& name)
    {
        StatePath path;
        const auto* structure = type.kind == TypeKind::structure ? type.structure : nullptr;
        while(structure != nullptr)
        {
            if(structure->hint_variables != nullptr)
            {
                for(const auto& variable: *structure->hint_variables)
                {
                    if(variable.name == name)
                    {
                        return {&variable, std::move(path)};
                    }
                }
            }
            const auto* embedded = structure->find_embedded();
            structure = embedded != nullptr ? embedded->type.structure : nullptr;
            if(embedded != nullptr)
            {
                path.emplace_back(embedded->name);
            }
        }
        return {nullptr, {}};
    }

    static const StructInfo*
    find_extended(const StructInfo* structure, std::size_t steps)
    {
        for(std::size_t step = 0; step < steps; step += 1)
        {
            structure = structure->find_embedded()->type.structure;
        }
        return structure;
    }

    /// Hint variables could be wrong even if no function uses them
    void
    check_hint_variables(const StructInfo& structure)
    {
        if(structure.hint_variables == nullptr)
        {
            return;
        }
        std::map<std::string, Offset> names;
        for(const auto& variable: *structure.hint_variables)
        {
            check_name(variable.name, variable.offset);
            const auto path = structure.find_path(variable.name);
            const auto function = structure.find_function(variable.name);
            const auto [other, was_added] = names.insert({variable.name, variable.offset});
            if(path.empty() == false || function.member != nullptr || was_added == false)
            {
                reporter->error(variable.offset, fmt::format("'{}' is already declared", variable.name));
                reporter->note
                (
                    path.empty() == false ? path.back()->offset :
                    function.member != nullptr ? function.member->offset :
                    other->second,
                    "declared here"
                );
                continue;
            }

            std::vector<ResolvedComparison> ignored;
            const auto comparison = HintComparison{{HintName{variable.name, variable.offset}}, true, true, variable.offset};
            resolve_path(type_from_struct(&structure), 0, {}, comparison, 0, 0, &ignored);
        }
    }

    static bool
    needs_empty(const std::vector<Attribute>& attributes)
    {
        return std::any_of(attributes.begin(), attributes.end(), [](const Attribute& x) { return x.name == "owns_nothing"; });
    }

    /// The path when it is used in the function itself
    static StatePath
    path_in_function(const FunctionInfo& function, const ResolvedComparison& comparison)
    {
        StatePath ret = {comparison.parameter == returned_value ? "return" : function.parameters[comparison.parameter].name};
        ret.insert(ret.end(), comparison.path.begin(), comparison.path.end());
        return ret;
    }

    static std::string
    condition_to_string(const HintCondition& condition)
    {
        const auto& source = condition.offset.source->source;
        return source.substr(condition.offset.start, condition.offset.end - condition.offset.start);
    }

    static StatePath
    to_state_path(const Place& place)
    {
        StatePath ret = {place.name};
        ret.insert(ret.end(), place.path.begin(), place.path.end());
        return ret;
    }

    /// Find what is known about a value, as if it was stored in the path.
    void
    find_known_in_value(const Expression& expression, const StatePath& path, State* known)
    {
        if(code->decays.contains(expression.uid.value) == false)
        {
            find_known_in_original(expression, path, known);
            return;
        }
        State original;
        find_known_in_original(expression, {}, &original);
        for(auto& [to, values]: to_view(original).possible)
        {
            auto full = path;
            full.insert(full.end(), to.begin(), to.end());
            known->possible.insert_or_assign(std::move(full), values);
        }
    }

    /// What is known about a owning pointer is also known if it is used as a pointer that doesn't own anything
    static State
    to_view(const State& owner)
    {
        State ret;
        for(const auto& [path, values]: owner.possible)
        {
            auto to = path;
            if(to.empty() == false && to[0] == pointee_step)
            {
                to[0] = view_step;
            }
            ret.possible.insert_or_assign(std::move(to), values);
        }
        return ret;
    }

    void
    find_known_in_original(const Expression& expression, const StatePath& path, State* known)
    {
        const auto& x = skip_casts(expression);
        auto conversion = code->conversions.find(expression.uid.value);
        if(conversion == code->conversions.end())
        {
            conversion = code->conversions.find(x.uid.value);
        }
        if(conversion != code->conversions.end())
        {
            known->possible.insert_or_assign(path, std::set<std::size_t>{conversion->second.variant_index});
        }
        if(const auto type = code->expression_types.find(x.uid.value); type != code->expression_types.end())
        {
            if(type->second.kind == TypeKind::pointer && type->second.is_nullable() == false)
            {
                // it could be stored as a pointer that can be null
                known->possible.insert_or_assign(path, std::set<std::size_t>{not_null_value});
            }
        }

        if(const auto stored = known_values.find(x.uid.value); stored != known_values.end())
        {
            for(const auto& [other, moved]: stored->second.moved)
            {
                auto to = path;
                to.insert(to.end(), other.begin(), other.end());
                known->moved.insert_or_assign(std::move(to), moved);
            }
            for(const auto& [other, values]: stored->second.possible)
            {
                if(conversion == code->conversions.end() || other.empty() == false)
                {
                    auto to = path;
                    to.insert(to.end(), other.begin(), other.end());
                    known->possible.insert_or_assign(std::move(to), values);
                }
            }
        }
        else if(x.get_type() == ExpressionType::as_expression)
        {
            // skip_casts stops at a conversion to a union
            find_known_in_value(*static_cast<const AsExpression&>(x).value, path, known);
        }
        else if(x.get_type() == ExpressionType::null_expression)
        {
            known->possible.insert_or_assign(path, std::set<std::size_t>{null_value});
        }
        else if(const auto place = find_place(x))
        {
            const auto from = to_state_path(*place);
            for(const auto& [other, values]: state.possible)
            {
                if(is_starting_with(other, from) && (conversion == code->conversions.end() || other.size() > from.size()))
                {
                    auto to = path;
                    to.insert(to.end(), other.begin() + static_cast<std::ptrdiff_t>(from.size()), other.end());
                    known->possible.insert_or_assign(std::move(to), values);
                }
            }
        }
        else if(x.get_type() == ExpressionType::literal_expression)
        {
            if(const auto* value = std::get_if<bool>(&static_cast<const LiteralExpression&>(x).value))
            {
                known->possible.insert_or_assign(path, std::set<std::size_t>{*value ? std::size_t{1} : std::size_t{0}});
            }
        }
        else if(x.get_type() == ExpressionType::structliteral_expression)
        {
            const auto& literal = static_cast<const StructLiteralExpression&>(x);
            const auto found = code->struct_literals.find(x.uid.value);
            if(found == code->struct_literals.end())
            {
                return;
            }

            // a field could be a copy from before another field changed it
            const auto old_state = state;
            forget_changes(x);
            if(literal.spread)
            {
                auto to = path;
                const auto spread = code->expression_types.find(literal.spread->uid.value);
                const auto* structure = found->second;
                while(spread != code->expression_types.end() && structure != nullptr && structure != spread->second.structure)
                {
                    // the value is something that is extended
                    const auto* embedded = structure->find_embedded();
                    structure = embedded != nullptr ? embedded->type.structure : nullptr;
                    if(embedded != nullptr)
                    {
                        to.emplace_back(embedded->name);
                    }
                }
                find_known_in_value(*literal.spread, to, known);
            }
            for(const auto& field: literal.fields)
            {
                auto to = path;
                for(const auto* step: found->second->find_path(field.name))
                {
                    to.emplace_back(step->name);
                }
                known->forget(to);
                find_known_in_value(*field.value, to, known);
            }
            state = old_state;
            const auto spread = literal.spread ? code->expression_types.find(literal.spread->uid.value) : code->expression_types.end();
            const auto* const copied = spread != code->expression_types.end() ? spread->second.structure : nullptr;
            find_known_defaults(*found->second, copied, literal.fields, path, known);
        }
    }

    /// The fields that aren't in a struct literal
    void
    find_known_defaults(const StructInfo& structure, const StructInfo* spread, const std::vector<FieldInitializer>& fields, const StatePath& path, State* known)
    {
        if(&structure == spread) { return; }
        for(const auto& field: structure.fields)
        {
            auto to = path;
            to.emplace_back(field.name);
            if(field.is_embedded)
            {
                // it is a error to extend something else than a struct
                if(field.type.structure != nullptr) { find_known_defaults(*field.type.structure, spread, fields, to, known); }
                continue;
            }
            const auto is_written = std::any_of(fields.begin(), fields.end(), [&field](const FieldInitializer& x) { return x.name == field.name; });
            if(is_written || field.has_default() == false || field.default_value->kind != DefaultKind::value || field.default_value->is_checking) { continue; }

            // the ids and the names could be the same as in this function
            State found;
            auto* const old_code = std::exchange(code, field.default_value->code.get());
            auto old_state = std::exchange(state, State{});
            auto old_values = std::exchange(known_values, {});
            find_known_in_value(*field.default_value->value, to, &found);
            known_values = std::move(old_values);
            state = std::move(old_state);
            code = old_code;
            for(auto& [other, values]: found.possible) { known->possible.insert_or_assign(other, std::move(values)); }
        }
    }

    /// The variable or field has a new value
    void
    assign_state(const StatePath& path, const Expression* value)
    {
        State known;
        if(value != nullptr)
        {
            find_known_in_value(*value, path, &known);
        }
        state.forget(path);
        state.forget_moved(path);
        for(auto& [to, values]: known.possible)
        {
            state.possible.insert_or_assign(to, std::move(values));
        }
    }

    // --------------------------------------------------------------------------------------------
    // evaluation order

    /// Find all variables and fields that are changed in the expression
    std::vector<StatePath>
    find_written_paths(const Expression& expression)
    {
        std::vector<StatePath> ret;
        auto* old_paths = std::exchange(written_paths, &ret);
        forget_changes(expression);
        written_paths = old_paths;
        return ret;
    }

    /// Could a pointer that doesn't own anything point to it?
    bool
    is_on_heap(const StatePath& path) const
    {
        const auto* local = find_local_or_hidden(path[0]);
        // a mut argument could be a part of something on the heap
        return local == nullptr || local->type.is_owner() || local->is_mutable_argument();
    }

    static bool
    is_any_overlapping(const std::vector<StatePath>& paths, const StatePath& path)
    {
        return std::any_of(paths.begin(), paths.end(), [&path](const StatePath& other)
        {
            return is_starting_with(path, other) || is_starting_with(other, path);
        });
    }

    /// The generated code needs to know what can't be moved. Call it when all of the values are checked.
    void
    find_changed_values(const std::vector<OrderedValue>& values)
    {
        std::vector<std::vector<StatePath>> written;
        for(const auto& value: values)
        {
            written.emplace_back(find_written_paths(*value.expression));
        }
        for(std::size_t index = 0; index < values.size(); index += 1)
        {
            const auto& value = values[index];
            const auto place = value.is_mutable ? std::nullopt : find_place(skip_casts(*value.expression));
            if(place.has_value() == false)
            {
                continue;
            }
            const auto path = to_state_path(*place);
            const auto is_owner = code->expression_types[value.expression->uid.value].is_owner() && code->decays.contains(value.expression->uid.value) == false;
            for(std::size_t other = 0; other < values.size(); other += 1)
            {
                if(other != index && (is_any_overlapping(written[other], path) || (is_from_view(path) && written[other].empty() == false)))
                {
                    if(other > index && is_owner)
                    {
                        reporter->error
                        (
                            value.expression->offset,
                            fmt::format("'{}' is changed or moved later in the same expression, and it can't be copied since it could own something", state_path_to_string(path))
                        );
                        break;
                    }
                    (other < index ? code->changed_before : code->changed_after).insert(value.expression->uid.value);
                }
            }
        }
    }

    /// The state for each value of a bool, call it directly after the expression is checked
    Outcome
    find_outcome(const Expression& expression) const
    {
        const auto found = outcomes.find(expression.uid.value);
        return found != outcomes.end() ? found->second : Outcome{state, state};
    }

    void
    add_outcome(const Expression& expression, State when_true, State when_false)
    {
        outcomes.insert_or_assign(expression.uid.value, Outcome{std::move(when_true), std::move(when_false)});
    }

    /// If it is a bool that can be tracked
    void
    add_outcome_of_place(const Expression& expression, const Type& type)
    {
        const auto place = type.kind == TypeKind::boolean ? find_place(expression) : std::nullopt;
        if(place)
        {
            add_comparison_outcome(expression, to_state_path(*place), 1, 2, true);
        }
    }

    void
    add_comparison_outcome(const Expression& expression, const StatePath& path, std::size_t value, std::size_t value_count, bool is_equal)
    {
        auto when_true = state;
        auto when_false = state;
        when_true.learn(path, value, value_count, is_equal);
        when_false.learn(path, value, value_count, is_equal == false);
        add_outcome(expression, std::move(when_true), std::move(when_false));
    }

    /// If the expression is a union, or a pointer to one, with a known variant, then it can be used as that variant.
    std::optional<VariantAccess>
    find_known_variant(const Expression& expression, const Type& type) const
    {
        const auto is_pointer = type.kind == TypeKind::pointer;
        const auto* onion = is_pointer ? type.pointer->type.onion : type.onion;
        const auto place = onion != nullptr ? find_place(expression) : std::nullopt;
        if(place.has_value() == false)
        {
            return std::nullopt;
        }
        auto path = to_state_path(*place);
        if(is_pointer)
        {
            path.emplace_back(step_from(type));
        }
        const auto variant = state.find_only_value(path);
        if(variant.has_value() == false || *variant >= onion->variants.size())
        {
            return std::nullopt;
        }
        return VariantAccess{onion->variants[*variant], *variant};
    }

    /// Something else could have changed the union since the expression was checked, and this is still a reference to the old variant.
    void
    check_variants_are_same(const Expression& expression, bool is_replaced = false)
    {
        const auto* x = &skip_casts(expression);
        const auto place = find_place(expression);
        if(x->get_type() == ExpressionType::variable_expression && is_replaced)
        {
            return;
        }
        while(x->get_type() == ExpressionType::getproperty_expression || x->get_type() == ExpressionType::dereference_expression)
        {
            const auto& object = skip_present(x->get_type() == ExpressionType::getproperty_expression
                ? *static_cast<const GetPropertyExpression*>(x)->object
                : *static_cast<const DereferenceExpression*>(x)->value);
            const auto known_type = code->expression_types.find(object.uid.value);
            if(known_type == code->expression_types.end())
            {
                // the name of a type, that error is already reported
                return;
            }
            const auto type = known_type->second;
            if(type.kind == TypeKind::pointer && is_not_null(object) == false && is_moved(object) == false)
            {
                if(reporter->failure != nullptr && reporter->failure->has_value())
                {
                    // it could have been null before too
                    return;
                }
                reporter->error(object.offset, "This could be changed to null by a function that is called in the same statement");
                return;
            }
            const auto access = code->variant_accesses.find(x->uid.value);
            if(access != code->variant_accesses.end())
            {
                const auto known = find_known_variant(object, code->expression_types.at(object.uid.value));
                if(known.has_value() == false || known->variant_index != access->second.variant_index)
                {
                    reporter->error(object.offset, "This could be changed to another variant by a function that is called in the same statement");
                    return;
                }
            }
            x = &skip_grouping(object);
        }
        auto path = place ? to_state_path(*place) : StatePath{};
        if(is_replaced && path.empty() == false)
        {
            // it doesn't matter if the value that is replaced is moved
            path.pop_back();
        }
        const auto is_reported = reporter->failure != nullptr && reporter->failure->has_value();
        const auto is_partly_moved = is_replaced == false && state.is_unreachable == false && std::any_of(state.moved.begin(), state.moved.end(), [&path](const auto& moved)
        {
            return is_starting_with(moved.first, path);
        });
        if(path.empty() == false && is_reported == false && (is_partly_moved || state.is_moved(path)))
        {
            reporter->error(x->offset, "This is moved in the same statement, so it can't be changed");
        }
    }

    /// Is it moved, or a part of something that is moved?
    bool
    is_moved(const Expression& expression) const
    {
        const auto place = find_place(expression);
        return place && state.is_moved(to_state_path(*place));
    }

    /// Check that the call is allowed, all arguments need to be checked.
    void
    check_required_hints(const FunctionInfo& function, const CallExpression& x, const Expression* object, const FieldPath& embedded, const std::map<std::size_t, State>& known_arguments)
    {
        for(const auto& hint: function.hints)
        {
            if(hint.declaration->kind != HintKind::require)
            {
                continue;
            }
            const auto is_comparison_known = [&](const ResolvedComparison& comparison)
            {
                const auto* value = find_argument(x, object, comparison.parameter);
                if(comparison.parameter == returned_value || value == nullptr || state.is_unreachable)
                {
                    return true;
                }
                // the argument is from before the arguments after it, but if it is mut then it is a reference
                State known;
                if(const auto found = known_arguments.find(comparison.parameter); found != known_arguments.end())
                {
                    known = found->second;
                }
                else
                {
                    find_known_in_value(*value, {}, &known);
                }
                return known.is_known(path_in_argument(object, embedded, comparison), comparison.value, comparison.is_equal);
            };
            if(std::all_of(hint.comparisons.begin(), hint.comparisons.end(), is_comparison_known))
            {
                continue;
            }

            const auto condition = condition_to_string(hint.declaration->condition);
            reporter->error(x.offset, fmt::format("'{}' can only be called when it is known that {}", function.declaration->name, condition));
            reporter->note(hint.declaration->offset, "required here");
            suggest_check(function, hint);
        }
    }

    /// Find a function that can be used to check what is required
    void
    suggest_check(const FunctionInfo& function, const ResolvedHint& required)
    {
        if(function.structure == nullptr)
        {
            return;
        }
        for(const auto& member: function.structure->functions)
        {
            const auto& other = *member.declaration;
            for(const auto& hint: other.hints)
            {
                if(other.is_static == false && hint.kind == HintKind::result && condition_to_string(hint.condition) == condition_to_string(required.declaration->condition))
                {
                    reporter->note(other.offset, fmt::format("call '{}' first and check that it returns {}", other.name, hint.result));
                    return;
                }
            }
        }
    }

    /// The argument for the parameter, the object is the argument for this. Returns null if there is no such argument.
    static const Expression*
    find_argument(const CallExpression& x, const Expression* object, std::size_t parameter)
    {
        if(object != nullptr)
        {
            if(parameter == 0)
            {
                return object;
            }
            parameter -= 1;
        }
        return parameter < x.arguments.size() ? x.arguments[parameter].value.get() : nullptr;
    }

    StatePath
    path_in_argument(const Expression* object, const FieldPath& embedded, const ResolvedComparison& comparison)
    {
        StatePath ret;
        if(object != nullptr && comparison.parameter == 0)
        {
            if(const auto type = code->expression_types.at(object->uid.value); type.kind == TypeKind::pointer)
            {
                ret.emplace_back(step_from(type));
            }
            for(const auto* field: embedded)
            {
                ret.emplace_back(field->name);
            }
        }
        ret.insert(ret.end(), comparison.path.begin(), comparison.path.end());
        return ret;
    }

    void
    add_result_hints
    (
        const FunctionInfo& function, const CallExpression& x, const Expression* object, const FieldPath& embedded,
        const std::vector<StatePath>& changed, const std::map<std::size_t, State>& known_arguments
    )
    {
        if(function.hints.empty())
        {
            return;
        }

        State returned;
        const auto learn_from = [&](const ResolvedHint& hint, State* known)
        {
            for(const auto& comparison: hint.comparisons)
            {
                if(comparison.same_as)
                {
                    const auto argument = known_arguments.find(*comparison.same_as);
                    for(const auto& [other, values]: argument != known_arguments.end() ? argument->second.possible : State{}.possible)
                    {
                        auto path = comparison.path;
                        path.insert(path.end(), other.begin(), other.end());
                        returned.possible.insert_or_assign(std::move(path), values);
                    }
                    continue;
                }
                if(comparison.parameter == returned_value)
                {
                    returned.learn(comparison.path, comparison.value, comparison.value_count, comparison.is_equal);
                    continue;
                }
                const auto* argument = find_argument(x, object, comparison.parameter);
                const auto is_copy = argument == nullptr || is_converted(*argument);
                const auto place = is_copy ? std::nullopt : find_place(skip_casts(*argument));
                if(place)
                {
                    auto path = to_state_path(*place);
                    auto rest = path_in_argument(object, embedded, comparison);
                    if(code->decays.contains(argument->uid.value) && rest.empty() == false && rest[0] == view_step)
                    {
                        rest[0] = pointee_step;
                    }
                    path.insert(path.end(), rest.begin(), rest.end());

                    // the argument says nothing about the variable if it has changed since then
                    const auto is_old = function.parameters[comparison.parameter].is_mutable == false
                        && (code->changed_after.contains(argument->uid.value) || is_any_overlapping(changed, path) || (is_from_view(path) && changed.empty() == false));
                    if(is_old)
                    {
                        continue;
                    }
                    known->learn(path, comparison.value, comparison.value_count, comparison.is_equal);
                }
            }
        };

        for(const auto& hint: function.hints)
        {
            if(hint.declaration->kind == HintKind::after)
            {
                learn_from(hint, &state);
            }
        }
        known_values.insert_or_assign(x.uid.value, std::move(returned));

        auto when_true = state;
        auto when_false = state;
        for(const auto& hint: function.hints)
        {
            if(hint.declaration->kind == HintKind::result)
            {
                learn_from(hint, hint.declaration->result ? &when_true : &when_false);
            }
        }
        add_outcome(x, std::move(when_true), std::move(when_false));
    }

    bool
    is_hint_known(const State& known, const ResolvedHint& hint) const
    {
        return std::all_of(hint.comparisons.begin(), hint.comparisons.end(), [&](const ResolvedComparison& comparison)
        {
            return known.is_known(path_in_function(*current_function, comparison), comparison.value, comparison.is_equal);
        });
    }

    /// Does the function keep what it promises in #imply_result?
    void
    check_result_hints(const Expression& returned)
    {
        const auto outcome = find_outcome(returned);
        for(const auto& hint: current_function->hints)
        {
            const auto is_true = hint.declaration->result;
            if(hint.declaration->kind == HintKind::result && is_hint_known(is_true ? outcome.when_true : outcome.when_false, hint) == false)
            {
                reporter->error
                (
                    returned.offset,
                    fmt::format("This could be {}, but it isn't known that {}", is_true, condition_to_string(hint.declaration->condition))
                );
                reporter->note(hint.declaration->offset, "promised here");
            }
        }
    }

    /// Does the function keep what it promises in #imply_after? Called everywhere the function could end.
    void
    check_after_hints(const Offset& offset, const Expression* returned = nullptr)
    {
        auto known = state;
        if(returned != nullptr)
        {
            find_known_in_value(*returned, {"return"}, &known);
        }
        for(const auto& hint: current_function->hints)
        {
            if(hint.declaration->kind == HintKind::after && is_hint_known(known, hint) == false)
            {
                reporter->error
                (
                    offset,
                    fmt::format("'{}' could end here, but it isn't known that {}", current_function->declaration->name, condition_to_string(hint.declaration->condition))
                );
                reporter->note(hint.declaration->offset, "promised here");
            }
        }
    }

    /// Forget everything that is changed anywhere in a loop, since that could be before what we are looking at.
    void
    forget_changes(const Statement& statement)
    {
        switch(statement.get_type())
        {
        case StatementType::block_statement:
            forget_changes_in(static_cast<const BlockStatement&>(statement).statements);
            break;
        case StatementType::expression_statement:
            forget_changes(*static_cast<const ExpressionStatement&>(statement).expression);
            break;
        case StatementType::if_statement:
            {
                const auto& x = static_cast<const IfStatement&>(statement);
                forget_changes(*x.condition);
                forget_changes(*x.then_branch);
                if(x.else_branch) { forget_changes(*x.else_branch); }
            }
            break;
        case StatementType::return_statement:
            if(const auto& value = static_cast<const ReturnStatement&>(statement).value) { forget_changes(*value); }
            break;
        case StatementType::assert_statement:
            {
                const auto& x = static_cast<const AssertStatement&>(statement);
                forget_changes(*x.condition);
                if(x.message) { forget_changes(*x.message); }
            }
            break;
        case StatementType::addgenerated_statement:
            forget_changes(*static_cast<const AddGeneratedStatement&>(statement).value);
            break;
        case StatementType::section_statement:
            forget_changes(*static_cast<const SectionStatement&>(statement).body);
            break;
        case StatementType::casevalue_statement:
            forget_changes(*static_cast<const CaseValueStatement&>(statement).value);
            break;
        case StatementType::var_statement:
            forget_changes(*static_cast<const VarStatement&>(statement).initializer);
            break;
        case StatementType::use_statement:
            {
                const auto& x = static_cast<const UseStatement&>(statement);
                forget_changes_in(x.body);
                for(const auto& variable: x.exports) { forget_changes(*variable->initializer); }
            }
            break;
        case StatementType::break_statement:
        case StatementType::continue_statement:
        case StatementType::error_statement:
            break;
        case StatementType::while_statement:
            forget_changes(*static_cast<const WhileStatement&>(statement).condition);
            forget_changes(*static_cast<const WhileStatement&>(statement).body);
            break;
        case StatementType::for_statement:
            {
                const auto& x = static_cast<const ForStatement&>(statement);
                if(x.initializer) { forget_changes(*x.initializer); }
                if(x.condition) { forget_changes(*x.condition); }
                if(x.step) { forget_changes(*x.step); }
                forget_changes(*x.body);
            }
            break;
        case StatementType::foreach_statement:
            forget_changes(*static_cast<const ForEachStatement&>(statement).container);
            forget_changes(*static_cast<const ForEachStatement&>(statement).body);
            break;
        case StatementType::assign_statement:
            forget_changes(*static_cast<const AssignStatement&>(statement).target);
            forget_changes(*static_cast<const AssignStatement&>(statement).value);
            forget_written(*static_cast<const AssignStatement&>(statement).target);
            if(const auto& set = static_cast<const AssignStatement&>(statement).set) { forget_changes(*set); }
            break;
        case StatementType::nullishassign_statement:
            // the one for structs changes the same things
            forget_changes(*static_cast<const NullishAssignStatement&>(statement).for_pointer);
            break;
        case StatementType::switch_statement:
            forget_changes(*static_cast<const SwitchStatement&>(statement).subject);
            for(const auto& c: static_cast<const SwitchStatement&>(statement).cases)
            {
                for(const auto& label: c.labels)
                {
                    // the value of a case can't change anything, and could be the name of a variant
                    if(label.kind == SwitchLabelKind::condition) { forget_changes(*label.value); }
                }
                forget_changes_in(c.body);
            }
            break;
        }
    }

    void
    forget_changes_in(const std::vector<std::shared_ptr<Statement>>& statements)
    {
        for(const auto& statement: statements)
        {
            forget_changes(*statement);
        }
    }

    void
    forget_changes(const Expression& expression)
    {
        switch(expression.get_type())
        {
        case ExpressionType::literal_expression:
        case ExpressionType::null_expression:
        case ExpressionType::undefined_expression:
        case ExpressionType::embed_expression:
        case ExpressionType::generatedindex_expression:
        case ExpressionType::variable_expression:
        case ExpressionType::type_expression:
        case ExpressionType::variantname_expression:
        case ExpressionType::values_expression:
        case ExpressionType::nullishvalue_expression:
        case ExpressionType::present_expression:
            break;
        case ExpressionType::nullish_expression:
            forget_changes(*static_cast<const NullishExpression&>(expression).left);
            forget_changes(*static_cast<const NullishExpression&>(expression).right);
            break;
        case ExpressionType::safeaccess_expression:
            forget_changes(*static_cast<const SafeAccessExpression&>(expression).object);
            forget_changes(*static_cast<const SafeAccessExpression&>(expression).rest);
            break;
        case ExpressionType::placeholder_expression:
            if(code->moved_placeholders.contains(expression.uid.value)) { forget_written(expression); }
            break;
        case ExpressionType::switch_expression:
            forget_changes(*static_cast<const SwitchExpression&>(expression).body);
            break;
        case ExpressionType::generatedvalues_expression:
            forget_changes_in(static_cast<const GeneratedValuesExpression&>(expression).statements);
            break;
        case ExpressionType::lambda_expression:
            // it can only be called by what it is a argument for
            for(const auto& capture: static_cast<const LambdaExpression&>(expression).captures)
            {
                if(capture.is_default) { continue; }
                forget_changes(*capture.value);
                if(capture.kind == CaptureKind::mutable_reference) { forget_written(*capture.value); }
            }
            break;
        case ExpressionType::move_expression:
            forget_written(*static_cast<const MoveExpression&>(expression).value);
            break;
        case ExpressionType::dereference_expression:
            forget_changes(*static_cast<const DereferenceExpression&>(expression).value);
            break;
        case ExpressionType::grouping_expression:
            forget_changes(*static_cast<const GroupingExpression&>(expression).expression);
            break;
        case ExpressionType::as_expression:
            forget_changes(*static_cast<const AsExpression&>(expression).value);
            break;
        case ExpressionType::unary_expression:
            forget_changes(*static_cast<const UnaryExpression&>(expression).right);
            break;
        case ExpressionType::binary_expression:
            forget_changes(*static_cast<const BinaryExpression&>(expression).left);
            forget_changes(*static_cast<const BinaryExpression&>(expression).right);
            break;
        case ExpressionType::logical_expression:
            forget_changes(*static_cast<const LogicalExpression&>(expression).left);
            forget_changes(*static_cast<const LogicalExpression&>(expression).right);
            break;
        case ExpressionType::pipeline_expression:
            forget_changes(*static_cast<const PipelineExpression&>(expression).left);
            forget_changes(*static_cast<const PipelineExpression&>(expression).right);
            break;
        case ExpressionType::index_expression:
            // get is a func, so it can't change anything
            forget_changes(*static_cast<const IndexExpression&>(expression).object);
            for(const auto& value: static_cast<const IndexExpression&>(expression).values) { forget_changes(*value); }
            break;
        case ExpressionType::dictionary_expression:
            for(const auto& entry: static_cast<const DictionaryExpression&>(expression).entries)
            {
                forget_changes(*entry.key);
                forget_changes(*entry.value);
            }
            break;
        case ExpressionType::format_expression:
            for(const auto& value: static_cast<const FormatExpression&>(expression).values)
            {
                forget_changes(*value.value);
                for(const auto& x: value.format_values) { forget_changes(*x); }
            }
            break;
        case ExpressionType::getproperty_expression:
            forget_changes(*static_cast<const GetPropertyExpression&>(expression).object);
            break;
        case ExpressionType::structliteral_expression:
            {
                const auto& x = static_cast<const StructLiteralExpression&>(expression);
                if(x.spread) { forget_changes(*x.spread); }
                for(const auto& field: x.fields) { forget_changes(*field.value); }
            }
            break;
        case ExpressionType::unnamedcall_expression:
            forget_changed_arguments(static_cast<const UnnamedCallExpression&>(expression).arguments);
            break;
        case ExpressionType::call_expression:
            {
                const auto& x = static_cast<const CallExpression&>(expression);
                forget_changes(*x.callee);
                forget_changed_arguments(x.arguments);
                if(x.callee->get_type() == ExpressionType::getproperty_expression)
                {
                    const auto& callee = static_cast<const GetPropertyExpression&>(*x.callee);
                    if(could_change_this(callee, x.arguments)) { forget_written(*callee.object, true); }
                }
                const auto is_calling_value = find_declared_type(*x.callee).has_function() || std::any_of(x.arguments.begin(), x.arguments.end(), [this](const Argument& argument)
                {
                    return find_declared_type(*argument.value).has_function();
                });
                if(is_calling_value)
                {
                    // the function could have a reference to something on the heap
                    if(written_paths != nullptr) { written_paths->emplace_back(StatePath{"$function"}); }
                    else { state.forget_views(); }
                }
            }
            break;
        }
    }

    void
    forget_changed_arguments(const std::vector<Argument>& arguments)
    {
        for(const auto& argument: arguments)
        {
            forget_changes(*argument.value);
            if(argument.mut) { forget_written(*argument.value); }
        }
    }

    /// The types aren't known yet, so forget everything about the variable except for what the written field is inside of.
    /// If it is what a function is called on, then a pointer isn't changed but what it points to is.
    void
    forget_written(const Expression& expression, bool is_object = false)
    {
        StatePath path;
        const auto* x = &skip_grouping(expression);
        while(true)
        {
            if(x->get_type() == ExpressionType::getproperty_expression)
            {
                const auto& property = static_cast<const GetPropertyExpression&>(*x);
                path.insert(path.begin(), property.name);
                x = &skip_grouping(*property.object);
            }
            else if(x->get_type() == ExpressionType::dereference_expression)
            {
                path.insert(path.begin(), pointee_step);
                x = &skip_grouping(*static_cast<const DereferenceExpression&>(*x).value);
            }
            else if(x->get_type() == ExpressionType::present_expression)
            {
                x = static_cast<const PresentExpression&>(*x).value.get();
            }
            else if(x->get_type() == ExpressionType::nullishvalue_expression)
            {
                x = &skip_to_rest(*static_cast<const NullishValueExpression&>(*x).object);
            }
            else
            {
                break;
            }
        }
        const auto pipeline = x->get_type() == ExpressionType::placeholder_expression ? code->pipelines.find(x->uid.value) : code->pipelines.end();
        if(x->get_type() != ExpressionType::variable_expression && pipeline == code->pipelines.end())
        {
            return;
        }
        const auto name = pipeline != code->pipelines.end() ? pipeline_state_name(pipeline->second) : static_cast<const VariableExpression&>(*x).name;
        const auto* local = find_local(name);
        if(local == nullptr)
        {
            return;
        }

        // a.x could be a part of a.Extended
        StatePath full = {name};
        auto type = local->type;
        auto is_complete = true;
        for(const auto& field: path)
        {
            if(type.kind == TypeKind::pointer)
            {
                full.emplace_back(step_from(type));
                type = type.pointer->type;
                if(field == pointee_step)
                {
                    continue;
                }
            }
            const auto fields = type.kind == TypeKind::structure ? type.structure->find_path(field) : FieldPath{};
            if(fields.empty())
            {
                // in a union, so it depends on the variant
                is_complete = false;
                break;
            }
            for(const auto* step: fields)
            {
                full.emplace_back(step->name);
            }
            type = fields.back()->type;
        }
        if(is_object && is_complete && type.kind == TypeKind::pointer)
        {
            full.emplace_back(step_from(type));
        }
        if(written_paths != nullptr)
        {
            written_paths->emplace_back(std::move(full));
            return;
        }
        if(is_complete == false)
        {
            // still the same variant, but anything in it could be changed
            std::erase_if(state.possible, [&full](const auto& known) { return known.first.size() > full.size() && is_starting_with(known.first, full); });
            return;
        }
        state.forget(full);
        if(is_on_heap(full))
        {
            state.forget_views();
        }
        for(auto& [other, moved]: state.moved)
        {
            // it could have a new value
            moved.is_always = moved.is_always && is_starting_with(other, full) == false;
        }
    }

    bool
    could_change_this(const GetPropertyExpression& callee, const std::vector<Argument>& arguments) const
    {
        const auto is_changing = [&](const StructInfo* structure)
        {
            // for a field with a function there are none
            const auto declarations = find_declarations(find_methods(*structure, callee.name));
            if(const auto selected = select_function(declarations, arguments))
            {
                return declarations[*selected]->is_this_mutable;
            }
            return std::any_of(declarations.begin(), declarations.end(), [](const FunctionDeclaration* x) { return x->is_this_mutable; });
        };

        auto type = find_declared_type(*callee.object);
        if(type.kind == TypeKind::pointer)
        {
            type = type.pointer->type;
        }
        if(type.kind == TypeKind::structure)
        {
            return is_changing(type.structure);
        }
        if(type.kind == TypeKind::onion)
        {
            return std::any_of(type.onion->variants.begin(), type.onion->variants.end(), is_changing);
        }
        // the type isn't known
        return true;
    }

    static std::vector<const FunctionDeclaration*>
    find_declarations(const std::vector<FoundFunction>& functions)
    {
        std::vector<const FunctionDeclaration*> ret;
        for(const auto& x: functions)
        {
            ret.emplace_back(x.member->declaration);
        }
        return ret;
    }

    /// The type of a variable or field, or a error if it isn't known without checking the expression.
    Type
    find_declared_type(const Expression& expression) const
    {
        const auto& x = skip_grouping(expression);
        if(x.get_type() == ExpressionType::variable_expression)
        {
            const auto* local = find_local(static_cast<const VariableExpression&>(x).name);
            return local != nullptr ? local->type : Type{};
        }
        if(x.get_type() == ExpressionType::getproperty_expression)
        {
            const auto& property = static_cast<const GetPropertyExpression&>(x);
            auto type = find_declared_type(*property.object);
            if(type.kind == TypeKind::pointer)
            {
                type = type.pointer->type;
            }
            const auto path = type.kind == TypeKind::structure ? type.structure->find_path(property.name) : FieldPath{};
            return path.empty() ? Type{} : path.back()->type;
        }
        if(x.get_type() == ExpressionType::dereference_expression)
        {
            const auto type = find_declared_type(*static_cast<const DereferenceExpression&>(x).value);
            return type.kind == TypeKind::pointer ? type.pointer->type : Type{};
        }
        return {};
    }

    Type
    resolve_return_type(const FunctionDeclaration& x, bool is_in_struct, bool is_in_trait)
    {
        if(x.return_type.has_value() == false)
        {
            return type_from_kind(TypeKind::nothing);
        }
        if(is_returning_auto(x))
        {
            if(is_in_trait)
            {
                // it could be anything
                return {};
            }
            // decided when the body is checked
            if(x.body.has_value() == false && x.syntax_error.has_value() == false)
            {
                reporter->error(x.return_type->offset, fmt::format("'{}' has no body, so it can't return #auto", x.name));
            }
            return {};
        }
        // functions in different structs can have the same name
        return resolve_or_declare_type(*x.return_type, x.name, is_in_struct == false);
    }

    /// Does the first return decide the type?
    static bool
    is_return_inferred(const FunctionInfo& x)
    {
        return x.is_return_inferred || is_returning_auto(*x.declaration);
    }

    static bool
    is_returning_auto(const FunctionDeclaration& x)
    {
        return x.return_type && x.return_type->kind == TypeNameKind::automatic;
    }

    void
    check_cpp_attribute(const FunctionDeclaration& x, FunctionInfo* info)
    {
        auto has_cpp = false; // or is it only the name?

        for(const auto& attribute: x.attributes)
        {
            if(attribute.name != "cpp")
            {
                continue;
            }

            has_cpp = has_cpp || attribute.arguments.empty();
            for(const auto& argument: attribute.arguments)
            {
                has_cpp = has_cpp || argument.name != "name";
                const auto* value = std::get_if<std::string>(&argument.value);
                if(argument.name != "include" && argument.name != "code" && argument.name != "name" && argument.name != "pure")
                {
                    reporter->error(argument.offset, fmt::format("Unknown argument '{}', cpp has include, code, name and pure", argument.name));
                }
                else if(argument.name == "pure")
                {
                    const auto* is_pure = std::get_if<bool>(&argument.value);
                    if(is_pure == nullptr)
                    {
                        reporter->error(argument.offset, "'pure' needs to be true or false");
                    }
                    else if(x.kind == FunctionKind::func)
                    {
                        reporter->error(argument.offset, "A func is always pure, this is for a proc that only changes its arguments");
                    }
                    else
                    {
                        info->is_cpp_pure = *is_pure;
                    }
                }
                else if(value == nullptr)
                {
                    reporter->error(argument.offset, fmt::format("'{}' needs to be a string", argument.name));
                }
                else if(argument.name == "name")
                {
                    check_cpp_name(*value, argument.offset, info);
                }
                else if(argument.name == "code")
                {
                    if(info->cpp_code)
                    {
                        reporter->error(argument.offset, "There is already code for this function");
                    }
                    info->cpp_code = *value;
                }
                else
                {
                    if(value->starts_with('<') == false && value->starts_with('"') == false)
                    {
                        reporter->error(argument.offset, "The include needs to be surrounded by <> or \"\"");
                    }
                    info->cpp_includes.emplace_back(*value);
                }
            }
        }

        if(has_cpp && x.body)
        {
            reporter->error(x.offset, fmt::format("'{}' can't have a body, since it is implemented in C++", x.name));
        }
        else if(has_cpp && info->cpp_code.has_value() == false)
        {
            reporter->error(x.offset, fmt::format("The cpp attribute for '{}' has no code", x.name));
        }
        else if(has_cpp == false && x.body.has_value() == false && x.syntax_error.has_value() == false)
        {
            reporter->error(x.offset, fmt::format("'{}' needs a body, or a cpp attribute with code", x.name));
        }
    }

    void
    check_functions()
    {
        // functions in local structs are added in the loop
        for(std::size_t index = 0; index < result->functions.size(); index += 1)
        {
            check_function_once(result->functions[index].get());
        }
        check_generic_types();
    }

    /// Can be called in the middle of checking another function
    void
    check_function(FunctionInfo* info)
    {
        if(info->structure != nullptr && info->structure->arguments.empty() == false)
        {
            check_all_type_arguments();
        }
        if(const auto found = generic_state->structs_without_traits.find(info->structure); found != generic_state->structs_without_traits.end())
        {
            info->error = found->second;
            function_status[info] = CheckStatus::checked;
            return;
        }

        const auto placeholder = generic_state->placeholder_functions.find(info->declaration);
        const auto has_placeholder = placeholder != generic_state->placeholder_functions.end();
        if(has_placeholder && placeholder->second.function != info)
        {
            auto& [function, checker, error] = placeholder->second;
            checker->check_function_once(function);
            if(error)
            {
                info->error = error;
                function_status[info] = CheckStatus::checked;
                return;
            }
        }

        const auto errors = reporter->errors;
        const auto context = find_context(info);
        use_context(context.get(), [&]() { check_function_in_context(info); });
        if(has_placeholder && placeholder->second.function == info && reporter->errors > errors)
        {
            placeholder->second.error = info->error.value_or(describe_error(info->declaration->offset, "There is a error in this function"));
        }
    }

    /// What a function without a name knows about the function around it
    struct LambdaScope
    {
        std::vector<std::pair<std::string, Local>> captures;
        State state;
    };

    /// The function that is called or used as a value is needed by the current function
    void
    add_call(const FunctionInfo* function, const Offset& offset)
    {
        // the function that creates another function is responsible for everything it does
        if(root_function != nullptr)
        {
            root_function->calls.emplace_back(CallSite{function, offset, root_statement ? root_statement : current_statement});
        }
    }

    /// Lambda is null if the function has a name
    void
    check_function_in_context(FunctionInfo* info, const LambdaScope* lambda = nullptr, const std::function<void()>& check_instead = nullptr)
    {
        const auto& x = *info->declaration;
        function_status[info] = CheckStatus::checking;

        auto* const old_function = std::exchange(current_function, info);
        const auto old_statement = std::exchange(current_statement, std::nullopt);
        auto* const old_root_function = root_function;
        const auto old_root_statement = root_statement;
        auto old_outer_scopes = outer_scopes;
        if(lambda == nullptr)
        {
            root_function = info;
            root_statement = std::nullopt;
            outer_scopes.clear();
        }
        else if(root_statement.has_value() == false)
        {
            root_statement = old_statement;
        }
        auto* const old_code = std::exchange(code, &info->code);
        auto* const old_failure = std::exchange(reporter->failure, &info->error);
        const auto* const old_unused_value = std::exchange(unused_value, nullptr);
        const auto old_auto_return = std::exchange(auto_return, AutoReturn{});
        std::vector<std::map<std::string, Local>> old_scopes;
        std::vector<Pipeline> old_pipelines;
        std::map<std::string, Local> old_nullish_locals;
        auto old_nullish_types = std::exchange(nullish_types, {});
        const auto* const old_missing_allowed = std::exchange(missing_allowed, nullptr);
        std::map<std::string, LocalType> old_local_types;
        const auto old_first_visible_scope = std::exchange(first_visible_scope, 0);
        const auto old_loops = std::exchange(loops, {});
        // swap, since there could be pointers to the locals
        scopes.swap(old_scopes);
        pipelines.swap(old_pipelines);
        nullish_locals.swap(old_nullish_locals);
        local_types.swap(old_local_types);
        if(lambda != nullptr)
        {
            outer_scopes.emplace_back(&old_scopes);
            local_types = old_local_types;
        }

        if(const auto found = local_types_from_member.find(info); found != local_types_from_member.end())
        {
            local_types = found->second;
        }
        if(lambda == nullptr) { declare_local_types(x); }
        scopes.emplace_back();

        auto old_state = std::exchange(state, {});
        auto old_outcomes = std::exchange(outcomes, {});
        auto old_known_values = std::exchange(known_values, {});
        auto old_early_arguments = std::exchange(early_arguments, {});
        const auto* const old_assigned_target = std::exchange(assigned_target, nullptr);
        const auto old_ownership_errors = std::exchange(ownership_errors, 0);
        const auto old_errors_before = std::exchange(errors_before, reporter->errors);

        if(lambda != nullptr)
        {
            for(const auto& [name, local]: lambda->captures) { declare_local(name, local, false); }
            state = lambda->state;
        }
        const std::size_t first_parameter = info->has_this() ? 1 : 0;
        if(info->has_this())
        {
            scopes.back().insert
            ({
                std::string{this_name},
                Local{LocalKind::this_parameter, info->parameters[0].type, x.offset, x.is_this_mutable, std::nullopt, std::nullopt}
            });
        }
        for(std::size_t index = 0; index < x.parameters.size(); index += 1)
        {
            const auto& parameter = x.parameters[index];
            auto local = Local{LocalKind::parameter, info->parameters[first_parameter + index].type, parameter.offset, parameter.is_mutable, std::nullopt, std::nullopt};
            local.is_moved_here = parameter.is_moved;
            if(local.type.kind == TypeKind::function) { local.function_parameter = Local::FunctionParameter{info, first_parameter + index}; }
            // we don't know what the C++ code uses
            declare_local(parameter.name, local, check_attributes(parameter.attributes, false, true) || x.body.has_value() == false);
        }

        for(const auto& hint: info->hints)
        {
            // the caller has checked this
            for(const auto& comparison: hint.comparisons)
            {
                if(hint.declaration->kind == HintKind::require)
                {
                    state.learn(path_in_function(*info, comparison), comparison.value, comparison.value_count, comparison.is_equal);
                }
            }
        }

        if(check_instead) { check_instead(); }
        if(x.body)
        {
            if(x.test_name) { section_block = &*x.body; }
            check_statements(*x.body);
            check_nothing_is_lost(0, nullptr);

            if(is_return_inferred(*info))
            {
                const auto has_no_return = auto_return.type.is_error() && auto_return.has_error == false && x.syntax_error.has_value() == false;
                info->return_type = has_no_return ? type_from_kind(TypeKind::nothing) : auto_return.type;
            }
            if(info->return_type.kind != TypeKind::nothing && always_leaves(*x.body) == false && x.syntax_error.has_value() == false)
            {
                reporter->failure = &info->missing_return;
                reporter->error(x.offset, fmt::format("'{}' doesn't always return a value", x.name));
            }
            else if(info->return_type.kind == TypeKind::nothing && x.syntax_error.has_value() == false)
            {
                reporter->failure = &info->missing_return;
                check_after_hints(x.offset);
            }
        }

        state = std::move(old_state);
        outcomes = std::move(old_outcomes);
        known_values = std::move(old_known_values);
        early_arguments = std::move(old_early_arguments);
        assigned_target = old_assigned_target;
        ownership_errors = old_ownership_errors;
        errors_before = old_errors_before + (reporter->errors - errors_before);
        first_visible_scope = old_first_visible_scope;
        loops = old_loops;
        scopes.swap(old_scopes);
        pipelines.swap(old_pipelines);
        nullish_locals.swap(old_nullish_locals);
        nullish_types = std::move(old_nullish_types);
        missing_allowed = old_missing_allowed;
        local_types.swap(old_local_types);
        auto_return = old_auto_return;
        unused_value = old_unused_value;
        current_function = old_function;
        current_statement = old_statement;
        root_function = old_root_function;
        root_statement = old_root_statement;
        outer_scopes = std::move(old_outer_scopes);
        code = old_code;
        reporter->failure = old_failure;
        function_status[info] = CheckStatus::checked;
    }

    /// The type of a call. If the function returns #auto then it might need to be checked first.
    Type
    find_return_type(const FunctionInfo* function, const Offset& call)
    {
        const auto is_in_trait = function->structure != nullptr && function->structure->is_placeholder;
        if(is_returning_auto(*function->declaration) == false || is_in_trait)
        {
            return function->return_type;
        }

        const auto context = find_context(function);
        if(context != nullptr && context->checker != this)
        {
            return context->checker->find_return_type(function, call);
        }

        const auto& functions = context != nullptr ? context->output->checked->functions : own_output.checked->functions;
        const auto found = std::find_if(functions.begin(), functions.end(), [function](const auto& x)
        {
            return x.get() == function;
        });
        if(found == functions.end())
        {
            // imported modules are already checked
            return function->return_type;
        }

        const auto status = function_status.find(function);
        if(status == function_status.end())
        {
            check_function(found->get());
        }
        else if(status->second == CheckStatus::checking)
        {
            // all returns have the same type, so the first is enough
            if(function == current_function && auto_return.type.is_error() == false)
            {
                return auto_return.type;
            }

            if(function != current_function || auto_return.has_error == false)
            {
                reporter->error
                (
                    call,
                    fmt::format("The return type of '{}' depends on this call, write the type instead of #auto", function->declaration->name)
                );
            }
            auto_return.has_error = true;
            return {};
        }
        return function->return_type;
    }


    // --------------------------------------------------------------------------------------------
    // locals

    const Local*
    find_local(const std::string& name) const
    {
        return find_local_from(first_visible_scope, name);
    }

    /// Also finds variables that can't be used, since they are outside of the use section
    const Local*
    find_local_or_hidden(const std::string& name) const
    {
        return find_local_from(0, name);
    }

    const Local*
    find_local_from(std::size_t first_scope, const std::string& name) const
    {
        if(const auto nullish = nullish_locals.find(name); nullish != nullish_locals.end())
        {
            return &nullish->second;
        }
        if(name.starts_with('$'))
        {
            const auto found = std::find_if(pipelines.begin(), pipelines.end(), [&name](const Pipeline& x) { return pipeline_state_name(x.id) == name; });
            return found != pipelines.end() ? found->local.get() : nullptr;
        }
        for(auto index = scopes.size(); index > first_scope; index -= 1)
        {
            const auto& scope = scopes[index - 1];
            if(const auto found = scope.find(name); found != scope.end())
            {
                return &found->second;
            }
        }
        return nullptr;
    }

    /// Returns true if the name can't be read, and reports it.
    /// It is either ignored or a variable outside of the use section.
    bool
    report_if_hidden(const std::string& name, const Offset& offset)
    {
        if(name == ignored_name)
        {
            reporter->error(offset, "'_' is ignored, so it has no value");
            return true;
        }

        const auto* hidden = find_local(name) == nullptr ? find_local_or_hidden(name) : nullptr;
        if(hidden == nullptr)
        {
            return false;
        }
        reporter->error(offset, fmt::format("'{}' can't be used here, add it to the variables after use", name));
        reporter->note(hidden->offset, "declared here");
        return true;
    }

    /// A variable in one of the functions around this one, or null
    const Local*
    find_outer_local(const std::string& name) const
    {
        for(auto outer = outer_scopes.rbegin(); outer != outer_scopes.rend(); ++outer)
        {
            for(auto scope = (*outer)->rbegin(); scope != (*outer)->rend(); ++scope)
            {
                if(const auto found = scope->find(name); found != scope->end()) { return &found->second; }
            }
        }
        return nullptr;
    }

    /// Returns true if the name is a variable outside of this function, and reports it.
    bool
    report_if_not_captured(const std::string& name, const Offset& offset)
    {
        const auto* outer = find_outer_local(name);
        if(outer == nullptr)
        {
            return false;
        }
        reporter->error(offset, fmt::format("'{}' is outside of this function, write [{}] before the parameters to use it", name, name));
        reporter->note(outer->offset, "declared here");
        return true;
    }

    /// Why can't the variable be modified?
    static std::string_view
    explain_immutable(const Local& local)
    {
        if(local.is_read_only_in_use)
        {
            return "it isn't marked with mut after use";
        }
        if(local.is_captured)
        {
            return "it isn't marked with mut where it is captured";
        }
        switch(local.kind)
        {
        case LocalKind::let_variable: return "it is declared with let";
        case LocalKind::const_variable: return "it is declared with const";
        case LocalKind::parameter: return "the parameter isn't marked with mut";
        case LocalKind::this_parameter: return "only a proc with mut before its name can do that";
        case LocalKind::case_binding: return "it is a copy of the value in the switch";
        case LocalKind::pipeline_value: return "it is only the value from the left side of |>";
        case LocalKind::loop_value: return "it is only the value in the loop";
        default: assert(false); return "???";
        }
    }

    void
    declare_local(const std::string& name, Local local, bool is_unused)
    {
        if(name == ignored_name)
        {
            if(local.kind != LocalKind::parameter && local.kind != LocalKind::case_binding)
            {
                reporter->error(local.offset, "A variable can't be named '_', write _ = value; to ignore a value");
            }
            return;
        }
        if(auto* listener = find_listener(); listener != nullptr && name.find(macro_name_separator) == std::string::npos) { listener->on_variable(name, local.offset, local.type); }
        if(local.is_captured == false || name != this_name) { check_name(name, local.offset); }
        if(const auto* found = find_local_or_hidden(name); found != nullptr)
        {
            reporter->error(local.offset, fmt::format("There is already a variable named '{}'", name));
            reporter->note(found->offset, "declared here");
            return;
        }
        if(const auto* outer = local.is_captured ? nullptr : find_outer_local(name); outer != nullptr)
        {
            reporter->error(local.offset, fmt::format("There is already a variable named '{}' outside of this function", name));
            reporter->note(outer->offset, "declared here");
        }
        if(const auto* symbol = find_entry(symbols, name); symbol != nullptr && symbol->is_from_all == false && (std::holds_alternative<const ConstInfo*>(symbol->symbol) || std::holds_alternative<const ImportedAll*>(symbol->symbol)))
        {
            // still declare it, to not get more errors when it is used
            reporter->error(local.offset, fmt::format("There is already a {} named '{}'", std::holds_alternative<const ConstInfo*>(symbol->symbol) ? "const" : "module", name));
            reporter->note(symbol->offset, "declared here");
        }
        if(is_unused == false && module.read_in_macros.contains(name) == false)
        {
            const auto kind = local.is_captured ? "captured variable" : local.kind == LocalKind::parameter ? "parameter" : "variable";
            local.usage = add_usage(fmt::format("The {} '{}'", kind, name), local.offset, true);
        }
        // there could have been another variable with the same name
        state.forget({name});
        state.forget_moved({name});
        scopes.back().insert({name, local});
    }

    /// The struct with the field, it could be a variant of a union. Null if it isn't known.
    const StructInfo*
    find_structure(const GetPropertyExpression& property) const
    {
        if(const auto access = code->variant_accesses.find(property.uid.value); access != code->variant_accesses.end())
        {
            return access->second.structure;
        }
        const auto type = code->expression_types.find(property.object->uid.value);
        if(type == code->expression_types.end())
        {
            return nullptr;
        }
        return type->second.kind == TypeKind::pointer ? type->second.pointer->type.structure : type->second.structure;
    }

    /// The value that is used with `??` or `?.`, for the ones that aren't in a variable
    static std::string
    nullish_state_name(const Expression& object, bool is_from_get = false)
    {
        return fmt::format("$?{}{}", object.uid.value, is_from_get ? ".get()" : "");
    }

    bool
    is_present_from_struct(const PresentExpression& x) const
    {
        const auto found = code->nullish_tests.find(static_cast<const NullishValueExpression&>(*x.value).object->uid.value);
        return found != code->nullish_tests.end() && found->second == NullishTest::structure;
    }

    /// In `a?.b` this goes from the a that isn't null to the a that could be. Also goes through parentheses.
    const Expression&
    skip_present(const Expression& expression) const
    {
        const auto* x = &skip_grouping(expression);
        while(x->get_type() == ExpressionType::present_expression && is_present_from_struct(static_cast<const PresentExpression&>(*x)) == false)
        {
            x = &skip_to_rest(*static_cast<const NullishValueExpression&>(*static_cast<const PresentExpression&>(*x).value).object);
        }
        return *x;
    }

    std::optional<Place>
    find_place(const Expression& any_expression) const
    {
        const auto& expression = skip_grouping(any_expression);
        if(expression.get_type() == ExpressionType::dereference_expression)
        {
            auto place = find_place(*static_cast<const DereferenceExpression&>(expression).value);
            if(place)
            {
                const auto type = code->expression_types.find(static_cast<const DereferenceExpression&>(expression).value->uid.value);
                place->path.emplace_back(type != code->expression_types.end() ? step_from(type->second) : pointee_step);
            }
            return place;
        }
        if(expression.get_type() == ExpressionType::placeholder_expression)
        {
            const auto pipeline = code->pipelines.find(expression.uid.value);
            const auto name = pipeline != code->pipelines.end() ? pipeline_state_name(pipeline->second) : "";
            const auto* local = name.empty() ? nullptr : find_local(name);
            return local != nullptr ? std::optional{Place{local, name, {}}} : std::nullopt;
        }
        if(expression.get_type() == ExpressionType::variable_expression)
        {
            const auto& name = static_cast<const VariableExpression&>(expression).name;
            const auto* local = find_local(name);
            if(local != nullptr)
            {
                return Place{local, name, {}};
            }
        }
        else if(expression.get_type() == ExpressionType::getproperty_expression)
        {
            const auto& property = static_cast<const GetPropertyExpression&>(expression);
            auto place = find_place(*property.object);
            if(place)
            {
                const auto type = code->expression_types.find(property.object->uid.value);
                if(type != code->expression_types.end() && type->second.kind == TypeKind::pointer)
                {
                    place->path.emplace_back(step_from(type->second));
                }
                // a.x could be a part of a.Extended
                if(const auto* structure = find_structure(property))
                {
                    auto path = structure->find_path(property.name);
                    if(path.empty() == false)
                    {
                        path.pop_back();
                    }
                    for(const auto* embedded: path)
                    {
                        place->path.emplace_back(embedded->name);
                    }
                }
                place->path.emplace_back(property.name);
            }
            return place;
        }
        else if(expression.get_type() == ExpressionType::nullishvalue_expression)
        {
            const auto& object = *static_cast<const NullishValueExpression&>(expression).object;
            const auto name = nullish_state_name(object);
            const auto local = nullish_locals.find(name);
            return local != nullish_locals.end() ? std::optional{Place{&local->second, name, {}}} : find_place(skip_to_rest(object));
        }
        else if(expression.get_type() == ExpressionType::present_expression)
        {
            const auto& present = static_cast<const PresentExpression&>(expression);
            if(is_present_from_struct(present) == false)
            {
                return find_place(*present.value);
            }
            const auto name = nullish_state_name(*static_cast<const NullishValueExpression&>(*present.value).object, true);
            const auto local = nullish_locals.find(name);
            return local != nullish_locals.end() ? std::optional{Place{&local->second, name, {}}} : find_place(*present.get);
        }
        else if(expression.get_type() == ExpressionType::index_expression)
        {
            const auto& get = static_cast<const IndexExpression&>(expression).get;
            return get != nullptr ? find_place(*get) : std::nullopt;
        }
        else if(expression.get_type() == ExpressionType::call_expression)
        {
            const auto call = code->calls.find(expression.uid.value);
            if(call == code->calls.end() || call->second->is_returning_reference() == false)
            {
                return std::nullopt;
            }
            const auto& object = *static_cast<const GetPropertyExpression&>(*static_cast<const CallExpression&>(expression).callee).object;
            auto place = find_place(object);
            if(place)
            {
                const auto type = code->expression_types.at(object.uid.value);
                const auto is_pointer = type.kind == TypeKind::pointer;
                if(is_pointer)
                {
                    place->path.emplace_back(step_from(type));
                }
                const auto* structure = is_pointer ? type.pointer->type.structure : type.structure;
                for(const auto* embedded: structure->find_extended_path(call->second->structure))
                {
                    place->path.emplace_back(embedded->name);
                }
                place->path.emplace_back(element_step);
            }
            return place;
        }
        return std::nullopt;
    }

    /// Find the let field in a.b.c, or null if there is none.
    const FieldInfo*
    find_let_in_place(const Expression& any_expression) const
    {
        const auto& expression = skip_present(any_expression);
        if(expression.get_type() == ExpressionType::dereference_expression)
        {
            return find_let_in_place(*static_cast<const DereferenceExpression&>(expression).value);
        }
        if(expression.get_type() != ExpressionType::getproperty_expression)
        {
            return nullptr;
        }

        const auto& property = static_cast<const GetPropertyExpression&>(expression);
        if(const auto* structure = find_structure(property))
        {
            const auto path = structure->find_path(property.name);
            if(path.empty() == false && path.back()->is_let)
            {
                return path.back();
            }
        }
        return find_let_in_place(*property.object);
    }

    /// Is it, or something it is a part of, a argument for a macro that isn't marked with mut?
    const ReadOnlyInMacro*
    find_read_only_in_macro(const Expression& expression) const
    {
        if(const auto found = module.read_only_in_macros.find(expression.uid.value); found != module.read_only_in_macros.end())
        {
            // the macro can change a variable that it has declared
            const auto is_declared_by_macro = found->second.is_name && module.declared_by_macros.contains({expression.offset.source.get(), expression.offset.start});
            return is_declared_by_macro ? nullptr : &found->second;
        }
        switch(expression.get_type())
        {
        case ExpressionType::present_expression: return find_read_only_in_macro(*static_cast<const PresentExpression&>(expression).value);
        case ExpressionType::nullishvalue_expression: return find_read_only_in_macro(skip_to_rest(*static_cast<const NullishValueExpression&>(expression).object));
        case ExpressionType::grouping_expression: return find_read_only_in_macro(*static_cast<const GroupingExpression&>(expression).expression);
        case ExpressionType::dereference_expression: return find_read_only_in_macro(*static_cast<const DereferenceExpression&>(expression).value);
        case ExpressionType::getproperty_expression: return find_read_only_in_macro(*static_cast<const GetPropertyExpression&>(expression).object);
        case ExpressionType::index_expression: return find_read_only_in_macro(*static_cast<const IndexExpression&>(expression).object);
        case ExpressionType::call_expression: return find_read_only_in_macro(*static_cast<const CallExpression&>(expression).callee);
        default: return nullptr;
        }
    }

    /// Report a error if the expression can't be modified. Returns nullopt if it isn't a place.
    std::optional<Place>
    check_mutable(const Expression& expression, std::string_view action)
    {
        auto place = find_place(expression);
        if(place.has_value() == false)
        {
            // unknown variables are already reported
            if(code->expression_types[expression.uid.value].is_error() == false)
            {
                reporter->error(expression.offset, fmt::format("Can't {} this, it isn't a var", action));
            }
            return std::nullopt;
        }

        if(is_in_collection(place->path))
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', it is in a #array or #dictionary where only all of the value can be replaced", action, source_of(expression)));
        }
        else if(is_from_view(place->path))
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', a pointer with * can only be used to look at things", action, source_of(expression)));
        }
        else if(place->root->is_mutable == false)
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', {}", action, state_path_to_string({place->name}), explain_immutable(*place->root)));
        }
        else if(const auto* field = find_let_in_place(expression))
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', it is a let field", action, field->name));
            reporter->note(field->offset, "declared here");
        }
        else if(const auto* parameter = find_read_only_in_macro(expression))
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', '{}' isn't marked with mut in the macro", action, source_of(expression), parameter->name));
            reporter->note(parameter->offset, fmt::format("add mut before '{}'", parameter->name));
        }
        return place;
    }


    // --------------------------------------------------------------------------------------------
    // ownership

    static std::string
    source_of(const Expression& expression)
    {
        // it could have been added by the parser, and then the offset is the function
        return expression.get_type() == ExpressionType::placeholder_expression ? "$" : source_of_offset(expression.offset);
    }

    static std::string
    source_of_offset(const Offset& offset)
    {
        return offset.source->source.substr(offset.start, offset.end - offset.start);
    }

    /// Is it a pointer that is known to not be null?
    bool
    is_not_null(const Expression& expression)
    {
        State known;
        find_known_in_value(expression, {}, &known);
        return state.is_unreachable || known.is_known({}, null_value, false);
    }

    /// The value ends up somewhere else, and only one can own it.
    void
    check_not_copied(const Expression& expression)
    {
        const auto type = code->expression_types[expression.uid.value];
        const auto is_used_as_owner = type.is_owner() && code->decays.contains(expression.uid.value) == false;
        const auto place = is_used_as_owner ? find_place(skip_casts(expression)) : std::nullopt;
        if(place.has_value() == false)
        {
            return;
        }
        const auto is_from_pipeline = place->root->kind == LocalKind::pipeline_value;
        if(is_from_pipeline && place->path.empty() && place->root->is_moved_here)
        {
            // like other new values it doesn't need move
            const auto& placeholder = skip_casts(expression);
            give_away(placeholder, *place, expression.offset);
            code->moved_placeholders.insert(placeholder.uid.value);
            return;
        }
        const auto source = is_from_pipeline && place->path.empty() ? "$" : source_of(expression);
        reporter->error(expression.offset, fmt::format("'{}' can't be copied, since {} could own something", source, type.to_string()));
        if(is_from_pipeline)
        {
            if(place->path.empty())
            {
                reporter->note(place->root->offset, "write move before this to give it to the pipeline");
            }
        }
        else if(is_in_collection(place->path))
        {
            explain_owned_by_collection(expression.offset, type);
        }
        else if(place->root->kind == LocalKind::loop_value && place->path.empty())
        {
            reporter->note(place->root->offset, "write move before what is looped over to own the values");
        }
        else if(place->path.empty() || (is_owned_here(*place->root) && is_from_view(place->path) == false))
        {
            const auto view = type.kind == TypeKind::pointer ? make_pointer(type.pointer->type, false, type.is_nullable()) : Type{};
            const auto alternative = view.is_error() ? "" : fmt::format(", or use the type {} to only look at it", view.to_string());
            reporter->note(expression.offset, fmt::format("write move {} to give it away{}", source, alternative));
        }
        else if(type.is_nullable() && place->root->is_mutable && is_from_view(place->path) == false)
        {
            reporter->note(expression.offset, fmt::format("take(mut {}) in the memory module gives it away and leaves null", source));
        }
    }

    void
    explain_owned_by_collection(const Offset& offset, const Type& type)
    {
        if(type.kind == TypeKind::pointer)
        {
            const auto view = make_pointer(type.pointer->type, false, type.is_nullable());
            reporter->note(offset, fmt::format("use the type {} to only look at it, or call a function that removes it like take", view.to_string()));
        }
        else
        {
            reporter->note(offset, "call a function that removes it, like take");
        }
    }

    /// Does the function have to move or free it?
    static bool
    is_owned_here(const Local& local)
    {
        return local.kind == LocalKind::var_variable || local.kind == LocalKind::let_variable || local.is_moved_here;
    }

    /// Something that is moved can't be used, and neither can something with a part that is moved.
    /// Variables that are moved are reported when they are found.
    void
    check_not_moved(const Expression& expression)
    {
        const auto is_partly_allowed = &expression == partly_moved;
        const auto is_replaced = &expression == assigned_target;
        if(state.is_unreachable || state.moved.empty())
        {
            return;
        }
        const auto place = find_place(expression);
        const auto path = place ? to_state_path(*place) : StatePath{};
        for(const auto& [other, moved]: state.moved)
        {
            if(place.has_value() == false || other.size() == 1 || is_in_collection(path))
            {
                continue;
            }
            const auto verb = moved.is_always ? "is" : "could be";
            if(is_starting_with(path, other) && (is_replaced && path == other) == false)
            {
                reporter->error(expression.offset, fmt::format("'{}' {} moved, so it can't be used until it gets a new value", state_path_to_string(other), verb));
            }
            else if(is_starting_with(other, path) && is_replaced == false && is_partly_allowed == false)
            {
                reporter->error(expression.offset, fmt::format("'{}' {} moved, so all of '{}' can't be used", state_path_to_string(other), verb, state_path_to_string(path)));
            }
            else
            {
                continue;
            }
            reporter->note(moved.offset, "moved here");
            return;
        }
    }

    /// The value in the variable now belongs to something else, but remember what is known about the value.
    void
    give_away(const Expression& expression, const Place& place, const Offset& offset)
    {
        State known;
        find_known_in_value(expression, {}, &known);
        const auto path = to_state_path(place);
        const auto type = code->expression_types[expression.uid.value];
        if(path.size() > 1 && is_on_heap(path))
        {
            state.forget_views();
        }
        for(const auto& [other, moved]: state.moved)
        {
            if(is_starting_with(other, path) && other.size() > path.size())
            {
                known.moved.insert({StatePath(other.begin() + static_cast<std::ptrdiff_t>(path.size()), other.end()), moved});
            }
        }
        known_values.insert_or_assign(expression.uid.value, std::move(known));
        state.forget(path);
        state.forget_moved(path);
        state.moved.insert_or_assign(path, State::Moved{offset, true, type});
    }

    /// The value is only looked at, so if it isn't in a variable then nothing owns it after this.
    void
    check_not_lost(const Expression& expression)
    {
        const auto type = code->expression_types[expression.uid.value];
        const auto& x = skip_casts(expression);
        if(type.is_owner() == false || code->decays.contains(expression.uid.value) || find_place(x))
        {
            return;
        }
        if(x.get_type() == ExpressionType::move_expression)
        {
            reporter->error(expression.offset, "The value is only used here and not kept, so it can't be moved");
            return;
        }
        State known;
        find_known_in_value(expression, {}, &known);
        if(find_owned(known, {}, type))
        {
            reporter->error(expression.offset, fmt::format("This {} could own something that would be lost, store it in a variable first", type.to_string()));
        }
    }

    /// Like check_convertible, but the value is kept
    void
    check_stored(const Expression& expression, const Type& expected)
    {
        check_convertible(expression, expected);
        check_not_copied(expression);
    }

    /// The type of what a pointer points to. Other types are the same.
    Type
    check_pointer(const Expression& expression, const Type& type)
    {
        if(type.kind != TypeKind::pointer)
        {
            return type;
        }
        if(is_not_null(expression) == false && is_moved(expression) == false)
        {
            const auto source = source_of(expression);
            const auto place = find_place(expression);
            reporter->error
            (
                expression.offset,
                skip_grouping(expression).get_type() == ExpressionType::present_expression
                    ? fmt::format("get() returns a pointer that could be null too, write ({} ?? null) to handle both", source) :
                place && is_in_collection(place->path)
                    ? fmt::format("'{}' could be null, store it in a variable and check that first", source)
                    : fmt::format("'{}' could be null, check that {} != null first", source, source)
            );
        }
        return type.pointer->type;
    }

    /// Things that aren't freed are only interesting if the rest is correct, and they don't stop anything from being generated.
    void
    report_ownership(const Offset& offset, const std::string& message, const Offset& note_offset, const std::string& note)
    {
        if(reporter->errors - errors_before > ownership_errors)
        {
            return;
        }
        auto* const old_failure = std::exchange(reporter->failure, nullptr);
        const auto old_errors = reporter->errors;
        reporter->error(offset, message);
        if(offset.start != note_offset.start)
        {
            reporter->note(note_offset, note);
        }
        ownership_errors += reporter->errors - old_errors;
        reporter->failure = old_failure;
    }

    /// Called when the variables in the scope, and all scopes inside of it, can't be used any more.
    /// Exit is null if it isn't a return, break or continue.
    void
    check_nothing_is_lost(std::size_t first_scope, const Statement* exit)
    {
        if(state.is_unreachable)
        {
            return;
        }
        // a variable that is narrowed or listed in a use section has the same name as the original
        std::unordered_set<std::string> names;
        std::vector<std::pair<std::string, const Local*>> locals;
        for(std::size_t index = 0; index < scopes.size(); index += 1)
        {
            for(const auto& [name, local]: scopes[index])
            {
                if(names.insert(name).second && index >= first_scope)
                {
                    locals.emplace_back(name, &local);
                }
            }
        }
        std::sort(locals.begin(), locals.end(), [](const auto& lhs, const auto& rhs) { return lhs.second->offset.start < rhs.second->offset.start; });
        for(const auto& [name, local]: locals)
        {
            check_is_not_lost(name, *local, exit);
        }
    }

    static std::string
    explain_exit(const Statement* exit)
    {
        if(exit == nullptr) { return "at the end of its scope"; }
        switch(exit->get_type())
        {
        case StatementType::break_statement: return "at this break";
        case StatementType::continue_statement: return "at this continue";
        case StatementType::casevalue_statement: return "after this value";
        default: return "at this return";
        }
    }

    void
    check_is_not_lost(const std::string& name, const Local& local, const Statement* exit)
    {
        if(local.type.is_owner() == false)
        {
            return;
        }
        if(is_owned_here(local) == false)
        {
            for(const auto& [path, moved]: state.moved)
            {
                if(path[0] == name)
                {
                    report_ownership
                    (
                        exit != nullptr ? exit->offset : moved.offset,
                        fmt::format("'{}' needs a new value before the function ends, since it belongs to the caller", state_path_to_string(path)),
                        moved.offset, "moved here"
                    );
                    return;
                }
            }
            return;
        }
        if(const auto owned = find_owned(state, {name}, local.type))
        {
            if(const auto moved = find_sometimes_moved(*owned))
            {
                report_ownership
                (
                    exit != nullptr ? exit->offset : local.offset,
                    fmt::format
                    (
                        "'{}' isn't always moved, so it could still own something {}",
                        state_path_to_string(moved->first), explain_exit(exit)
                    ),
                    moved->second.offset, "moved here"
                );
                return;
            }
            const auto what = state_path_to_string(*owned);
            const auto is_collection = owned->size() == 1 && local.type.kind == TypeKind::structure && local.type.structure->collection.has_value();
            const auto names = is_collection && local.type.structure->kind == StructKind::dictionary ? "key, value" : "value";
            const auto solution = is_collection ? fmt::format("move it or use for(move {} each {})", what, names) : "move or free it first";
            report_ownership
            (
                exit != nullptr ? exit->offset : local.offset,
                fmt::format("'{}' could still own something {}, {}", what, explain_exit(exit), solution),
                local.offset, "declared here"
            );
        }
    }

    /// Why something could own something, if it is since it isn't always moved
    std::optional<std::pair<StatePath, State::Moved>>
    find_sometimes_moved(const StatePath& owned) const
    {
        for(const auto& [path, moved]: state.moved)
        {
            if(moved.is_always == false && is_starting_with(owned, path))
            {
                return std::pair{path, moved};
            }
        }
        return std::nullopt;
    }

    /// The old value can't own something when it is replaced
    void
    check_can_be_replaced(const Expression& target, const Type& type)
    {
        const auto place = type.is_owner() && state.is_unreachable == false ? find_place(target) : std::nullopt;
        if(place.has_value() == false)
        {
            return;
        }
        if(const auto owned = find_owned(state, to_state_path(*place), type))
        {
            const auto moved = find_sometimes_moved(*owned);
            report_ownership
            (
                target.offset,
                fmt::format("'{}' could still own something, move or free it before it gets a new value", state_path_to_string(*owned)),
                moved ? moved->second.offset : place->root->offset, moved ? "not always moved here" : "declared here"
            );
        }
    }

    /// Is it known that there is no such value? Either since a pointer is null, or since a union is another variant.
    bool
    is_impossible(const State& known, const StatePath& path) const
    {
        const auto* local = find_local_or_hidden(path[0]);
        if(local == nullptr || known.is_moved(path))
        {
            return false;
        }
        auto type = local->type;
        auto current = StatePath{path[0]};
        for(std::size_t index = 1; index < path.size(); index += 1)
        {
            const auto& step = path[index];
            if(step == pointee_step || step == view_step)
            {
                if(type.kind != TypeKind::pointer)
                {
                    return false;
                }
                if(known.is_known(current, null_value, true))
                {
                    return true;
                }
                type = type.pointer->type;
                current.emplace_back(step);
                continue;
            }

            const auto* structure = type.structure;
            if(type.kind == TypeKind::onion)
            {
                std::size_t count = 0;
                for(std::size_t variant = 0; variant < type.onion->variants.size(); variant += 1)
                {
                    const auto* possible = type.onion->variants[variant];
                    if(possible->find_field(step) != nullptr && known.is_known(current, variant, false) == false)
                    {
                        structure = possible;
                        count += 1;
                    }
                }
                if(count != 1)
                {
                    return count == 0;
                }
            }
            const auto* field = structure != nullptr ? structure->find_field(step) : nullptr;
            if(field == nullptr)
            {
                return false;
            }
            type = field->type;
            current.emplace_back(step);
        }
        return false;
    }

    /// What is known if either of them could be the state
    State
    join_states(const State& lhs, const State& rhs) const
    {
        auto ret = join(lhs, rhs);
        if(lhs.is_unreachable || rhs.is_unreachable)
        {
            return ret;
        }
        const auto add = [&](const State& from, const State& other)
        {
            for(const auto& [path, values]: from.possible)
            {
                if(ret.possible.contains(path) == false && is_impossible(other, path))
                {
                    ret.possible.insert({path, values});
                }
            }
            for(const auto& [path, moved]: from.moved)
            {
                auto both = moved;
                if(const auto found = other.moved.find(path); found != other.moved.end())
                {
                    both.is_always = moved.is_always && found->second.is_always;
                }
                else
                {
                    both.is_always = moved.is_always && (is_impossible(other, path) || find_owned(other, path, moved.type).has_value() == false);
                }
                ret.moved.insert({path, both});
            }
        };
        add(lhs, rhs);
        add(rhs, lhs);
        return ret;
    }


    // --------------------------------------------------------------------------------------------
    // expression utils

    /// Calculate the type of a expression, expected is only a hint.
    Type
    check(const Expression& expression, const std::optional<Type>& expected)
    {
        if(const auto early = early_arguments.find(expression.uid.value); early != early_arguments.end() && early->second.is_checked == false)
        {
            // everything in it is already checked
            early->second.is_checked = true;
            is_checking_object = false;
            return early->second.type;
        }
        expected_type = expected;
        const auto is_grouping = expression.get_type() == ExpressionType::grouping_expression;
        const auto is_part_of_place = is_grouping ? false : std::exchange(is_checking_object, false);
        const auto type = expression.accept(this);
        code->expression_types[expression.uid.value] = type;
        if(auto* listener = find_listener()) { listener->on_value(expression.offset, type); }
        if(is_part_of_place == false && is_grouping == false && type.is_error() == false)
        {
            check_not_moved(expression);
        }
        if(type.is_error())
        {
            mark_as_dependent(expression);
        }
        return type;
    }

    /// The value is only used to find something in it
    Type
    check_object(const Expression& expression)
    {
        is_checking_object = true;
        return check(expression, std::nullopt);
    }

    /// The expression uses something with a error, the error could be somewhere else.
    void
    mark_as_dependent(const Expression& expression)
    {
        reporter->mark_as_failed(describe_error(expression.offset, "This depends on something that has a error"));
    }

    /// The expression needs to be of the type, or be a variant of it.
    void
    check_convertible(const Expression& expression, const Type& expected)
    {
        convert(expression, check(expression, expected), expected);
    }

    /// The second part of check_convertible, when the type already is known
    void
    convert(const Expression& expression, const Type& type, const Type& expected)
    {
        if(expected.is_error())
        {
            mark_as_dependent(expression);
        }
        if(type == expected || type.is_error() || expected.is_error())
        {
            return;
        }

        if(add_variant_conversion(expression, type, expected))
        {
            return;
        }

        if(add_pointer_conversion(expression, type, expected))
        {
            return;
        }

        report_wrong_type(expression, type, expected.to_string());
        explain_similar_types(type, expected);
        explain_extended(expression, type, expected);
        if(type.is_fixed() && expected.is_float())
        {
            reporter->note(expression.offset, "divide it with 1 to get a float");
        }
        else if(type.underlying() == expected.underlying())
        {
            const auto is_exact = steps_in_one(expected) % steps_in_one(type) == 0;
            reporter->note(expression.offset, fmt::format("add #as {} to convert it{}", expected.to_string(), is_exact ? "" : ", but decimals that don't fit are removed"));
        }
    }

    /// Is it a new value, that is made from the one in the expression?
    bool
    is_converted(const Expression& expression) const
    {
        return code->conversions.contains(expression.uid.value) || code->interfaces.contains(expression.uid.value);
    }

    /// Use a struct as a union. Returns false if it isn't a variant.
    bool
    add_variant_conversion(const Expression& expression, const Type& type, const Type& expected)
    {
        if(type.kind != TypeKind::structure || type.strong != nullptr || expected.kind != TypeKind::onion)
        {
            return false;
        }
        const auto variant = expected.onion->find_variant(type.structure);
        if(variant.has_value() == false)
        {
            return false;
        }
        code->conversions.insert({expression.uid.value, Conversion{expected.onion, *variant}});
        return true;
    }

    /// Use a pointer as one that could be null, or the other way if it is known that it isn't null. 
    /// They are the same in the generated code, except for if it was a owner and the new type isn't.
    bool
    add_pointer_conversion(const Expression& expression, const Type& type, const Type& expected)
    {
        if(add_interface_conversion(expression, type, expected))
        {
            return true;
        }
        const auto is_decaying = type.can_decay_to(expected);
        if(type.is_same_pointer(expected) == false && is_decaying == false)
        {
            return false;
        }
        check_could_be_null(expression, type, expected);
        if(is_decaying)
        {
            // something else has to own it
            check_not_lost(expression);
            code->decays.insert({expression.uid.value, expected});
        }
        return true;
    }

    /// Use a pointer to a struct as a pointer to a interface. Returns false if it isn't that.
    bool
    add_interface_conversion(const Expression& expression, const Type& type, const Type& expected)
    {
        if(type.kind != TypeKind::pointer || expected.kind != TypeKind::pointer || type.strong != nullptr || expected.strong != nullptr)
        {
            return false;
        }
        const auto& from = type.pointer->type;
        const auto& to = expected.pointer->type;
        const auto is_owning = expected.pointer->is_owning;
        if(to.is_interface() == false || from.kind != TypeKind::structure || from.is_interface() || (is_owning && type.pointer->is_owning == false))
        {
            return false;
        }

        const auto message = fmt::format("Can't use {} as {}", type.to_string(), expected.to_string());
        const auto problems = find_trait_problems(from, find_trait_of_interface(*to.structure), expression.offset);
        if(report_trait_problems(expression.offset, fmt::format("{}, since {} doesn't satisfy {}", message, from.to_string(), to.to_string()), problems) == false)
        {
            // it isn't copied, so don't report that too
            if(is_owning == false) { code->decays.insert({expression.uid.value, expected}); }
            return true;
        }
        if(is_owning && from.is_owner())
        {
            reporter->error(expression.offset, fmt::format("{}, since {} could own something", message, from.to_string()));
            reporter->note(expression.offset, fmt::format("what it owns has to be freed first, and that isn't possible with a {}. Use a {}* and keep the owner", expected.to_string(), to.to_string()));
            return true;
        }

        check_could_be_null(expression, type, expected);
        if(type.pointer->is_owning && is_owning == false)
        {
            check_not_lost(expression);
            code->decays.insert({expression.uid.value, make_pointer(from, false, type.is_nullable())});
        }

        auto conversion = InterfaceConversion{from.structure, expected, {}};
        for(const auto& member: to.structure->functions)
        {
            const auto* called = get_function(FoundFunction{{}, to.structure, &member});
            const auto* function = get_function(find_same_function(*from.structure, *member.declaration));
            const auto has_error = [](const FunctionInfo& x)
            {
                return x.return_type.is_error() || std::any_of(x.parameters.begin(), x.parameters.end(), [](const ParameterInfo& parameter) { return parameter.type.is_error(); });
            };
            if(called == nullptr || function == nullptr || has_error(*called) || has_error(*function))
            {
                mark_as_dependent(expression);
                return true;
            }
            // calling the one in the interface could call any of these, so a func can only do that if none of them affects more than its arguments
            auto& calls = const_cast<FunctionInfo*>(called)->calls;
            if(std::none_of(calls.begin(), calls.end(), [function](const CallSite& x) { return x.callee == function; }))
            {
                calls.emplace_back(CallSite{function, expression.offset, std::nullopt});
            }
            for(std::size_t index = 0; index < called->parameters.size(); index += 1)
            {
                if(called->parameters[index].type.kind == TypeKind::function)
                {
                    generic_state->passed_functions.emplace_back(GenericState::PassedFunction{called, index, function, index, expression.offset});
                }
            }
            conversion.functions.emplace_back(function);
        }
        code->interfaces.insert_or_assign(expression.uid.value, std::move(conversion));
        return true;
    }

    void
    check_could_be_null(const Expression& expression, const Type& type, const Type& expected)
    {
        if(expected.is_nullable() == false && is_not_null(expression) == false)
        {
            const auto* x = &skip_casts(expression);
            if(x->get_type() == ExpressionType::move_expression)
            {
                x = &skip_grouping(*static_cast<const MoveExpression*>(x)->value);
            }
            const auto source = source_of(*x);
            reporter->error
            (
                expression.offset,
                find_place(*x)
                    ? fmt::format("Expected {} but '{}' could be null, check that {} != null first", expected.to_string(), source, source)
                    : fmt::format("Expected {} but this {} could be null, store it in a variable and check it first", expected.to_string(), type.to_string())
            );
        }
    }

    void
    explain_extended(const Expression& expression, const Type& type, const Type& expected)
    {
        const auto* structure = type.structure;
        while(structure != nullptr)
        {
            const auto* embedded = structure->find_embedded();
            if(embedded != nullptr && embedded->type == expected)
            {
                reporter->note
                (
                    expression.offset,
                    fmt::format("{} extends {}, add .{} after the value to use only that part", type.to_string(), expected.to_string(), embedded->name)
                );
                return;
            }
            structure = embedded != nullptr ? embedded->type.structure : nullptr;
        }
    }

    void
    report_wrong_type(const Expression& expression, const Type& type, const std::string& expected)
    {
        reporter->error(expression.offset, fmt::format("Expected {} but found {}", expected, type.to_string()));
        explain_division(expression);
    }

    /// Two different types could look the same in a error
    void
    explain_similar_types(const Type& type, const Type& expected)
    {
        const auto is_anonymous = [](const Type& x) { return x.strong == nullptr && x.kind == TypeKind::structure && x.structure->is_anonymous(); };
        const auto find_declaration = [](const Type& x) -> const Offset*
        {
            if(x.strong != nullptr) { return &x.strong->offset; }
            if(x.kind == TypeKind::structure) { return x.structure->is_tuple ? nullptr : &x.structure->offset; }
            if(x.kind == TypeKind::onion) { return &x.onion->offset; }
            if(x.kind == TypeKind::enumeration) { return &x.enumeration->offset; }
            return nullptr;
        };

        const auto* found = find_declaration(type);
        const auto* wanted = find_declaration(expected);
        if(found == nullptr || wanted == nullptr)
        {
            return;
        }

        if(is_anonymous(type) == false && type.to_string() == expected.to_string())
        {
            reporter->note(*found, fmt::format("this '{}' was found", type.to_string()));
            reporter->note(*wanted, fmt::format("but this '{}' was expected", expected.to_string()));
        }
        else if(is_anonymous(type) && is_anonymous(expected))
        {
            reporter->note
            (
                type.structure->offset,
                "this is a new type, even if the fields are the same. Use #auto to get the type from the value, or give the struct a name"
            );
        }
    }

    static bool is_regular_int(const Type& type) { return type.is_int() && type.strong == nullptr; }

    /// The expected type for what a value is multiplied with or divided by. For a #fixed `2` is a int, so it doesn't have to fit.
    static Type
    find_factor_type(const Expression& factor, const Type& other)
    {
        const auto* x = &skip_grouping(factor);
        if(x->get_type() == ExpressionType::unary_expression) { x = &skip_grouping(*static_cast<const UnaryExpression*>(x)->right); }
        const auto is_int = x->get_type() == ExpressionType::literal_expression && std::holds_alternative<u64>(static_cast<const LiteralExpression*>(x)->value);
        return is_int && other.is_fixed() ? type_from_kind(TypeKind::i64) : other;
    }

    /// Check both sides of a operator, and return their type if they agree
    Type
    check_operands(const Expression& left, TokenType op, const Offset& op_offset, const Expression& right, const std::optional<Type>& expected)
    {
        const auto left_literal = find_literal_number(left);
        const auto right_literal = find_literal_number(right);
        const auto is_strong_string = expected && expected->strong != nullptr && expected->kind == TypeKind::string;
        auto hint = expected && (expected->is_number() || is_strong_string || expected->kind == TypeKind::enumeration) ? expected : std::nullopt;
        // what the values are isn't the same as the result
        const auto is_scaling = op == TokenType::STAR || op == TokenType::SLASH;
        if(hint && ((op == TokenType::SLASH && hint->is_float() == false && hint->is_fixed() == false) || (op == TokenType::DOT_SLASH && hint->is_int() == false))) { hint = std::nullopt; }

        auto left_type = Type{};
        auto right_type = Type{};
        if(left_literal != LiteralNumber::none && right_literal != LiteralNumber::none)
        {
            // regular ints can be larger than what a float has room for, but only a literal can be a strong typedef
            const auto is_dividing_ints = op == TokenType::SLASH && left_literal == LiteralNumber::only_ints && right_literal == LiteralNumber::only_ints;
            if(is_dividing_ints && hint && hint->strong == nullptr) { hint = std::nullopt; }
            if(hint.has_value() == false && (left_literal == LiteralNumber::has_float || right_literal == LiteralNumber::has_float))
            {
                hint = type_from_kind(TypeKind::f32);
            }
            left_type = check(left, hint);
            right_type = check(right, hint);
        }
        else if(left_literal != LiteralNumber::none || (is_string_or_bool_literal(left) && is_string_or_bool_literal(right) == false)
            || (needs_enum(left) && needs_enum(right) == false))
        {
            right_type = check(right, hint);
            left_type = check(left, op == TokenType::STAR ? find_factor_type(left, right_type) : right_type);
        }
        else
        {
            left_type = check(left, hint);
            right_type = check(right, is_scaling ? find_factor_type(right, left_type) : left_type);
        }

        const auto pointers = op == TokenType::EQUAL_EQUAL || op == TokenType::BANG_EQUAL
            ? check_pointer_operands(left, left_type, op, op_offset, right, right_type)
            : std::nullopt;
        find_changed_values({{&left, false}, {&right, false}});
        if(pointers)
        {
            return *pointers;
        }

        if(left_type.is_error() || right_type.is_error())
        {
            // both sides have the same type, but a literal could be many types
            if(right_literal == LiteralNumber::none) { add_expected_to_unnamed(left, right_type); }
            if(left_literal == LiteralNumber::none) { add_expected_to_unnamed(right, left_type); }
            return {};
        }

        // a #fixed can be multiplied with and divided by a regular int
        if(is_scaling && left_type.is_fixed() && is_regular_int(right_type)) { return left_type; }
        if(op == TokenType::STAR && is_regular_int(left_type) && right_type.is_fixed()) { return right_type; }

        if(left_type != right_type)
        {
            reporter->error
            (
                op_offset,
                fmt::format("'{}' needs the same type on both sides, but found {} and {}",
                    tokentype_to_string(op), left_type.to_string(), right_type.to_string())
            );
            if(right_type.is_int()) { explain_division(left); }
            if(left_type.is_int()) { explain_division(right); }
            return {};
        }

        return left_type;
    }

    /// Pointers are the same if they point to the same thing, and it doesn't matter if one of them owns it.
    /// Returns nullopt if it isn't two pointers to the same type, and a error if they can't be compared.
    std::optional<Type>
    check_pointer_operands
    (
        const Expression& left, const Type& left_type, TokenType op, const Offset& op_offset, const Expression& right, const Type& right_type
    )
    {
        if(left_type.kind != TypeKind::pointer || right_type.kind != TypeKind::pointer)
        {
            return std::nullopt;
        }
        if(left_type.can_decay_to(right_type) || right_type.can_decay_to(left_type))
        {
            const auto is_left_owner = left_type.can_decay_to(right_type);
            const auto& owner = is_left_owner ? left : right;
            const auto& view_type = is_left_owner ? right_type : left_type;
            check_not_lost(owner);
            code->decays.insert({owner.uid.value, view_type});
            return view_type;
        }
        if(left_type != right_type && left_type.is_same_pointer(right_type) == false)
        {
            return std::nullopt;
        }
        if(left_type.is_view())
        {
            return left_type;
        }

        reporter->error
        (
            op_offset,
            fmt::format("'{}' can't be used with two owners, only one can own something so they never point to the same thing", tokentype_to_string(op))
        );
        const auto& value = left_type.pointer->type;
        if(value.is_number() || value.kind == TypeKind::string || value.kind == TypeKind::boolean)
        {
            reporter->note(op_offset, "add * before both to compare the values");
        }
        return Type{};
    }

    /// If two pointers are the same, then what is known about one of them is also true for the other
    void
    add_pointer_outcome(const BinaryExpression& x)
    {
        for(const auto* value: {x.left.get(), x.right.get()})
        {
            if(code->changed_before.contains(value->uid.value) || code->changed_after.contains(value->uid.value))
            {
                return;
            }
        }

        const auto is_equal = x.op == TokenType::EQUAL_EQUAL;
        auto when_same = state;
        auto when_different = state;
        for(const auto& [value, other]: {std::pair{x.left.get(), x.right.get()}, std::pair{x.right.get(), x.left.get()}})
        {
            const auto place = find_place(skip_casts(*value));
            if(place.has_value() == false || code->expression_types.at(value->uid.value).is_nullable() == false)
            {
                continue;
            }
            const auto path = to_state_path(*place);
            State known;
            find_known_in_value(*other, {}, &known);
            if(code->expression_types.at(other->uid.value).is_nullable() == false || known.is_known({}, null_value, false))
            {
                when_same.learn(path, null_value, pointer_value_count, false);
            }
            else if(known.is_known({}, null_value, true))
            {
                when_same.learn(path, null_value, pointer_value_count, true);
                when_different.learn(path, null_value, pointer_value_count, false);
            }
        }
        add_outcome(x, is_equal ? when_same : when_different, is_equal ? when_different : when_same);
    }

    void
    explain_bit_operator(TokenType op, const Offset& offset, const Type& type)
    {
        if(op == TokenType::SHIFT_LEFT)
        {
            reporter->note(offset, "it can only be used for the values in a enum");
        }
        else if((is_bit_operator(op) || op == TokenType::TILDE) && type.kind == TypeKind::enumeration)
        {
            reporter->note(type.enumeration->offset, fmt::format("write enum #bitset {} to use the values as bits", type.enumeration->name));
        }
        else if(is_bit_operator(op) || op == TokenType::TILDE)
        {
            reporter->note(offset, "it can only be used with a enum #bitset");
        }
    }

    /// The result of `/` was used as something else than a float
    void
    explain_division(const Expression& expression)
    {
        const auto& x = skip_grouping(expression);
        if(x.get_type() != ExpressionType::binary_expression) { return; }
        const auto& binary = static_cast<const BinaryExpression&>(x);
        const auto left = code->expression_types.find(binary.left->uid.value);
        const auto is_dividing_ints = binary.op == TokenType::SLASH && left != code->expression_types.end()
            && (left->second.is_int() || find_literal_number(*binary.left) == LiteralNumber::only_ints);
        if(is_dividing_ints) { reporter->note(binary.op_offset, "'/' always returns a float, use './' to divide ints"); }
    }

    /// Returns the result of the operator, or a error
    Type
    check_operator(TokenType op, const Offset& op_offset, const Type& type, const std::optional<Type>& expected)
    {
        if(type.is_error())
        {
            return {};
        }

        const auto [is_ok, result_type] = [&]() -> std::pair<bool, Type>
        {
            const auto boolean = type_from_kind(TypeKind::boolean);
            switch(op)
            {
            case TokenType::PLUS:
                return {type.is_number() || type.kind == TypeKind::string, type};
            case TokenType::MINUS: case TokenType::STAR:
                return {type.is_number(), type};
            case TokenType::SLASH:
                if(type.is_int()) { return {true, type_from_kind(expected && expected->kind == TypeKind::f64 ? TypeKind::f64 : TypeKind::f32)}; }
                // a #fixed is rounded, unless a float is expected
                if(type.is_fixed()) { return {true, expected && expected->is_float() ? type_from_kind(expected->kind) : type}; }
                return {type.is_float(), type};
            case TokenType::PERCENT:
                return {type.is_int() || type.is_fixed(), type};
            case TokenType::DOT_SLASH:
                return {type.is_int(), type};
            case TokenType::LESS: case TokenType::LESS_EQUAL: case TokenType::GREATER: case TokenType::GREATER_EQUAL:
                return {type.is_number(), boolean};
            case TokenType::EQUAL_EQUAL: case TokenType::BANG_EQUAL:
                return {type.is_number() || type.kind == TypeKind::string || type.kind == TypeKind::boolean || type.kind == TypeKind::enumeration, boolean};
            case TokenType::BAR: case TokenType::AMPERSAND: case TokenType::CARET:
                return {type.is_bitset(), type};
            case TokenType::SHIFT_LEFT:
                return {false, type};
            default:
                assert(false && "unhandled operator");
                return {false, {}};
            }
        }();

        if(is_ok == false)
        {
            reporter->error(op_offset, fmt::format("'{}' can't be used with {}", tokentype_to_string(op), type.to_string()));
            explain_bit_operator(op, op_offset, type);
            if(op == TokenType::DOT_SLASH && type.is_float()) { reporter->note(op_offset, "it is only for ints, use '/' to divide floats"); }
            if(op == TokenType::DOT_SLASH && type.is_fixed()) { reporter->note(op_offset, "it is only for ints, use '/' and the result is rounded"); }
            return {};
        }

        return result_type;
    }

    // Values in a larger calculation, only the result of it has to be in the range of a type.
    std::unordered_set<const Expression*> parts_of_calculations;

    static std::string
    describe_range(const Type& type)
    {
        return fmt::format("isn't in {}, which is {}", type.to_string(), type.rules()->range_to_string());
    }

    /// If the value is known then it is checked now, otherwise it is checked when the program runs.
    void
    check_range(const Expression& x, const Type& type, const Offset& offset)
    {
        const auto* rules = type.rules();
        if(rules == nullptr || rules->has_range() == false || parts_of_calculations.contains(&x))
        {
            return;
        }
        // it isn't stored until after this
        const auto [stored, is_new] = code->expression_types.try_emplace(x.uid.value, type);
        const auto constant = evaluate_constant(x);
        if(is_new) { code->expression_types.erase(stored); }
        const auto* number = constant ? std::get_if<Integer>(&*constant) : nullptr;
        if(number != nullptr && rules->is_inside(*number) == false)
        {
            reporter->error(offset, fmt::format("{} {}", rules->value_to_string(*number), describe_range(type)));
            return;
        }
        code->range_checks.insert(x.uid.value);
    }

    /// The expression is either the literal, or the minus before it
    Type
    check_number_literal(const Expression& x, const Literal& value, bool is_negative, const std::optional<Type>& expected)
    {
        const auto* whole = std::get_if<u64>(&value);
        const auto* number = std::get_if<double>(&value);
        const auto text = [&]()
        {
            const auto decimal = number != nullptr ? decimal_from_double(*number) : std::nullopt;
            return fmt::format("{}{}", is_negative ? "-" : "", whole != nullptr ? std::to_string(*whole) : decimal ? decimal->to_string() : fmt::format("{}", *number));
        };

        if(expected && expected->is_fixed())
        {
            const auto& rules = *expected->rules();
            const auto steps = fixed_from_literal(value, is_negative, rules);
            if(steps && is_in_range(*steps, rules.storage))
            {
                if(rules.is_inside(*steps) == false && parts_of_calculations.contains(&x) == false)
                {
                    reporter->error(x.offset, fmt::format("{} {}", text(), describe_range(*expected)));
                }
                return *expected;
            }
            const auto decimal = number != nullptr ? decimal_from_double(*number) : std::optional{Decimal{}};
            const auto is_too_large = steps || whole != nullptr || std::abs(*number) > static_cast<double>(max_int(rules.storage)) / static_cast<double>(rules.steps);
            reporter->error
            (
                x.offset,
                is_too_large ? fmt::format("{} doesn't fit in {}", text(), expected->to_string()) :
                decimal.has_value() == false ? fmt::format("The number has too many digits to be stored exactly in {}, at most 15 is possible", expected->to_string()) :
                fmt::format("{} isn't a multiple of {}, the smallest step in {}", text(), rules.step_to_string(), expected->to_string())
            );
            return *expected;
        }

        auto type = Type{};
        if(whole != nullptr)
        {
            const auto errors = reporter->errors;
            type = check_int_literal(x.offset, *whole, is_negative, expected);
            if(reporter->errors > errors) { return type; }
        }
        else
        {
            type = expected && expected->is_float() ? *expected : type_from_kind(TypeKind::f32);
            if(type.kind == TypeKind::f32 && *number > static_cast<double>(std::numeric_limits<float>::max()))
            {
                reporter->error(x.offset, "The number doesn't fit in f32");
                return type;
            }
        }

        const auto* rules = type.rules();
        // values larger than what a #mod has are never needed
        if(rules != nullptr && rules->has_range() && (parts_of_calculations.contains(&x) == false || rules->modulus > 0))
        {
            const auto value_as_float = (is_negative ? -1.0 : 1.0) * (whole != nullptr ? static_cast<double>(*whole) : *number);
            const auto is_ok = type.is_float() ? rules->is_inside(value_as_float, type.kind) : rules->is_inside(Integer{*whole, is_negative});
            if(is_ok == false) { reporter->error(x.offset, fmt::format("{} {}", text(), describe_range(type))); }
        }
        return type;
    }

    Type
    check_int_literal(const Offset& offset, u64 value, bool is_negative, const std::optional<Type>& expected)
    {
        const auto type = expected && expected->is_number() ? *expected : type_from_kind(TypeKind::i64);

        const auto max = [&]() -> u64
        {
            if(type.is_int())
            {
                // negative numbers have room for one more
                return is_negative == false ? max_int(type.kind) : type.is_unsigned() ? 0 : max_int(type.kind) + 1;
            }
            switch(type.kind)
            {
            // all integers up to this can be stored without rounding
            case TypeKind::f32: return u64{1} << std::numeric_limits<float>::digits;
            case TypeKind::f64: return u64{1} << std::numeric_limits<double>::digits;
            default: assert(false); return 0;
            }
        }();

        if(value > max)
        {
            reporter->error(offset, fmt::format("{}{} doesn't fit in {}", is_negative ? "-" : "", value, type.to_string()));
        }
        return type;
    }


    // --------------------------------------------------------------------------------------------
    // expressions

    Type
    on_literal_expression(const LiteralExpression& x) override
    {
        // the expected type could be a strong typedef
        const auto use_expected = [this](TypeKind kind)
        {
            return expected_type && expected_type->kind == kind ? *expected_type : type_from_kind(kind);
        };
        if(const auto* value = std::get_if<bool>(&x.value))
        {
            auto never = state;
            never.is_unreachable = true;
            add_outcome(x, *value ? state : never, *value ? never : state);
            return use_expected(TypeKind::boolean);
        }
        if(std::holds_alternative<std::string>(x.value)) { return use_expected(TypeKind::string); }
        if(expected_type && expected_type->is_bitset() && x.value == Literal{u64{0}})
        {
            // a bitset without any of the values
            return *expected_type;
        }
        return check_number_literal(x, x.value, false, expected_type);
    }

    Type
    on_undefined_expression(const UndefinedExpression& x) override
    {
        if(expected_type == std::nullopt)
        {
            reporter->error(x.offset, "It isn't known what type this #undefined has");
            return {};
        }
        if(expected_type->is_error()) { return {}; }
        if(expected_type->can_be_undefined() == false)
        {
            reporter->error(x.offset, fmt::format("This can't be #undefined, since {} could have a pointer or a function in it", expected_type->to_string()));
            return {};
        }
        return *expected_type;
    }

    /// Can it have all of the bytes in a file?
    static bool
    is_byte_array(const Type& type)
    {
        const auto is_array = type.kind == TypeKind::structure && type.structure->kind == StructKind::array && type.structure->collection;
        return is_array && type.structure->collection->value == type_from_kind(TypeKind::u8);
    }

    Type
    on_embed_expression(const EmbedExpression& x) override
    {
        const auto& file = *x.file;
        const auto is_bytes = expected_type && is_byte_array(*expected_type);
        const auto is_other_array = expected_type && is_bytes == false && expected_type->kind == TypeKind::structure && expected_type->structure->kind == StructKind::array;
        if(is_other_array)
        {
            reporter->error(x.offset, fmt::format("A file can be a string or a array of u8, but not {}", expected_type->to_string()));
            return {};
        }
        if(file.content == nullptr)
        {
            reporter->error(file.offset, fmt::format("Unable to find the file \"{}\"", file.name));
            return {};
        }
        if(is_bytes == false && text_from_bytes(*file.content).has_value() == false)
        {
            reporter->error(file.offset, fmt::format("\"{}\" isn't text in UTF-8, so it can't be a string", file.name));
            reporter->note(file.offset, fmt::format("use a array for the bytes in it, like: let data: Array<u8> = #embed \"{}\";", file.name));
            return {};
        }

        // a test is always checked, but it isn't always a part of the program
        if(is_in_test() == false || generic_state->is_tests)
        {
            auto& used = (*generic_state->embedded)[file.content.get()];
            (is_bytes ? used.is_bytes : used.is_text) = true;
        }
        if(is_bytes)
        {
            code->collections.insert_or_assign(x.uid.value, expected_type->structure);
            return *expected_type;
        }
        return expected_type && expected_type->kind == TypeKind::string ? *expected_type : type_from_kind(TypeKind::string);
    }

    /// Can the current code use #check and #generate?
    bool
    is_in_test() const
    {
        return root_function != nullptr && root_function->declaration->test_name.has_value();
    }

    Type
    on_generatedindex_expression(const GeneratedIndexExpression& x) override
    {
        if(is_in_test() == false) { reporter->error(x.offset, "#generate can only be used in a #test"); }
        return type_from_kind(TypeKind::i64);
    }

    Type
    on_generatedvalues_expression(const GeneratedValuesExpression& x) override
    {
        if(is_in_test() == false) { reporter->error(x.offset, "#generate can only be used in a #test"); }
        auto values = CaseValues{std::nullopt, expected_type};
        if(cast_value != &x) { values.expected = expected_type; }
        values.is_generate = true;

        const auto errors = reporter->errors;
        case_values.emplace_back(std::move(values));
        for(const auto& statement: x.statements) { check_statement(*statement); }
        const auto found = std::move(case_values.back());
        case_values.pop_back();

        const auto type = found.expected.value_or(found.type);
        if(reporter->errors == errors) { report_not_stored(x.offset, type); }
        return type;
    }

    /// What a value points to only exists for as long as the test runs, and then it runs again
    bool
    report_not_stored(const Offset& offset, const Type& type)
    {
        if(type.can_be_undefined()) { return false; }
        reporter->error(offset, fmt::format("#generate with each stores the values, but {} could have a pointer or a function in it", type.to_string()));
        return true;
    }

    void
    on_addgenerated_statement(const AddGeneratedStatement& x) override
    {
        check_case_value(*x.value);
    }

    Type
    on_null_expression(const NullExpression& x) override
    {
        if(expected_type && expected_type->is_nullable())
        {
            return *expected_type;
        }
        if(expected_type == std::nullopt)
        {
            reporter->error(x.offset, "It isn't known what type this null has");
        }
        else if(expected_type->is_error() == false)
        {
            reporter->error(x.offset, fmt::format("Expected {} but found null", expected_type->to_string()));
            if(expected_type->kind == TypeKind::pointer)
            {
                reporter->note(x.offset, fmt::format("only {}? can be null", expected_type->to_string()));
            }
        }
        return {};
    }

    Type
    on_dereference_expression(const DereferenceExpression& x) override
    {
        const auto type = check_object(*x.value);
        if(type.is_error())
        {
            return {};
        }
        if(type.kind != TypeKind::pointer)
        {
            report_wrong_type(*x.value, type, "a pointer");
            return {};
        }
        check_not_lost(*x.value);
        const auto pointee = check_pointer(*x.value, type);
        if(pointee.is_interface())
        {
            reporter->error(x.offset, fmt::format("What a {} points to can't be used directly, since it could be any struct. Its functions can be called without *", type.to_string()));
            return {};
        }
        add_outcome_of_place(x, pointee);
        return pointee;
    }

    /// Give away the value in a variable
    Type
    on_move_expression(const MoveExpression& x) override
    {
        if(&x == empty_argument)
        {
            // only for what the pointer points to, otherwise what is left in it would be lost
            partly_moved = &skip_grouping(*x.value);
        }
        const auto type = check(*x.value, expected_type);
        if(type.is_error())
        {
            return {};
        }
        const auto place = find_place(*x.value);
        if(place.has_value() == false)
        {
            const auto value_type = skip_grouping(*x.value).get_type();
            reporter->error
            (
                x.offset,
                value_type == ExpressionType::variable_expression ? "A const can't be moved" :
                value_type == ExpressionType::safeaccess_expression ? "Something that could be missing can't be moved, check that first and use . instead of ?." :
                "Only variables can be moved, a new value doesn't need move"
            );
            return {};
        }

        if(is_in_collection(place->path))
        {
            reporter->error(x.offset, fmt::format("Can't move '{}', it would still be in the #array or #dictionary", source_of(*x.value)));
            explain_owned_by_collection(x.offset, type);
            return {};
        }

        const auto& local = *place->root;
        const auto can_move = local.kind == LocalKind::var_variable || local.kind == LocalKind::let_variable || local.is_moved_here || local.is_mutable;
        if(can_move == false || local.is_read_only_in_use)
        {
            const auto reason =
                local.kind == LocalKind::pipeline_value ? "write move on the left side of |> instead" :
                local.kind == LocalKind::parameter && local.is_read_only_in_use == false ? "the parameter isn't marked with move" : explain_immutable(local);
            reporter->error(x.offset, fmt::format("Can't move '{}', {}", state_path_to_string(to_state_path(*place)), reason));
            return {};
        }

        if(is_from_view(place->path))
        {
            reporter->error(x.offset, fmt::format("Can't move '{}', a pointer with * can only be used to look at things", source_of(*x.value)));
            return {};
        }

        if(const auto* parameter = find_read_only_in_macro(*x.value))
        {
            reporter->error(x.offset, fmt::format("Can't move '{}', '{}' isn't marked with mut in the macro", source_of(*x.value), parameter->name));
            reporter->note(parameter->offset, fmt::format("add mut before '{}', or remove move here and write it in the call", parameter->name));
            return {};
        }

        give_away(*x.value, *place, x.offset);
        known_values[x.uid.value] = known_values[x.value->uid.value];
        return type;
    }

    /// Only changes what the type is called, so the value is always the same. The exception is a #fixed, where decimals could be removed.
    Type
    on_as_expression(const AsExpression& x) override
    {
        const auto target = x.type ? resolve_type(*x.type) : Type{};

        if(target.is_fixed() && find_literal_number(*x.value) == LiteralNumber::has_float)
        {
            check_convertible(*x.value, target);
            return target;
        }

        // a function that isn't decided could return any type that can be converted
        const auto is_unnamed = skip_grouping(*x.value).get_type() == ExpressionType::unnamedcall_expression;
        cast_value = &skip_grouping(*x.value);
        const auto type = check(*x.value, target.is_error() || is_unnamed ? std::nullopt : std::optional{target.underlying()});

        if(x.type.has_value() == false)
        {
            if(type.is_error())
            {
                return {};
            }
            if(type.strong == nullptr)
            {
                reporter->error(x.type_offset, fmt::format("{} has no base, only types declared with 'type' have one", type.to_string()));
                return {};
            }
            return type.strong->type;
        }

        if(type.is_error() || target.is_error() || type.underlying() == target.underlying()
            || add_variant_conversion(*x.value, type, target) || add_pointer_conversion(*x.value, type, target))
        {
            if(is_converted(*x.value))
            {
                check_not_copied(*x.value);
            }
            if(type.is_error() == false && type != target) { check_converted(x, type, target); }
            return target;
        }

        if(type.kind == TypeKind::enumeration && target.underlying().kind == type.enumeration->size)
        {
            check_converted(x, type, target);
            return target;
        }

        reporter->error(x.offset, fmt::format("Can't use {} as {}, #as needs types that are declared from the same type", type.to_string(), target.to_string()));
        if(type.is_number() && target.is_number())
        {
            reporter->note(x.offset, "the functions in the convert module can change the value to another type of number");
        }
        if(type.kind == TypeKind::enumeration && target.is_number())
        {
            reporter->note(x.offset, fmt::format("the values are {}", type_from_kind(type.enumeration->size).to_string()));
        }
        if(type.is_int() && target.kind == TypeKind::enumeration)
        {
            reporter->note(x.offset, "a int could be something else than the values in the enum, use a switch to find the right one");
        }
        return target;
    }

    /// Report if the value is known and it doesn't fit in the type. What isn't known is checked when the program runs.
    void
    check_converted(const AsExpression& x, const Type& type, const Type& target)
    {
        const auto from = steps_in_one(type);
        const auto to = steps_in_one(target);
        const auto constant = from != to ? evaluate_constant(*x.value) : std::nullopt;
        const auto* number = constant ? std::get_if<Integer>(&*constant) : nullptr;
        const auto converted = number != nullptr ? convert_steps(*number, from, to) : std::nullopt;
        if(number != nullptr && (converted.has_value() == false || is_in_range(*converted, target.underlying().kind) == false))
        {
            reporter->error(x.offset, fmt::format("{} doesn't fit in {}", type.is_fixed() ? type.rules()->value_to_string(*number) : number->to_string(), target.to_string()));
            return;
        }
        check_range(x, target, x.offset);
    }

    /// The part of a expression that is passed by reference in the generated code
    const Expression&
    skip_casts(const Expression& expression) const
    {
        const auto* x = &skip_grouping(expression);
        while(x->get_type() == ExpressionType::as_expression)
        {
            const auto& value = *static_cast<const AsExpression*>(x)->value;
            if(is_converted(value) || code->decays.contains(value.uid.value))
            {
                // the conversion is a copy
                break;
            }
            x = &skip_grouping(value);
        }
        return *x;
    }

    Type
    on_pipeline_expression(const PipelineExpression& x) override
    {
        const auto expected = expected_type;

        // the left side can use the placeholder from a surrounding pipeline
        auto type = check(*x.left, std::nullopt);
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(x.left->offset, "This doesn't return a value");
            type = {};
        }

        const auto id = next_pipeline_id++;
        code->pipelines.insert({x.uid.value, id});

        pipelines.emplace_back(Pipeline{id, type, false, narrow_pipelines ? find_unnamed(*x.left) : std::nullopt});
        const auto borrowed = type.is_owner() ? find_place(skip_casts(*x.left)) : std::nullopt;
        if(type.is_owner())
        {
            auto local = Local{LocalKind::pipeline_value, type, x.left->offset, false, std::nullopt, std::nullopt};
            local.is_moved_here = borrowed.has_value() == false;
            pipelines.back().local = std::make_shared<Local>(local);
            assign_state({pipeline_state_name(id)}, x.left.get());
        }
        const auto result_type = check(*x.right, expected);
        // the result could be the value itself
        check_not_copied(*x.right);
        State known;
        find_known_in_value(*x.right, {}, &known);
        known_values.insert_or_assign(x.uid.value, std::move(known));
        if(type.is_owner())
        {
            check_pipeline_owner(x, id, borrowed);
        }
        if(pipelines.back().is_used == false)
        {
            reporter->error(x.right->offset, "The right side of |> needs to use the value, write $ where it should be");
        }
        pipelines.pop_back();

        return result_type;
    }

    /// Called after the right side is checked, when the value could own something
    void
    check_pipeline_owner(const PipelineExpression& x, std::size_t id, const std::optional<Place>& borrowed)
    {
        const auto name = pipeline_state_name(id);
        if(borrowed)
        {
            code->borrowing_pipelines.insert(x.uid.value);
            const auto path = to_state_path(*borrowed);
            const auto written = find_written_paths(*x.right);
            if(is_any_overlapping(written, path) || (is_from_view(path) && written.empty() == false))
            {
                reporter->error
                (
                    x.left->offset,
                    fmt::format("'{}' is changed or moved on the right side of |>, and it can't be copied since it could own something", state_path_to_string(path))
                );
            }
        }
        else if(state.is_unreachable == false)
        {
            if(find_owned(state, {name}, pipelines.back().type))
            {
                report_ownership
                (
                    x.left->offset,
                    fmt::format("This {} could own something that would be lost, the right side of |> needs to take it over", pipelines.back().type.to_string()),
                    x.right->offset, "this doesn't always take it over"
                );
            }
        }
        state.forget({name});
        state.forget_moved({name});
    }

    // --------------------------------------------------------------------------------------------
    // ?? and ?.

    /// Can the value be missing? Reports a error and returns nullopt if it can't.
    std::optional<NullishTest>
    find_nullish_test(const Expression& expression, const Type& type, const Offset& op_offset, std::string_view op)
    {
        if(type.is_nullable())
        {
            return NullishTest::pointer;
        }
        if(type.kind == TypeKind::structure && is_nullish(*type.structure))
        {
            return NullishTest::structure;
        }
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(expression.offset, "This doesn't return a value");
        }
        else if(type.kind == TypeKind::pointer)
        {
            reporter->error(op_offset, fmt::format("{} can never be null, so {}", type.to_string(), op == "?." ? "use . instead of ?." : fmt::format("{} does nothing", op)));
        }
        else
        {
            reporter->error(op_offset, fmt::format("'{}' needs a pointer that can be null or a struct with the trait {}, but this is {}", op, nullish_trait_name, type.to_string()));
            if(type.kind == TypeKind::structure && find_methods(*type.structure, "has_value").empty() == false)
            {
                reporter->note(type.structure->offset, fmt::format("add : {} after the name, it is in the {} module", nullish_trait_name, nullish_module_name));
            }
        }
        return std::nullopt;
    }

    /// Called when the object is checked, and before what uses the nullish value is. The states are for if there is a value or not.
    /// If it isn't whole, then something before the last ?. in the object could also be what is missing.
    std::optional<Outcome>
    open_nullish(const Expression& object, const Type& type, NullishTest test, const Expression& has, bool is_whole, bool is_object)
    {
        const auto id = object.uid.value;
        code->nullish_tests.insert_or_assign(id, test);
        nullish_locals.erase(nullish_state_name(object));
        const auto& value = skip_to_rest(object);
        auto place = find_place(value);
        const auto add_name = [&](const Type& local_type)
        {
            const auto name = nullish_state_name(object);
            const auto local = nullish_locals.insert_or_assign(name, Local{LocalKind::pipeline_value, local_type, object.offset, false, std::nullopt, std::nullopt}).first;
            assign_state({name}, &value);
            place = Place{&local->second, name, {}};
        };

        if(test == NullishTest::pointer)
        {
            nullish_types[id] = make_pointer(type.pointer->type, type.pointer->is_owning, false);
            if(place.has_value() == false && (is_object || type.is_view()))
            {
                // something else owns what it points to, or it is already a error, so it is fine to only look at things in it
                add_name(nullish_types[id]);
            }
            auto ret = Outcome{state, state};
            if(place)
            {
                const auto path = to_state_path(*place);
                ret.when_true.learn(path, null_value, pointer_value_count, false);
                if(is_whole) { ret.when_false.learn(path, null_value, pointer_value_count, true); }
            }
            return ret;
        }

        nullish_types[id] = type;
        if(test == NullishTest::none)
        {
            return Outcome{state, state};
        }

        check_not_lost(value);
        if(place.has_value() == false)
        {
            // it needs a name, or what has_value says would be forgotten
            add_name(type);
        }
        const auto errors = reporter->errors;
        const auto has_type = check(has, type_from_kind(TypeKind::boolean));
        if(has_type.kind != TypeKind::boolean)
        {
            if(reporter->errors == errors && has_type.is_error() == false)
            {
                report_wrong_type(has, has_type, "bool from has_value()");
            }
            return std::nullopt;
        }
        return find_outcome(has);
    }

    /// The value isn't used any more
    void
    close_nullish(const Expression& object)
    {
        for(const auto& name: {nullish_state_name(object), nullish_state_name(object, true)})
        {
            state.forget({name});
            state.forget_moved({name});
        }
    }

    void
    add_changed(const Expression& expression)
    {
        if(const auto& x = skip_grouping(expression); x.get_type() == ExpressionType::safeaccess_expression)
        {
            changed_nullish.insert(&x);
        }
    }

    void
    add_changed(const std::vector<Argument>& arguments)
    {
        for(const auto& argument: arguments)
        {
            if(argument.mut) { add_changed(*argument.value); }
        }
    }

    Type
    on_nullishvalue_expression(const NullishValueExpression& x) override
    {
        return nullish_types[x.object->uid.value];
    }

    Type
    on_present_expression(const PresentExpression& x) override
    {
        const auto type = check_object(*x.value);
        if(type.is_error() || is_present_from_struct(x) == false)
        {
            return type;
        }
        const auto ret = check(*x.get, std::nullopt);
        if(ret.kind == TypeKind::nothing)
        {
            reporter->error(x.offset, "get() doesn't return a value");
            return {};
        }
        const auto name = nullish_state_name(*static_cast<const NullishValueExpression&>(*x.value).object, true);
        nullish_locals.erase(name);
        if(ret.is_view() && find_place(*x.get).has_value() == false)
        {
            // the struct still owns what it points to, so it is fine to only look at things in it
            nullish_locals.insert({name, Local{LocalKind::pipeline_value, ret, x.offset, false, std::nullopt, std::nullopt}});
            assign_state({name}, x.get.get());
        }
        return ret;
    }

    Type
    on_safeaccess_expression(const SafeAccessExpression& x) override
    {
        const auto is_missing_allowed = std::exchange(missing_allowed, nullptr) == &x;
        if(changed_nullish.contains(&x))
        {
            reporter->error(x.op_offset, fmt::format("There could be nothing to change, check '{}' first and use . instead of ?.", source_of(*x.object)));
            check(*x.object, std::nullopt);
            return {};
        }
        const auto type = check_object(*x.object);
        const auto test = type.is_error() ? std::nullopt : find_nullish_test(*x.object, type, x.op_offset, "?.");
        if(test == NullishTest::pointer)
        {
            check_not_lost(*x.object);
        }
        const auto outcome = test ? open_nullish(*x.object, type, *test, *x.has, skip_grouping(*x.object).get_type() != ExpressionType::safeaccess_expression, true) : std::nullopt;
        if(outcome.has_value() == false)
        {
            // still check the arguments
            code->nullish_tests.erase(x.object->uid.value);
            nullish_types[x.object->uid.value] = {};
            check(*x.rest, std::nullopt);
            return {};
        }

        state = outcome->when_true;
        const auto is_nested = is_missing_allowed && x.rest->get_type() == ExpressionType::safeaccess_expression;
        missing_allowed = is_nested ? x.rest.get() : nullptr;
        const auto rest = check(*x.rest, std::nullopt);
        missing_allowed = nullptr;
        auto when_present = state;
        auto when_missing = outcome->when_false;
        if(const auto inner = is_nested ? safe_outcomes.find(x.rest->uid.value) : safe_outcomes.end(); inner != safe_outcomes.end())
        {
            when_present = inner->second.when_true;
            when_missing = join_states(when_missing, inner->second.when_false);
        }

        auto ret = rest;
        if(is_missing_allowed == false && rest.kind == TypeKind::pointer)
        {
            const auto is_new = rest.is_owner() && find_place(skip_casts(*x.rest)).has_value() == false;
            ret = make_pointer(rest.pointer->type, is_new, true);
            convert(*x.rest, rest, ret);
        }
        else if(is_missing_allowed == false && rest.is_error() == false && rest.kind != TypeKind::nothing)
        {
            reporter->error(x.offset, fmt::format("This could be missing and {} can't be null, write ({} ?? value) with the value to use then", rest.to_string(), source_of(x)));
            ret = {};
        }

        state = join_states(when_present, when_missing);
        safe_outcomes.insert_or_assign(x.uid.value, Outcome{std::move(when_present), std::move(when_missing)});
        close_nullish(*x.object);
        return ret;
    }

    Type
    on_nullish_expression(const NullishExpression& x) override
    {
        const auto& left = skip_grouping(*x.left);
        const auto is_safe = left.get_type() == ExpressionType::safeaccess_expression;
        missing_allowed = is_safe ? &left : nullptr;
        const auto type = check(*x.left, std::nullopt);
        missing_allowed = nullptr;

        auto when_present = state;
        auto when_missing = state;
        if(const auto safe = is_safe ? safe_outcomes.find(left.uid.value) : safe_outcomes.end(); safe != safe_outcomes.end())
        {
            when_present = safe->second.when_true;
            when_missing = safe->second.when_false;
        }

        // `a?.b ?? c` is c both if a is missing and if b is
        const auto is_always = is_safe && type.is_nullable() == false && type.kind != TypeKind::nothing && (type.kind != TypeKind::structure || is_nullish(*type.structure) == false);
        const auto test =
            type.is_error() ? std::nullopt :
            is_always ? std::optional{NullishTest::none} :
            find_nullish_test(*x.left, type, x.op_offset, "??");
        state = when_present;
        const auto outcome = test ? open_nullish(*x.left, type, *test, *x.has, true, false) : std::nullopt;
        if(outcome.has_value() == false)
        {
            check(*x.right, std::nullopt);
            return {};
        }
        when_missing = test == NullishTest::none ? when_missing : is_safe ? join_states(when_missing, outcome->when_false) : outcome->when_false;

        state = outcome->when_true;
        const auto ret = check_nullish_values(x, when_missing);
        close_nullish(*x.left);
        return ret;
    }

    /// Both sides need to have the same type, but if one of them is a pointer that could be null then so is the result.
    Type
    check_nullish_values(const NullishExpression& x, const State& when_missing)
    {
        const auto type = check(*x.present, std::nullopt);
        if(type.is_error())
        {
            const auto when_present = std::exchange(state, when_missing);
            check(*x.right, std::nullopt);
            state = join_states(when_present, state);
            return {};
        }

        const auto& value = *static_cast<const PresentExpression&>(*x.present).value;
        const auto is_new = type.is_owner() && find_place(*x.present).has_value() == false;
        if(is_new && is_present_from_struct(static_cast<const PresentExpression&>(*x.present)) == false)
        {
            code->moved_nullish.insert(value.uid.value);
        }

        if(type.kind != TypeKind::pointer)
        {
            check_not_copied(*x.present);
            const auto when_present = std::exchange(state, when_missing);
            check_stored(*x.right, type);
            state = join_states(when_present, state);
            return type;
        }

        const auto when_present = std::exchange(state, when_missing);
        const auto right = check(*x.right, make_pointer(type.pointer->type, is_new, true));
        if(right.is_error())
        {
            state = join_states(when_present, state);
            return {};
        }
        if(is_new == false && type.is_owner() && right.is_owner() && find_place(skip_casts(*x.right)).has_value() == false && skip_grouping(*x.right).get_type() != ExpressionType::null_expression)
        {
            const auto source = source_of(*x.left);
            reporter->error(x.left->offset, fmt::format("The right side of ?? gives away a pointer, but '{}' would still own the one to the left", source));
            reporter->note(x.left->offset, fmt::format("write move {} to give it away", source));
            state = join_states(when_present, state);
            return {};
        }
        const auto is_nullable = type.is_nullable() || (right.is_nullable() && is_not_null(*x.right) == false);
        const auto ret = make_pointer(type.pointer->type, is_new, is_nullable);
        const auto errors = reporter->errors;
        convert(*x.right, right, ret);
        check_not_copied(*x.right);
        const auto after_right = std::exchange(state, when_present);
        convert(*x.present, type, ret);
        state = join_states(state, after_right);
        return reporter->errors > errors ? Type{} : ret;
    }

    Type
    on_variantname_expression(const VariantNameExpression& x) override
    {
        if(expected_type) { tell_expected(x.offset, *expected_type); }
        if(expected_type && expected_type->kind == TypeKind::enumeration)
        {
            return check_enum_value(x, *expected_type, x.name, x.offset);
        }
        if(expected_type && expected_type->is_error() == false && expected_type->kind != TypeKind::onion)
        {
            reporter->error(x.offset, fmt::format("'.{}' needs to be a value in a enum, but {} was expected", x.name, expected_type->to_string()));
            return {};
        }
        if(expected_type && expected_type->is_error())
        {
            mark_as_dependent(x);
            return {};
        }
        if(expected_type)
        {
            reporter->error(x.offset, fmt::format("'.{}' can only be compared with a union, add {{}} after it to create a value", x.name));
            return {};
        }
        reporter->error(x.offset, fmt::format("It isn't known what enum '.{}' is in, write the name of the enum before it", x.name));
        reporter->note(x.offset, "for a variant in a union, add {} after it to create a value");
        return {};
    }

    /// `Type.Name`, or `.Name` when the type is known
    Type
    check_enum_value(const Expression& x, const Type& type, const std::string& name, const Offset& name_offset)
    {
        const auto* value = type.enumeration->find_value(name);
        if(value != nullptr) { tell_name(name, name_offset, value->offset, true); }
        if(value == nullptr)
        {
            tell_unknown(UnknownName::Kind::static_member, name, name_offset, type);
            reporter->error(name_offset, fmt::format("There is no value named '{}' in {}", name, type.to_string()));
            return {};
        }
        code->enum_values.insert_or_assign(x.uid.value, value->value);
        return type;
    }

    Type
    on_placeholder_expression(const PlaceholderExpression& x) override
    {
        if(pipelines.empty())
        {
            reporter->error(x.offset, "$ can only be used on the right side of |> and in a #case");
            return {};
        }

        auto& pipeline = pipelines.back();
        pipeline.is_used = true;
        code->pipelines.insert({x.uid.value, pipeline.id});
        if(const auto moved = state.moved.find({pipeline_state_name(pipeline.id)}); moved != state.moved.end() && state.is_unreachable == false)
        {
            reporter->error(x.offset, fmt::format("The value {} moved, so $ can't be used", moved->second.is_always ? "is" : "could be"));
            reporter->note(moved->second.offset, "moved here");
        }
        if(pipeline.unnamed)
        {
            unnamed_from_expression.insert_or_assign(x.uid.value, *pipeline.unnamed);
            if(expected_type)
            {
                add_expected_to_unnamed(x, *expected_type);
            }
        }
        return pipeline.type;
    }

    Type
    on_insert_expression(const InsertExpression&) override
    {
        assert(false && "macros are already expanded");
        return {};
    }

    Type
    on_grouping_expression(const GroupingExpression& x) override
    {
        auto type = Type{};
        if(x.expected)
        {
            // a argument for a macro, there is no conversion since the value is only used in the generated code
            type = resolve_type(*x.expected);
            const auto actual = check(*x.expression, type.is_error() ? std::nullopt : std::optional{type});
            if(type.is_error() == false && actual.is_error() == false && actual != type)
            {
                report_wrong_type(*x.expression, actual, type.to_string());
            }
            type = actual == type ? type : Type{};
        }
        else
        {
            type = check(*x.expression, expected_type);
        }
        if(const auto found = outcomes.find(x.expression->uid.value); found != outcomes.end())
        {
            const auto outcome = found->second;
            add_outcome(x, outcome.when_true, outcome.when_false);
        }
        return type;
    }

    Type
    on_unary_expression(const UnaryExpression& x) override
    {
        if(x.op == TokenType::BANG)
        {
            check_convertible(*x.right, type_from_kind(TypeKind::boolean));
            const auto outcome = find_outcome(*x.right);
            add_outcome(x, outcome.when_false, outcome.when_true);
            return type_from_kind(TypeKind::boolean);
        }

        if(x.op == TokenType::TILDE)
        {
            const auto type = check(*x.right, expected_type);
            if(type.is_error() || type.is_bitset())
            {
                return type;
            }
            reporter->error(x.offset, fmt::format("'~' can't be used with {}", type.to_string()));
            explain_bit_operator(x.op, x.offset, type);
            return {};
        }

        assert(x.op == TokenType::MINUS);

        // the smallest int doesn't fit without the minus
        if(x.right->get_type() == ExpressionType::literal_expression)
        {
            const auto& value = static_cast<const LiteralExpression&>(*x.right).value;
            if(std::holds_alternative<u64>(value) || std::holds_alternative<double>(value))
            {
                const auto type = check_number_literal(x, value, true, expected_type);
                code->expression_types[x.right->uid.value] = type;
                return type;
            }
        }

        parts_of_calculations.insert(&skip_grouping(*x.right));
        const auto type = check(*x.right, expected_type);
        if(type.is_error() == false && type.is_number() == false)
        {
            report_wrong_type(*x.right, type, "a number");
            return {};
        }
        if(type.underlying().is_unsigned() && (type.rules() == nullptr || type.rules()->modulus == 0))
        {
            reporter->error(x.offset, fmt::format("'-' can't be used with {}, it has no negative values", type.to_string()));
            return {};
        }
        check_result(x, x.op, x.offset, type, {x.right.get()});
        return type;
    }

    Type
    on_binary_expression(const BinaryExpression& x) override
    {
        const auto is_calculation =
               x.op == TokenType::PLUS || x.op == TokenType::MINUS
            || x.op == TokenType::STAR || x.op == TokenType::SLASH || x.op == TokenType::DOT_SLASH || x.op == TokenType::PERCENT || is_bit_operator(x.op);
        const auto hint = is_calculation ? expected_type : std::nullopt;
        const auto is_equality = x.op == TokenType::EQUAL_EQUAL || x.op == TokenType::BANG_EQUAL;
        if(is_equality && x.right->get_type() == ExpressionType::variantname_expression)
        {
            return check_variant_test(x, *x.left, static_cast<const VariantNameExpression&>(*x.right));
        }
        if(is_equality && x.left->get_type() == ExpressionType::variantname_expression)
        {
            return check_variant_test(x, *x.right, static_cast<const VariantNameExpression&>(*x.left));
        }

        const auto is_null = [](const Expression& value) { return skip_grouping(value).get_type() == ExpressionType::null_expression; };
        if(is_equality && is_null(*x.left) != is_null(*x.right))
        {
            return check_null_test(x, is_null(*x.right) ? *x.left : *x.right, is_null(*x.right) ? *x.right : *x.left);
        }

        parts_of_calculations.insert(&skip_grouping(*x.left));
        parts_of_calculations.insert(&skip_grouping(*x.right));
        const auto type = check_operands(*x.left, x.op, x.op_offset, *x.right, hint);
        if(is_equality && type.kind == TypeKind::pointer)
        {
            add_pointer_outcome(x);
            return type_from_kind(TypeKind::boolean);
        }
        if(is_equality && type.kind == TypeKind::boolean)
        {
            // `value == true` is the same as only `value`
            const auto add_from = [&](const Expression& value, const Expression& other)
            {
                const auto& literal = skip_grouping(other);
                const auto* is_true = literal.get_type() == ExpressionType::literal_expression
                    ? std::get_if<bool>(&static_cast<const LiteralExpression&>(literal).value)
                    : nullptr;
                if(is_true != nullptr)
                {
                    const auto outcome = find_outcome(value);
                    const auto is_same = *is_true == (x.op == TokenType::EQUAL_EQUAL);
                    add_outcome(x, is_same ? outcome.when_true : outcome.when_false, is_same ? outcome.when_false : outcome.when_true);
                }
                return is_true != nullptr;
            };
            if(add_from(*x.left, *x.right) == false)
            {
                add_from(*x.right, *x.left);
            }
        }
        const auto ret = check_operator(x.op, x.op_offset, type, hint);
        check_result(x, x.op, x.op_offset, ret, {x.left.get(), x.right.get()});
        return ret;
    }

    void
    check_result(const Expression& x, TokenType op, const Offset& op_offset, const Type& type, std::initializer_list<const Expression*> values)
    {
        const auto errors = reporter->errors;
        check_constant_overflow(x, op, op_offset, type, values);
        const auto is_wrapped = type.rules() != nullptr && type.rules()->modulus > 0;
        if(reporter->errors == errors && is_wrapped == false) { check_range(x, type, x.offset); }
    }

    /// If everything is known while compiling, then a result that doesn't fit is a error (C++ compilers also complain about it).
    void
    check_constant_overflow(const Expression& x, TokenType op, const Offset& op_offset, const Type& type, std::initializer_list<const Expression*> values)
    {
        const auto is_exact = op == TokenType::PLUS || op == TokenType::MINUS || op == TokenType::PERCENT;
        if((type.is_int() || (type.is_fixed() && is_exact)) == false || std::all_of(values.begin(), values.end(), [this](const Expression* value) { return evaluate_constant(*value).has_value(); }) == false)
        {
            return;
        }
        // it isn't stored until after this
        const auto [stored, is_new] = code->expression_types.try_emplace(x.uid.value, type);
        const auto is_ok = evaluate_constant(x).has_value();
        if(is_new) { code->expression_types.erase(stored); }
        if(is_ok == false)
        {
            reporter->error(op_offset, fmt::format("The result of '{}' isn't a {} that fits in {}", tokentype_to_string(op), type.is_int() ? "int" : "number", type.to_string()));
        }
    }

    /// `value == null`
    Type
    check_null_test(const BinaryExpression& x, const Expression& value, const Expression& null)
    {
        const auto type = check(value, std::nullopt);
        if(type.is_error())
        {
            return {};
        }
        if(type.kind != TypeKind::pointer)
        {
            reporter->error(x.op_offset, fmt::format("Only pointers can be compared with null, but this is {}", type.to_string()));
            return {};
        }
        if(type.is_nullable() == false)
        {
            reporter->error(x.op_offset, fmt::format("{} can never be null", type.to_string()));
            return {};
        }
        check_not_lost(value);
        check(null, type);
        if(const auto place = find_place(value))
        {
            add_comparison_outcome(x, to_state_path(*place), null_value, pointer_value_count, x.op == TokenType::EQUAL_EQUAL);
        }
        return type_from_kind(TypeKind::boolean);
    }

    /// `value == .Variant`
    Type
    check_variant_test(const BinaryExpression& x, const Expression& value, const VariantNameExpression& name)
    {
        const auto type = check(value, std::nullopt);
        if(type.is_error())
        {
            return {};
        }
        if(type.kind == TypeKind::enumeration)
        {
            const auto is_ok = check(name, type).is_error() == false;
            find_changed_values({{x.left.get(), false}, {x.right.get(), false}});
            return is_ok ? type_from_kind(TypeKind::boolean) : Type{};
        }
        if(type.kind != TypeKind::onion)
        {
            reporter->error(name.offset, fmt::format("Only enums and unions have something named like this, but it is compared with {}", type.to_string()));
            return {};
        }
        tell_expected(name.offset, type);
        const auto variant = type.onion->find_variant(name.name);
        if(variant.has_value() == false)
        {
            reporter->error(name.offset, fmt::format("There is no variant named '{}' in {}", name.name, type.to_string()));
            return {};
        }
        tell_name(name.name, name.offset, type.onion->variants[*variant]->offset, true);

        check_not_lost(value);
        code->variant_tests.insert({x.uid.value, *variant});
        if(const auto place = find_place(value))
        {
            add_comparison_outcome(x, to_state_path(*place), *variant, type.onion->variants.size(), x.op == TokenType::EQUAL_EQUAL);
        }
        return type_from_kind(TypeKind::boolean);
    }

    Type
    on_logical_expression(const LogicalExpression& x) override
    {
        const auto boolean = type_from_kind(TypeKind::boolean);
        check_convertible(*x.left, boolean);
        const auto left = find_outcome(*x.left);

        // the right side is only used if the left side didn't decide the result
        const auto is_and = x.op == TokenType::AND;
        state = is_and ? left.when_true : left.when_false;
        check_convertible(*x.right, boolean);
        const auto right = find_outcome(*x.right);

        auto when_true = is_and ? right.when_true : join_states(left.when_true, right.when_true);
        auto when_false = is_and ? join_states(left.when_false, right.when_false) : right.when_false;
        state = join_states(when_true, when_false);
        add_outcome(x, std::move(when_true), std::move(when_false));
        return boolean;
    }

    Type
    on_variable_expression(const VariableExpression& x) override
    {
        if(const auto* local = find_local(x.name))
        {
            if(local->usage)
            {
                usages[*local->usage].is_used = true;
            }
            if(local->listed_usage)
            {
                usages[*local->listed_usage].is_used = true;
            }
            tell_name(x.name, x.offset, local->offset);
            code->variables.insert({x.uid.value, VariableInfo{nullptr, local->narrow_id}});
            if(const auto moved = state.moved.find({x.name}); moved != state.moved.end() && &x != assigned_target && state.is_unreachable == false)
            {
                reporter->error(x.offset, fmt::format("'{}' {} moved, so it can't be used until it gets a new value", x.name, moved->second.is_always ? "is" : "could be"));
                reporter->note(moved->second.offset, "moved here");
            }
            if(local->function_parameter && direct_function != &x)
            {
                keep_function(*local->function_parameter, x.offset);
            }
            add_outcome_of_place(x, local->type);
            return local->type;
        }

        if(report_if_hidden(x.name, x.offset) || report_if_not_captured(x.name, x.offset))
        {
            return {};
        }

        if(const auto* functions = find_function_symbols(x.name))
        {
            report_if_ambiguous(x.name, x.offset);
            std::vector<const FunctionInfo*> all;
            for(const auto& function: *functions) { all.emplace_back(function.function); }
            return check_function_value(x, all, x.name);
        }
        if(const auto* overload = find_symbol<OverloadInfo>(x.name))
        {
            tell_symbol(x.name, x.offset);
            if(overload->functions.empty())
            {
                mark_as_dependent(x);
                return {};
            }
            return check_function_value(x, overload->functions, x.name, true);
        }

        if(const auto* constant = find_symbol<ConstInfo>(x.name))
        {
            tell_symbol(x.name, x.offset);
            code->variables.insert({x.uid.value, VariableInfo{constant, std::nullopt}});
            if(constant->error)
            {
                reporter->mark_as_failed(*constant->error);
            }
            return constant->type;
        }

        tell_unknown(UnknownName::Kind::value, x.name, x.offset);
        const auto* structure = current_structure();
        if(x.name == this_name && structure != nullptr)
        {
            reporter->error(x.offset, "'this' can't be used in a static function");
        }
        else if(const auto* entry = find_entry(symbols, x.name); entry != nullptr && std::holds_alternative<const ImportedAll*>(entry->symbol))
        {
            reporter->error(x.offset, fmt::format("'{}' is a module, write {}.name to use something in it", x.name, x.name));
        }
        else if(is_type_name(x.name))
        {
            report_type_as_value(x.name, x.offset);
        }
        else if(x.name == this_name)
        {
            reporter->error(x.offset, "'this' can only be used in functions that are declared in a struct");
        }
        else if(structure != nullptr && current_function->has_this() && structure->find_path(x.name).empty() == false)
        {
            reporter->error(x.offset, fmt::format("There is no variable named '{}', write this.{} to use the field", x.name, x.name));
        }
        else
        {
            reporter->error(x.offset, fmt::format("There is no variable named '{}'", x.name));
        }
        return {};
    }

    /// Is it the name of a type, and not of a variable or something else?
    bool
    is_type_name(const std::string& name) const
    {
        if(find_local_or_hidden(name) != nullptr)
        {
            return false;
        }
        if(type_arguments.contains(name) || local_types.contains(name))
        {
            return true;
        }
        const auto* entry = find_entry(symbols, name);
        return entry != nullptr
            ? std::holds_alternative<const ConstInfo*>(entry->symbol) == false && std::holds_alternative<FunctionSymbols>(entry->symbol) == false && std::holds_alternative<const OverloadInfo*>(entry->symbol) == false && std::holds_alternative<const ImportedAll*>(entry->symbol) == false
            : find_builtin_type(name).has_value();
    }

    void
    report_type_as_value(const std::string& name, const Offset& offset)
    {
        reporter->error(offset, fmt::format("'{}' is a type, so it has no value", name));
    }

    /// If it is a type and not a value, then what is after the . is a static function. The type could be a error.
    std::optional<Type>
    find_type_before_dot(const Expression& expression)
    {
        if(expression.get_type() == ExpressionType::type_expression)
        {
            return resolve_type(static_cast<const TypeExpression&>(expression).type);
        }
        if(expression.get_type() == ExpressionType::variable_expression)
        {
            const auto& name = static_cast<const VariableExpression&>(expression).name;
            if(is_type_name(name))
            {
                return resolve_type(TypeName{"", name, expression.offset});
            }
        }
        return std::nullopt;
    }

    /// A generic type without type arguments, then they depend on how the function is called. Returns null if it is something else.
    GenericInfo*
    find_generic_before_dot(const Expression& expression)
    {
        if(expression.get_type() != ExpressionType::variable_expression)
        {
            return nullptr;
        }
        const auto& name = static_cast<const VariableExpression&>(expression).name;
        auto* const ret = is_type_name(name) && type_arguments.contains(name) == false ? find_generic(name) : nullptr;
        if(ret != nullptr) { tell_symbol(name, expression.offset); }
        return ret;
    }

    Type
    on_type_expression(const TypeExpression& x) override
    {
        report_type_as_value(source_of(x), x.offset);
        return {};
    }

    // --------------------------------------------------------------------------------------------
    // arrays and dictionaries

    /// A value in a #array, or both parts of a entry in a #dictionary
    struct CollectionValue
    {
        const Expression* key; // null if it is a array
        const Expression* value;
    };

    void
    check_without_type(const std::vector<CollectionValue>& values)
    {
        for(const auto& x: values)
        {
            if(x.key != nullptr) { check(*x.key, std::nullopt); }
            check(*x.value, std::nullopt);
        }
    }

    /// `Type[value]` or `Type{(key: value)}`. The type arguments are from the values if the type is generic.
    Type
    check_collection_literal
    (
        const Expression& x, StructKind kind, GenericInfo* generic, Type type, const std::vector<CollectionValue>& values, const std::optional<Type>& expected
    )
    {
        const auto name = generic != nullptr ? generic->name : type.to_string();
        const auto* const generic_structure = generic != nullptr ? find_generic_structure(*generic) : nullptr;
        const auto actual_kind =
            generic != nullptr ? (generic_structure != nullptr ? generic_structure->kind : StructKind::regular) :
            type.kind == TypeKind::structure ? type.structure->kind : StructKind::regular;
        if(generic == nullptr && type.is_error())
        {
            check_without_type(values);
            return {};
        }
        if(actual_kind != kind)
        {
            reporter->error(x.offset, fmt::format("{} isn't a {}", name, kind_to_string(kind)));
            if(actual_kind == StructKind::array) { reporter->note(x.offset, fmt::format("write the values as {} [value, value]", name)); }
            if(actual_kind == StructKind::dictionary) { reporter->note(x.offset, fmt::format("write the values as {} {{(key: value), (key: value)}}", name)); }
            check_without_type(values);
            return {};
        }

        if(generic != nullptr)
        {
            type = find_collection_type(x, *generic, values, expected);
            if(type.is_error())
            {
                mark_as_dependent(x);
                return {};
            }
        }

        const auto& collection = *type.structure->collection;
        if(collection.error)
        {
            mark_as_dependent(x);
        }
        std::set<std::string> known_keys;
        for(const auto& entry: values)
        {
            if(entry.key != nullptr)
            {
                check_stored(*entry.key, collection.key);
                const auto is_literal = skip_grouping(*entry.key).get_type() == ExpressionType::literal_expression;
                if(is_literal && known_keys.insert(source_of(skip_grouping(*entry.key))).second == false)
                {
                    reporter->error(entry.key->offset, fmt::format("The key {} already has a value", source_of(*entry.key)));
                }
            }
            check_stored(*entry.value, collection.value);
        }
        code->collections.insert({x.uid.value, type.structure});
        return type;
    }

    Type
    find_collection_type(const Expression& x, GenericInfo& generic, const std::vector<CollectionValue>& values, const std::optional<Type>& expected)
    {
        for(const auto& [arguments, made]: generic.types)
        {
            if(expected && expected->structure != nullptr && (generic.definition != nullptr ? made == *expected : made.structure == expected->structure))
            {
                return made;
            }
        }

        const auto* get = find_get_function(*find_generic_structure(generic));
        const auto is_declared = get != nullptr && get->return_type.has_value();
        const auto key_type = is_declared ? find_type_in_typedef(generic, get->parameters[0].type) : std::nullopt;
        const auto value_type = is_declared ? find_type_in_typedef(generic, *get->return_type) : std::nullopt;
        std::vector<ValueWithType> all;
        for(const auto& entry: values)
        {
            if(entry.key != nullptr)
            {
                all.emplace_back(ValueWithType{entry.key, key_type ? &*key_type : nullptr, nullptr});
            }
            all.emplace_back(ValueWithType{entry.value, value_type ? &*value_type : nullptr, nullptr});
        }
        auto types = find_types_for_values(*generic.checker, generic.name, "values", generic.parameters(), std::nullopt, all, x, std::nullopt,
            std::pair{x.offset, fmt::format("or add the type arguments after {}", generic.name)});
        if(types.has_value() == false)
        {
            return {};
        }
        return find_or_make_type(&generic, std::move(*types), x.offset);
    }

    /// The switch has the values, and here is the type of the array
    Type
    on_values_expression(const ValuesExpression& x) override
    {
        auto* const generic = find_generic_before_dot(*x.object);
        const auto known_type = generic == nullptr ? find_type_before_dot(*x.object) : std::nullopt;
        if(generic == nullptr && known_type.has_value() == false)
        {
            check(*x.object, std::nullopt);
            reporter->error(x.object->offset, "Expected the name of a #array before #values");
            return {};
        }

        const auto found = std::find_if(loops.rbegin(), loops.rend(), [](const Loop& loop) { return loop.switch_values.has_value(); });
        if(found == loops.rend() || found->switch_values->is_default == false)
        {
            reporter->error(x.offset, "#values can only be used in the default case of a switch");
            return {};
        }
        const auto& values = *found->switch_values;
        if(values.has_condition)
        {
            reporter->error(x.offset, "#values can't be used in a switch with #case, since there could be any number of values");
            return {};
        }
        if(values.type.is_error() || (known_type && known_type->is_error()))
        {
            mark_as_dependent(x);
            return {};
        }
        if(values.type.kind == TypeKind::onion)
        {
            reporter->error(x.offset, "#values can't be used for a union, since the cases only have the names of variants");
            return {};
        }

        auto type = known_type.value_or(Type{});
        if(generic != nullptr)
        {
            const auto* const structure = find_generic_structure(*generic);
            if(structure != nullptr && structure->kind == StructKind::array && generic->parameters().size() == 1)
            {
                type = find_or_make_type(generic, {values.type}, x.offset);
                if(type.is_error()) { return {}; }
            }
        }
        if(type.kind != TypeKind::structure || type.structure->kind != StructKind::array)
        {
            reporter->error(x.object->offset, fmt::format("{} isn't a #array", source_of(*x.object)));
            return {};
        }
        const auto& collection = *type.structure->collection;
        if(collection.error)
        {
            mark_as_dependent(x);
        }
        else if(collection.value != values.type)
        {
            reporter->error(x.object->offset, fmt::format("The values in the switch are {}, but this is a array of {}", values.type.to_string(), collection.value.to_string()));
            return {};
        }
        code->collections.insert({x.uid.value, type.structure});
        code->tested_values.insert_or_assign(x.uid.value, *values.tested);
        return type;
    }

    Type
    on_index_expression(const IndexExpression& x) override
    {
        const auto expected = expected_type;
        auto* const generic = find_generic_before_dot(*x.object);
        const auto type = generic == nullptr ? find_type_before_dot(*x.object) : std::nullopt;
        if(generic != nullptr || type)
        {
            std::vector<CollectionValue> values;
            for(const auto& value: x.values)
            {
                values.emplace_back(CollectionValue{nullptr, value.get()});
            }
            return check_collection_literal(x, StructKind::array, generic, type.value_or(Type{}), values, expected);
        }

        if(x.get == nullptr)
        {
            check(*x.object, std::nullopt);
            for(const auto& value: x.values)
            {
                check(*value, std::nullopt);
            }
            reporter->error(x.offset, fmt::format("Expected one value between [ and ] but got {}", x.values.size()));
            return {};
        }

        const auto ret = check(*x.get, expected);
        if(const auto call = code->calls.find(x.get->uid.value); call != code->calls.end())
        {
            if(call->second->declaration->kind == FunctionKind::proc)
            {
                reporter->error(x.offset, "get needs to be a func to be used with []");
            }
            add_index_check(x, *call->second);
        }
        return ret;
    }

    /// Find the function that knows if there is something at the index. The object and index need to be checked.
    void
    add_index_check(const IndexExpression& x, const FunctionInfo& called)
    {
        const auto& callee = static_cast<const GetPropertyExpression&>(*static_cast<const CallExpression&>(*x.get).callee);
        const auto* structure = find_structure(callee);
        const auto index_type = called.parameters[1].type;
        const auto found = structure != nullptr ? find_methods(*structure, "has") : std::vector<FoundFunction>{};
        const auto has = std::find_if(found.begin(), found.end(), [](const FoundFunction& function)
        {
            const auto& parameters = function.member->declaration->parameters;
            return parameters.size() == 1 && parameters[0].argument_name.empty();
        });
        const auto* function =
            has == found.end() ? nullptr :
            has->member->function != nullptr ? has->member->function :
            declare_generic_function(has->structure, *has->member->declaration);
        const auto is_ok = function != nullptr && function->declaration->kind == FunctionKind::func
            && function->return_type.kind == TypeKind::boolean && function->parameters[1].type == index_type && function->parameters[1].is_moved == false;
        if(is_ok == false)
        {
            if(index_type.is_error() == false)
            {
                reporter->error
                (
                    x.offset,
                    fmt::format("To use [], {} needs to have func has(_: {}): bool", structure != nullptr ? type_from_struct(structure).to_string() : "this", index_type.to_string())
                );
            }
            return;
        }
        if(current_function != nullptr)
        {
            add_call(function, x.offset);
        }
        code->index_checks.insert_or_assign(x.uid.value, function);
    }

    /// `object[index] = value`
    void
    check_index_assign(const AssignStatement& x)
    {
        const auto& target = static_cast<const IndexExpression&>(*x.target);
        if(find_generic_before_dot(*target.object) != nullptr || find_type_before_dot(*target.object))
        {
            reporter->error(target.offset, "Can't change this, it isn't a var");
            return;
        }

        check(*x.set, std::nullopt);
        const auto call = code->calls.find(x.set->uid.value);
        if(call == code->calls.end())
        {
            return;
        }
        // a dictionary adds the key, and += has already used get
        if(call->second->structure->kind != StructKind::dictionary && x.op == TokenType::EQUAL)
        {
            add_index_check(target, *call->second);
        }
    }

    Type
    on_dictionary_expression(const DictionaryExpression& x) override
    {
        const auto expected = expected_type;
        std::vector<CollectionValue> values;
        for(const auto& entry: x.entries)
        {
            values.emplace_back(CollectionValue{entry.key.get(), entry.value.get()});
        }
        auto* const generic = find_generic_without_arguments(x.type);
        return check_collection_literal(x, StructKind::dictionary, generic, generic == nullptr ? resolve_type(x.type) : Type{}, values, expected);
    }

    // --------------------------------------------------------------------------------------------
    // f-strings and t-strings

    Type
    on_format_expression(const FormatExpression& x) override
    {
        const auto expected = expected_type;
        std::vector<OrderedValue> values;
        for(const auto& value: x.values)
        {
            const auto type = check_formatted(*value.value);
            values.emplace_back(OrderedValue{value.value.get(), false});
            const auto format_error = x.is_template || type.is_error() ? "" : find_format_error(value.spec, type);
            if(format_error.empty() == false)
            {
                reporter->error(value.format_offset, format_error);
            }
            for(const auto& size: value.format_values)
            {
                const auto size_type = check_formatted(*size);
                values.emplace_back(OrderedValue{size.get(), false});
                if(x.is_template == false && size_type.is_error() == false && size_type.is_int() == false)
                {
                    reporter->error(size->offset, fmt::format("A width or precision needs to be a int, but this is {}", size_type.to_string()));
                }
            }
        }
        find_changed_values(values);

        if(x.is_template)
        {
            return find_template_type(x);
        }
        return expected && expected->kind == TypeKind::string ? *expected : type_from_kind(TypeKind::string);
    }

    /// Returns a error if the value can't be formatted
    Type
    check_formatted(const Expression& value)
    {
        const auto type = check(value, std::nullopt);
        if(type.is_error() || can_format(type))
        {
            return type;
        }
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(value.offset, "This doesn't return a value");
            return {};
        }
        reporter->error(value.offset, fmt::format("{} can't be formatted, only numbers, bool and string", type.to_string()));
        if(type.kind == TypeKind::pointer && can_format(type.pointer->type))
        {
            reporter->note(value.offset, fmt::format("write *{} to use what it points to", source_of(value)));
        }
        return {};
    }

    /// The generated code uses all of the types in the module, so check that they are what it expects.
    Type
    find_template_type(const FormatExpression& x)
    {
        const auto module_exports = exports_from_module.find(std::string{template_module_name});
        const auto* entry = module_exports != exports_from_module.end() ? find_entry(module_exports->second.symbols, "Template") : nullptr;
        const auto* const* found = entry != nullptr ? std::get_if<const StructInfo*>(&entry->symbol) : nullptr;
        if(found == nullptr || is_template(**found) == false)
        {
            reporter->error(x.offset, "t-strings can't be used, the module 'template' isn't the one from the standard library");
            return {};
        }
        return type_from_struct(*found);
    }

    static bool
    is_template(const StructInfo& structure)
    {
        const auto has_fields = [](const StructInfo& x, std::initializer_list<std::string_view> names)
        {
            return x.kind == StructKind::regular && std::equal(x.fields.begin(), x.fields.end(), names.begin(), names.end(), [](const FieldInfo& field, std::string_view name)
            {
                return field.name == name;
            });
        };
        const auto find_item = [](const Type& type)
        {
            const auto is_array = type.structure != nullptr && type.structure->kind == StructKind::array && type.structure->collection;
            return is_array ? type.structure->collection->value : Type{};
        };
        if(has_fields(structure, {"strings", "values"}) == false || find_item(structure.fields[0].type).kind != TypeKind::string)
        {
            return false;
        }

        const auto interpolation = find_item(structure.fields[1].type);
        if(interpolation.structure == nullptr || has_fields(*interpolation.structure, {"value", "expression", "format"}) == false)
        {
            return false;
        }
        const auto& fields = interpolation.structure->fields;
        if(fields[0].type.onion == nullptr || fields[1].type.kind != TypeKind::string || fields[2].type.kind != TypeKind::string)
        {
            return false;
        }
        const auto kinds = {TypeKind::i64, TypeKind::u64, TypeKind::f32, TypeKind::f64, TypeKind::boolean, TypeKind::string};
        return std::all_of(kinds.begin(), kinds.end(), [&](TypeKind kind)
        {
            const auto variant = fields[0].type.onion->find_variant(std::string{template_variant_name(kind)});
            const auto* value = variant ? fields[0].type.onion->variants[*variant] : nullptr;
            return value != nullptr && has_fields(*value, {"value"}) && value->fields[0].type.kind == kind;
        });
    }

    /// Returns null if it isn't a generic type, or if it has arguments
    GenericInfo*
    find_generic_without_arguments(const TypeName& type)
    {
        const auto is_name = type.kind == TypeNameKind::named && type.scope.empty() && type.arguments.empty() && type.pointers.empty();
        auto* const ret = is_name && type_arguments.contains(type.name) == false ? find_generic(type.name) : nullptr;
        if(ret != nullptr) { tell_symbol(type.name, type.offset); }
        return ret;
    }

    /// The generic type that a typedef is declared as, or null
    static GenericInfo*
    find_next_generic(const GenericInfo& generic)
    {
        if(generic.definition == nullptr || generic.definition->type.kind != TypeNameKind::named)
        {
            return nullptr;
        }
        const auto& type = generic.definition->type;
        return type.scope.empty() && type.pointers.empty() && type.arguments.empty() == false ? generic.checker->find_symbol<GenericInfo>(type.name) : nullptr;
    }

    /// Without type arguments, `alias Name<T> = Other<T>;` is exactly the same as Other
    GenericInfo*
    find_generic(const std::string& name)
    {
        auto* ret = find_symbol<GenericInfo>(name);
        for(std::size_t steps = 0; ret != nullptr && steps < max_type_depth; steps += 1)
        {
            auto* const next = ret->definition != nullptr && ret->definition->is_strong == false && has_traits(ret->parameters()) == false ? find_next_generic(*ret) : nullptr;
            const auto is_same = next != nullptr && std::equal
            (
                ret->parameters().begin(), ret->parameters().end(), ret->definition->type.arguments.begin(), ret->definition->type.arguments.end(),
                [](const TypeParameter& parameter, const TypeName& argument)
                {
                    return argument.scope.empty() && argument.arguments.empty() && argument.pointers.empty() && argument.name == parameter.name;
                }
            );
            if(is_same == false || next->parameters().size() != ret->parameters().size())
            {
                break;
            }
            ret = next;
        }
        return ret;
    }

    /// The struct behind a generic struct or typedef, or null
    static const StructDeclaration*
    find_generic_structure(const GenericInfo& generic)
    {
        const auto* current = &generic;
        for(std::size_t steps = 0; current != nullptr && steps < max_type_depth; steps += 1)
        {
            if(current->definition == nullptr)
            {
                return current->structure;
            }
            current = find_next_generic(*current);
        }
        return nullptr;
    }

    /// How a type in the struct behind a typedef would be written in the typedef. With `alias IntMap<T> = Dictionary<int, T>`, V is T.
    /// Returns nullopt if it can't be written there.
    static std::optional<TypeName>
    find_type_in_typedef(const GenericInfo& generic, const TypeName& type)
    {
        const auto* next = find_next_generic(generic);
        if(next == nullptr)
        {
            return type;
        }
        const auto inner = find_type_in_typedef(*next, type);
        if(inner.has_value() == false || inner->kind != TypeNameKind::named || inner->scope.empty() == false || inner->arguments.empty() == false)
        {
            return std::nullopt;
        }
        const auto& arguments = generic.definition->type.arguments;
        for(std::size_t index = 0; index < std::min(arguments.size(), next->parameters().size()); index += 1)
        {
            if(next->parameters()[index].name == inner->name)
            {
                auto ret = arguments[index];
                ret.pointers.insert(ret.pointers.end(), inner->pointers.begin(), inner->pointers.end());
                return ret;
            }
        }
        // the other module could use the name for something else
        return find_builtin_type(inner->name) ? inner : std::nullopt;
    }

    /// The struct that the current function is declared in, or null
    const StructInfo*
    current_structure() const
    {
        return current_function != nullptr ? current_function->structure : nullptr;
    }

    Type
    on_getproperty_expression(const GetPropertyExpression& x) override
    {
        if(const auto* generic = find_generic_before_dot(*x.object))
        {
            const auto* const structure = find_generic_structure(*generic);
            const auto is_function = structure != nullptr && std::any_of
            (
                structure->functions.begin(), structure->functions.end(), [&x](const FunctionDeclaration& function) { return function.name == x.name; }
            );
            if(is_function)
            {
                reporter->error(x.name_offset, fmt::format("'{}' is a function, add () after it to call it", x.name));
            }
            else
            {
                report_type_as_value(source_of(*x.object), x.object->offset);
            }
            return {};
        }
        if(const auto before = find_type_before_dot(*x.object))
        {
            const auto functions = before->structure != nullptr ? find_static_functions(*before->structure, x.name) : std::vector<FoundFunction>{};
            if(functions.empty() == false)
            {
                std::vector<const FunctionInfo*> all;
                for(const auto& found: functions)
                {
                    const auto* function = found.member->function != nullptr ? found.member->function : declare_generic_function(found.structure, *found.member->declaration);
                    if(function == nullptr) { return {}; }
                    all.emplace_back(function);
                }
                return check_function_value(x, all, source_of(x));
            }
            if(before->is_error())
            {
                mark_as_dependent(x);
            }
            else if(before->structure != nullptr && before->structure->find_function(x.name).member != nullptr)
            {
                reporter->error(x.name_offset, fmt::format("'{}' is a function, add () after it to call it", x.name));
            }
            else if(before->kind == TypeKind::enumeration)
            {
                return check_enum_value(x, *before, x.name, x.name_offset);
            }
            else
            {
                tell_unknown(UnknownName::Kind::static_member, x.name, x.name_offset, *before);
                report_type_as_value(source_of(*x.object), x.object->offset);
            }
            return {};
        }

        const auto object_type = check_object(*x.object);
        if(object_type.is_error())
        {
            return {};
        }
        check_not_lost(*x.object);
        const auto type = check_pointer(*x.object, object_type);

        if(const auto known = find_known_variant(*x.object, object_type))
        {
            const auto variant_path = known->structure->find_path(x.name);
            if(variant_path.empty())
            {
                tell_unknown(UnknownName::Kind::member, x.name, x.name_offset, type_from_struct(known->structure));
                reporter->error(x.name_offset, fmt::format("There is no field named '{}' in {}", x.name, type_from_struct(known->structure).to_string()));
                return {};
            }
            tell_name(x.name, x.name_offset, variant_path.back()->offset);
            code->variant_accesses.insert({x.uid.value, *known});
            const auto field_type = variant_path.back()->type;
            add_outcome_of_place(x, field_type);
            return field_type;
        }
        if(type.kind == TypeKind::onion)
        {
            reporter->error
            (
                x.name_offset,
                fmt::format("Use a switch with case X(name), or check that it is == .X first, to get values from the union '{}'", type.to_string())
            );
            return {};
        }

        const auto path = type.kind == TypeKind::structure ? type.structure->find_path(x.name) : FieldPath{};
        if(path.empty())
        {
            if(type.kind == TypeKind::structure && type.structure->has_unknown_fields())
            {
                // the error is already reported
                return {};
            }
            if(type.kind == TypeKind::structure && type.structure->find_function(x.name).member != nullptr)
            {
                reporter->error(x.name_offset, fmt::format("'{}' is a function, add () after it to call it", x.name));
                return {};
            }
            if(find_hint_variable(type, x.name).first != nullptr)
            {
                reporter->error(x.name_offset, fmt::format("'{}' can only be used in state hints, it has no value", x.name));
                return {};
            }
            tell_unknown(UnknownName::Kind::member, x.name, x.name_offset, type);
            reporter->error(x.name_offset, fmt::format("There is no field named '{}' in {}", x.name, type.to_string()));
            explain_placeholder(type, x.name_offset);
            return {};
        }

        const auto field_type = path.back()->type;
        tell_name(x.name, x.name_offset, path.back()->offset);
        add_outcome_of_place(x, field_type);
        return field_type;
    }

    /// The type is decided by where the literal is used. Returns a struct or a error.
    Type
    find_type_of_anonymous_literal(const StructLiteralExpression& x)
    {
        if(expected_type.has_value() == false)
        {
            reporter->error(x.offset, "It isn't known what struct this is, add the name before '{' or write the type");
            return {};
        }

        const auto type = *expected_type;
        if(type.is_error())
        {
            return {};
        }
        if(type.kind != TypeKind::structure)
        {
            reporter->error(x.offset, fmt::format("Expected {} but found a struct without a name", type.to_string()));
            return {};
        }
        if(type.structure->kind != StructKind::regular)
        {
            reporter->error(x.offset, fmt::format("{} is a {}, add the name before '{{'", type.to_string(), kind_to_string(type.structure->kind)));
            return {};
        }
        return type;
    }

    /// The type of `.name{}`, returns a error if it isn't a variant of what is expected
    Type
    find_expected_variant(const TypeName& name)
    {
        if(expected_type.has_value() == false)
        {
            reporter->error(name.offset, "It isn't known what union this is, add the name before '.' or write the type");
            return {};
        }

        const auto type = *expected_type;
        tell_expected(name.offset, type);
        if(type.is_error())
        {
            return {};
        }
        if(type.kind != TypeKind::onion)
        {
            reporter->error(name.offset, fmt::format("Expected {} but found a variant", type.to_string()));
            return {};
        }
        const auto variant = type.onion->find_variant(name.name);
        if(variant.has_value() == false)
        {
            reporter->error(name.offset, fmt::format("There is no variant named '{}' in {}", name.name, type.to_string()));
            return {};
        }
        tell_name(name.name, name.offset, type.onion->variants[*variant]->offset, true);
        return type_from_struct(type.onion->variants[*variant]);
    }

    void
    check_missing_fields(const StructInfo& structure, const StructInfo* spread, const std::unordered_set<std::string>& names, const Offset& offset)
    {
        if(&structure == spread)
        {
            return;
        }
        for(const auto& field: structure.fields)
        {
            if(field.is_embedded)
            {
                if(field.type.structure != nullptr)
                {
                    check_missing_fields(*field.type.structure, spread, names, offset);
                }
            }
            else if(names.contains(field.name) == false)
            {
                if(field.has_default())
                {
                    use_default(field, offset);
                    continue;
                }
                reporter->error(offset, fmt::format("The field '{}' needs a value", field.name));
            }
        }
    }

    /// `(a, b)`
    Type
    check_tuple(const StructLiteralExpression& x, const std::optional<Type>& expected)
    {
        const auto is_tuple = expected && expected->kind == TypeKind::structure && expected->structure->is_tuple && expected->structure->fields.size() == x.fields.size();
        const auto* const wanted = is_tuple ? expected->structure : nullptr;
        const auto unknown = expected && expected->is_error() ? expected : std::nullopt;
        std::vector<Type> types;
        std::vector<OrderedValue> values;
        for(std::size_t index = 0; index < x.fields.size(); index += 1)
        {
            const auto& value = *x.fields[index].value;
            values.emplace_back(OrderedValue{&value, false});
            if(wanted != nullptr)
            {
                check_stored(value, wanted->fields[index].type);
                continue;
            }
            types.emplace_back(check(value, unknown));
            if(types.back().kind == TypeKind::nothing)
            {
                reporter->error(value.offset, "This doesn't return a value");
                types.back() = {};
            }
            check_not_copied(value);
        }
        find_changed_values(values);
        if(std::any_of(types.begin(), types.end(), [](const Type& type) { return type.is_error(); }))
        {
            return {};
        }
        const auto* const structure = wanted != nullptr ? wanted : make_tuple(types);
        code->struct_literals.insert({x.uid.value, structure});
        return wanted != nullptr ? *expected : type_from_struct(structure);
    }

    Type
    on_structliteral_expression(const StructLiteralExpression& x) override
    {
        const auto expected = expected_type;
        if(x.type && x.type->kind == TypeNameKind::tuple)
        {
            return check_tuple(x, expected);
        }
        const auto is_empty = x.fields.empty() && x.spread == nullptr;
        auto* const generic = x.type ? find_generic_without_arguments(*x.type) : nullptr;
        const auto* const generic_structure = generic != nullptr ? find_generic_structure(*generic) : nullptr;
        if(is_empty && generic_structure != nullptr && generic_structure->kind != StructKind::regular)
        {
            return check_collection_literal(x, StructKind::dictionary, generic, {}, {}, expected);
        }

        const auto type =
            x.type.has_value() == false ? find_type_of_anonymous_literal(x) :
            x.type->kind == TypeNameKind::variant ? find_expected_variant(*x.type) :
            resolve_type(*x.type);
        if(type.kind == TypeKind::structure && type.structure->kind != StructKind::regular)
        {
            if(is_empty)
            {
                return check_collection_literal(x, StructKind::dictionary, nullptr, type, {}, expected);
            }
            const auto is_array = type.structure->kind == StructKind::array;
            reporter->error(x.offset, fmt::format("{} is a {}, so it has no fields", type.to_string(), kind_to_string(type.structure->kind)));
            reporter->note(x.offset, fmt::format("write the values as {} {}", type.to_string(), is_array ? "[value, value]" : "{(key: value), (key: value)}"));
            if(x.spread) { check(*x.spread, std::nullopt); }
            for(const auto& field: x.fields) { check(*field.value, std::nullopt); }
            return {};
        }
        const auto* structure = type.kind == TypeKind::structure ? type.structure : nullptr;
        if(structure != nullptr && structure->is_tuple)
        {
            reporter->error(x.offset, fmt::format("{} is a tuple, write the values as (value, value)", type.to_string()));
            if(x.spread) { check(*x.spread, std::nullopt); }
            for(const auto& field: x.fields) { check(*field.value, std::nullopt); }
            return {};
        }
        if(structure != nullptr && structure->is_placeholder)
        {
            reporter->error(x.offset, fmt::format("{} could be any type with the traits, so it isn't known what fields it has", type.to_string()));
        }

        if(type.is_error() == false && structure == nullptr)
        {
            reporter->error(x.type->offset, fmt::format("{} isn't a struct", type.to_string()));
        }

        const auto has_unknown_fields = structure != nullptr && structure->has_unknown_fields();
        if(has_unknown_fields)
        {
            reporter->mark_as_failed(describe_error(x.offset, "This depends on something that has a error"));
        }

        const auto spread_type = x.spread ? check(*x.spread, std::nullopt) : Type{};
        if(spread_type.is_owner())
        {
            reporter->error(x.spread->offset, fmt::format("{} can't be copied, since it could own something", spread_type.to_string()));
        }
        auto is_spread_ok = x.spread == nullptr;
        if(spread_type.is_error() == false && structure != nullptr)
        {
            is_spread_ok = spread_type.kind == TypeKind::structure && structure->is_or_extends(spread_type.structure);
            if(is_spread_ok == false && has_unknown_fields == false)
            {
                reporter->error
                (
                    x.spread->offset,
                    fmt::format("Can't copy the fields, {} isn't the same as {} or something it extends", spread_type.to_string(), type.to_string())
                );
            }
        }

        std::unordered_set<std::string> names;
        for(const auto& field: x.fields)
        {
            const auto path = structure != nullptr ? structure->find_path(field.name) : FieldPath{};
            const auto* info = path.empty() ? nullptr : path.back();
            if(info != nullptr) { tell_name(field.name, field.name_offset, info->offset); }
            else if(structure != nullptr) { tell_unknown(UnknownName::Kind::member, field.name, field.name_offset, type, true); }
            check_stored(*field.value, info != nullptr ? info->type : Type{});

            if(info != nullptr && info->is_embedded)
            {
                reporter->error(field.name_offset, fmt::format("'{}' is extended, start with ...value to copy all fields from it", field.name));
            }
            if(structure != nullptr && info == nullptr && has_unknown_fields == false)
            {
                reporter->error(field.name_offset, fmt::format("There is no field named '{}' in {}", field.name, type.to_string()));
            }
            if(names.insert(field.name).second == false)
            {
                reporter->error(field.name_offset, fmt::format("'{}' already has a value", field.name));
            }
        }

        std::vector<OrderedValue> values;
        if(x.spread)
        {
            values.emplace_back(OrderedValue{x.spread.get(), false});
        }
        for(const auto& field: x.fields)
        {
            values.emplace_back(OrderedValue{field.value.get(), false});
        }
        find_changed_values(values);

        if(structure == nullptr)
        {
            return {};
        }

        // if the value to copy has a error, then we don't know what is missing
        if(is_spread_ok)
        {
            check_missing_fields(*structure, spread_type.structure, names, x.type ? x.type->offset : x.offset);
        }

        code->struct_literals.insert({x.uid.value, structure});
        return type;
    }

    Type
    on_call_expression(const CallExpression& x) override
    {
        add_changed(x.arguments);
        const auto expected = expected_type;
        const auto* property = x.callee->get_type() == ExpressionType::getproperty_expression
            ? static_cast<const GetPropertyExpression*>(x.callee.get())
            : nullptr;
        auto* const generic_type = property != nullptr ? find_generic_before_dot(*property->object) : nullptr;
        const auto static_type = property != nullptr && generic_type == nullptr ? find_type_before_dot(*property->object) : std::nullopt;
        const auto* member = static_type || generic_type != nullptr ? nullptr : property; // null if there is no this
        called_field = nullptr;
        const auto found_member =
            generic_type != nullptr ? find_static_in_generic(generic_type, *property, x, expected) :
            static_type ? find_static_function(*property, *static_type, x.arguments) :
            member != nullptr ? find_member_function(*member, x.arguments) :
            FoundFunction{};
        const auto is_calling_field = member != nullptr && std::exchange(called_field, nullptr) == member;
        member = is_calling_field ? nullptr : member;
        const auto called = property == nullptr || is_calling_field ? check_called_value(x) : std::nullopt;
        const auto* const overload = property == nullptr && called.has_value() == false ? find_called_overload(*x.callee) : nullptr;
        const auto* function = called ? (called->is_error() ? nullptr : function_from_type(*called))
            : overload != nullptr ? select_overload(x, *overload)
            : property == nullptr ? find_callee(*x.callee, x.arguments)
            : found_member.member == nullptr ? nullptr
            : found_member.member->function != nullptr ? found_member.member->function
            : declare_generic_function(found_member.structure, *found_member.member->declaration);
        if(const auto generic = generic_state->generic_functions.find(function); generic != generic_state->generic_functions.end())
        {
            function = find_or_make_function(generic->second, x, expected);
        }
        if(function == nullptr)
        {
            // still check the arguments to find more errors
            for(const auto& argument: x.arguments)
            {
                const auto is_lambda = skip_grouping(*argument.value).get_type() == ExpressionType::lambda_expression;
                direct_function = &skip_grouping(*argument.value);
                check(*argument.value, is_lambda || overload != nullptr ? std::optional{Type{}} : std::nullopt);
            }
            return {};
        }

        code->calls.insert({x.uid.value, function});
        if(function->is_value == false)
        {
            add_call(function, x.offset);
        }

        const auto name = function->is_value == false ? function->declaration->name :
            skip_grouping(*x.callee).get_type() == ExpressionType::lambda_expression ? static_cast<const LambdaExpression&>(skip_grouping(*x.callee)).function->name : source_of(*x.callee);
        const std::size_t first_parameter = member != nullptr ? 1 : 0;
        const auto parameter_count = function->parameters.size() - first_parameter;
        if(parameter_count != x.arguments.size())
        {
            reporter->error
            (
                x.offset,
                fmt::format("'{}' needs {} argument(s) but got {}", name, parameter_count, x.arguments.size())
            );
            if(x.arguments.size() > 1 && x.arguments[0].is_implicit)
            {
                reporter->note(x.offset, "the value before |> is the first argument, write $ to use it somewhere else");
            }
        }

        std::vector<Reference> references;
        if(function->is_value) { add_captured_references(*x.callee, &references); }
        std::vector<const Expression*> not_null; // mut arguments that could be null, but not here
        std::vector<OrderedValue> values;
        std::map<std::size_t, State> known_arguments;
        const auto add_value = [&](const Expression& value, std::size_t parameter)
        {
            const auto is_mutable = function->parameters[parameter].is_mutable;
            values.emplace_back(OrderedValue{&value, is_mutable});
            if(is_mutable == false && function->hints.empty() == false)
            {
                known_arguments[parameter] = find_known_in_argument(value);
            }
        };

        if(member != nullptr)
        {
            add_value(*member->object, 0);

            // what is before the . is the argument for this, the type is already correct
            const auto& object = *member->object;
            if(function->parameters[0].needs_empty)
            {
                check_owns_nothing(object, function->parameters[0].type, name);
            }
            const auto is_mutable = function->parameters[0].is_mutable;
            auto place = is_mutable ? check_mutable(object, "modify") : find_place(skip_casts(object));
            if(place)
            {
                if(const auto type = code->expression_types.at(object.uid.value); type.kind == TypeKind::pointer)
                {
                    place->path.emplace_back(step_from(type));
                }
                for(const auto* embedded: found_member.path)
                {
                    place->path.emplace_back(embedded->name);
                }
                references.emplace_back(Reference{std::move(*place), is_mutable, object.offset, member->uid.value, function->parameters[0].type});
            }
        }

        for(std::size_t index = 0; index < x.arguments.size(); index += 1)
        {
            const auto& argument = x.arguments[index];
            const auto& value = *argument.value;
            if(index >= parameter_count)
            {
                check(value, std::nullopt);
                continue;
            }

            const auto& parameter = function->parameters[first_parameter + index];
            if(parameter_count == x.arguments.size())
            {
                check_argument_name(*function, name, argument, parameter);
            }
            if(parameter.is_mutable == false)
            {
                if(argument.mut)
                {
                    reporter->error(*argument.mut, fmt::format("'{}' doesn't modify '{}', remove mut", name, parameter.name));
                }

                if(parameter.needs_empty)
                {
                    empty_argument = &skip_grouping(value);
                }
                direct_function = parameter.is_moved ? nullptr : &skip_grouping(value);
                check_convertible(value, parameter.type);
                if(parameter.is_moved == false) { pass_function(value, *function, first_parameter + index, name, &references); }
                const auto is_early = early_arguments.contains(value.uid.value);
                if(parameter.is_moved ? is_early == false : is_converted(value))
                {
                    check_not_copied(value);
                }
                if(parameter.is_moved == false)
                {
                    check_not_lost(value);
                }
                if(parameter.needs_empty)
                {
                    check_owns_nothing(value, parameter.type, name);
                }
                add_value(value, first_parameter + index);

                const auto is_copy = parameter.is_moved || parameter.type.is_passed_by_value()
                    || is_converted(value) || code->decays.contains(value.uid.value);
                if(auto place = find_place(skip_casts(value)); place && is_copy == false)
                {
                    references.emplace_back(Reference{std::move(*place), false, value.offset, value.uid.value, parameter.type});
                }
                continue;
            }

            if(argument.mut.has_value() == false)
            {
                reporter->error(value.offset, fmt::format("'{}' modifies '{}', add mut before the argument", name, parameter.name));
            }

            // a converted value would be a copy, so it has to be the exact type
            direct_function = &skip_grouping(value);
            const auto type = check(value, parameter.type);
            pass_function(value, *function, first_parameter + index, name, &references);
            add_value(value, first_parameter + index);
            if(parameter.type.is_error())
            {
                mark_as_dependent(value);
            }
            const auto needs_check = type.is_same_pointer(parameter.type) && parameter.type.is_nullable() == false && type.is_nullable();
            if(needs_check && is_not_null(value))
            {
                // the function can't change it to null
                not_null.emplace_back(&value);
            }
            else if(type.is_error() == false && parameter.type.is_error() == false && type != parameter.type)
            {
                report_wrong_type(value, type, parameter.type.to_string());
                explain_extended(value, type, parameter.type);
                if(needs_check)
                {
                    reporter->note(value.offset, fmt::format("check that {} != null first", source_of(value)));
                }
                else if(type.is_same_pointer(parameter.type))
                {
                    reporter->note(value.offset, "a mut argument needs to be exactly the same type, since the function can change it to anything of that type");
                }
            }

            if(auto place = check_mutable(value, "modify"))
            {
                references.emplace_back(Reference{std::move(*place), true, value.offset, value.uid.value, parameter.type});
            }
        }

        for(std::size_t second = 1; second < references.size(); second += 1)
        {
            for(std::size_t first = 0; first < second; first += 1)
            {
                const auto& lhs = references[first];
                const auto& rhs = references[second];
                if((lhs.is_mutable || rhs.is_mutable) && is_overlapping(lhs.place, rhs.place))
                {
                    reporter->error
                    (
                        rhs.offset,
                        fmt::format("'{}' is used by more than one argument, and one of them is mut", rhs.place.name)
                    );
                    break;
                }
            }
        }

        // the function could change what it gets a reference to, if it also gets the owner
        const auto is_changing = std::any_of(function->parameters.begin(), function->parameters.end(), [](const ParameterInfo& x)
        {
            return x.is_mutable || (x.is_moved && x.type.is_owner()) || x.type.has_function();
        }) || function->is_value;
        for(const auto& reference: references)
        {
            if(is_changing == false || reference.is_mutable || is_from_view(reference.place.path) == false)
            {
                continue;
            }
            if(reference.type.is_owner() || reference.type.is_interface())
            {
                reporter->error
                (
                    reference.offset,
                    fmt::format("'{}' could change or free this while it is used, and it can't be copied since {} {}", name, reference.type.to_string(),
                        reference.type.is_interface() ? "is a interface" : "could own something")
                );
                continue;
            }
            code->copied_arguments.insert(reference.id);
        }

        find_changed_values(values);
        for(const auto& value: values)
        {
            if(value.is_mutable)
            {
                check_variants_are_same(*value.expression);
            }
        }
        for(const auto* value: not_null)
        {
            if(is_not_null(*value) == false)
            {
                reporter->error(value->offset, "This could be changed to null by a function that is called in the same statement");
            }
        }
        if(member != nullptr && function->parameters[0].is_mutable)
        {
            check_variants_are_same(*member);
        }
        const auto* object = member != nullptr ? member->object.get() : nullptr;
        check_required_hints(*function, x, object, found_member.path, known_arguments);
        std::vector<StatePath> changed;
        for(const auto& reference: references)
        {
            if(reference.is_mutable)
            {
                changed.emplace_back(to_state_path(reference.place));
                state.forget(changed.back());
                if(is_on_heap(changed.back()))
                {
                    state.forget_views();
                }
            }
        }
        if(std::any_of(function->parameters.begin(), function->parameters.end(), [](const ParameterInfo& x) { return (x.is_moved && x.type.is_owner()) || x.type.has_function(); }) || function->is_value)
        {
            // it could be freed, or changed by a function that has a reference to the owner
            state.forget_views();
        }
        for(const auto* value: not_null)
        {
            if(const auto place = find_place(*value))
            {
                state.learn(to_state_path(*place), null_value, pointer_value_count, false);
            }
        }
        add_result_hints(*function, x, object, found_member.path, changed, known_arguments);

        return find_return_type(function, x.offset);
    }

    /// A argument that isn't copied
    struct Reference
    {
        Place place;
        bool is_mutable;
        Offset offset;
        u64 id; // of the argument, or the callee if it is this
        Type type;
    };

    /// A function with references to variables is the same as also using them as arguments
    void
    add_captured_references(const Expression& value, std::vector<Reference>* references)
    {
        const auto& x = skip_grouping(value);
        const auto lambda = code->lambdas.find(x.uid.value);
        if(lambda == code->lambdas.end())
        {
            return;
        }
        for(const auto& capture: lambda->second.captures)
        {
            if(capture.declaration->kind == CaptureKind::copy) { continue; }
            if(auto place = find_place(*capture.declaration->value))
            {
                references->emplace_back(Reference{std::move(*place), capture.declaration->kind == CaptureKind::mutable_reference, capture.declaration->offset, value.uid.value, capture.type});
            }
        }
    }

    /// The parameter has a function that is used for something else than calling it. Then it can't refer to variables, since they might not exist any more.
    static void
    keep_function(const Local::FunctionParameter& x, const Offset& offset)
    {
        auto& kept = x.function->parameters[x.index].kept;
        if(kept.has_value() == false) { kept = offset; }
    }

    /// Remember where the function goes. If it is kept is known when everything is checked, see check_kept_functions.
    void
    pass_function(const Expression& value, const FunctionInfo& function, std::size_t parameter, const std::string& name, std::vector<Reference>* references)
    {
        const auto& x = skip_grouping(value);
        if(x.get_type() == ExpressionType::variable_expression)
        {
            const auto* local = find_local(static_cast<const VariableExpression&>(x).name);
            if(local == nullptr || local->function_parameter.has_value() == false) { return; }
            if(function.is_value) { keep_function(*local->function_parameter, x.offset); }
            else { generic_state->passed_functions.emplace_back(GenericState::PassedFunction{local->function_parameter->function, local->function_parameter->index, &function, parameter, x.offset}); }
            return;
        }
        add_captured_references(value, references);
        const auto lambda = code->lambdas.find(x.uid.value);
        if(lambda == code->lambdas.end())
        {
            return;
        }
        const auto& captures = lambda->second.captures;
        const auto capture = std::find_if(captures.begin(), captures.end(), [](const CaptureInfo& info) { return info.declaration->kind != CaptureKind::copy; });
        if(capture == captures.end())
        {
            return;
        }
        if(function.is_value)
        {
            reporter->error(capture->declaration->offset, fmt::format("It isn't known if '{}' keeps the function, so it can't refer to '{}'", name, capture->declaration->name));
            return;
        }
        generic_state->passed_references.emplace_back(GenericState::PassedReference
        {
            &function, parameter, capture->declaration->name, capture->declaration->offset, root_function, root_statement ? root_statement : current_statement
        });
    }

    /// The type of what is called if it is a value, or nullopt if it is the name of a function. It is a error if it can't be called.
    std::optional<Type>
    check_called_value(const CallExpression& x)
    {
        const auto& callee = skip_grouping(*x.callee);
        if(x.callee->get_type() == ExpressionType::variable_expression)
        {
            const auto* local = find_local(static_cast<const VariableExpression&>(callee).name);
            if(local == nullptr || (local->type.kind != TypeKind::function && local->type.is_error() == false))
            {
                return std::nullopt;
            }
        }

        direct_function = &callee;
        const auto type = check(*x.callee, callee.get_type() == ExpressionType::lambda_expression ? find_type_from_arguments(static_cast<const LambdaExpression&>(callee), x.arguments) : std::nullopt);
        if(type.kind == TypeKind::function || type.is_error())
        {
            return type;
        }
        reporter->error(x.callee->offset, "Only functions can be called");
        return Type{};
    }

    /// For a function that is called where it is created, like in `value |> [](a) => a + 1`
    std::optional<Type>
    find_type_from_arguments(const LambdaExpression& lambda, const std::vector<Argument>& arguments)
    {
        const auto& parameters = lambda.function->parameters;
        if(parameters.size() != arguments.size())
        {
            return std::nullopt;
        }
        std::vector<FunctionTypeInfo::Parameter> types;
        for(std::size_t index = 0; index < arguments.size(); index += 1)
        {
            auto type = Type{};
            const auto& value = *arguments[index].value;
            // the function is created before the arguments are evaluated
            if(parameters[index].type.kind == TypeNameKind::automatic && find_written_paths(value).empty())
            {
                type = check(value, std::nullopt);
                if(type.is_error()) { return Type{}; }
                if(type.kind == TypeKind::nothing)
                {
                    reporter->error(value.offset, "This doesn't return a value");
                    return Type{};
                }
                auto early = EarlyArgument{type, {}};
                find_known_in_value(value, {}, &early.known);
                early_arguments.insert_or_assign(value.uid.value, std::move(early));
            }
            types.emplace_back(FunctionTypeInfo::Parameter{type, parameters[index].is_mutable, parameters[index].is_moved});
        }
        return make_function_type(std::move(types), {});
    }

    /// The name of a function that is used as a value
    Type
    check_function_value(const Expression& x, const std::vector<const FunctionInfo*>& all, const std::string& name, bool is_overload = false)
    {
        const auto expected = expected_type;
        const auto* wanted = expected && expected->kind == TypeKind::function ? expected->function : nullptr;
        const auto is_wanted = [this, wanted](const FunctionInfo* function) { return wanted != nullptr && has_parameters(*function, *wanted); };
        const auto* function = all[0];
        if(all.size() > 1)
        {
            const auto count = std::count_if(all.begin(), all.end(), is_wanted);
            if(count != 1)
            {
                reporter->error(x.offset, fmt::format("There are {} functions {} '{}' that could be used here, write a function that calls the right one", count == 0 ? static_cast<std::ptrdiff_t>(all.size()) : count, is_overload ? "in" : "named", name));
                return {};
            }
            function = *std::find_if(all.begin(), all.end(), is_wanted);
        }
        if(root_function == nullptr || root_function->declaration != function->declaration) { mark_function_as_used(function); }

        if(is_overload == false) { tell_name(x.get_type() == ExpressionType::variable_expression ? name : function->declaration->name, x.offset, function->declaration->offset, x.get_type() == ExpressionType::getproperty_expression); }
        if(generic_state->generic_functions.contains(function))
        {
            reporter->error(x.offset, fmt::format("'{}' is generic, so it can't be used as a value. Write a function that calls it, like [](a) => {}(a)", name, name));
            return {};
        }
        const auto has_requirement = std::any_of(function->hints.begin(), function->hints.end(), [](const ResolvedHint& hint) { return hint.declaration->kind == HintKind::require; })
            || std::any_of(function->parameters.begin(), function->parameters.end(), [](const ParameterInfo& parameter) { return parameter.needs_empty; });
        if(has_requirement)
        {
            reporter->error(x.offset, fmt::format("'{}' needs to know something about its arguments, so it can't be used as a value. Write a function that checks it and then calls it", name));
            return {};
        }

        add_call(function, x.offset);
        const auto return_type = find_return_type(function, x.offset);
        std::vector<FunctionTypeInfo::Parameter> parameters;
        auto has_error = return_type.is_error();
        for(const auto& parameter: function->parameters)
        {
            parameters.emplace_back(FunctionTypeInfo::Parameter{parameter.type, parameter.is_mutable, parameter.is_moved});
            has_error = has_error || parameter.type.is_error();
        }
        if(has_error)
        {
            return {};
        }
        code->function_values.insert_or_assign(x.uid.value, function);
        return use_expected_name(make_function_type(std::move(parameters), return_type), expected);
    }

    /// A function that is written directly in the code can be used as a strong typedef, just like a number.
    static Type
    use_expected_name(const Type& type, const std::optional<Type>& expected)
    {
        return expected && expected->strong != nullptr && expected->underlying() == type ? *expected : type;
    }

    Type
    on_lambda_expression(const LambdaExpression& x) override
    {
        const auto expected = expected_type;
        const auto is_direct = direct_function == &x;
        const auto* wanted = expected && expected->kind == TypeKind::function ? expected->function : nullptr;
        const auto& declaration = *x.function;

        auto lambda = LambdaInfo{std::make_shared<FunctionInfo>(), {}};
        generic_state->lambdas.emplace_back(lambda.function);
        auto& info = *lambda.function;
        info.module_name = result->module->name;
        info.declaration = &declaration;
        auto has_error = false;
        auto scope = LambdaScope{};

        for(const auto& capture: x.captures)
        {
            if(capture.is_default && find_local_or_hidden(capture.name) == nullptr && find_outer_local(capture.name) == nullptr)
            {
                // it is a function, type or something in the function
                continue;
            }
            check_capture(capture, is_direct, &lambda, &scope);
            has_error = has_error || lambda.captures.back().type.is_error();
        }

        if(wanted != nullptr && wanted->parameters.size() != declaration.parameters.size())
        {
            reporter->error(declaration.offset, fmt::format("Expected a function with {} parameter(s) but this has {}", wanted->parameters.size(), declaration.parameters.size()));
            has_error = true;
        }
        for(std::size_t index = 0; index < declaration.parameters.size(); index += 1)
        {
            const auto& parameter = declaration.parameters[index];
            auto type = Type{};
            if(parameter.type.kind != TypeNameKind::automatic) { type = resolve_type(parameter.type); }
            else
            {
                if(wanted != nullptr && index < wanted->parameters.size()) { type = wanted->parameters[index].type; }
                if(type.is_error() && has_error == false && (expected.has_value() == false || expected->is_error() == false))
                {
                    reporter->error(parameter.offset, fmt::format("The type of '{}' isn't known here, write it after the name", parameter.name));
                }
            }
            has_error = has_error || type.is_error();
            info.parameters.emplace_back(ParameterInfo{parameter.name, type, parameter.is_mutable, "", parameter.is_moved});
        }

        if(declaration.return_type && declaration.return_type->kind != TypeNameKind::automatic)
        {
            info.return_type = resolve_or_declare_type(*declaration.return_type, "function");
            has_error = has_error || info.return_type.is_error();
        }
        else if(declaration.return_type.has_value() == false && wanted != nullptr && wanted->result.is_error() == false)
        {
            info.return_type = wanted->result;
        }
        else
        {
            info.is_return_inferred = true;
        }

        check_function_in_context(&info, &scope);
        function_status.erase(&info);
        if(info.error)
        {
            reporter->mark_as_failed(*info.error);
            has_error = true;
        }

        std::vector<FunctionTypeInfo::Parameter> parameters;
        for(const auto& parameter: info.parameters)
        {
            parameters.emplace_back(FunctionTypeInfo::Parameter{parameter.type, parameter.is_mutable, parameter.is_moved});
        }
        const auto return_type = info.return_type;
        code->lambdas.insert_or_assign(x.uid.value, std::move(lambda));
        return has_error || return_type.is_error() ? Type{} : use_expected_name(make_function_type(std::move(parameters), return_type), expected);
    }

    void
    check_capture(const Capture& capture, bool is_direct, LambdaInfo* lambda, LambdaScope* scope)
    {
        const auto& value = *capture.value;
        const auto is_copy = capture.kind == CaptureKind::copy;
        const auto is_mutable = capture.kind == CaptureKind::mutable_reference;
        const auto is_variable = value.get_type() == ExpressionType::variable_expression && static_cast<const VariableExpression&>(value).name == capture.name;
        // a reference to a function doesn't keep it
        direct_function = is_copy ? nullptr : &value;
        auto type = check(value, std::nullopt);
        auto local = Local{LocalKind::parameter, {}, capture.offset, is_mutable, std::nullopt, std::nullopt};
        local.is_captured = true;

        const auto place = type.is_error() ? std::nullopt : find_place(skip_casts(value));
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(value.offset, "This doesn't return a value");
            type = {};
        }
        else if(is_variable && place.has_value() == false && type.is_error() == false)
        {
            reporter->error(capture.offset, fmt::format("'{}' can be used everywhere, so it can't be captured", capture.name));
            type = {};
        }
        else if(is_copy && type.is_owner())
        {
            if(type.kind == TypeKind::pointer && place)
            {
                type = make_pointer(type.pointer->type, false, type.is_nullable());
                code->decays.insert_or_assign(value.uid.value, type);
            }
            else
            {
                reporter->error(value.offset, fmt::format("A function can't own something, but {} could", type.to_string()));
                if(is_variable) { reporter->note(value.offset, fmt::format("write &{} or mut {} to refer to the variable instead", capture.name, capture.name)); }
                type = {};
            }
        }
        else if(is_copy == false && type.is_error() == false)
        {
            if(is_mutable) { check_mutable(value, "modify"); }
            if(is_direct == false)
            {
                reporter->error(capture.offset, fmt::format("A function that refers to '{}' can only be used directly as a argument, since it can't be used when the variable doesn't exist any more", capture.name));
                if(type.is_owner() == false) { reporter->note(capture.offset, fmt::format("write only {} to copy it", capture.name)); }
            }
            local.function_parameter = place->root->function_parameter;
        }
        local.type = type;

        // it could be called many times, so what it changes isn't known. The same goes for things on the heap.
        State known;
        if(is_mutable == false && type.is_error() == false)
        {
            find_known_in_value(value, {capture.name}, &known);
        }
        for(const auto& [path, values]: known.possible)
        {
            if(is_from_view(path) == false) { scope->state.possible.insert_or_assign(path, values); }
        }
        lambda->captures.emplace_back(CaptureInfo{&capture, type});
        scope->captures.emplace_back(capture.name, std::move(local));
    }

    /// What is known about a argument, directly after it is checked
    State
    find_known_in_argument(const Expression& value)
    {
        State ret;
        const auto early = early_arguments.find(value.uid.value);
        if(early == early_arguments.end())
        {
            find_known_in_value(value, {}, &ret);
            return ret;
        }
        ret = code->decays.contains(value.uid.value) ? to_view(early->second.known) : early->second.known;
        if(const auto conversion = code->conversions.find(value.uid.value); conversion != code->conversions.end())
        {
            ret.possible.insert_or_assign(StatePath{}, std::set<std::size_t>{conversion->second.variant_index});
        }
        return ret;
    }

    /// For [owns_nothing]. If it is a pointer then this is about what it points to, unless it is null.
    void
    check_owns_nothing(const Expression& value, const Type& type, const std::string& function)
    {
        if(type.kind == TypeKind::structure && type.structure->collection)
        {
            if(type.is_owner())
            {
                const auto values = type.structure->collection->value.to_string();
                reporter->error(value.offset, fmt::format("'{}' can only be used when the values own nothing, but {} could own something", function, values));
            }
            return;
        }
        const auto known = find_known_in_argument(value);
        const auto is_pointer = type.kind == TypeKind::pointer;
        const auto owned =
            is_pointer == false ? find_owned(known, {}, type) :
            known.is_known({}, null_value, true) ? std::nullopt :
            find_owned(known, {pointee_step}, type.pointer->type);
        if(owned)
        {
            const auto field = state_path_to_string(*owned);
            reporter->error
            (
                value.offset,
                fmt::format("'{}' needs a value that owns nothing, but {} could still own something", function, field.empty() ? "this" : "'" + field + "' in it")
            );
        }
    }

    void
    check_argument_name(const FunctionInfo& function, const std::string& function_name, const Argument& argument, const ParameterInfo& parameter)
    {
        const auto& expected = parameter.argument_name;
        const auto name = argument.name ? argument.name->name : "";
        if(argument.name && name == expected && function.is_value == false)
        {
            for(const auto& declared: function.declaration->parameters)
            {
                if(declared.argument_name == name) { tell_name(name, argument.name->offset, declared.offset); }
            }
        }
        if(argument.is_implicit || name == expected)
        {
            return;
        }

        if(argument.name.has_value() == false)
        {
            reporter->error(argument.value->offset, fmt::format("'{}' needs a name for this argument, write '{}:' before it", function_name, expected));
            return;
        }
        if(expected.empty())
        {
            reporter->error(argument.name->offset, fmt::format("This argument for '{}' has no name, remove '{}:'", function_name, name));
            return;
        }

        reporter->error(argument.name->offset, fmt::format("Expected '{}:' but found '{}:'", expected, name));
        const auto is_other = std::any_of(function.parameters.begin(), function.parameters.end(), [&name](const ParameterInfo& x)
        {
            return x.argument_name == name;
        });
        if(is_other)
        {
            reporter->note(function.declaration->offset, "the arguments need to be in the same order as here");
        }
    }

    /// Find the unnamed call that decides the value of the expression
    std::optional<std::size_t>
    find_unnamed(const Expression& expression) const
    {
        const auto* x = &skip_grouping(expression);
        while(x->get_type() == ExpressionType::pipeline_expression)
        {
            x = &skip_grouping(*static_cast<const PipelineExpression*>(x)->right);
        }
        const auto found = unnamed_from_expression.find(x->uid.value);
        return found != unnamed_from_expression.end() ? std::optional{found->second} : std::nullopt;
    }

    /// If the value is from a unnamed call, then that function needs to return this type.
    void
    add_expected_to_unnamed(const Expression& expression, const Type& type)
    {
        const auto index = find_unnamed(expression);
        if(index.has_value() == false || type.is_error())
        {
            return;
        }

        auto& expected = unnamed.calls[*index].expected;
        if(std::find(expected.begin(), expected.end(), type) == expected.end())
        {
            expected.emplace_back(type);
        }
    }

    /// The function isn't known, so remember what we know about it and look for matching functions later.
    Type
    on_unnamedcall_expression(const UnnamedCallExpression& x) override
    {
        add_changed(x.arguments);
        reporter->mark_as_failed(describe_error(x.offset, "The function to call isn't decided"));

        const auto is_expected_known = expected_type && expected_type->is_error() == false;
        auto call = UnnamedCall
        {
            x.name, x.offset, root_function, {},
            &x != unused_value, is_expected_known ? std::vector<Type>{*expected_type} : std::vector<Type>{}
        };

        for(const auto& argument: x.arguments)
        {
            const auto& value = *argument.value;
            auto type = check(value, std::nullopt);
            if(type.kind == TypeKind::nothing)
            {
                reporter->error(value.offset, "This doesn't return a value");
                type = {};
            }

            // the last name in a.b.c is a good name for the parameter
            const auto place = find_place(value);
            const auto name = place ? (place->path.empty() ? place->name : place->path.back()) : "";
            if(argument.mut)
            {
                if(const auto changed = check_mutable(value, "modify"))
                {
                    state.forget(to_state_path(*changed));
                }
            }

            auto text = source_of(value);
            if(text.find('\n') != std::string::npos)
            {
                text = "...";
            }

            call.arguments.emplace_back(UnnamedArgument
            {
                type, find_literal_number(value), argument.mut.has_value(), std::move(text), name, argument.name ? argument.name->name : ""
            });
        }

        // the same call in a generic type is only reported once
        const auto known = std::find_if(unnamed.calls.begin(), unnamed.calls.end(), [&x](const UnnamedCall& other)
        {
            return other.offset.start == x.offset.start;
        });
        if(known != unnamed.calls.end())
        {
            unnamed_from_expression.insert_or_assign(x.uid.value, static_cast<std::size_t>(known - unnamed.calls.begin()));
            return {};
        }

        unnamed_from_expression.insert_or_assign(x.uid.value, unnamed.calls.size());
        unnamed.calls.emplace_back(std::move(call));
        return {};
    }

    /// needs to be called after everything is checked
    void
    find_usable_functions()
    {
        for(const auto& [name, entry]: symbols)
        {
            if(name.find(macro_name_separator) != std::string::npos)
            {
                continue;
            }
            if(const auto* functions = std::get_if<FunctionSymbols>(&entry.symbol))
            {
                for(const auto& x: *functions)
                {
                    unnamed.usable.insert({x.function, name});
                }
            }
            else if(const auto* const* structure = std::get_if<const StructInfo*>(&entry.symbol))
            {
                for(const auto& x: (*structure)->functions)
                {
                    unnamed.usable.insert({x.function, name});
                }
            }
        }
    }

    /// Returns nullopt and reports a error if it isn't known what function to call. There needs to be at least one function.
    std::optional<std::size_t>
    find_selected_function
    (
        const std::string& name, const std::vector<const FunctionDeclaration*>& functions, const std::vector<Argument>& arguments,
        const Offset& offset, const std::string& where
    )
    {
        if(auto* listener = find_listener()) { listener->on_call(offset, functions); }
        if(const auto selected = select_function(functions, arguments))
        {
            tell_name(name, offset, functions[*selected]->offset);
            return selected;
        }
        if(functions.size() == 1)
        {
            tell_name(name, offset, functions[0]->offset);
            // it's clear what function it is, so the errors for the arguments are easier to understand
            return 0;
        }

        reporter->error(offset, fmt::format("There is no function '{}'{}", call_to_string(name, arguments), where));
        for(const auto* function: functions)
        {
            reporter->note(function->offset, fmt::format("there is '{}'", signature_to_string(*function)));
        }
        return std::nullopt;
    }

    /// Checks what is before the . and reports a error if there is no such function in it.
    FoundFunction
    find_member_function(const GetPropertyExpression& callee, const std::vector<Argument>& arguments)
    {
        const auto object_type = check(*callee.object, std::nullopt);
        if(object_type.is_error())
        {
            return {};
        }
        check_not_lost(*callee.object);
        const auto type = check_pointer(*callee.object, object_type);
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(callee.object->offset, "This doesn't return a value");
            return {};
        }

        const auto known = find_known_variant(*callee.object, object_type);
        if(known)
        {
            code->variant_accesses.insert({callee.uid.value, *known});
        }
        const auto* structure = known ? known->structure : type.kind == TypeKind::structure ? type.structure : nullptr;
        const auto found = structure != nullptr ? find_methods(*structure, callee.name) : std::vector<FoundFunction>{};
        if(found.empty() == false)
        {
            const auto selected = find_selected_function
            (
                callee.name, find_declarations(found), arguments, callee.name_offset, " in " + type_from_struct(structure).to_string()
            );
            return selected ? found[*selected] : FoundFunction{};
        }

        if(const auto other = structure != nullptr ? structure->find_function(callee.name) : FoundFunction{}; other.member != nullptr)
        {
            const auto owner = type_from_struct(other.structure).to_string();
            reporter->error(callee.name_offset, fmt::format("'{}' is static, write {}.{}() to call it", callee.name, owner, callee.name));
        }
        else if(structure != nullptr && structure->find_path(callee.name).empty() == false)
        {
            const auto field = structure->find_path(callee.name).back()->type;
            if(field.kind == TypeKind::function || field.is_error())
            {
                called_field = &callee;
                early_arguments.insert_or_assign(callee.object->uid.value, EarlyArgument{object_type, {}});
                return {};
            }
            reporter->error(callee.name_offset, fmt::format("'{}' isn't a function", callee.name));
        }
        else if(structure != nullptr && structure->has_unknown_fields())
        {
            // the error is already reported
            mark_as_dependent(callee);
        }
        else if(source_of_offset(callee.name_offset).starts_with('['))
        {
            const auto signature = callee.name == "get" ? "func get(_:)" : "proc mut set(_:value:)";
            reporter->error(callee.name_offset, fmt::format("{} can't be used with [], it has no {}", type.to_string(), signature));
        }
        else
        {
            tell_unknown(UnknownName::Kind::member, callee.name, callee.name_offset, type);
            reporter->error(callee.name_offset, fmt::format("There is no function named '{}' in {}", callee.name, type.to_string()));
            explain_placeholder(type, callee.name_offset);
        }
        return {};
    }

    /// The function in `Type.function()`, reports a error if there is none.
    FoundFunction
    find_static_function(const GetPropertyExpression& callee, const Type& type, const std::vector<Argument>& arguments)
    {
        if(type.is_error())
        {
            mark_as_dependent(callee);
            return {};
        }

        const auto* structure = type.kind == TypeKind::structure ? type.structure : nullptr;
        const auto found = structure != nullptr ? find_static_functions(*structure, callee.name) : std::vector<FoundFunction>{};
        if(found.empty() == false)
        {
            const auto selected = find_selected_function(callee.name, find_declarations(found), arguments, callee.name_offset, " in " + type.to_string());
            return selected ? found[*selected] : FoundFunction{};
        }

        const auto other = structure != nullptr ? structure->find_function(callee.name) : FoundFunction{};
        if(other.member == nullptr || other.member->declaration->is_static == false)
        {
            tell_unknown(UnknownName::Kind::static_member, callee.name, callee.name_offset, type);
            report_not_static(callee, type.to_string(), other.member != nullptr ? other.member->declaration : nullptr);
        }
        else
        {
            const auto owner = type_from_struct(other.structure).to_string();
            reporter->error(callee.name_offset, fmt::format("'{}' is in the extended struct, write {}.{}() to call it", callee.name, owner, callee.name));
        }
        return {};
    }

    /// The other is a function with the same name that needs a value, or null
    void
    report_not_static(const GetPropertyExpression& callee, const std::string& type, const FunctionDeclaration* other)
    {
        if(other == nullptr)
        {
            reporter->error(callee.name_offset, fmt::format("There is no static function named '{}' in {}", callee.name, type));
            return;
        }
        reporter->error(callee.name_offset, fmt::format("'{}' isn't static, so it has to be called on a value and not on a type", callee.name));
        reporter->note(other->offset, "declared here");
    }

    /// The function in `Generic.function()`. The arguments decide what type it is, so this checks them.
    FoundFunction
    find_static_in_generic(GenericInfo* generic, const GetPropertyExpression& callee, const CallExpression& x, const std::optional<Type>& expected)
    {
        if(generic->definition != nullptr)
        {
            std::string names;
            for(const auto& parameter: generic->parameters()) { names += (names.empty() ? "" : ", ") + parameter.name; }
            reporter->error(callee.object->offset, fmt::format("The type arguments of '{}' can't be found here, write {}<{}>.{}() with the types", generic->name, generic->name, names, callee.name));
            return {};
        }

        std::vector<const FunctionDeclaration*> declarations;
        const FunctionDeclaration* other = nullptr;
        if(generic->structure != nullptr)
        {
            for(const auto& function: generic->structure->functions)
            {
                if(function.name != callee.name) { continue; }
                if(function.is_static) { declarations.emplace_back(&function); }
                else { other = &function; }
            }
        }
        if(declarations.empty())
        {
            report_not_static(callee, generic->name, other);
            return {};
        }

        const auto selected = find_selected_function(callee.name, declarations, x.arguments, callee.name_offset, " in " + generic->name);
        if(selected.has_value() == false)
        {
            return {};
        }
        const auto& declaration = *declarations[*selected];
        auto types = find_types_for_call(*generic->checker, declaration, generic->parameters(), x, expected);
        if(types.has_value() == false)
        {
            return {};
        }
        const auto type = find_or_make_type(generic, std::move(*types), callee.object->offset);
        if(type.is_error())
        {
            return {};
        }
        for(const auto& member: type.structure->functions)
        {
            if(member.declaration == &declaration)
            {
                return FoundFunction{{}, type.structure, &member};
            }
        }
        assert(false && "the type has all functions in the declaration");
        return {};
    }

    const FunctionInfo*
    find_callee(const Expression& callee, const std::vector<Argument>& arguments)
    {
        if(callee.get_type() != ExpressionType::variable_expression)
        {
            reporter->error(callee.offset, "Only functions can be called");
            return nullptr;
        }

        const auto& name = static_cast<const VariableExpression&>(callee).name;
        if(report_if_hidden(name, callee.offset) || (find_local(name) == nullptr && report_if_not_captured(name, callee.offset)))
        {
            return nullptr;
        }

        const auto is_known = find_local(name) != nullptr || symbols.contains(name) || local_types.contains(name);
        const auto* functions = find_local(name) == nullptr ? find_function_symbols(name) : nullptr;
        const auto* structure = current_structure();
        if(is_known == false && structure != nullptr && find_static_functions(*structure, name).empty() == false)
        {
            const auto type = type_from_struct(structure).to_string();
            reporter->error(callee.offset, fmt::format("There is no function named '{}', write {}.{}() to call the one in the struct", name, type, name));
        }
        else if(is_known == false && structure != nullptr && current_function->has_this() && find_methods(*structure, name).empty() == false)
        {
            reporter->error(callee.offset, fmt::format("There is no function named '{}', write this.{}() to call the one in the struct", name, name));
        }
        else if(functions == nullptr)
        {
            reporter->error
            (
                callee.offset,
                is_known ? fmt::format("'{}' isn't a function", name) : fmt::format("There is no function named '{}'", name)
            );
        }
        if(functions == nullptr)
        {
            tell_unknown(UnknownName::Kind::value, name, callee.offset);
            return nullptr;
        }

        std::vector<const FunctionDeclaration*> declarations;
        for(const auto& x: *functions)
        {
            declarations.emplace_back(x.function->declaration);
        }
        report_if_ambiguous(name, callee.offset);
        const auto selected = find_selected_function(name, declarations, arguments, callee.offset, "");
        if(selected.has_value() == false)
        {
            return nullptr;
        }

        // calling itself doesn't make a function used
        const auto* function = (*functions)[*selected].function;
        const auto is_calling_itself = root_function != nullptr && function->declaration == root_function->declaration;
        if(is_calling_itself == false) { mark_function_as_used(function); }
        return function;
    }


    // --------------------------------------------------------------------------------------------
    // overloads

    /// All functions and imports are declared before this
    void
    declare_overloads()
    {
        for(const auto& x: module.overloads)
        {
            overloads.emplace_back(std::make_unique<OverloadInfo>(OverloadInfo{x.name, x.offset, &x}));
            auto* const info = overloads.back().get();
            unresolved_overloads.insert({info, info});
            const OverloadInfo* symbol = info;
            declare_symbol("overload", x.name, x.offset, symbol, x.is_exported, check_attributes(x.attributes));
        }
        for(const auto& x: overloads) { resolve_overload(x.get()); }
    }

    void
    resolve_overload(const OverloadInfo* overload)
    {
        const auto found = unresolved_overloads.find(overload);
        if(found == unresolved_overloads.end() || found->second == nullptr) { return; }
        auto* const info = std::exchange(found->second, nullptr);
        const auto& declaration = *info->declaration;
        if(declaration.functions.empty())
        {
            reporter->error(declaration.offset, "A overload needs at least one function");
        }

        std::set<std::string> names;
        for(const auto& x: declaration.functions)
        {
            tell_symbol(x.name, x.offset);
            if(names.insert(x.name).second == false)
            {
                reporter->error(x.offset, fmt::format("'{}' is already in '{}'", x.name, info->name));
                continue;
            }
            if(const auto* functions = find_function_symbols(x.name))
            {
                for(const auto& function: *functions)
                {
                    mark_function_as_used(function.function);
                    add_to_overload(info, function.function, x);
                }
                continue;
            }
            if(const auto* other = find_symbol<OverloadInfo>(x.name))
            {
                if(const auto unresolved = unresolved_overloads.find(other); unresolved != unresolved_overloads.end() && unresolved->second == nullptr)
                {
                    reporter->error(x.offset, fmt::format("'{}' can't contain itself", other->name));
                    continue;
                }
                resolve_overload(other);
                for(const auto* function: other->functions) { add_to_overload(info, function, x); }
                continue;
            }
            tell_unknown(UnknownName::Kind::value, x.name, x.offset);
            const auto is_known = symbols.contains(x.name) || find_builtin_type(x.name);
            reporter->error(x.offset, is_known ? fmt::format("'{}' isn't a function", x.name) : fmt::format("There is no function named '{}'", x.name));
        }
        unresolved_overloads.erase(overload);
    }

    void
    add_to_overload(OverloadInfo* info, const FunctionInfo* function, const OverloadDeclaration::Function& x)
    {
        // it could be in more than one of the overloads in this one
        if(std::find(info->functions.begin(), info->functions.end(), function) != info->functions.end()) { return; }

        const auto& declaration = *function->declaration;
        if(info->declaration->kind == FunctionKind::func && declaration.kind == FunctionKind::proc)
        {
            reporter->error(x.offset, fmt::format("'{}' is a proc, so it can't be in a func overload", declaration.name));
            reporter->note(info->offset, "use #overload proc to have both funcs and procs");
            return;
        }
        const auto same = std::find_if(info->functions.begin(), info->functions.end(), [&](const FunctionInfo* other) { return has_same_arguments(*function, *other); });
        if(same != info->functions.end())
        {
            reporter->error(x.offset, fmt::format("'{}' has the same arguments as '{}', so it isn't possible to know which one to call", declaration.name, (*same)->declaration->name));
            reporter->note((*same)->declaration->offset, fmt::format("there is '{}'", function_to_source(*(*same)->declaration)));
            reporter->note(declaration.offset, fmt::format("there is '{}'", function_to_source(declaration)));
            return;
        }
        info->functions.emplace_back(function);
    }

    /// Would all calls that fit one of them also fit the other?
    bool
    has_same_arguments(const FunctionInfo& lhs, const FunctionInfo& rhs) const
    {
        if(generic_state->generic_functions.contains(&lhs) || generic_state->generic_functions.contains(&rhs)) { return false; }
        return std::equal
        (
            lhs.parameters.begin(), lhs.parameters.end(), rhs.parameters.begin(), rhs.parameters.end(), [](const ParameterInfo& x, const ParameterInfo& y)
            {
                return x.argument_name == y.argument_name && x.is_mutable == y.is_mutable && x.type.is_error() == false && x.type == y.type;
            }
        );
    }

    /// Is it a function with these parameters? A error in the wanted type could be anything.
    bool
    has_parameters(const FunctionInfo& function, const FunctionTypeInfo& wanted) const
    {
        return generic_state->generic_functions.contains(&function) == false && std::equal
        (
            wanted.parameters.begin(), wanted.parameters.end(), function.parameters.begin(), function.parameters.end(), [](const FunctionTypeInfo::Parameter& x, const ParameterInfo& y)
            {
                return x.type.is_error() || (x.type == y.type && x.is_mutable == y.is_mutable && x.is_moved == y.is_moved);
            }
        );
    }

    /// Returns null if it is something else
    const OverloadInfo*
    find_called_overload(const Expression& callee)
    {
        if(callee.get_type() != ExpressionType::variable_expression) { return nullptr; }
        const auto& name = static_cast<const VariableExpression&>(callee).name;
        return find_local_or_hidden(name) == nullptr ? find_symbol<OverloadInfo>(name) : nullptr;
    }

    /// How well a argument fits a parameter, less is better
    struct ArgumentMatch
    {
        int conversion; // 0 if it is the exact type
        int generic; // 0 if there are no type parameters in it, and most if it could be any type
        int name; // 1 if the parameter has a name that isn't written, since the value is from a pipeline

        auto operator<=>(const ArgumentMatch&) const = default;
    };

    /// A function in a overload that might be the one to call
    struct Candidate
    {
        const FunctionInfo* function;
        GenericFunction* generic; // null if it isn't generic
        TypeArguments known; // the types that are found so far
        std::map<std::size_t, ArgumentMatch> matches; // from the index of the argument
    };

    /// `f"{a}"` can be any type of string, but what is in it has to be checked in order
    static bool
    is_formatted_string(const Expression& value, const Type& type)
    {
        return skip_grouping(value).get_type() == ExpressionType::format_expression && type == type_from_kind(TypeKind::string);
    }

    /// Can the value be used as the type? A value that isn't checked has no type, and then it depends on what it is used as.
    std::optional<int>
    find_conversion(const Expression& value, const std::optional<Type>& type, const Type& wanted)
    {
        if(wanted.is_error() || (type && type->is_error())) { return 0; }
        if(type.has_value() == false) { return find_conversion_from_context(skip_grouping(value), wanted); }
        if(*type == wanted) { return 0; }
        if(is_formatted_string(value, *type) && wanted.kind == TypeKind::string) { return 1; }
        if(type->kind == TypeKind::structure && type->strong == nullptr && wanted.kind == TypeKind::onion)
        {
            return wanted.onion->find_variant(type->structure) ? std::optional{2} : std::nullopt;
        }
        if(type->is_same_pointer(wanted) || type->can_decay_to(wanted))
        {
            // the last could be a error, but it is easier to understand if the function is found
            return type->is_nullable() == false || wanted.is_nullable() || is_not_null(value) ? 1 : 3;
        }
        if(type->kind == TypeKind::pointer && wanted.kind == TypeKind::pointer && type->strong == nullptr && wanted.strong == nullptr)
        {
            const auto& from = type->pointer->type;
            const auto& to = wanted.pointer->type;
            const auto is_possible = to.is_interface() && from.kind == TypeKind::structure && from.is_interface() == false && (type->pointer->is_owning || wanted.pointer->is_owning == false);
            if(is_possible && find_trait_problems(from, find_trait_of_interface(*to.structure), value.offset).empty()) { return 2; }
        }
        return std::nullopt;
    }

    /// Does the type of the value depend on what it is used as? Then it can't be checked before the function is known.
    bool
    depends_on_context(const Expression& expression) const
    {
        const auto& x = skip_grouping(expression);
        if(find_literal_number(x) != LiteralNumber::none || needs_enum(x)) { return true; }
        switch(x.get_type())
        {
        case ExpressionType::literal_expression:
        case ExpressionType::null_expression:
        case ExpressionType::undefined_expression:
        case ExpressionType::embed_expression:
        case ExpressionType::lambda_expression:
            return true;
        case ExpressionType::structliteral_expression:
            {
                const auto& literal = static_cast<const StructLiteralExpression&>(x);
                if(literal.type && literal.type->kind == TypeNameKind::tuple)
                {
                    return std::all_of(literal.fields.begin(), literal.fields.end(), [this](const auto& field) { return depends_on_context(*field.value); });
                }
                return literal.type.has_value() == false || literal.type->kind == TypeNameKind::variant;
            }
        case ExpressionType::variable_expression:
            return find_named_functions(x).size() > 1;
        default:
            return false;
        }
    }

    /// The functions that a name could be, empty if it is something else
    std::vector<const FunctionInfo*>
    find_named_functions(const Expression& x) const
    {
        const auto& name = static_cast<const VariableExpression&>(x).name;
        const auto* entry = find_local_or_hidden(name) == nullptr && local_types.contains(name) == false ? find_entry(symbols, name) : nullptr;
        if(entry == nullptr) { return {}; }
        if(const auto* const* overload = std::get_if<const OverloadInfo*>(&entry->symbol)) { return (*overload)->functions; }
        std::vector<const FunctionInfo*> ret;
        if(const auto* functions = std::get_if<FunctionSymbols>(&entry->symbol))
        {
            for(const auto& function: *functions) { ret.emplace_back(function.function); }
        }
        return ret;
    }

    std::optional<int>
    find_conversion_from_context(const Expression& x, const Type& wanted)
    {
        const auto if_ok = [](bool is_ok) { return is_ok ? std::optional{0} : std::nullopt; };
        if(const auto number = find_literal_number(x); number != LiteralNumber::none)
        {
            const auto is_regular = wanted.strong == nullptr;
            if(number == LiteralNumber::only_ints && wanted.is_int()) { return is_regular && wanted.kind == TypeKind::i64 ? 0 : 1; }
            const auto float_conversion = number == LiteralNumber::only_ints ? 2 : 0;
            if(wanted.is_float()) { return float_conversion + (is_regular && wanted.kind == TypeKind::f32 ? 0 : 1); }
            if(wanted.is_fixed()) { return float_conversion + 1; }
            const auto is_zero = x.get_type() == ExpressionType::literal_expression && static_cast<const LiteralExpression&>(x).value == Literal{u64{0}};
            return wanted.is_bitset() && is_zero ? std::optional{3} : std::nullopt;
        }
        if(needs_enum(x)) { return if_ok(wanted.kind == TypeKind::enumeration && has_enum_values(x, *wanted.enumeration)); }

        switch(x.get_type())
        {
        case ExpressionType::literal_expression:
            {
                const auto kind = std::holds_alternative<bool>(static_cast<const LiteralExpression&>(x).value) ? TypeKind::boolean : TypeKind::string;
                return wanted.kind != kind ? std::nullopt : std::optional{wanted.strong == nullptr ? 0 : 1};
            }
        case ExpressionType::embed_expression:
            if(is_byte_array(wanted)) { return wanted.strong == nullptr ? 2 : 3; }
            return wanted.kind != TypeKind::string ? std::nullopt : std::optional{wanted.strong == nullptr ? 0 : 1};
        case ExpressionType::null_expression: return if_ok(wanted.is_nullable());
        case ExpressionType::undefined_expression: return if_ok(wanted.can_be_undefined());
        case ExpressionType::lambda_expression:
            {
                const auto& parameters = static_cast<const LambdaExpression&>(x).function->parameters;
                return if_ok(wanted.kind == TypeKind::function && std::equal
                (
                    parameters.begin(), parameters.end(), wanted.function->parameters.begin(), wanted.function->parameters.end(),
                    [this](const ParameterDeclaration& parameter, const FunctionTypeInfo::Parameter& other)
                    {
                        const auto is_written = parameter.type.kind == TypeNameKind::named;
                        return parameter.is_mutable == other.is_mutable && parameter.is_moved == other.is_moved && (is_written == false || resolve_type(parameter.type) == other.type);
                    }
                ));
            }
        case ExpressionType::variable_expression:
            {
                const auto functions = find_named_functions(x);
                return if_ok(wanted.kind == TypeKind::function && std::any_of(functions.begin(), functions.end(), [&](const FunctionInfo* function) { return has_parameters(*function, *wanted.function); }));
            }
        case ExpressionType::structliteral_expression: return find_conversion_of_literal(static_cast<const StructLiteralExpression&>(x), wanted);
        default: return std::nullopt;
        }
    }

    std::optional<int>
    find_conversion_of_literal(const StructLiteralExpression& x, const Type& wanted)
    {
        if(x.type && x.type->kind == TypeNameKind::variant)
        {
            return wanted.kind == TypeKind::onion && wanted.onion->find_variant(x.type->name) ? std::optional{0} : std::nullopt;
        }
        const auto* structure = wanted.kind == TypeKind::structure && wanted.structure->kind == StructKind::regular ? wanted.structure : nullptr;
        if(structure == nullptr || structure->is_tuple != x.type.has_value()) { return std::nullopt; }
        if(structure->is_tuple)
        {
            if(structure->fields.size() != x.fields.size()) { return std::nullopt; }
            auto ret = 0;
            for(std::size_t index = 0; index < x.fields.size(); index += 1)
            {
                const auto conversion = find_conversion(*x.fields[index].value, std::nullopt, structure->fields[index].type);
                if(conversion.has_value() == false) { return std::nullopt; }
                ret = std::max(ret, *conversion);
            }
            return ret;
        }

        std::set<std::string> names;
        for(const auto& field: x.fields)
        {
            if(structure->find_path(field.name).empty()) { return std::nullopt; }
            names.insert(field.name);
        }
        const auto is_complete = x.spread != nullptr || std::all_of(structure->fields.begin(), structure->fields.end(), [&names](const FieldInfo& field)
        {
            return field.is_embedded || field.has_default() || names.contains(field.name);
        });
        return is_complete ? std::optional{0} : std::nullopt;
    }

    /// All names in something where needs_enum is true
    static bool
    has_enum_values(const Expression& expression, const EnumInfo& enumeration)
    {
        const auto& x = skip_grouping(expression);
        switch(x.get_type())
        {
        case ExpressionType::variantname_expression: return enumeration.find_value(static_cast<const VariantNameExpression&>(x).name) != nullptr;
        case ExpressionType::unary_expression: return enumeration.is_bitset && has_enum_values(*static_cast<const UnaryExpression&>(x).right, enumeration);
        case ExpressionType::binary_expression:
            return enumeration.is_bitset && has_enum_values(*static_cast<const BinaryExpression&>(x).left, enumeration) && has_enum_values(*static_cast<const BinaryExpression&>(x).right, enumeration);
        default: return false;
        }
    }

    /// The type of a literal if nothing else decides it
    static std::optional<Type>
    find_type_of_literal(const Expression& expression)
    {
        const auto& x = skip_grouping(expression);
        const auto number = find_literal_number(x);
        if(number != LiteralNumber::none) { return type_from_kind(number == LiteralNumber::only_ints ? TypeKind::i64 : TypeKind::f32); }
        if(x.get_type() != ExpressionType::literal_expression) { return std::nullopt; }
        return type_from_kind(std::holds_alternative<bool>(static_cast<const LiteralExpression&>(x).value) ? TypeKind::boolean : TypeKind::string);
    }

    /// Returns nullopt if it can't be used as the argument. The literals only decide a type if it is the last time, since nothing else did.
    std::optional<ArgumentMatch>
    match_argument(Candidate* candidate, std::size_t index, const Argument& argument, const std::optional<Type>& type, const Offset& offset, bool is_last)
    {
        const auto& value = *argument.value;
        const auto& declaration = *candidate->function->declaration;
        const auto& parameter = declaration.parameters[index];
        auto ret = ArgumentMatch{0, 0, argument.is_implicit && parameter.argument_name.empty() == false ? 1 : 0};
        const auto use = [&](const Type& wanted) -> std::optional<ArgumentMatch>
        {
            const auto conversion = find_conversion(value, type, wanted);
            if(conversion.has_value() == false) { return std::nullopt; }
            ret.conversion = *conversion;
            return ret;
        };
        if(candidate->generic == nullptr) { return use(candidate->function->parameters[index].type); }

        auto& owner = *candidate->generic->checker;
        const auto& parameters = declaration.type_parameters;
        const auto& name = parameter.type;
        if(is_using_unknown(parameters, name, {}))
        {
            const auto type_parameter = std::find_if(parameters.begin(), parameters.end(), [&name](const TypeParameter& x) { return x.name == name.name; });
            const auto is_any = name.kind == TypeNameKind::named && name.scope.empty() && name.arguments.empty() && name.pointers.empty() && type_parameter != parameters.end();
            ret.generic = is_any == false ? 1 : type_parameter->traits.empty() ? 3 : 2;
            if(type)
            {
                if(type->is_error()) { return ret; }
                TypeArguments found;
                owner.find_type_arguments(parameters, name, *type, &found);
                if(is_using_unknown(parameters, name, found)) { return std::nullopt; }
                const auto is_same = std::all_of(found.begin(), found.end(), [candidate](const auto& x)
                {
                    const auto known = candidate->known.find(x.first);
                    return known == candidate->known.end() || known->second == x.second;
                });
                // for `T` it could still be converted
                if(is_any == false && is_same == false) { return std::nullopt; }
                candidate->known.insert(found.begin(), found.end());
            }
            else if(is_using_unknown(parameters, name, candidate->known))
            {
                const auto& x = skip_grouping(value);
                const auto literal = find_type_of_literal(x);
                const auto has_type = literal.has_value() || (x.get_type() == ExpressionType::lambda_expression && ret.generic == 3);
                if(is_any && is_last && literal) { candidate->known.insert({name.name, *literal}); }
                const auto is_lambda = x.get_type() == ExpressionType::lambda_expression && name.kind == TypeNameKind::function
                    && name.function->parameters.size() == static_cast<const LambdaExpression&>(x).function->parameters.size();
                const auto is_null = x.get_type() == ExpressionType::null_expression && name.pointers.empty() == false;
                return (is_any && has_type) || is_lambda || is_null ? std::optional{ret} : std::nullopt;
            }
        }
        return use(owner.resolve_parameter_type(declaration.name, name, candidate->known, offset));
    }

    /// Do the types that are found so far have the traits that they need?
    bool
    has_needed_traits(const Candidate& candidate, const Offset& offset)
    {
        if(candidate.generic == nullptr) { return true; }
        const auto& parameters = candidate.function->declaration->type_parameters;
        return std::all_of(parameters.begin(), parameters.end(), [&](const TypeParameter& parameter)
        {
            const auto type = candidate.known.find(parameter.name);
            return type == candidate.known.end() || std::all_of(parameter.traits.begin(), parameter.traits.end(), [&](const TypeName& name)
            {
                const auto trait = candidate.generic->checker->resolve_trait(name, parameters, candidate.known, offset);
                return trait.has_value() == false || find_trait_problems(type->second, *trait, offset).empty();
            });
        });
    }

    /// Is it better for at least one argument, and never worse?
    static bool
    is_better(const Candidate& lhs, const Candidate& rhs)
    {
        auto ret = false;
        for(const auto& [index, match]: lhs.matches)
        {
            const auto& other = rhs.matches.at(index);
            if(other < match) { return false; }
            ret = ret || match < other;
        }
        return ret;
    }

    /// The type of the parameter if it is the same in all of the functions, then it can be used when the argument is checked
    std::optional<Type>
    find_common_type(const std::vector<Candidate>& candidates, std::size_t index)
    {
        std::optional<Type> ret;
        for(const auto& x: candidates)
        {
            if(x.generic != nullptr || x.function->parameters[index].is_moved != candidates[0].function->declaration->parameters[index].is_moved) { return std::nullopt; }
            const auto& type = x.function->parameters[index].type;
            if(ret && *ret != type) { return std::nullopt; }
            ret = type;
        }
        return ret;
    }

    /// A struct or function that isn't checked in order can't change what the arguments after it use
    bool
    is_changing_others(const Expression& expression) const
    {
        const auto& x = skip_grouping(expression);
        if(x.get_type() == ExpressionType::lambda_expression)
        {
            const auto& captures = static_cast<const LambdaExpression&>(x).captures;
            return std::any_of(captures.begin(), captures.end(), [this](const Capture& capture) { return capture.value != nullptr && is_changing_others(*capture.value); });
        }
        if(x.get_type() != ExpressionType::structliteral_expression) { return has_word(source_of(x), "move") || has_word(source_of(x), "mut"); }
        const auto& literal = static_cast<const StructLiteralExpression&>(x);
        return (literal.spread != nullptr && is_changing_others(*literal.spread)) || std::any_of(literal.fields.begin(), literal.fields.end(), [this](const auto& field) { return is_changing_others(*field.value); });
    }

    static bool
    has_word(const std::string& text, std::string_view word)
    {
        const auto is_in_name = [&text](std::size_t index) { return index < text.size() && (std::isalnum(static_cast<unsigned char>(text[index])) != 0 || text[index] == '_'); };
        for(auto index = text.find(word); index != std::string::npos; index = text.find(word, index + 1))
        {
            const auto is_start = index == 0 || is_in_name(index - 1) == false;
            if(is_start && is_in_name(index + word.size()) == false) { return true; }
        }
        return false;
    }

    /// Find the function to call from the types of the arguments. Everything that has a type of its own is checked here, so check only returns
    /// what was found. Returns null and reports a error if it isn't known.
    const FunctionInfo*
    select_overload(const CallExpression& x, const OverloadInfo& overload)
    {
        const auto& name = static_cast<const VariableExpression&>(*x.callee).name;
        tell_symbol(name, x.callee->offset);
        if(auto* listener = find_listener())
        {
            std::vector<const FunctionDeclaration*> declarations;
            for(const auto* function: overload.functions) { declarations.emplace_back(function->declaration); }
            listener->on_call(x.callee->offset, declarations);
        }
        if(overload.functions.empty())
        {
            // that is already reported
            mark_as_dependent(x);
            return nullptr;
        }

        const auto explain = [&](const std::vector<Candidate>& candidates)
        {
            constexpr std::size_t max_notes = 6;
            for(std::size_t index = 0; index < std::min(candidates.size(), max_notes); index += 1)
            {
                const auto& declaration = *candidates[index].function->declaration;
                reporter->note(declaration.offset, fmt::format("there is '{}'", function_to_source(declaration)));
            }
            if(candidates.size() > max_notes) { reporter->note(overload.offset, fmt::format("and {} more", candidates.size() - max_notes)); }
        };
        std::vector<Candidate> all;
        std::vector<Candidate> candidates; // with the right names
        for(const auto* function: overload.functions)
        {
            const auto generic = generic_state->generic_functions.find(function);
            all.emplace_back(Candidate{function, generic != generic_state->generic_functions.end() ? generic->second : nullptr, {}, {}});
            const auto& parameters = function->declaration->parameters;
            const auto is_match = std::equal(x.arguments.begin(), x.arguments.end(), parameters.begin(), parameters.end(), [](const Argument& argument, const ParameterDeclaration& parameter)
            {
                return argument.is_implicit || (argument.name ? argument.name->name : "") == parameter.argument_name;
            });
            if(is_match) { candidates.emplace_back(all.back()); }
        }
        if(candidates.empty())
        {
            // with only one the errors for the arguments are easier to understand
            if(all.size() == 1) { return all[0].function; }
            reporter->error(x.callee->offset, fmt::format("There is no function '{}' in the overload", call_to_string(name, x.arguments)));
            explain(all);
            return nullptr;
        }
        const auto has_same_mut = [&x](const Candidate& candidate)
        {
            const auto& parameters = candidate.function->declaration->parameters;
            return std::equal(x.arguments.begin(), x.arguments.end(), parameters.begin(), parameters.end(), [](const Argument& argument, const ParameterDeclaration& parameter) { return argument.mut.has_value() == parameter.is_mutable; });
        };
        if(std::any_of(candidates.begin(), candidates.end(), has_same_mut))
        {
            std::erase_if(candidates, [&](const Candidate& candidate) { return has_same_mut(candidate) == false; });
        }

        const auto with_names = candidates;
        std::vector<std::optional<Type>> types(x.arguments.size());
        auto has_error = false;
        const auto keep_matching = [&](std::size_t index, bool is_last = false)
        {
            std::erase_if(candidates, [&](Candidate& candidate)
            {
                const auto match = match_argument(&candidate, index, x.arguments[index], types[index], x.offset, is_last);
                if(match) { candidate.matches.insert_or_assign(index, *match); }
                return match.has_value() == false;
            });
        };
        const auto report_no_match = [&]()
        {
            std::vector<std::string> arguments;
            for(std::size_t index = 0; index < x.arguments.size(); index += 1)
            {
                const auto& argument = x.arguments[index];
                auto text = types[index] ? types[index]->to_string() : source_of(*argument.value);
                if(text.find('\n') != std::string::npos) { text = "..."; }
                arguments.emplace_back(fmt::format("{}{}{}", argument.name ? argument.name->name + ": " : "", argument.mut ? "mut " : "", text));
            }
            reporter->error(x.callee->offset, fmt::format("No function in '{}' can be called with ({})", name, fmt::join(arguments, ", ")));
            explain(with_names);
        };

        for(std::size_t index = 0; index < x.arguments.size() && candidates.size() > 1; index += 1)
        {
            const auto& value = *x.arguments[index].value;
            const auto is_from_context = depends_on_context(value);
            if(is_from_context)
            {
                keep_matching(index);
                if(candidates.empty())
                {
                    report_no_match();
                    return nullptr;
                }
                if(candidates.size() == 1) { break; }
            }
            const auto common = find_common_type(candidates, index);
            if(is_from_context && common.has_value() == false)
            {
                // checked when the function is known
                if(index + 1 < x.arguments.size() && is_changing_others(value))
                {
                    reporter->error(value.offset, "This changes a variable, so its type has to be known before the arguments after it. Write the type, or store it in a variable first");
                    return nullptr;
                }
                continue;
            }

            const auto has_parameter = [&](const auto& predicate) { return std::any_of(candidates.begin(), candidates.end(), [&](const Candidate& candidate) { return predicate(candidate.function->declaration->parameters[index]); }); };
            if(has_parameter([](const ParameterDeclaration& parameter) { return needs_empty(parameter.attributes); })) { empty_argument = &skip_grouping(value); }
            direct_function = has_parameter([](const ParameterDeclaration& parameter) { return parameter.is_moved; }) ? nullptr : &skip_grouping(value);
            auto type = check(value, common);
            if(type.kind == TypeKind::nothing)
            {
                reporter->error(value.offset, "This doesn't return a value");
                type = {};
            }
            has_error = has_error || type.is_error();
            types[index] = type;
            auto early = EarlyArgument{type, {}};
            find_known_in_value(value, {}, &early.known);
            early_arguments.insert_or_assign(value.uid.value, std::move(early));

            const auto* const any = candidates[0].function;
            keep_matching(index);
            if(candidates.empty())
            {
                // if they want the same type, then the error for the argument says what it is
                if(common) { return any; }
                report_no_match();
                return nullptr;
            }
        }

        if(candidates.size() > 1)
        {
            // more types could be known now
            for(std::size_t index = 0; index < x.arguments.size(); index += 1)
            {
                if(types[index].has_value() == false) { keep_matching(index, true); }
            }
            std::erase_if(candidates, [&](const Candidate& candidate) { return has_needed_traits(candidate, x.offset) == false; });
        }
        if(candidates.empty())
        {
            report_no_match();
            return nullptr;
        }
        const auto best = std::find_if(candidates.begin(), candidates.end(), [&candidates](const Candidate& candidate)
        {
            return std::all_of(candidates.begin(), candidates.end(), [&candidate](const Candidate& other) { return &candidate == &other || is_better(candidate, other); });
        });
        if(best == candidates.end())
        {
            const auto has_wrong_function = std::any_of(candidates.begin(), candidates.end(), [](const Candidate& candidate)
            {
                const auto& parameters = candidate.function->parameters;
                return std::any_of(parameters.begin(), parameters.end(), [](const ParameterInfo& parameter) { return parameter.type.is_error(); });
            });
            if(has_error || has_wrong_function)
            {
                mark_as_dependent(x);
                return nullptr;
            }
            std::erase_if(candidates, [all_candidates = candidates](const Candidate& candidate)
            {
                return std::any_of(all_candidates.begin(), all_candidates.end(), [&candidate](const Candidate& other) { return is_better(other, candidate); });
            });
            reporter->error(x.callee->offset, fmt::format("It isn't clear which function in '{}' to call, {} of them fit equally well", name, candidates.size()));
            explain(candidates);
            reporter->note(x.offset, "write the type of a argument, like 1 #as i32, or call one of the functions directly");
            return nullptr;
        }

        for(std::size_t index = 0; index < x.arguments.size(); index += 1)
        {
            // a generic function does this when the types are found
            if(types[index].has_value() == false || best->generic != nullptr) { continue; }
            const auto& value = *x.arguments[index].value;
            const auto& parameter = best->function->parameters[index];
            if(parameter.is_moved) { check_not_copied(value); }
            if(is_formatted_string(value, *types[index]) && parameter.type.kind == TypeKind::string)
            {
                early_arguments.at(value.uid.value).type = parameter.type;
                code->expression_types[value.uid.value] = parameter.type;
            }
        }
        return best->function;
    }


    // --------------------------------------------------------------------------------------------
    // statements

    void
    check_statements(const std::vector<std::shared_ptr<Statement>>& statements)
    {
        if(auto* listener = find_listener()) { listener->on_statements(statements); }
        const auto can_have_sections = std::exchange(section_block, nullptr) == &statements;
        std::optional<Offset> previous_section;
        for(std::size_t index = 0; index < statements.size(); index += 1)
        {
            if(statements[index]->get_type() != StatementType::section_statement)
            {
                check_statement(*statements[index]);
                continue;
            }

            // one of them always runs
            const auto before = state;
            auto after = std::optional<State>{};
            const auto first = index;
            for(; index < statements.size() && statements[index]->get_type() == StatementType::section_statement; index += 1)
            {
                state = before;
                section_place = SectionPlace{can_have_sections, index == first ? previous_section : std::nullopt};
                check_statement(*statements[index]);
                after = after ? join_states(*after, state) : state;
            }
            state = std::move(*after);
            previous_section = statements[first]->offset;
            index -= 1;
        }
    }

    void
    on_section_statement(const SectionStatement& x) override
    {
        const auto place = std::exchange(section_place, {});
        if(place.is_allowed == false)
        {
            reporter->error(x.offset, "A #section can only be directly in a #test or in another #section");
        }
        else if(place.previous)
        {
            reporter->error(x.offset, "All #section in the same block have to be next to each other, since only one of them runs at a time");
            reporter->note(*place.previous, "move it to after this, or into it");
        }
        section_block = &static_cast<const BlockStatement&>(*x.body).statements;
        x.body->accept(this);
    }

    void
    check_statement(const Statement& statement)
    {
        std::optional<std::string> failure;
        auto* const old_failure = std::exchange(reporter->failure, &failure);
        const auto old_statement = std::exchange(current_statement, statement.uid.value);
        statement.accept(this);
        current_statement = old_statement;
        reporter->failure = old_failure;

        if(failure)
        {
            code->failed_statements.insert({statement.uid.value, std::move(*failure)});
        }
    }

    void on_macrocall_statement(const MacroCallStatement&) override { assert(false && "macros are already expanded"); }
    void on_emit_statement(const EmitStatement&) override { assert(false && "macros are already expanded"); }
    void on_insert_statement(const InsertStatement&) override { assert(false && "macros are already expanded"); }

    void
    on_error_statement(const ErrorStatement& x) override
    {
        // could have been a return
        auto_return.has_error = true;
        state.is_unreachable = true;
        reporter->mark_as_failed(x.message);
    }

    /// A name in something that a macro ignored. It could also be declared in there, or not exist.
    void
    mark_ignored_as_used(const std::string& name)
    {
        const auto mark = [this](const std::optional<std::size_t>& usage) { if(usage) { usages[*usage].is_used = true; } };
        if(const auto* local = find_local(name))
        {
            mark(local->usage);
            mark(local->listed_usage);
        }
        else if(const auto type = local_types.find(name); type != local_types.end()) { mark(type->second.usage); }
        else { mark_name_as_used(name); }
    }

    void
    on_block_statement(const BlockStatement& x) override
    {
        if(const auto ignored = module.ignored_in_macros.find(x.uid.value); ignored != module.ignored_in_macros.end())
        {
            for(const auto& name: ignored->second) { mark_ignored_as_used(name); }
        }
        scopes.emplace_back();
        check_statements(x.statements);
        check_nothing_is_lost(scopes.size() - 1, nullptr);
        scopes.pop_back();
    }

    void
    on_use_statement(const UseStatement& x) override
    {
        std::map<std::string, Local> listed;
        for(const auto& variable: x.variables)
        {
            const auto is_unused = check_attributes(variable.attributes);
            if(listed.contains(variable.name))
            {
                reporter->error(variable.offset, fmt::format("'{}' is already listed", variable.name));
                continue;
            }

            const auto* found = find_local(variable.name);
            if(found == nullptr)
            {
                if(report_if_hidden(variable.name, variable.offset) == false)
                {
                    const auto is_known = symbols.contains(variable.name) || local_types.contains(variable.name);
                    reporter->error
                    (
                        variable.offset,
                        is_known
                            ? fmt::format("'{}' isn't a variable in this function, so it can be used without listing it", variable.name)
                            : fmt::format("There is no variable named '{}'", variable.name)
                    );
                }
                continue;
            }

            tell_name(variable.name, variable.offset, found->offset);
            if(variable.is_mutable && found->is_mutable == false)
            {
                reporter->error(variable.offset, fmt::format("Can't modify '{}', {}", variable.name, explain_immutable(*found)));
            }
            if(found->listed_usage)
            {
                usages[*found->listed_usage].is_used = true;
            }

            auto local = *found;
            local.is_read_only_in_use = found->is_read_only_in_use || (found->is_mutable && variable.is_mutable == false);
            // if it can't be mutable then that is already reported
            local.is_mutable = variable.is_mutable;
            local.listed_usage = is_unused
                ? std::nullopt
                : std::optional{add_usage(fmt::format("The variable '{}' in the use section", variable.name), variable.offset, true)};
            listed.insert({variable.name, local});
        }

        const auto old_first_visible_scope = std::exchange(first_visible_scope, scopes.size());
        scopes.emplace_back(std::move(listed));
        check_statements(x.body);
        std::vector<Type> types;
        for(const auto& variable: x.exports)
        {
            types.emplace_back(check_initializer(*variable));
        }
        check_nothing_is_lost(scopes.size() - 1, nullptr);
        scopes.pop_back();
        first_visible_scope = old_first_visible_scope;

        // not visible in the section, so they can have the same names as the variables in it
        for(std::size_t index = 0; index < x.exports.size(); index += 1)
        {
            const auto& variable = *x.exports[index];
            code->variable_types.insert({variable.uid.value, types[index]});
            declare_local
            (
                variable.name,
                Local{LocalKind::let_variable, types[index], variable.name_offset, false, std::nullopt, std::nullopt},
                check_attributes(variable.attributes)
            );
        }
    }

    void
    on_expression_statement(const ExpressionStatement& x) override
    {
        check_unused_value(x.expression);
    }

    void
    check_unused_value(const std::shared_ptr<Expression>& expression)
    {
        const auto* last = expression.get();
        while(last->get_type() == ExpressionType::pipeline_expression)
        {
            last = static_cast<const PipelineExpression*>(last)->right.get();
        }

        if(last->get_type() == ExpressionType::safeaccess_expression)
        {
            // the value isn't used, so it doesn't matter if it is missing
            missing_allowed = last == expression.get() ? last : nullptr;
            last = &skip_to_rest(*last);
        }

        unused_value = last;
        check(*expression, std::nullopt);
        missing_allowed = nullptr;
        check_not_lost(*expression);
        unused_value = nullptr;

        if(last->get_type() != ExpressionType::call_expression && last->get_type() != ExpressionType::unnamedcall_expression)
        {
            reporter->error(expression->offset, "This does nothing, only calls can be used as statements");
        }
    }

    void
    on_if_statement(const IfStatement& x) override
    {
        check_convertible(*x.condition, type_from_kind(TypeKind::boolean));
        const auto outcome = find_outcome(*x.condition);
        state = outcome.when_true;
        check_statement(*x.then_branch);
        const auto after_then = std::exchange(state, outcome.when_false);
        if(x.else_branch)
        {
            check_statement(*x.else_branch);
        }
        state = join_states(after_then, state);
    }

    void
    on_assert_statement(const AssertStatement& x) override
    {
        const auto is_check = x.kind != AssertKind::assert;
        if(is_check && is_in_test() == false)
        {
            reporter->error(x.offset, fmt::format("{} can only be used in a #test, use #assert in other code", x.kind == AssertKind::check ? "#check" : "#check_false"));
        }
        check_convertible(*x.condition, type_from_kind(TypeKind::boolean));
        const auto outcome = find_outcome(*x.condition);
        if(x.message)
        {
            // only evaluated if it is wrong, for a #assert that is right before the program stops
            state = x.kind == AssertKind::check_false ? outcome.when_true : outcome.when_false;
            check_convertible(*x.message, type_from_kind(TypeKind::string));
        }
        // a test continues after a #check, so then nothing is known
        if(is_check) { state = x.message ? join_states(state, x.kind == AssertKind::check_false ? outcome.when_false : outcome.when_true) : join_states(outcome.when_true, outcome.when_false); }
        else { state = outcome.when_true; }
    }

    void
    on_while_statement(const WhileStatement& x) override
    {
        forget_changes(x);
        const auto before = state;
        check_convertible(*x.condition, type_from_kind(TypeKind::boolean));
        const auto outcome = find_outcome(*x.condition);
        state = outcome.when_true;
        const auto after_break = check_loop_body(*x.body, scopes.size(), std::nullopt);
        check_moved_in_loop(before);
        state = join_states(outcome.when_false, after_break);
    }

    /// Something that is moved can't be moved again the next time
    void
    check_moved_in_loop(const State& before)
    {
        for(const auto& [path, moved]: state.moved)
        {
            if(state.is_unreachable == false && before.is_moved(path) == false && find_local(path[0]) != nullptr)
            {
                reporter->error
                (
                    moved.offset, fmt::format("'{}' is moved in a loop, so it needs a new value before the loop continues", state_path_to_string(path))
                );
            }
        }
    }

    void
    on_for_statement(const ForStatement& x) override
    {
        scopes.emplace_back();
        if(x.initializer)
        {
            check_statement(*x.initializer);
        }

        // the initializer isn't a part of the loop
        if(x.condition) { forget_changes(*x.condition); }
        if(x.step) { forget_changes(*x.step); }
        forget_changes(*x.body);
        const auto before = state;
        auto after = state;
        after.is_unreachable = true;
        if(x.condition)
        {
            check_convertible(*x.condition, type_from_kind(TypeKind::boolean));
            auto outcome = find_outcome(*x.condition);
            state = std::move(outcome.when_true);
            after = std::move(outcome.when_false);
        }
        const auto after_break = check_loop_body(*x.body, scopes.size(), std::nullopt);
        if(x.step)
        {
            check_statement(*x.step);
        }
        check_moved_in_loop(before);
        state = join_states(after, after_break);
        check_nothing_is_lost(scopes.size() - 1, nullptr);
        scopes.pop_back();
    }

    void
    on_foreach_statement(const ForEachStatement& x) override
    {
        const auto type = check(*x.container, std::nullopt);
        auto info = LoopInfo{nullptr, false, false};
        const auto is_collection = type.kind == TypeKind::structure && type.structure->collection.has_value();
        if(is_collection || find_loop_functions(*x.container, type, &info))
        {
            info.structure = type.structure;
        }
        const auto* structure = info.structure;
        if(is_collection && structure->collection->error)
        {
            mark_as_dependent(*x.container);
        }

        const auto place = find_place(skip_casts(*x.container));
        info.is_owning = is_collection && type.is_owner() && place.has_value() == false;
        if(structure != nullptr && is_collection == false)
        {
            // get makes a new value, so nothing can be moved from the struct
            check_not_lost(*x.container);
        }
        if(info.next != nullptr)
        {
            // next changes a copy, so the same struct can be used in many loops
            if(place && type.is_owner())
            {
                reporter->error(x.container->offset, fmt::format("The loop uses a copy of '{}', and it can't be copied since it could own something", source_of(*x.container)));
            }
        }
        else if(structure != nullptr && place)
        {
            info.is_reference = check_not_changed_in_loop(x, type, *place);
        }

        // the first is the key if there is one
        std::vector<Type> types;
        if(structure != nullptr && structure->kind == StructKind::dictionary) { types.emplace_back(structure->collection->key); }
        if(structure != nullptr) { types.emplace_back(is_collection ? structure->collection->value : info.value); }
        if(structure != nullptr && types.size() != x.variables.size())
        {
            reporter->error
            (
                x.variables[0].offset,
                x.variables[0].name.starts_with('(') ? fmt::format("#generate needs a single value, but {} has both keys and values", type.to_string()) :
                structure->kind == StructKind::dictionary
                    ? fmt::format("Expected a key and a value after each but got {} name(s), use _ for the ones that aren't needed", x.variables.size())
                    : fmt::format("{} only has values, but got {} names after each", is_collection ? "A #array" : type.to_string(), x.variables.size())
            );
        }

        const auto is_generate = x.variables[0].name.starts_with('(');
        if(is_generate && types.size() == 1 && report_not_stored(x.container->offset, types[0]))
        {
            code->loops.insert({x.uid.value, info});
            return;
        }

        forget_changes(*x.body);
        const auto before = state;
        scopes.emplace_back();
        for(std::size_t index = 0; index < x.variables.size(); index += 1)
        {
            const auto& variable = x.variables[index];
            const auto variable_type = index < types.size() ? types[index] : Type{};
            const auto is_owner = (info.is_owning || is_collection == false) && variable_type.is_owner();
            if(variable.name == ignored_name)
            {
                if(is_owner)
                {
                    reporter->error(variable.offset, fmt::format("{} could own something that would be lost, give it a name and move or free it", variable_type.to_string()));
                }
                continue;
            }
            const auto kind = is_owner ? LocalKind::let_variable : LocalKind::loop_value;
            declare_local(variable.name, Local{kind, variable_type, variable.offset, false, std::nullopt, std::nullopt}, false);
        }
        const auto after_break = check_loop_body(*x.body, scopes.size() - 1, info.is_owning ? std::optional{x.container->offset} : std::nullopt);
        scopes.pop_back();
        check_moved_in_loop(before);
        state = join_states(before, after_break);
        code->loops.insert({x.uid.value, info});
    }

    /// The functions used to loop over a struct that isn't a #array or #dictionary. Returns false, and reports a error, if they can't be used.
    bool
    find_loop_functions(const Expression& container, const Type& type, LoopInfo* info)
    {
        if(type.is_error())
        {
            return false;
        }

        std::vector<TraitProblem> problems;
        const auto int_type = type_from_kind(TypeKind::i64);
        const auto find = [&](const Type& owner, const std::string& name, const std::string& signature, std::size_t parameters) -> const FunctionInfo*
        {
            const auto methods = find_methods(*owner.structure, name);
            const auto found = std::find_if(methods.begin(), methods.end(), [&](const FoundFunction& x)
            {
                return signature_to_string(*x.member->declaration) == signature;
            });
            if(found == methods.end())
            {
                problems.emplace_back(TraitProblem{container.offset, fmt::format("there is no func '{}' in {}", signature, owner.to_string())});
                return nullptr;
            }
            const auto* function = get_function(*found);
            if(function == nullptr)
            {
                return nullptr;
            }
            const auto& offset = function->declaration->offset;
            if(function->declaration->kind != FunctionKind::func && name != "next")
            {
                problems.emplace_back(TraitProblem{offset, fmt::format("'{}' needs to be a func", signature)});
            }
            if(parameters > 0 && function->parameters[1].type.is_error() == false && function->parameters[1].type != int_type)
            {
                problems.emplace_back(TraitProblem{offset, fmt::format("'{}' needs to have {} as the type of '{}'", signature, int_type.to_string(), function->parameters[1].name)});
            }
            const auto needs_hint = std::any_of(function->hints.begin(), function->hints.end(), [](const ResolvedHint& x) { return x.declaration->kind == HintKind::require; });
            if(needs_hint && info->has_value == nullptr)
            {
                problems.emplace_back(TraitProblem{offset, fmt::format("'{}' can't have #imply_require", signature)});
            }
            return function;
        };

        if(type.kind == TypeKind::structure)
        {
            if(find_methods(*type.structure, "size").empty() && find_methods(*type.structure, "next").empty() == false)
            {
                info->next = find(type, "next", "next()", 0);
            }
            else
            {
                info->size = find(type, "size", "size()", 0);
                info->get = find(type, "get", "get(_:)", 1);
            }
        }
        if(info->next != nullptr)
        {
            const auto item = find_return_type(info->next, container.offset);
            if(item.is_nullable())
            {
                info->value = make_pointer(item.pointer->type, item.pointer->is_owning, false);
            }
            else if(item.kind == TypeKind::structure && is_nullish(*item.structure))
            {
                info->has_value = find(item, "has_value", "has_value()", 0);
                info->get = find(item, "get", "get()", 0);
                if(item.is_owner())
                {
                    problems.emplace_back(TraitProblem{info->next->declaration->offset, fmt::format("'next()' returns {}, that could own something that would be lost", item.to_string())});
                }
            }
            else if(item.is_error() == false)
            {
                problems.emplace_back(TraitProblem
                {
                    info->next->declaration->offset,
                    fmt::format("'next()' needs to return a pointer that can be null or a struct with the trait {}, but it returns {}", nullish_trait_name, item.kind == TypeKind::nothing ? "nothing" : item.to_string())
                });
            }
        }
        if(info->size != nullptr)
        {
            const auto size_type = find_return_type(info->size, container.offset);
            if(size_type.is_error() == false && size_type != int_type)
            {
                problems.emplace_back(TraitProblem{info->size->declaration->offset, fmt::format("'size()' needs to return {}", int_type.to_string())});
            }
        }
        if(info->has_value != nullptr)
        {
            const auto test_type = find_return_type(info->has_value, container.offset);
            if(test_type.is_error() == false && test_type.kind != TypeKind::boolean)
            {
                problems.emplace_back(TraitProblem{info->has_value->declaration->offset, "'has_value()' needs to return bool"});
            }
        }
        if(info->get != nullptr)
        {
            info->value = find_return_type(info->get, container.offset);
            if(info->value.kind == TypeKind::nothing)
            {
                problems.emplace_back(TraitProblem{info->get->declaration->offset, fmt::format("'{}' needs to return a value", info->next != nullptr ? "get()" : "get(_:)")});
            }
        }

        if((info->next == nullptr && (info->size == nullptr || info->get == nullptr)) || problems.empty() == false)
        {
            report_wrong_type(container, type, "a #array, #dictionary or struct with next, or with size and get");
            for(const auto& problem: problems)
            {
                reporter->note(problem.offset, problem.message);
            }
            explain_placeholder(type, container.offset);
            if(type.kind == TypeKind::pointer && type.pointer->type.kind == TypeKind::structure && type.pointer->type.is_interface() == false)
            {
                reporter->note(container.offset, fmt::format("write *{} to use what it points to", source_of(container)));
            }
            return false;
        }

        for(const auto* function: {info->size, info->next, info->has_value, info->get})
        {
            if(function == nullptr)
            {
                continue;
            }
            if(function->parameters[0].needs_empty)
            {
                check_owns_nothing(container, function->parameters[0].type, function->declaration->name);
            }
            if(current_function != nullptr)
            {
                add_call(function, container.offset);
            }
        }
        return true;
    }

    /// Returns true if the loop can use the container directly, and false if it needs a copy.
    bool
    check_not_changed_in_loop(const ForEachStatement& x, const Type& type, const Place& place)
    {
        const auto path = to_state_path(place);
        std::vector<StatePath> written;
        auto* const old_paths = std::exchange(written_paths, &written);
        forget_changes(*x.body);
        written_paths = old_paths;

        const auto is_changed = is_any_overlapping(written, path);
        const auto could_be_changed = is_from_view(path)
            && std::any_of(written.begin(), written.end(), [this](const StatePath& other) { return is_on_heap(other); });
        if(is_changed == false && could_be_changed == false)
        {
            return true;
        }
        if(is_changed == false && type.is_owner() == false)
        {
            // it isn't visible in the code that it could be the same thing
            return false;
        }

        const auto source = source_of(*x.container);
        reporter->error(x.container->offset, fmt::format("'{}' {} changed in the loop, so it can't be looped over", source, is_changed ? "is" : "could be"));
        reporter->note
        (
            x.container->offset,
            type.is_owner() && (is_from_view(path) || type.structure->collection.has_value() == false) ? "loop over the index instead" :
            type.is_owner() ? fmt::format("loop over the index instead, or write move {} to own the values", source) : "store a copy in a variable and loop over that"
        );
        return true;
    }

    /// The value in a statement can be a switch that sometimes returns instead. In other places that would skip something that already is evaluated.
    void
    allow_return(const Expression& value)
    {
        return_allowed = &skip_grouping(value);
    }

    Type
    on_switch_expression(const SwitchExpression& x) override
    {
        auto values = CaseValues{std::nullopt, expected_type};
        if(cast_value != &x) { values.expected = expected_type; }
        if(x.type) { values.expected = resolve_type(*x.type); }
        values.is_generate = is_generate(x);
        if(find_switch_with_return(x) != nullptr && return_allowed != &x)
        {
            reporter->error(x.offset, "A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first");
        }

        const auto errors = reporter->errors;
        case_values.emplace_back(std::move(values));
        on_switch_statement(*x.body);
        const auto found = std::move(case_values.back());
        case_values.pop_back();

        if(found.expected) { return *found.expected; }
        if(found.type.is_error() && found.has_error == false && (x.body->cases.empty() == false || reporter->errors == errors))
        {
            reporter->error(x.offset, x.body->cases.empty() ? "This switch has no value, there are no cases" : "This switch has no value, all of the cases return");
        }
        return found.type;
    }

    void
    on_casevalue_statement(const CaseValueStatement& x) override
    {
        allow_return(*x.value);
        check_case_value(*x.value);

        // the rest is the same as for a break
        auto& loop = loops.back();
        check_nothing_is_lost(loop.first_scope, &x);
        loop.after_break = join_states(loop.after_break, state);
        state.is_unreachable = true;
    }

    /// All values need the same type
    void
    check_case_value(const Expression& value)
    {
        const auto expected = case_values.back().expected;
        const auto known = case_values.back().type;
        if(expected)
        {
            check_stored(value, *expected);
        }
        else if(known.is_error())
        {
            auto type = check(value, case_values.back().suggested);
            if(type.is_error() && case_values.back().suggested.has_value() == false && skip_grouping(value).get_type() == ExpressionType::variantname_expression)
            {
                reporter->note(value.offset, "or write the type after the switch: switch : Type {");
            }
            if(type.kind == TypeKind::nothing)
            {
                reporter->error(value.offset, "This doesn't return a value");
                type = {};
            }
            check_not_copied(value);
            auto& values = case_values.back();
            values.type = type;
            values.has_error = values.has_error || type.is_error();
            if(type.is_error() == false) { values.decided_by = value.offset; }
        }
        else
        {
            const auto errors = reporter->errors;
            check_stored(value, known);
            const auto type = code->expression_types.at(value.uid.value);
            if(reporter->errors > errors && type.is_error() == false && type != known)
            {
                reporter->note(*case_values.back().decided_by, case_values.back().is_generate
                    ? "the type is from this value, specify the type of the variable if it is wrong"
                    : "the type is from this value, write another one after the switch if it is wrong: switch : Type {");
            }
        }
    }

    void
    on_return_statement(const ReturnStatement& x) override
    {
        if(current_function == nullptr)
        {
            // in a const, and already reported
            state.is_unreachable = true;
            return;
        }
        if(x.value) { allow_return(*x.value); }
        check_return(x);
        if(x.value)
        {
            check_result_hints(*x.value);
        }
        check_after_hints(x.offset, x.value.get());
        check_nothing_is_lost(0, &x);
        const auto owning = std::find_if(loops.rbegin(), loops.rend(), [](const Loop& loop) { return loop.owning.has_value(); });
        if(owning != loops.rend())
        {
            check_loop_is_not_lost(*owning, x);
        }
        state.is_unreachable = true;
    }

    /// Called when a loop is left before it is done
    void
    check_loop_is_not_lost(const Loop& loop, const Statement& exit)
    {
        if(loop.owning && state.is_unreachable == false)
        {
            report_ownership(exit.offset, fmt::format("The values that are left in the loop would be lost {}", explain_exit(&exit)), *loop.owning, "moved here");
        }
    }

    void
    on_break_statement(const BreakStatement& x) override
    {
        if(loops.empty())
        {
            reporter->error(x.offset, "There is no loop or switch to break out of");
        }
        else
        {
            auto& loop = loops.back();
            check_nothing_is_lost(loop.first_scope, &x);
            check_loop_is_not_lost(loop, x);
            loop.after_break = join_states(loop.after_break, state);
        }
        state.is_unreachable = true;
    }

    void
    on_continue_statement(const ContinueStatement& x) override
    {
        const auto loop = std::find_if(loops.rbegin(), loops.rend(), [](const Loop& other) { return other.switch_values.has_value() == false; });
        if(loop == loops.rend())
        {
            reporter->error(x.offset, "There is no loop to continue");
        }
        else
        {
            check_nothing_is_lost(loop->first_scope, &x);
            loop->after_continue = join_states(loop->after_continue, state);
        }
        state.is_unreachable = true;
    }

    /// Checks the body with the current state. After it, the state is the one at the end of the body or at a continue,
    /// and the returned state is the one at a break.
    State
    check_loop_body(const Statement& body, std::size_t first_scope, const std::optional<Offset>& owning)
    {
        State never;
        never.is_unreachable = true;
        loops.emplace_back(Loop{first_scope, owning, never, never});
        check_statement(body);
        // what is declared in the loop doesn't exist after it
        check_nothing_is_lost(first_scope, nullptr);
        const auto loop = std::move(loops.back());
        loops.pop_back();
        state = join_states(state, loop.after_continue);
        return loop.after_break;
    }

    void
    check_return(const ReturnStatement& x)
    {
        if(is_return_inferred(*current_function))
        {
            check_auto_return(x);
            return;
        }

        const auto& expected = current_function->return_type;
        const auto& name = current_function->declaration->name;

        if(x.value == nullptr)
        {
            if(expected.kind != TypeKind::nothing)
            {
                reporter->error(x.offset, fmt::format("'{}' needs to return {}", name, expected.to_string()));
            }
        }
        else if(expected.kind == TypeKind::nothing && current_function->declaration->is_single_value)
        {
            check_unused_value(x.value);
        }
        else if(expected.kind == TypeKind::nothing)
        {
            check(*x.value, std::nullopt);
            reporter->error(x.value->offset, current_function->declaration->test_name
                ? "A #test or #example can't return a value"
                : fmt::format("'{}' has no return type, so it can't return a value", name));
        }
        else
        {
            check_stored(*x.value, expected);
        }
    }

    /// The first return decides the type, and the others need to have exactly the same.
    void
    check_auto_return(const ReturnStatement& x)
    {
        const auto& offset = x.value ? x.value->offset : x.offset;
        const auto is_known = auto_return.type.is_error() == false;

        auto type = type_from_kind(TypeKind::nothing);
        if(x.value)
        {
            // literals can use the type from the first return
            type = check(*x.value, is_known ? std::optional{auto_return.type} : std::nullopt);
            if(type.kind == TypeKind::nothing && current_function->declaration->is_single_value == false)
            {
                reporter->error(offset, "This doesn't return a value");
                type = {};
            }
            const auto place = type.is_owner() && type.kind == TypeKind::pointer ? find_place(skip_casts(*x.value)) : std::nullopt;
            if(place && (place->root->kind == LocalKind::pipeline_value && place->path.empty()) == false)
            {
                // it isn't moved, so this is only a pointer to what it points to
                type = make_pointer(type.pointer->type, false, type.is_nullable());
                code->decays.insert({x.value->uid.value, type});
            }
            check_not_copied(*x.value);
        }

        if(type.is_error())
        {
            auto_return.has_error = true;
        }
        else if(auto_return.type.is_error())
        {
            // could be known now even if it wasn't before the value was checked
            auto_return.type = type;
            auto_return.offset = offset;
        }
        else if(type != auto_return.type)
        {
            reporter->error
            (
                offset,
                fmt::format("All returns in '{}' need the same type, expected {} but found {}",
                    current_function->declaration->name, auto_return.type.to_string(), type.to_string())
            );
            reporter->note(*auto_return.offset, "the type is from this return");
            explain_similar_types(type, auto_return.type);
        }
    }

    void
    on_var_statement(const VarStatement& x) override
    {
        if(x.kind != VariableKind::const_variable) { allow_return(*x.initializer); }
        auto type = check_initializer(x);
        if(x.name.starts_with('('))
        {
            // from `let (a, b) = value`
            const auto count = static_cast<std::size_t>(std::count(x.name.begin(), x.name.end(), ',')) + 1;
            const auto is_tuple = type.kind == TypeKind::structure && type.structure->is_tuple;
            if(type.is_error() == false && (is_tuple == false || type.structure->fields.size() != count))
            {
                reporter->error(x.name_offset, fmt::format("Expected a tuple with {} values but found {}", count, type.to_string()));
                if(is_tuple) { reporter->note(x.name_offset, "use _ for the values that aren't needed"); }
                type = {};
            }
        }
        const auto kind =
            x.kind == VariableKind::var_variable ? LocalKind::var_variable :
            x.kind == VariableKind::let_variable ? LocalKind::let_variable :
            LocalKind::const_variable;

        code->variable_types.insert({x.uid.value, type});
        auto local = Local{kind, type, x.name_offset, kind == LocalKind::var_variable, std::nullopt, std::nullopt};
        if(kind == LocalKind::const_variable)
        {
            local.value = evaluate_constant(*x.initializer);
        }
        declare_local(x.name, local, check_attributes(x.attributes));
        assign_state({x.name}, x.initializer.get());
    }

    void
    on_assign_statement(const AssignStatement& x) override
    {
        // `a[i] += value` is `a.set(i, a[i] + value)`, and then it isn't all of the value
        if(x.set == nullptr || x.op == TokenType::EQUAL) { allow_return(*x.value); }
        if(is_ignored(x))
        {
            if(check(*x.value, std::nullopt).kind == TypeKind::nothing)
            {
                reporter->error(x.value->offset, "This doesn't return a value, so there is nothing to ignore");
            }
            check_not_lost(*x.value);
            return;
        }

        if(x.set != nullptr)
        {
            check_index_assign(x);
            return;
        }

        add_changed(*x.target);

        // assigning to a local variable isn't a use, but a mut parameter is visible to the caller
        const auto place = find_place(*x.target);
        const auto usage = place && place->root->kind != LocalKind::parameter ? place->root->usage : std::nullopt;
        const auto was_used = usage && usages[*usage].is_used;

        const auto is_replaced = x.op == TokenType::EQUAL;
        const auto* const old_assigned_target = std::exchange(assigned_target, is_replaced ? &skip_grouping(*x.target) : nullptr);
        const auto type = check(*x.target, std::nullopt);
        assigned_target = old_assigned_target;
        check_mutable(*x.target, "change");

        if(usage)
        {
            usages[*usage].is_used = was_used;
            usages[*usage].is_assigned = true;
        }

        if(x.op == TokenType::EQUAL)
        {
            check_stored(*x.value, type);
            check_variants_are_same(*x.target, true);
            check_can_be_replaced(*x.target, type);
            const auto& value = skip_grouping(*x.value);
            if(value.get_type() == ExpressionType::move_expression && place)
            {
                const auto moved = find_place(*static_cast<const MoveExpression&>(value).value);
                if(moved && to_state_path(*moved) == to_state_path(*place))
                {
                    reporter->error(x.value->offset, fmt::format("'{}' is moved to itself", state_path_to_string(to_state_path(*moved))));
                }
            }
            if(const auto changed = find_place(*x.target))
            {
                if(is_on_heap(to_state_path(*changed)))
                {
                    state.forget_views();
                }
                assign_state(to_state_path(*changed), x.value.get());
            }
            return;
        }

        const auto op = [&]()
        {
            switch(x.op)
            {
            case TokenType::PLUSEQ: return TokenType::PLUS;
            case TokenType::MINUSEQ: return TokenType::MINUS;
            case TokenType::STAREQ: return TokenType::STAR;
            case TokenType::SLASHEQ: return TokenType::SLASH;
            case TokenType::DOT_SLASHEQ: return TokenType::DOT_SLASH;
            case TokenType::PERCENTEQ: return TokenType::PERCENT;
            case TokenType::BAREQ: return TokenType::BAR;
            case TokenType::AMPERSANDEQ: return TokenType::AMPERSAND;
            case TokenType::CARETEQ: return TokenType::CARET;
            default: assert(false && "unhandled assignment"); return TokenType::PLUS;
            }
        }();
        const auto is_dividing_int = op == TokenType::SLASH && type.is_int();
        if(is_dividing_int)
        {
            reporter->error(x.target->offset, fmt::format("'/=' can't be used with {}, since '/' always returns a float", type.to_string()));
            reporter->note(x.target->offset, "use './=' to divide ints");
        }
        if(is_dividing_int == false && check_operator(op, x.target->offset, type, std::nullopt).is_error() == false)
        {
            // the range is checked after the calculation
            parts_of_calculations.insert(&skip_grouping(*x.value));
            const auto is_scaled = type.is_fixed() && (op == TokenType::STAR || op == TokenType::SLASH);
            const auto expected = is_scaled ? find_factor_type(*x.value, type) : type;
            const auto found = check(*x.value, expected);
            if(is_scaled == false || is_regular_int(found) == false) { convert(*x.value, found, type); }
            check_variants_are_same(*x.target);
        }
        else
        {
            check(*x.value, type.is_error() ? std::nullopt : std::optional{type});
        }
    }

    void
    on_nullishassign_statement(const NullishAssignStatement& x) override
    {
        const auto errors = reporter->errors;
        const auto* root = &skip_grouping(*x.target);
        while(root->get_type() == ExpressionType::getproperty_expression || root->get_type() == ExpressionType::dereference_expression)
        {
            root = &skip_grouping(root->get_type() == ExpressionType::getproperty_expression
                ? *static_cast<const GetPropertyExpression*>(root)->object
                : *static_cast<const DereferenceExpression*>(root)->value);
        }
        if(root->get_type() == ExpressionType::index_expression)
        {
            // the target is used twice, and the index could change something
            reporter->error(x.op_offset, "'??=' can't be used with [], check the value and then set it");
        }
        add_changed(*x.target);
        const auto type = check(*x.target, std::nullopt);
        const auto kind = type.is_error() || reporter->errors > errors ? std::nullopt : find_nullish_test(*x.target, type, x.op_offset, "??=");
        const auto has_set = [&]()
        {
            const auto found = find_methods(*type.structure, "set");
            return std::any_of(found.begin(), found.end(), [](const FoundFunction& function)
            {
                const auto& parameters = function.member->declaration->parameters;
                return parameters.size() == 1 && parameters[0].argument_name.empty();
            });
        };
        if(kind == NullishTest::structure && has_set() == false)
        {
            reporter->error(x.op_offset, fmt::format("To use '??=', {} needs to have a proc mut set(_:)", type.to_string()));
        }
        if(kind.has_value() == false || reporter->errors > errors)
        {
            check(*x.value, std::nullopt);
            return;
        }
        if(kind == NullishTest::structure)
        {
            code->struct_assigns.insert(x.uid.value);
        }
        check_statement(kind == NullishTest::structure ? *x.for_struct : *x.for_pointer);
    }

    /// The name in a case that is only a name, without what is added to it in a macro. It could be a variant or a enum value.
    static std::optional<std::string>
    find_name_in_case(const Expression& expression)
    {
        const auto& x = skip_grouping(expression);
        if(x.get_type() == ExpressionType::variantname_expression) { return static_cast<const VariantNameExpression&>(x).name; }
        if(x.get_type() != ExpressionType::variable_expression) { return std::nullopt; }
        const auto& name = static_cast<const VariableExpression&>(x).name;
        return name.substr(0, name.find(macro_name_separator));
    }

    /// Returns the index of the variant
    std::optional<std::size_t>
    check_variant_in_case(const SwitchLabel& label, const Type& type)
    {
        auto name = find_name_in_case(*label.value);
        tell_expected(label.value->offset, type);
        if(const auto& x = skip_grouping(*label.value); x.get_type() == ExpressionType::getproperty_expression)
        {
            const auto& property = static_cast<const GetPropertyExpression&>(x);
            const auto* const generic = find_generic_before_dot(*property.object);
            const auto scope = generic == nullptr ? find_type_before_dot(*property.object) : std::nullopt;
            if(scope && scope->is_error())
            {
                mark_as_dependent(x);
                return std::nullopt;
            }
            if(scope && scope->underlying() != type.underlying())
            {
                reporter->error(property.object->offset, fmt::format("This is a switch over {}, not {}", type.to_string(), scope->to_string()));
                return std::nullopt;
            }
            if(scope || generic != nullptr) { name = property.name; }
        }
        if(name.has_value() == false)
        {
            reporter->error(label.offset, fmt::format("Expected the name of a variant in {}, use #case for a condition", type.to_string()));
            return std::nullopt;
        }
        const auto variant = type.onion->find_variant(*name);
        if(variant.has_value() == false)
        {
            reporter->error(label.offset, fmt::format("There is no variant named '{}' in '{}'", *name, type.onion->name));
        }
        else { tell_name(*name, label.value->offset, type.onion->variants[*variant]->offset, skip_grouping(*label.value).get_type() != ExpressionType::variable_expression); }
        return variant;
    }

    /// The value of `A | B`, or nullopt if it isn't only names of values in the bitset.
    std::optional<Integer>
    find_bits(const Expression& expression, const EnumInfo& bitset)
    {
        const auto& x = skip_grouping(expression);
        if(const auto name = find_name_in_case(x))
        {
            const auto* value = bitset.find_value(*name);
            if(value != nullptr) { tell_name(*name, x.offset, value->offset, x.get_type() == ExpressionType::variantname_expression); }
            return value != nullptr ? std::optional{value->value} : std::nullopt;
        }
        if(x.get_type() != ExpressionType::binary_expression)
        {
            return std::nullopt;
        }
        const auto& binary = static_cast<const BinaryExpression&>(x);
        const auto left = is_bit_operator(binary.op) ? find_bits(*binary.left, bitset) : std::nullopt;
        const auto right = left ? find_bits(*binary.right, bitset) : std::nullopt;
        return right ? calculate(binary.op, *left, *right) : std::nullopt;
    }

    std::optional<ConstantValue>
    check_value_in_case(const SwitchLabel& label, const Type& type)
    {
        if(type.is_bitset())
        {
            if(const auto bits = find_bits(*label.value, *type.enumeration)) { return *bits; }
        }
        const auto& value = skip_grouping(*label.value);
        const auto name = find_name_in_case(value);
        tell_expected(label.value->offset, type);
        if(type.kind == TypeKind::enumeration && name)
        {
            if(const auto* found = type.enumeration->find_value(*name))
            {
                tell_name(*name, value.offset, found->offset, value.get_type() == ExpressionType::variantname_expression);
                return found->value;
            }
            // it could also be a const
            if(value.get_type() == ExpressionType::variantname_expression || find_value_type(static_cast<const VariableExpression&>(value).name).has_value() == false)
            {
                reporter->error(label.offset, fmt::format("There is no value named '{}' in {}", *name, type.to_string()));
                return std::nullopt;
            }
        }

        const auto errors = reporter->errors;
        check_convertible(*label.value, type);
        if(reporter->errors > errors || code->expression_types.at(label.value->uid.value).is_error())
        {
            return std::nullopt;
        }
        auto ret = evaluate_constant(*label.value);
        if(ret.has_value() == false)
        {
            reporter->error(label.offset, fmt::format("The value of a case needs to be known while compiling, use #case $ == {} instead", source_of(*label.value)));
        }
        return ret;
    }

    /// The type of a variable or const, or nullopt if there is none with the name.
    std::optional<Type>
    find_value_type(const std::string& name)
    {
        if(const auto* local = find_local(name)) { return local->type; }
        const auto* constant = find_symbol<ConstInfo>(name);
        return constant != nullptr ? std::optional{constant->type} : std::nullopt;
    }

    /// Returns false if only conditions can be used with the type
    static bool
    can_have_cases(const Type& type)
    {
        return type.is_error() || type.kind == TypeKind::onion || type.kind == TypeKind::enumeration || type.kind == TypeKind::boolean
            || type.is_int() || type.kind == TypeKind::string;
    }

    /// Returns false if there can't be a case for the type
    bool
    check_switch_subject(const SwitchStatement& x, const Type& type, bool has_condition, bool has_value)
    {
        const auto& subject = *x.subject;
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(subject.offset, "This doesn't return a value");
            return false;
        }
        if(has_value && can_have_cases(type) == false)
        {
            report_wrong_type(subject, type, "a union, enum, bool, int or string");
            if(type.kind == TypeKind::pointer && can_have_cases(type.pointer->type))
            {
                reporter->note(subject.offset, fmt::format("write *{} to use what it points to", source_of(subject)));
            }
            else
            {
                reporter->note(subject.offset, "other types can only be used with #case, like in #case $ == value:");
            }
        }
        if(has_condition && type.is_owner())
        {
            reporter->error(subject.offset, fmt::format("A switch with #case makes a copy of the value, but {} could own something", type.to_string()));
        }
        check_not_lost(subject);
        if(type.kind == TypeKind::onion && type.onion->variants.empty())
        {
            mark_as_dependent(subject);
        }
        return has_value == false || can_have_cases(type);
    }

    /// Reports the values that there is no case for
    void
    check_all_values(const SwitchStatement& x, const Type& type, const std::set<std::size_t>& variants, const std::vector<ConstantValue>& tested, bool has_condition)
    {
        const auto report = [&](const std::string& name)
        {
            reporter->error(x.offset, fmt::format("The switch has no case for '{}'", name));
        };
        const auto is_tested = [&tested](const ConstantValue& value) { return std::find(tested.begin(), tested.end(), value) != tested.end(); };

        if(type.is_error())
        {
            return;
        }
        if(type.kind == TypeKind::onion)
        {
            for(std::size_t index = 0; index < type.onion->variants.size(); index += 1)
            {
                if(variants.contains(index) == false) { report(type.onion->variants[index]->name); }
            }
        }
        else if(type.kind == TypeKind::boolean)
        {
            for(const auto value: {true, false})
            {
                if(is_tested(value) == false) { report(value ? "true" : "false"); }
            }
        }
        else if(type.kind == TypeKind::enumeration && type.is_bitset() == false)
        {
            for(const auto& value: type.enumeration->values)
            {
                if(is_tested(value.value) == false && type.enumeration->find_first(value.value) == &value) { report(value.name); }
            }
        }
        else
        {
            reporter->error
            (
                x.offset,
                has_condition ? "A switch with #case needs a default, since it isn't known if one of the conditions always is true" :
                fmt::format("A switch over {} needs a default, since there could be other values", type.to_string())
            );
        }
    }

    void
    on_switch_statement(const SwitchStatement& x) override
    {
        const auto has_label = [&x](SwitchLabelKind kind)
        {
            return std::any_of(x.cases.begin(), x.cases.end(), [kind](const SwitchCase& c) { return c.has_label(kind); });
        };
        const auto has_condition = has_label(SwitchLabelKind::condition);
        const auto has_default = has_label(SwitchLabelKind::fallback);

        const auto type = check(*x.subject, std::nullopt);
        const auto is_ok = check_switch_subject(x, type, has_condition, has_label(SwitchLabelKind::value));
        const auto subject_outcome = type.kind == TypeKind::boolean ? std::optional{find_outcome(*x.subject)} : std::nullopt;

        // The subject can be narrowed if it is a variable, otherwise a case needs a binding to use the value.
        // A condition could change the variable, and then it isn't the value that the cases are about.
        std::optional<Local> subject;
        std::string subject_name;
        if(x.subject->get_type() == ExpressionType::variable_expression && has_condition == false && (type.kind == TypeKind::onion || type.is_error()))
        {
            subject_name = static_cast<const VariableExpression&>(*x.subject).name;
            if(const auto* local = find_local(subject_name))
            {
                subject = *local;
            }
            else
            {
                subject = Local{LocalKind::const_variable, type, x.subject->offset, false, std::nullopt, std::nullopt};
            }
        }
        const auto subject_place = type.kind == TypeKind::onion && has_condition == false ? find_place(*x.subject) : std::nullopt;

        auto info = SwitchInfo{next_switch_id++, next_pipeline_id++, {}};
        std::set<std::size_t> variants;
        std::vector<ConstantValue> tested;

        State never;
        never.is_unreachable = true;
        auto after = never;
        auto not_handled = state; // when none of the cases so far were used

        for(const auto& c: x.cases)
        {
            auto case_info = SwitchCaseInfo{{}, std::nullopt};
            auto at_start = never;
            auto variant_type = Type{};
            const auto is_last = &c == &x.cases.back();

            for(const auto& label: c.labels)
            {
                auto label_info = SwitchLabelInfo{};
                state = not_handled;
                if(label.kind == SwitchLabelKind::fallback)
                {
                    if(is_last == false || &label != &c.labels.back())
                    {
                        reporter->error(label.offset, "default needs to be last in the switch");
                    }
                    else if(c.has_label(SwitchLabelKind::condition))
                    {
                        reporter->error(label.offset, "default can't be together with a #case, the condition would make no difference");
                    }
                    at_start = join_states(at_start, state);
                }
                else if(label.kind == SwitchLabelKind::condition)
                {
                    pipelines.emplace_back(Pipeline{info.pipeline_id, type.kind == TypeKind::nothing ? Type{} : type, false, std::nullopt});
                    check_convertible(*label.value, type_from_kind(TypeKind::boolean));
                    pipelines.pop_back();
                    auto outcome = find_outcome(*label.value);
                    at_start = join_states(at_start, outcome.when_true);
                    not_handled = std::move(outcome.when_false);
                }
                else if(type.kind == TypeKind::onion)
                {
                    const auto variant = check_variant_in_case(label, type);
                    if(variant && variants.insert(*variant).second == false)
                    {
                        reporter->error(label.offset, fmt::format("There is already a case for '{}'", type.onion->variants[*variant]->name));
                    }
                    if(variant)
                    {
                        label_info.variant_index = *variant;
                        if(c.labels.size() == 1) { variant_type = type_from_struct(type.onion->variants[*variant]); }
                    }
                    if(variant && subject_place)
                    {
                        const auto path = to_state_path(*subject_place);
                        state.learn(path, *variant, type.onion->variants.size(), true);
                        not_handled.learn(path, *variant, type.onion->variants.size(), false);
                    }
                    at_start = join_states(at_start, state);
                }
                else
                {
                    if(label.binding && type.is_error() == false)
                    {
                        reporter->error(label.binding->offset, "Only variants in a union have something in them that can have a name");
                        reporter->note(label.offset, "to call a function, use #case");
                    }
                    else if(type.is_error() == false && can_have_cases(type))
                    {
                        label_info.value = check_value_in_case(label, type);
                    }
                    if(label_info.value && std::find(tested.begin(), tested.end(), *label_info.value) != tested.end())
                    {
                        reporter->error(label.offset, fmt::format("There is already a case for {}", source_of(*label.value)));
                    }
                    else if(label_info.value)
                    {
                        tested.emplace_back(*label_info.value);
                    }
                    const auto* const is_true = label_info.value ? std::get_if<bool>(&*label_info.value) : nullptr;
                    if(is_true != nullptr && subject_outcome && has_condition == false)
                    {
                        at_start = join_states(at_start, *is_true ? subject_outcome->when_true : subject_outcome->when_false);
                        not_handled = *is_true ? subject_outcome->when_false : subject_outcome->when_true;
                    }
                    else
                    {
                        at_start = join_states(at_start, state);
                    }
                }
                case_info.labels.emplace_back(std::move(label_info));
            }

            state = std::move(at_start);
            scopes.emplace_back();
            const auto binding = std::find_if(c.labels.begin(), c.labels.end(), [](const SwitchLabel& label) { return label.binding.has_value(); });
            if(binding != c.labels.end())
            {
                const auto& declared = *binding->binding;
                if(c.labels.size() > 1)
                {
                    reporter->error(declared.offset, "The value can only have a name if there is one case before the code, since it could be any of the variants");
                }
                else if(declared.name != ignored_name && variant_type.is_owner())
                {
                    reporter->error(declared.offset, fmt::format("'{}' would be a copy, but {} could own something", declared.name, variant_type.to_string()));
                    reporter->note(declared.offset, fmt::format("write only case {}: and use the value in the switch", source_of(*binding->value)));
                }
                if(type.kind == TypeKind::onion || find_local(declared.name) == nullptr) declare_local
                (
                    declared.name,
                    Local{LocalKind::case_binding, variant_type, declared.offset, false, std::nullopt, std::nullopt},
                    check_attributes(declared.attributes)
                );
            }
            else if(subject && c.labels.size() == 1 && c.labels[0].kind == SwitchLabelKind::value)
            {
                case_info.narrow_id = next_narrow_id++;
                auto narrowed = *subject;
                narrowed.type = variant_type;
                narrowed.narrow_id = case_info.narrow_id;
                scopes.back().insert({subject_name, narrowed});
            }

            const auto values = SwitchValues{type, c.has_label(SwitchLabelKind::fallback), has_condition, &tested};
            loops.emplace_back(Loop{scopes.size() - 1, std::nullopt, never, never, values});
            check_statements(c.body);
            check_nothing_is_lost(scopes.size() - 1, nullptr);
            const auto loop = std::move(loops.back());
            loops.pop_back();
            scopes.pop_back();

            if(always_leaves(c.body) == false)
            {
                reporter->error(c.labels.back().offset, "The case needs to end with a break, return or continue");
                if(is_last == false)
                {
                    reporter->note(c.labels.back().offset, "only a case without any code continues in the next one");
                }
            }
            info.cases.emplace_back(std::move(case_info));
            after = join_states(after, join_states(loop.after_break, state));
        }
        state = x.cases.empty() ? not_handled : after;

        if(has_default == false && is_ok)
        {
            check_all_values(x, type, variants, tested, has_condition);
        }
        code->switches.insert({x.uid.value, std::move(info)});
    }
};


// --------------------------------------------------------------------------------------------
// purity

/// Find the functions that are stored by something, they can't refer to variables.
void
check_kept_functions(const GenericState& generic_state, Reporter* reporter)
{
    // from a parameter to where the function is kept, and the function that does it
    using Parameter = std::pair<const FunctionInfo*, std::size_t>;
    std::map<Parameter, std::pair<Offset, const FunctionInfo*>> kept;
    const auto find_kept = [&kept](const FunctionInfo* function, std::size_t parameter) -> std::optional<std::pair<Offset, const FunctionInfo*>>
    {
        if(function->cpp_code) { return std::pair{function->declaration->offset, function}; }
        if(const auto& offset = function->parameters[parameter].kept) { return std::pair{*offset, function}; }
        const auto found = kept.find({function, parameter});
        return found != kept.end() ? std::optional{found->second} : std::nullopt;
    };
    for(auto has_changed = true; has_changed; )
    {
        has_changed = false;
        for(const auto& x: generic_state.passed_functions)
        {
            if(find_kept(x.from, x.from_parameter)) { continue; }
            if(const auto found = find_kept(x.to, x.to_parameter))
            {
                kept.insert({{x.from, x.from_parameter}, *found});
                has_changed = true;
            }
        }
    }

    for(const auto& x: generic_state.passed_references)
    {
        const auto found = find_kept(x.to, x.parameter);
        if(found.has_value() == false) { continue; }
        const auto message = fmt::format("'{}' could keep the function, so it can't refer to '{}'", function_to_string(*x.to), x.name);
        reporter->error(x.offset, message);
        reporter->note(found->first, found->second->cpp_code ? "it isn't known what the C++ code does with it" : "it is used for something else than calling it here");
        if(x.caller != nullptr && x.statement)
        {
            x.caller->code.failed_statements.try_emplace(*x.statement, describe_error(x.offset, message));
        }
    }
}


/// From a impure proc to what it calls, or null if it is implemented in C++
using ImpureProcs = std::unordered_map<const FunctionInfo*, const FunctionInfo*>;


bool
is_proc(const FunctionInfo& function)
{
    return function.declaration->kind == FunctionKind::proc;
}


ImpureProcs
find_impure_procs(const std::vector<const CheckedModule*>& modules)
{
    ImpureProcs impure;

    auto has_changed = true;
    while(has_changed)
    {
        has_changed = false;
        for(const auto* module: modules)
        {
            for(const auto& function: module->functions)
            {
                if(is_proc(*function) == false || impure.contains(function.get()))
                {
                    continue;
                }

                if(function->cpp_code && function->is_cpp_pure == false)
                {
                    impure.insert({function.get(), nullptr});
                    has_changed = true;
                    continue;
                }

                for(const auto& call: function->calls)
                {
                    if(impure.contains(call.callee))
                    {
                        impure.insert({function.get(), call.callee});
                        has_changed = true;
                        break;
                    }
                }
            }
        }
    }

    return impure;
}


/// A func can't call a proc that is implemented in C++, since that is the only way to reach the outside world.
void
check_purity(CheckedProgram& program, const ImpureProcs& impure, Reporter* reporter)
{
    for(const auto& module: program.modules)
    {
        for(const auto& function: module->functions)
        {
            if(is_proc(*function))
            {
                continue;
            }

            for(const auto& call: function->calls)
            {
                auto found = impure.find(call.callee);
                if(found == impure.end())
                {
                    continue;
                }

                const auto message = fmt::format
                (
                    "{} can't call {}, since it affects more than its arguments",
                    describe_function(*function), describe_function(*call.callee)
                );
                reporter->error(call.offset, message);
                if(call.statement)
                {
                    function->code.failed_statements.try_emplace(*call.statement, describe_error(call.offset, message));
                }
                while(found->second != nullptr)
                {
                    reporter->note
                    (
                        found->first->declaration->offset,
                        fmt::format("'{}' calls '{}'", function_to_string(*found->first), function_to_string(*found->second))
                    );
                    found = impure.find(found->second);
                }
            }
        }
    }
}


// --------------------------------------------------------------------------------------------
// unnamed calls

struct IgnoreErrors : ErrorHandler
{
    void on_errors(const Offset&, const std::vector<std::string>&) override {}
    void on_warnings(const Offset&, const std::vector<std::string>&) override {}
    void on_notes(const Offset&, const std::vector<std::string>&) override {}
};


/// Returns the number of errors
int
check_unnamed_calls
(
    const Program& program,
    const std::vector<std::unique_ptr<ModuleChecker>>& checkers,
    std::map<std::string, ModuleExports> exports_from_module,
    std::vector<const CheckedModule*> modules,
    const SuggestionOptions& options,
    GenericState* generic_state,
    ErrorHandler* error_handler
)
{
    // the program doesn't use these modules, so errors in them only mean that they can't be suggested
    IgnoreErrors ignore_errors;
    std::vector<std::unique_ptr<CheckedModule>> not_imported;
    std::vector<std::unique_ptr<Reporter>> reporters;
    std::vector<std::unique_ptr<ModuleChecker>> other_checkers; // others could use the generic types in them
    for(const auto& checker: checkers)
    {
        checker->is_done = true;
    }
    for(const auto& module: program.not_imported)
    {
        const auto has_imports = std::all_of(module->imports.begin(), module->imports.end(), [&](const ImportDeclaration& import)
        {
            return exports_from_module.contains(import.module_name);
        });
        if(has_imports == false || module->has_macro_errors)
        {
            continue;
        }

        auto checked = std::make_unique<CheckedModule>();
        checked->module = module;
        reporters.emplace_back(std::make_unique<Reporter>(Reporter{&ignore_errors}));
        other_checkers.emplace_back(std::make_unique<ModuleChecker>
        (
            reporters.back().get(), exports_from_module, checked.get(), false, options.narrow_pipelines, generic_state
        ));
        other_checkers.back()->is_only_for_suggestions = true;
        other_checkers.back()->run();
        if(reporters.back()->errors == 0)
        {
            exports_from_module.insert({module->name, other_checkers.back()->exports});
            modules.emplace_back(checked.get());
        }
        not_imported.emplace_back(std::move(checked));
    }

    auto area = SearchArea{modules, {}};
    for(const auto& [function, reason]: find_impure_procs(modules))
    {
        area.impure.insert(function);
    }

    int errors = 0;
    for(const auto& checker: checkers)
    {
        checker->find_usable_functions();
        errors += report_unnamed_calls(checker->unnamed, area, options, error_handler);
    }
    return errors;
}


/// The reporter knows why if it returns null
const FunctionInfo*
find_main(const CheckedModule& module, Reporter* reporter)
{
    const auto is_named_main = [](const auto& function)
    {
        return function->structure == nullptr && function->declaration->name == "main";
    };
    const auto has_correct = std::any_of(module.functions.begin(), module.functions.end(), [&](const auto& function)
    {
        return is_named_main(function) && function->parameters.empty();
    });

    const FunctionInfo* ret = nullptr;
    for(const auto& function: module.functions)
    {
        // the others with arguments are regular functions
        if(is_named_main(function) == false || (has_correct && function->parameters.empty() == false))
        {
            continue;
        }

        ret = function.get();
        const auto& offset = function->declaration->offset;
        if(function->is_duplicate)
        {
            // already reported, and the first is something else than a function
            reporter->mark_as_failed(describe_error(offset, "'main' is already declared"));
            return nullptr;
        }
        if(function->parameters.empty() == false)
        {
            reporter->error(offset, "'main' can't have parameters");
            ret = nullptr;
        }
        const auto& type = function->return_type;
        if(type.is_error() == false && type.kind != TypeKind::nothing && type.kind != TypeKind::i32 && type.kind != TypeKind::i64)
        {
            reporter->error(offset, "'main' can only return i32, i64 or nothing");
            ret = nullptr;
        }
        return ret;
    }

    reporter->error({module.module->source, 0}, "There is no 'main' function");
    return nullptr;
}


}}


namespace cz
{


bool
FunctionInfo::is_returning_reference() const
{
    return structure != nullptr && structure->collection.has_value() && cpp_code.has_value()
        && is_get_function(*declaration) && structure->collection->value.is_owner();
}


std::string
signature_to_string(const FunctionDeclaration& function)
{
    std::string ret = function.name + "(";
    for(const auto& parameter: function.parameters)
    {
        ret += (parameter.argument_name.empty() ? "_" : parameter.argument_name) + ":";
    }
    return ret + ")";
}


std::string
function_to_string(const FunctionInfo& function)
{
    const auto& name = function.declaration->name;
    if(function.structure != nullptr)
    {
        return type_from_struct(function.structure).to_string() + "." + name;
    }
    std::string arguments;
    for(const auto& argument: function.type_arguments)
    {
        arguments += (arguments.empty() ? "<" : ", ") + argument.to_string();
    }
    return arguments.empty() ? name : name + arguments + ">";
}


CheckedProgram
check_program(const Program& program, ErrorHandler* program_errors, const SuggestionOptions& options, CheckListener* listener)
{
    CheckedProgram result;
    ExplainMacros explain_macros{program_errors};
    auto* const error_handler = &explain_macros;
    auto reporter = Reporter{error_handler};
    reporter.errors += check_documentation(program, error_handler);
    reporter.errors += expand_macros(program, error_handler);
    std::map<std::string, ModuleExports> exports_from_module;
    std::vector<std::unique_ptr<ModuleChecker>> checkers;
    GenericState generic_state;
    generic_state.pointers = &result.pointers;
    generic_state.function_types = &result.function_types;
    generic_state.tuples = &result.tuples;
    generic_state.embedded = &result.embedded;
    generic_state.is_tests = program.is_tests;
    generic_state.listener = listener;

    result.placeholders = std::make_unique<CheckedModule>();
    if(program.modules.empty() == false)
    {
        auto module = std::make_shared<Module>();
        module->name = placeholder_module_name;
        module->source = program.modules.back()->source;
        result.placeholders->module = std::move(module);
    }
    auto placeholders = ModuleOutput{result.placeholders.get(), std::numeric_limits<std::size_t>::max(), {}};
    placeholders.can_sort_types = true;
    generic_state.placeholders = &placeholders;
    generic_state.outputs.insert({placeholder_module_name, &placeholders});

    for(const auto& module: program.modules)
    {
        result.modules.emplace_back(std::make_unique<CheckedModule>());
        result.modules.back()->module = module;

        const auto is_main = module == program.main_module;
        checkers.emplace_back(std::make_unique<ModuleChecker>(&reporter, exports_from_module, result.modules.back().get(), is_main, options.narrow_pipelines, &generic_state));
        checkers.back()->run();
        exports_from_module.insert({module->name, checkers.back()->exports});
    }

    std::vector<const CheckedModule*> modules;
    for(const auto& module: result.modules)
    {
        modules.emplace_back(module.get());
    }
    check_purity(result, find_impure_procs(modules), &reporter);
    check_kept_functions(generic_state, &reporter);

    const auto has_unnamed = std::any_of(checkers.begin(), checkers.end(), [](const auto& checker)
    {
        return checker->unnamed.calls.empty() == false;
    });
    if(has_unnamed)
    {
        reporter.errors += check_unnamed_calls(program, checkers, exports_from_module, std::move(modules), options, &generic_state, error_handler);
    }

    result.is_tests = program.is_tests;
    if(result.modules.empty() == false && listener == nullptr && program.needs_main)
    {
        std::optional<std::string> error;
        reporter.failure = &error;
        const auto found = std::find_if(result.modules.begin(), result.modules.end(), [&program](const auto& x) { return x->module == program.main_module; });
        result.main_module = found != result.modules.end() ? found->get() : result.modules.back().get();
        result.main = find_main(*result.main_module, &reporter);
        reporter.failure = nullptr;
        result.main_error = error.value_or("");
    }

    if(listener != nullptr && has_unnamed == false)
    {
        IgnoreErrors ignore_errors;
        const auto errors = reporter.errors;
        reporter.error_handler = &ignore_errors;
        generic_state.placeholder_functions.clear();
        for(const auto& checker: checkers) { checker->check_all_generic(); }
        reporter.error_handler = error_handler;
        reporter.errors = errors;
    }

    // things could look unused because of a error
    if(reporter.errors == 0)
    {
        std::unordered_set<const FunctionInfo*> called;
        const auto add_called = [&called](const CheckedModule& module)
        {
            for(const auto& function: module.functions)
            {
                for(const auto& call: function->calls)
                {
                    // calling itself doesn't make a function used
                    if(call.callee != function.get())
                    {
                        called.insert(call.callee);
                    }
                }
            }
        };
        for(const auto& module: result.modules)
        {
            add_called(*module);
        }
        add_called(*result.placeholders);
        std::set<std::string> ignored;
        for(const auto& module: program.modules)
        {
            ignored.insert(module->ignored_members.begin(), module->ignored_members.end());
        }
        for(const auto& checker: checkers)
        {
            checker->mark_members_as_used(called, ignored);
            if(checker->module.is_in_library == false) { checker->report_unused(); }
        }
    }

    result.errors = reporter.errors;
    return result;
}


}
