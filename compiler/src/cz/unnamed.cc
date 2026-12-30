#include "cz/unnamed.h"

#include <algorithm>
#include <tuple>
#include <unordered_map>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/errorhandler.h"
#include "cz/scanner.h"


namespace cz { namespace {


constexpr std::size_t max_suggestions = 5;


/// All calls that should use the same function
using Usages = std::vector<const UnnamedCall*>;


/// Can a value be used where the other type is expected?
bool
is_convertible(const Type& from, LiteralNumber literal, const Type& to)
{
    if(from.is_error() || to.is_error() || from == to)
    {
        // errors are already reported, so don't let them hide a function
        return true;
    }
    if(literal == LiteralNumber::only_ints) { return to.is_number(); }
    if(literal == LiteralNumber::has_float) { return to.is_float(); }
    if(from.is_same_pointer(to) || from.can_decay_to(to)) { return to.is_nullable() || from.is_nullable() == false; }
    return from.strong == nullptr && from.kind == TypeKind::structure && to.kind == TypeKind::onion && to.onion->find_variant(from.structure).has_value();
}


bool
is_matching(const UnnamedArgument& argument, const ParameterInfo& parameter)
{
    if(argument.is_mutable != parameter.is_mutable || (argument.argument_name.empty() == false && argument.argument_name != parameter.argument_name))
    {
        return false;
    }
    return argument.is_mutable
        ? argument.type == parameter.type || argument.type.is_error() || parameter.type.is_error()
        : is_convertible(argument.type, argument.literal, parameter.type);
}


/// Find a parameter for each argument, in any order. Result is from argument index to parameter index.
bool
match_arguments(const UnnamedCall& call, const FunctionInfo& function, std::vector<std::size_t>* result)
{
    const auto index = result->size();
    if(index == call.arguments.size())
    {
        return true;
    }

    const auto try_parameter = [&](std::size_t parameter)
    {
        const auto is_taken = std::find(result->begin(), result->end(), parameter) != result->end();
        if(is_taken || is_matching(call.arguments[index], function.parameters[parameter]) == false)
        {
            return false;
        }

        result->emplace_back(parameter);
        if(match_arguments(call, function, result))
        {
            return true;
        }
        result->pop_back();
        return false;
    };

    // prefer the order in the call
    if(index < function.parameters.size() && try_parameter(index))
    {
        return true;
    }
    for(std::size_t parameter = 0; parameter < function.parameters.size(); parameter += 1)
    {
        if(parameter != index && try_parameter(parameter))
        {
            return true;
        }
    }
    return false;
}


/// Returns the parameter for each argument, or nullopt if the function can't be used
std::optional<std::vector<std::size_t>>
match_call(const UnnamedCall& call, const FunctionInfo& function)
{
    if(call.is_value_used)
    {
        const auto& type = function.return_type;
        const auto is_expected = std::all_of(call.expected.begin(), call.expected.end(), [&type](const Type& expected)
        {
            return is_convertible(type, LiteralNumber::none, expected);
        });
        if(type.kind == TypeKind::nothing || is_expected == false)
        {
            return std::nullopt;
        }
    }

    std::vector<std::size_t> ret;
    if(call.arguments.size() > function.parameters.size() || match_arguments(call, function, &ret) == false)
    {
        return std::nullopt;
    }
    return ret;
}


/// The index is without this. The name of the argument is only needed if it isn't what the parameter gets by default.
std::string
parameter_to_string(std::size_t index, const std::string& argument_name, const std::string& name, const Type& type, bool is_mutable)
{
    const auto default_name = index == 0 || name == "_" ? "" : name;
    const auto prefix =
        argument_name == default_name ? "" :
        argument_name.empty() ? "_ " :
        argument_name + " ";
    return fmt::format("{}{}{}: {}", is_mutable ? "mut " : "", prefix, name, type.is_error() ? "?" : type.to_string());
}


std::string
declaration_to_string(bool is_func, const std::string& name, const std::vector<std::string>& parameters, const std::optional<Type>& return_type, bool is_auto = false)
{
    const auto suffix =
        is_auto ? ": #auto" :
        return_type.has_value() == false ? ": ?" :
        return_type->kind == TypeKind::nothing ? "" :
        ": " + return_type->to_string();
    return fmt::format("{} {}({}){}", is_func ? "func" : "proc", name, fmt::join(parameters, ", "), suffix);
}


/// Does the module import the other, directly or not?
bool
is_importing(const SearchArea& area, const Module& module, const std::string& other)
{
    return std::any_of(module.imports.begin(), module.imports.end(), [&](const ImportDeclaration& import)
    {
        if(import.is_failed)
        {
            // could be a cycle
            return false;
        }
        if(import.module_name == other)
        {
            return true;
        }
        const auto found = std::find_if(area.modules.begin(), area.modules.end(), [&import](const CheckedModule* x)
        {
            return x->module->name == import.module_name;
        });
        return found != area.modules.end() && is_importing(area, *(*found)->module, other);
    });
}


/// A func can't call a impure proc, not even through another function. So if the calls are to a impure proc, then all
/// functions that lead to the calls need to be a proc. Returns the ones that are a func today.
std::vector<const FunctionInfo*>
find_functions_to_change(const Usages& usages, const SearchArea& area)
{
    std::vector<const FunctionInfo*> affected;
    const auto add = [&affected](const FunctionInfo* function)
    {
        if(function != nullptr && std::find(affected.begin(), affected.end(), function) == affected.end())
        {
            affected.emplace_back(function);
        }
    };

    for(const auto* call: usages)
    {
        add(call->caller);
    }

    // affected grows in the loop
    for(std::size_t index = 0; index < affected.size(); index += 1)
    {
        for(const auto* module: area.modules)
        {
            for(const auto& function: module->functions)
            {
                const auto is_calling = std::any_of(function->calls.begin(), function->calls.end(), [&](const CallSite& call)
                {
                    return call.callee == affected[index];
                });
                if(is_calling)
                {
                    add(function.get());
                }
            }
        }
    }

    std::erase_if(affected, [](const FunctionInfo* function)
    {
        return function->declaration->kind == FunctionKind::proc;
    });
    return affected;
}


/// Files in sub folders can't be imported. Returns the ones that need to be moved to be able to import the module.
std::vector<std::string>
find_files_to_move(const SearchArea& area, const Module& module)
{
    std::vector<std::string> ret;
    if(module.sub_folder_path.empty())
    {
        return ret;
    }

    ret.emplace_back(module.sub_folder_path);
    for(const auto* other: area.modules)
    {
        const auto& path = other->module->sub_folder_path;
        if(path.empty() == false && is_importing(area, module, other->module->name))
        {
            ret.emplace_back(path);
        }
    }
    return ret;
}


/// A function in a struct needs something to be called on, and then the struct doesn't need to be imported.
bool
has_this(const UnnamedCall& call, const std::vector<std::size_t>& parameters, const FunctionInfo& function)
{
    const auto found = std::find(parameters.begin(), parameters.end(), std::size_t{0});
    return found != parameters.end()
        && call.arguments[static_cast<std::size_t>(found - parameters.begin())].type == function.parameters[0].type;
}


/// Can other modules use the function, if they import it or the struct it is in?
bool
is_exported(const Module& module, const FunctionInfo& function)
{
    if(function.structure == nullptr)
    {
        return function.declaration->is_exported;
    }
    // the static functions in generic and local structs aren't suggested
    return function.structure->is_local() == false && function.structure->arguments.empty() && std::any_of
    (
        module.structs.begin(), module.structs.end(), [&function](const StructDeclaration& x) { return x.is_exported && x.name == function.structure->name; }
    );
}


struct Suggestion
{
    const FunctionInfo* function;
    std::vector<std::size_t> parameters; // for the arguments in the first call
    std::size_t missing_arguments;
    bool is_reordered;
    bool needs_import;
    std::vector<std::string> files_to_move; // from a sub folder
    std::vector<const FunctionInfo*> functions_to_change; // from func to proc
};


std::vector<Suggestion>
find_suggestions
(
    const Usages& usages,
    const UnnamedCallsInModule& unnamed,
    const SearchArea& area,
    const SuggestionOptions& options
)
{
    const auto functions_to_change = find_functions_to_change(usages, area);

    std::vector<Suggestion> ret;
    for(const auto* module: area.modules)
    {
        const auto is_same_module = module->module.get() == unnamed.module;
        const auto creates_cycle = is_same_module == false && is_importing(area, *module->module, unnamed.module->name);

        const auto files_to_move = find_files_to_move(area, *module->module);

        for(const auto& function: module->functions)
        {
            const auto is_member = function->has_this();
            const auto needs_import = is_member == false && unnamed.usable.contains(function.get()) == false;
            const auto can_import = is_exported(*module->module, *function) && creates_cycle == false && options.not_imported;
            const auto is_main = function->structure == nullptr && function->declaration->name == "main";
            const auto is_made = function->type_arguments.empty() == false; // from a generic function
            if(is_main || is_made || function->declaration->test_name || (needs_import && can_import == false))
            {
                continue;
            }

            const auto needs_change = functions_to_change.empty() == false && area.impure.contains(function.get());
            if(needs_change && options.impure == false)
            {
                continue;
            }

            const auto is_ok = std::all_of(usages.begin(), usages.end(), [&](const UnnamedCall* call)
            {
                return match_call(*call, *function).has_value();
            });
            if(is_ok == false)
            {
                continue;
            }

            const auto& first = *usages[0];
            auto parameters = *match_call(first, *function);
            if(is_member && has_this(first, parameters, *function) == false)
            {
                continue;
            }
            const auto is_reordered = std::is_sorted(parameters.begin(), parameters.end()) == false;
            const auto missing = function->parameters.size() - first.arguments.size();
            ret.emplace_back(Suggestion
            {
                function.get(), std::move(parameters), missing, is_reordered, needs_import, files_to_move,
                needs_change ? functions_to_change : std::vector<const FunctionInfo*>{}
            });
        }
    }

    // best match first
    const auto sort_key = [](const Suggestion& x)
    {
        return std::make_tuple(x.missing_arguments, x.functions_to_change.size(), x.is_reordered, x.needs_import, x.files_to_move.size());
    };
    std::stable_sort(ret.begin(), ret.end(), [&](const Suggestion& lhs, const Suggestion& rhs)
    {
        return sort_key(lhs) < sort_key(rhs);
    });
    return ret;
}


/// What needs to be done before the function can be called, or empty
std::string
requirements_to_string(const Suggestion& suggestion, const Module& module)
{
    std::vector<std::string> requirements;

    if(suggestion.files_to_move.empty() == false)
    {
        requirements.emplace_back(fmt::format
        (
            "'{}' {} moved next to '{}.cz'",
            fmt::join(suggestion.files_to_move, "', '"), suggestion.files_to_move.size() == 1 ? "is" : "are", module.name
        ));
    }

    if(suggestion.needs_import)
    {
        const auto* structure = suggestion.function->structure;
        const auto name = structure != nullptr ? structure->name : "it";
        requirements.emplace_back(fmt::format("{} is imported from '{}'", name, suggestion.function->module_name));
    }

    if(suggestion.functions_to_change.empty() == false)
    {
        std::vector<std::string> names;
        for(const auto* function: suggestion.functions_to_change)
        {
            const auto where = function->module_name == module.name ? "" : fmt::format(" in '{}'", function->module_name);
            names.emplace_back(fmt::format("'{}'{}", function_to_string(*function), where));
        }
        requirements.emplace_back(fmt::format
        (
            "{} {}", fmt::join(names, ", "), names.size() == 1 ? "is changed to a proc" : "are changed to procs"
        ));
    }

    return requirements.empty() ? "" : fmt::format(" if {}", fmt::join(requirements, " and "));
}


std::string
suggestion_to_string(const Suggestion& suggestion, const UnnamedCall& call, const Module& module)
{
    const auto& function = *suggestion.function;
    const auto& name = function.declaration->name;

    // the call, with the arguments in the correct order and placeholders for the missing
    std::vector<std::string> parameters;
    std::vector<std::string> arguments;
    std::vector<std::string> names;
    const std::size_t first_parameter = function.has_this() ? 1 : 0;
    for(std::size_t index = 0; index < function.parameters.size(); index += 1)
    {
        const auto& parameter = function.parameters[index];
        parameters.emplace_back(parameter_to_string
        (
            index < first_parameter ? 0 : index - first_parameter, parameter.argument_name, parameter.name, parameter.type, parameter.is_mutable
        ));
        names.emplace_back(parameter.argument_name.empty() ? "" : parameter.argument_name + ": ");
        arguments.emplace_back(fmt::format("{}<{}{}: {}>", names.back(), parameter.is_mutable ? "mut " : "", parameter.name, parameter.type.to_string()));
    }
    for(std::size_t index = 0; index < call.arguments.size(); index += 1)
    {
        const auto& argument = call.arguments[index];
        arguments[suggestion.parameters[index]] = names[suggestion.parameters[index]] + (argument.is_mutable ? "mut " : "") + argument.text;
    }

    if(function.has_this())
    {
        const auto given = std::find(suggestion.parameters.begin(), suggestion.parameters.end(), std::size_t{0});
        const auto& text = call.arguments[static_cast<std::size_t>(given - suggestion.parameters.begin())].text;
        const auto needs_parentheses = text.find("|>") != std::string::npos || text.find("#as") != std::string::npos;
        const auto object = needs_parentheses ? "(" + text + ")" : text;
        arguments.erase(arguments.begin());
        parameters.erase(parameters.begin());
        return fmt::format
        (
            "could be {}.{}({}){}, declared in {} as: {}",
            object, name, fmt::join(arguments, ", "), requirements_to_string(suggestion, module), type_from_struct(function.structure).to_string(),
            declaration_to_string
            (
                function.declaration->kind == FunctionKind::func, (function.parameters[0].is_mutable ? "mut " : "") + name,
                parameters, function.return_type
            )
        );
    }

    if(function.structure != nullptr)
    {
        const auto type = type_from_struct(function.structure).to_string();
        return fmt::format
        (
            "could be {}.{}({}){}, declared in {} as: static {}",
            type, name, fmt::join(arguments, ", "), requirements_to_string(suggestion, module), type,
            declaration_to_string(function.declaration->kind == FunctionKind::func, name, parameters, function.return_type)
        );
    }

    return fmt::format
    (
        "could be {}({}){}, declared as: {}",
        name, fmt::join(arguments, ", "), requirements_to_string(suggestion, module),
        declaration_to_string(function.declaration->kind == FunctionKind::func, name, parameters, function.return_type)
    );
}


/// Suggest a new function that works for all calls, returns nullopt if there can't be one.
std::optional<std::string>
suggest_declaration(const Usages& usages)
{
    const auto& first = *usages[0];
    auto arguments = first.arguments;
    std::optional<Type> return_type;
    auto is_value_used = false;

    for(const auto* call: usages)
    {
        if(call->arguments.size() != arguments.size())
        {
            return std::nullopt;
        }
        for(std::size_t index = 0; index < arguments.size(); index += 1)
        {
            auto& known = arguments[index];
            const auto& argument = call->arguments[index];
            if(argument.is_mutable != known.is_mutable)
            {
                return std::nullopt;
            }

            // use the type that fits both, since one can be a literal or a variant
            if(is_convertible(argument.type, argument.literal, known.type) == false)
            {
                if(is_convertible(known.type, known.literal, argument.type) == false)
                {
                    return std::nullopt;
                }
                known.type = argument.type;
                known.literal = argument.literal;
            }
            else if(argument.literal == LiteralNumber::none)
            {
                known.literal = LiteralNumber::none;
            }
        }

        is_value_used = is_value_used || call->is_value_used;
        for(const auto& expected: call->expected)
        {
            // a variant can be used as a union, so the variant works for both
            if(return_type.has_value() == false || is_convertible(expected, LiteralNumber::none, *return_type))
            {
                return_type = expected;
            }
            else if(is_convertible(*return_type, LiteralNumber::none, expected) == false)
            {
                return std::nullopt;
            }
        }
    }

    std::vector<std::string> names;
    std::vector<std::string> parameters;
    auto has_mutable = false;
    for(std::size_t index = 0; index < arguments.size(); index += 1)
    {
        const auto& argument = arguments[index];
        const auto is_free = [&names](const std::string& name)
        {
            return name.empty() == false && std::find(names.begin(), names.end(), name) == names.end();
        };
        names.emplace_back
        (
            is_free(argument.name) ? argument.name :
            is_free(argument.argument_name) && is_keyword(argument.argument_name) == false ? argument.argument_name :
            fmt::format("arg{}", index + 1)
        );
        parameters.emplace_back(parameter_to_string(index, argument.argument_name, names.back(), argument.type.is_local() ? Type{} : argument.type, argument.is_mutable));
        has_mutable = has_mutable || argument.is_mutable;
    }

    // a func without a result does nothing
    const auto is_func = has_mutable == false && is_value_used;
    if(is_value_used == false)
    {
        return_type = type_from_kind(TypeKind::nothing);
    }
    const auto is_auto = return_type && return_type->is_local();
    return declaration_to_string(is_func, first.name.empty() ? "new_function" : first.name, parameters, return_type, is_auto);
}


void
report_unnamed_function
(
    const Usages& usages,
    const UnnamedCallsInModule& unnamed,
    const SearchArea& area,
    const SuggestionOptions& options,
    ErrorHandler* error_handler
)
{
    const auto& first = *usages[0];
    error_handler->on_error
    (
        first.offset,
        first.name.empty() ? "The function to call isn't decided" : fmt::format("The function for '.{}' isn't decided", first.name)
    );
    for(std::size_t index = 1; index < usages.size(); index += 1)
    {
        error_handler->on_note(usages[index]->offset, "also used here");
    }

    const auto suggestions = find_suggestions(usages, unnamed, area, options);
    for(std::size_t index = 0; index < std::min(suggestions.size(), max_suggestions); index += 1)
    {
        const auto& suggestion = suggestions[index];
        error_handler->on_note(suggestion.function->declaration->offset, suggestion_to_string(suggestion, first, *unnamed.module));
    }
    if(suggestions.size() > max_suggestions)
    {
        const auto more = suggestions.size() - max_suggestions;
        error_handler->on_note
        (
            first.offset,
            more == 1 ? "there is 1 more function that matches" : fmt::format("there are {} more functions that match", more)
        );
    }

    if(suggestions.empty())
    {
        const auto declaration = suggest_declaration(usages);
        error_handler->on_note
        (
            first.offset,
            declaration
                ? fmt::format("no function matches, it could be declared as: {}", *declaration)
                : "no function matches, and the calls are too different to use the same function"
        );
    }
}


}}


namespace cz
{


int
report_unnamed_calls
(
    const UnnamedCallsInModule& unnamed,
    const SearchArea& area,
    const SuggestionOptions& options,
    ErrorHandler* error_handler
)
{
    // calls with the same name and argument names are the same function, in the order they are first used
    std::vector<Usages> functions;
    std::unordered_map<std::string, std::size_t> index_from_name;
    for(const auto& call: unnamed.calls)
    {
        auto signature = call.name + "(";
        for(const auto& argument: call.arguments)
        {
            signature += argument.argument_name + ":";
        }
        const auto found = call.name.empty() ? index_from_name.end() : index_from_name.find(signature);
        if(found != index_from_name.end())
        {
            functions[found->second].emplace_back(&call);
            continue;
        }

        if(call.name.empty() == false)
        {
            index_from_name.insert({signature, functions.size()});
        }
        functions.emplace_back(Usages{&call});
    }

    for(const auto& usages: functions)
    {
        report_unnamed_function(usages, unnamed, area, options, error_handler);
    }
    return static_cast<int>(functions.size());
}


}
