#include "cz/checker.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <map>
#include <unordered_set>
#include <utility>

#include <fmt/format.h>

#include "cz/ast.h"
#include "cz/errorhandler.h"
#include "cz/printhandler.h"
#include "cz/unnamed.h"


namespace cz { namespace {


using Symbol = std::variant<const StructInfo*, const UnionInfo*, const TypedefInfo*, const ConstInfo*, const FunctionInfo*>;

struct SymbolEntry
{
    Symbol symbol;
    Offset offset;
};

using SymbolTable = std::map<std::string, SymbolEntry>;

const SymbolEntry*
find_entry(const SymbolTable& table, const std::string& name)
{
    const auto found = table.find(name);
    return found != table.end() ? &found->second : nullptr;
}

struct ModuleExports
{
    SymbolTable symbols;
    SymbolTable not_exported; // to explain why something can't be imported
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


struct Reporter
{
    ErrorHandler* error_handler;
    int errors = 0;

    /// Set to the first error in what is being checked, null if it doesn't stop anything from being generated.
    std::optional<std::string>* failure = nullptr;

    /// Something can't be generated, because of a error that already is reported.
    void
    mark_as_failed(const std::string& description)
    {
        if(failure != nullptr && failure->has_value() == false)
        {
            *failure = description;
        }
    }

    void
    error(const Offset& where, const std::string& message)
    {
        errors += 1;
        mark_as_failed(describe_error(where, message));
        error_handler->on_error(where, message);
    }

    void
    note(const Offset& where, const std::string& message)
    {
        error_handler->on_note(where, message);
    }
};


std::string
describe_function(const FunctionInfo& function)
{
    const auto kind = function.declaration->kind == FunctionKind::func ? "func" : "proc";
    return fmt::format("{} '{}'", kind, function_to_string(function));
}


enum class LocalKind
{
    var_variable, let_variable, const_variable, parameter, case_binding, this_parameter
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
};

/// A variable, or a field in one.
struct Place
{
    const Local* root;
    std::string name;
    std::vector<std::string> path;
};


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
            case TokenType::PLUS: case TokenType::MINUS: case TokenType::STAR: case TokenType::SLASH: case TokenType::PERCENT:
                {
                    const auto left = find_literal_number(*binary.left);
                    const auto right = find_literal_number(*binary.right);
                    if(left == LiteralNumber::none || right == LiteralNumber::none) { return LiteralNumber::none; }
                    return left == LiteralNumber::has_float ? left : right;
                }
            default:
                return LiteralNumber::none;
            }
        }
    default:
        return LiteralNumber::none;
    }
}


struct ModuleChecker : ExpressionTypeVisitor, StatementVoidVisitor
{
    Reporter* reporter;
    const std::map<std::string, ModuleExports>& exports_from_module;
    CheckedModule* result;
    const Module& module;

    SymbolTable symbols; // everything that can be used in this module
    ModuleExports exports; // everything that other modules can import from this module
    bool is_main_module;

    std::vector<Usage> usages;
    std::map<std::string, std::size_t> usage_from_symbol; // symbols that should be used in this module
    std::vector<std::pair<const FunctionInfo*, std::size_t>> usage_from_member; // functions in structs, can be used by other modules

    std::vector<std::map<std::string, Local>> scopes;
    std::size_t first_visible_scope = 0; // the variables before it can't be used in the current use section
    FunctionInfo* current_function = nullptr;
    std::optional<u64> current_statement;
    std::optional<Type> expected_type; // input to the expression visitors
    std::size_t next_narrow_id = 0;
    std::size_t next_switch_id = 0;

    struct Pipeline
    {
        std::size_t id;
        Type type; // of the placeholder
        bool is_used;
        std::optional<std::size_t> unnamed; // the unnamed call that the value is from
    };
    std::vector<Pipeline> pipelines; // the innermost is last
    std::size_t next_pipeline_id = 0;

    UnnamedCallsInModule unnamed;
    std::unordered_map<u64, std::size_t> unnamed_from_expression; // from unnamed calls and placeholders to index
    bool narrow_pipelines;
    const Expression* unused_value = nullptr; // a call that is used as a statement

    std::size_t next_type_id = 0; // for types that need a generated name
    bool can_sort_types = false; // is everything that a new type could contain already sorted?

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


    explicit ModuleChecker(Reporter* r, const std::map<std::string, ModuleExports>& e, CheckedModule* m, bool is_main, bool narrow)
        : reporter(r)
        , exports_from_module(e)
        , result(m)
        , module(*m->module)
        , is_main_module(is_main)
        , unnamed{&module, {}, {}}
        , narrow_pipelines(narrow)
    {
    }

    void
    run()
    {
        import_symbols();
        declare_types();
        resolve_types();
        sort_types();
        check_consts();
        declare_functions();
        check_functions();
    }


    // --------------------------------------------------------------------------------------------
    // attributes and usage

    /// Reports all attributes that can't be used, except for cpp if it is allowed.
    /// Returns true if there is a unused attribute.
    bool
    check_attributes(const std::vector<Attribute>& attributes, bool is_cpp_allowed = false)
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
            else if(attribute.name != "cpp")
            {
                reporter->error(attribute.offset, fmt::format("Unknown attribute '{}'", attribute.name));
            }
            else if(is_cpp_allowed == false)
            {
                reporter->error(attribute.offset, "cpp can only be used on functions");
            }
        }
        return is_unused;
    }

    std::size_t
    add_usage(std::string description, const Offset& offset, bool is_variable = false)
    {
        usages.emplace_back(Usage{std::move(description), offset, false, is_variable});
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
    mark_members_as_used(const std::unordered_set<const FunctionInfo*>& called)
    {
        for(const auto& [function, usage]: usage_from_member)
        {
            if(called.contains(function))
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
        for(const auto& usage: sorted)
        {
            if(usage.is_used == false)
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
    // symbols

    void
    check_name(const std::string& name, const Offset& offset)
    {
        if(name.starts_with("cz_"))
        {
            reporter->error(offset, "Names starting with 'cz_' are reserved for the compiler");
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

    bool
    add_symbol(const std::string& name, const Offset& offset, Symbol symbol)
    {
        const auto [found, was_added] = symbols.try_emplace(name, SymbolEntry{symbol, offset});
        if(was_added == false)
        {
            reporter->error(offset, fmt::format("'{}' is already declared", name));
            reporter->note(found->second.offset, "declared here");
        }
        return was_added;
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
        if(add_symbol(name, offset, symbol) == false)
        {
            return false;
        }

        if(is_exported)
        {
            export_symbol(name, offset, symbol);
            return true;
        }

        exports.not_exported.insert({name, SymbolEntry{symbol, offset}});
        const auto is_main = is_main_module && name == "main";
        if(is_unused == false && is_main == false)
        {
            usage_from_symbol.insert({name, add_usage(fmt::format("The {} '{}'", kind, name), offset)});
        }
        return true;
    }

    void
    export_symbol(const std::string& name, const Offset& offset, Symbol symbol)
    {
        const auto [found, was_added] = exports.symbols.try_emplace(name, SymbolEntry{symbol, offset});
        if(was_added == false)
        {
            reporter->error(offset, fmt::format("'{}' is already exported", name));
            reporter->note(found->second.offset, "exported here");
        }
    }

    template<typename T>
    const T*
    find_symbol(const std::string& name)
    {
        if(const auto local = local_types.find(name); local != local_types.end())
        {
            const auto* type = std::get_if<const T*>(&local->second.entry.symbol);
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
        const auto* symbol = std::get_if<const T*>(&found->second.symbol);
        if(symbol == nullptr)
        {
            return nullptr;
        }

        // calling itself doesn't make a function used
        if constexpr(std::is_same_v<T, FunctionInfo>)
        {
            if(*symbol == current_function)
            {
                return *symbol;
            }
        }
        mark_symbol_as_used(name);
        return *symbol;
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
                }
                else if(import.is_export)
                {
                    export_symbol(name.name, name.offset, entry->symbol);
                }
                else if(add_symbol(name.name, name.offset, entry->symbol) && is_unused == false)
                {
                    usage_from_symbol.insert({name.name, add_usage(fmt::format("The import '{}'", name.name), name.offset)});
                }
            }
        }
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
        result->structs.emplace_back(std::make_unique<StructInfo>(StructInfo{module.name, name, offset, parent, std::move(generated_name), {}}));
        return result->structs.back().get();
    }

    UnionInfo*
    add_union(const std::string& name, const Offset& offset, std::string generated_name = "")
    {
        result->unions.emplace_back(std::make_unique<UnionInfo>(UnionInfo{module.name, name, offset, std::move(generated_name), {}}));
        return result->unions.back().get();
    }

    // the infos that belong to the declarations in the module
    std::vector<StructInfo*> declared_structs;
    std::vector<UnionInfo*> declared_unions;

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
        result->typedefs.emplace_back(std::make_unique<TypedefInfo>(TypedefInfo{module.name, x.name, x.offset, x.is_strong, is_local, {}}));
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
        unresolved.info->type = resolve_or_declare_type(unresolved.declaration->type, info->name);
        unresolved_typedefs.erase(info);
        return type_from_typedef(info);
    }

    void
    resolve_typedefs()
    {
        // in the order they are declared, so the result always is the same
        for(const auto& info: result->typedefs)
        {
            resolve_typedef(info.get(), info->offset);
        }
    }

    void
    declare_types()
    {
        for(const auto& x: module.structs)
        {
            auto* info = add_struct(x.name, x.offset, nullptr);
            declared_structs.emplace_back(info);
            if(declare_type("struct", x.name, x.offset, info, x.is_exported, check_attributes(x.attributes)) == false)
            {
                info->generated_name = new_type_name("struct", x.name);
            }
        }

        for(const auto& x: module.unions)
        {
            auto* info = add_union(x.name, x.offset);
            declared_unions.emplace_back(info);
            if(declare_type("union", x.name, x.offset, info, x.is_exported, check_attributes(x.attributes)) == false)
            {
                info->generated_name = new_type_name("union", x.name);
            }
        }

        for(const auto& x: module.typedefs)
        {
            declare_type(typedef_kind(x), x.name, x.offset, add_typedef(x, false), x.is_exported, check_attributes(x.attributes));
        }
    }

    void
    resolve_types()
    {
        Structs structs;
        for(std::size_t index = 0; index < declared_structs.size(); index += 1)
        {
            structs.emplace_back(declared_structs[index], &module.structs[index].fields);
        }
        Unions unions;
        for(std::size_t index = 0; index < declared_unions.size(); index += 1)
        {
            unions.emplace_back(declared_unions[index], &module.unions[index]);
        }
        resolve_structs_and_unions(std::move(structs), unions);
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
                info->variants.emplace_back(structure);
            }
            else if(find_symbol<TypedefInfo>(variant.name) != nullptr)
            {
                reporter->error(variant.offset, fmt::format("'{}' isn't a struct, variants need the real name of the struct", variant.name));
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
            if(field.is_embedded && type.is_error() == false && type.kind != TypeKind::structure)
            {
                reporter->error(field.offset, fmt::format("Only structs can be extended, but {} isn't a struct", type.to_string()));
                type = {};
            }
            info->fields.emplace_back(FieldInfo{field.name, type, field.offset, field.is_embedded, field.is_let});
        }
    }

    /// For types that can be a anonymous struct. The name of what has the type is only used in the generated code.
    Type
    resolve_or_declare_type(const TypeName& type, const std::string& name, bool is_return_type = false)
    {
        if(type.kind != TypeNameKind::anonymous)
        {
            return resolve_type(type);
        }

        auto* structure = add_struct("", type.offset, nullptr, is_return_type ? "cz_result_" + name : new_type_name("struct", name));
        resolve_fields(structure, *type.fields);
        if(can_sort_types)
        {
            sort_type(structure);
        }
        return type_from_struct(structure);
    }

    std::string
    new_type_name(std::string_view kind, const std::string& name)
    {
        return fmt::format("cz_{}_{}_{}", kind, next_type_id++, name);
    }

    Type
    resolve_type(const TypeName& type)
    {
        if(type.kind == TypeNameKind::automatic)
        {
            // the parser already reported that it can't be used here
            reporter->mark_as_failed(describe_error(type.offset, "#auto can't be used here"));
            return {};
        }
        assert(type.kind == TypeNameKind::named);
        if(type.scope.empty() == false)
        {
            const auto* onion = find_symbol<UnionInfo>(type.scope);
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

            return type_from_struct(onion->variants[*variant]);
        }

        if(const auto builtin = find_builtin_type(type.name)) { return *builtin; }
        if(const auto* structure = find_symbol<StructInfo>(type.name)) { return type_from_struct(structure); }
        if(const auto* onion = find_symbol<UnionInfo>(type.name)) { return type_from_union(onion); }
        if(const auto* info = find_symbol<TypedefInfo>(type.name)) { return resolve_typedef(info, type.offset); }

        reporter->error(type.offset, fmt::format("There is no type named '{}'", type.name));
        return {};
    }

    enum class SortStatus { sorting, sorted };
    std::map<TypeInfo, SortStatus> sort_status;

    void
    sort_types()
    {
        for(const auto& x: result->structs) { sort_type(x.get()); }
        for(const auto& x: result->unions) { sort_type(x.get()); }
        can_sort_types = true;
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
                structs.emplace_back(info, &x.fields);
                declared.emplace_back(info, &x);
                add_local_type("struct", x.name, x.offset, info, check_attributes(x.attributes));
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

        // they can contain each other, so all need to be complete before they are sorted
        can_sort_types = false;
        resolve_structs_and_unions(std::move(structs), unions);
        can_sort_types = true;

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
            local_types_from_member.insert({result->functions[index].get(), local_types});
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

    /// returns false if the type contains itself
    bool
    sort_type(const TypeInfo& type)
    {
        const auto& [module_name, name, offset] = std::visit([](const auto* x)
        {
            return std::make_tuple(x->module_name, x->name, x->offset);
        }, type);

        if(module_name != module.name)
        {
            // imported types can't refer to this module
            return true;
        }

        if(const auto [found, was_added] = sort_status.try_emplace(type, SortStatus::sorting); was_added == false)
        {
            return found->second == SortStatus::sorted;
        }

        auto is_ok = true;
        if(const auto* const* structure = std::get_if<const StructInfo*>(&type))
        {
            // the infos are owned by this checker, remove what closes a cycle so the type can be generated
            for(auto& field: const_cast<StructInfo*>(*structure)->fields)
            {
                const auto is_field_ok =
                    field.type.kind == TypeKind::structure ? sort_type(field.type.structure) :
                    field.type.kind == TypeKind::onion ? sort_type(field.type.onion) :
                    true;
                if(is_field_ok == false)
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
        sort_status[type] = SortStatus::sorted;
        result->sorted_types.emplace_back(type);
        return true;
    }


    // --------------------------------------------------------------------------------------------
    // consts

    void
    check_consts()
    {
        for(const auto& declaration: module.consts)
        {
            const auto& x = *declaration.variable;
            std::optional<std::string> error;
            reporter->failure = &error;
            const auto type = check_initializer(x);
            reporter->failure = nullptr;

            result->consts.emplace_back(std::make_unique<ConstInfo>(ConstInfo{module.name, &x, type, std::move(error)}));
            auto* info = result->consts.back().get();
            info->is_duplicate = declare_symbol
            (
                "const", x.name, x.name_offset, info, declaration.is_exported, check_attributes(x.attributes)
            ) == false;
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
            check_convertible(*x.initializer, type);
        }
        else
        {
            type = check(*x.initializer, std::nullopt);
            if(type.kind == TypeKind::nothing)
            {
                reporter->error(x.initializer->offset, "This doesn't return a value");
                type = {};
            }
        }

        if(x.kind == VariableKind::const_variable)
        {
            check_constant(*x.initializer);
        }

        return type;
    }

    void
    check_constant(const Expression& expression)
    {
        switch(expression.get_type())
        {
        case ExpressionType::literal_expression:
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
        case ExpressionType::pipeline_expression:
            check_constant(*static_cast<const PipelineExpression&>(expression).left);
            check_constant(*static_cast<const PipelineExpression&>(expression).right);
            break;
        case ExpressionType::placeholder_expression:
            // the value is checked by the pipeline
            break;
        case ExpressionType::getproperty_expression:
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
        case ExpressionType::variable_expression:
            {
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
            reporter->error(expression.offset, "A const can't call functions");
            break;
        }
    }


    // --------------------------------------------------------------------------------------------
    // functions

    void
    declare_functions()
    {
        for(std::size_t index = 0; index < declared_structs.size(); index += 1)
        {
            declare_struct_functions(declared_structs[index], module.structs[index], module.structs[index].is_exported);
        }
        for(const auto* structure: declared_structs)
        {
            check_struct_function_names(*structure);
        }

        for(const auto& x: module.functions)
        {
            auto* info = add_function(x, nullptr);
            auto* const old_failure = std::exchange(reporter->failure, &info->error);
            const auto is_unused = check_attributes(x.attributes, true);
            info->is_duplicate = declare_symbol
            (
                x.kind == FunctionKind::func ? "func" : "proc", x.name, x.offset, info,
                x.is_exported, is_unused
            ) == false;
            reporter->failure = old_failure;
        }
    }

    void
    declare_struct_functions(StructInfo* structure, const StructDeclaration& declaration, bool is_exported)
    {
        for(const auto& x: declaration.functions)
        {
            auto* info = add_function(x, structure);
            auto* const old_failure = std::exchange(reporter->failure, &info->error);
            const auto is_unused = check_attributes(x.attributes, true);
            check_name(x.name, x.offset);

            const auto found = std::find_if(structure->functions.begin(), structure->functions.end(), [&x](const MemberFunction& member)
            {
                return member.name == x.name;
            });
            if(found != structure->functions.end())
            {
                info->is_duplicate = true;
                reporter->error(x.offset, fmt::format("There is already a function named '{}' in '{}'", x.name, structure->name));
                reporter->note(found->function->declaration->offset, "declared here");
            }
            else
            {
                structure->functions.emplace_back(MemberFunction{x.name, info});
                if(is_unused == false && is_exported == false)
                {
                    const auto kind = x.kind == FunctionKind::func ? "func" : "proc";
                    usage_from_member.emplace_back(info, add_usage(fmt::format("The {} '{}'", kind, function_to_string(*info)), x.offset));
                }
            }
            reporter->failure = old_failure;
        }
    }

    /// All functions, also in the extended structs, need to be declared.
    void
    check_struct_function_names(const StructInfo& structure)
    {
        for(const auto& member: structure.functions)
        {
            if(const auto path = structure.find_path(member.name); path.empty() == false)
            {
                reporter->error(member.function->declaration->offset, fmt::format("There is already a field named '{}' in '{}'", member.name, structure.name));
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
            if(const auto found = embedded->type.structure->find_function(name); found.function != nullptr)
            {
                reporter->error(offset, fmt::format("There is already a function named '{}' in the extended '{}'", name, embedded->type.to_string()));
                reporter->note(found.function->declaration->offset, "declared here");
            }
        };
        for(const auto& member: structure.functions)
        {
            check_extended(member.name, member.function->declaration->offset);
        }
        for(const auto& field: structure.fields)
        {
            check_extended(field.name, field.offset);
        }
    }

    /// The structure is null if the function isn't declared in one
    FunctionInfo*
    add_function(const FunctionDeclaration& x, const StructInfo* structure)
    {
        result->functions.emplace_back(std::make_unique<FunctionInfo>());
        auto* info = result->functions.back().get();
        info->module_name = module.name;
        info->declaration = &x;
        info->structure = structure;
        info->error = x.syntax_error;
        auto* const old_failure = std::exchange(reporter->failure, &info->error);
        info->return_type = resolve_return_type(x, structure != nullptr);

        const auto check_is_proc = [&](const Offset& offset)
        {
            if(x.kind == FunctionKind::func)
            {
                reporter->error(offset, fmt::format("A func can't modify its arguments, make '{}' a proc to use mut", x.name));
            }
        };

        if(structure != nullptr)
        {
            if(x.is_this_mutable)
            {
                check_is_proc(x.offset);
            }
            info->parameters.emplace_back(ParameterInfo{std::string{this_name}, type_from_struct(structure), x.is_this_mutable});
        }

        for(const auto& parameter: x.parameters)
        {
            if(parameter.is_mutable)
            {
                check_is_proc(parameter.offset);
            }
            if(parameter.is_mutable && parameter.type.kind == TypeNameKind::anonymous)
            {
                // the argument needs to be a variable of the same type
                reporter->error
                (
                    parameter.type.offset,
                    fmt::format("The struct needs a name since '{}' is mut, or there can't be a variable to call '{}' with", parameter.name, x.name)
                );
            }
            const auto type = resolve_or_declare_type(parameter.type, parameter.name);
            info->parameters.emplace_back(ParameterInfo{parameter.name, type, parameter.is_mutable});
        }

        check_cpp_attribute(x, info);
        reporter->failure = old_failure;
        return info;
    }

    Type
    resolve_return_type(const FunctionDeclaration& x, bool is_in_struct)
    {
        if(x.return_type.has_value() == false)
        {
            return type_from_kind(TypeKind::nothing);
        }
        if(is_returning_auto(x))
        {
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

    static bool
    is_returning_auto(const FunctionDeclaration& x)
    {
        return x.return_type && x.return_type->kind == TypeNameKind::automatic;
    }

    void
    check_cpp_attribute(const FunctionDeclaration& x, FunctionInfo* info)
    {
        auto has_cpp = false;

        for(const auto& attribute: x.attributes)
        {
            if(attribute.name != "cpp")
            {
                continue;
            }

            has_cpp = true;
            for(const auto& argument: attribute.arguments)
            {
                const auto* value = std::get_if<std::string>(&argument.value);
                if(argument.name != "include" && argument.name != "code")
                {
                    reporter->error(argument.offset, fmt::format("Unknown argument '{}', cpp has include and code", argument.name));
                }
                else if(value == nullptr)
                {
                    reporter->error(argument.offset, fmt::format("'{}' needs to be a string", argument.name));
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
            auto* info = result->functions[index].get();

            // it could be checked already, if it returns #auto
            if(function_status.contains(info) == false)
            {
                check_function(info);
            }
        }
    }

    /// Can be called in the middle of checking another function
    void
    check_function(FunctionInfo* info)
    {
        const auto& x = *info->declaration;
        function_status[info] = CheckStatus::checking;

        auto* const old_function = std::exchange(current_function, info);
        const auto old_statement = std::exchange(current_statement, std::nullopt);
        auto* const old_failure = std::exchange(reporter->failure, &info->error);
        const auto* const old_unused_value = std::exchange(unused_value, nullptr);
        const auto old_auto_return = std::exchange(auto_return, AutoReturn{});
        std::vector<std::map<std::string, Local>> old_scopes;
        std::vector<Pipeline> old_pipelines;
        std::map<std::string, LocalType> old_local_types;
        const auto old_first_visible_scope = std::exchange(first_visible_scope, 0);
        // swap, since there could be pointers to the locals
        scopes.swap(old_scopes);
        pipelines.swap(old_pipelines);
        local_types.swap(old_local_types);

        if(const auto found = local_types_from_member.find(info); found != local_types_from_member.end())
        {
            local_types = found->second;
        }
        declare_local_types(x);
        scopes.emplace_back();

        const std::size_t first_parameter = info->structure != nullptr ? 1 : 0;
        if(info->structure != nullptr)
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
            declare_local
            (
                parameter.name,
                Local{LocalKind::parameter, info->parameters[first_parameter + index].type, parameter.offset, parameter.is_mutable, std::nullopt, std::nullopt},
                // we don't know what the C++ code uses
                check_attributes(parameter.attributes) || x.body.has_value() == false
            );
        }

        if(x.body)
        {
            check_statements(*x.body);

            if(is_returning_auto(x))
            {
                const auto has_no_return = auto_return.type.is_error() && auto_return.has_error == false && x.syntax_error.has_value() == false;
                info->return_type = has_no_return ? type_from_kind(TypeKind::nothing) : auto_return.type;
            }
            if(info->return_type.kind != TypeKind::nothing && always_returns(*x.body) == false && x.syntax_error.has_value() == false)
            {
                reporter->failure = &info->missing_return;
                reporter->error(x.offset, fmt::format("'{}' doesn't always return a value", x.name));
            }
        }

        first_visible_scope = old_first_visible_scope;
        scopes.swap(old_scopes);
        pipelines.swap(old_pipelines);
        local_types.swap(old_local_types);
        auto_return = old_auto_return;
        unused_value = old_unused_value;
        current_function = old_function;
        current_statement = old_statement;
        reporter->failure = old_failure;
        function_status[info] = CheckStatus::checked;
    }

    /// The type of a call. If the function returns #auto then it might need to be checked first.
    Type
    find_return_type(const FunctionInfo* function, const Offset& call)
    {
        if(is_returning_auto(*function->declaration) == false)
        {
            return function->return_type;
        }

        const auto found = std::find_if(result->functions.begin(), result->functions.end(), [function](const auto& x)
        {
            return x.get() == function;
        });
        if(found == result->functions.end())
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

    /// Why can't the variable be modified?
    static std::string_view
    explain_immutable(const Local& local)
    {
        if(local.is_read_only_in_use)
        {
            return "it isn't marked with mut after use";
        }
        switch(local.kind)
        {
        case LocalKind::let_variable: return "it is declared with let";
        case LocalKind::const_variable: return "it is declared with const";
        case LocalKind::parameter: return "the parameter isn't marked with mut";
        case LocalKind::this_parameter: return "only a proc with mut before its name can do that";
        case LocalKind::case_binding: return "it is a copy of the value in the switch";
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
        check_name(name, local.offset);
        if(const auto* found = find_local_or_hidden(name); found != nullptr)
        {
            reporter->error(local.offset, fmt::format("There is already a variable named '{}'", name));
            reporter->note(found->offset, "declared here");
            return;
        }
        if(const auto* symbol = find_entry(symbols, name); symbol != nullptr && std::holds_alternative<const ConstInfo*>(symbol->symbol))
        {
            // still declare it, to not get more errors when it is used
            reporter->error(local.offset, fmt::format("There is already a const named '{}'", name));
            reporter->note(symbol->offset, "declared here");
        }
        if(is_unused == false)
        {
            const auto kind = local.kind == LocalKind::parameter ? "parameter" : "variable";
            local.usage = add_usage(fmt::format("The {} '{}'", kind, name), local.offset, true);
        }
        scopes.back().insert({name, local});
    }

    std::optional<Place>
    find_place(const Expression& expression) const
    {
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
                // a.x could be a part of a.Extended
                const auto type = result->expression_types.find(property.object->uid.value);
                if(type != result->expression_types.end() && type->second.kind == TypeKind::structure)
                {
                    auto path = type->second.structure->find_path(property.name);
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
        return std::nullopt;
    }

    /// Find the let field in a.b.c, or null if there is none.
    const FieldInfo*
    find_let_in_place(const Expression& expression) const
    {
        if(expression.get_type() != ExpressionType::getproperty_expression)
        {
            return nullptr;
        }

        const auto& property = static_cast<const GetPropertyExpression&>(expression);
        const auto type = result->expression_types.find(property.object->uid.value);
        if(type != result->expression_types.end() && type->second.kind == TypeKind::structure)
        {
            const auto path = type->second.structure->find_path(property.name);
            if(path.empty() == false && path.back()->is_let)
            {
                return path.back();
            }
        }
        return find_let_in_place(*property.object);
    }

    /// Report a error if the expression can't be modified. Returns nullopt if it isn't a place.
    std::optional<Place>
    check_mutable(const Expression& expression, std::string_view action)
    {
        auto place = find_place(expression);
        if(place.has_value() == false)
        {
            // unknown variables are already reported
            if(result->expression_types[expression.uid.value].is_error() == false)
            {
                reporter->error(expression.offset, fmt::format("Can't {} this, it isn't a var", action));
            }
            return std::nullopt;
        }

        if(place->root->is_mutable == false)
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', {}", action, place->name, explain_immutable(*place->root)));
        }
        else if(const auto* field = find_let_in_place(expression))
        {
            reporter->error(expression.offset, fmt::format("Can't {} '{}', it is a let field", action, field->name));
            reporter->note(field->offset, "declared here");
        }
        return place;
    }


    // --------------------------------------------------------------------------------------------
    // expression utils

    /// Calculate the type of a expression, expected is only a hint.
    Type
    check(const Expression& expression, const std::optional<Type>& expected)
    {
        expected_type = expected;
        const auto type = expression.accept(this);
        result->expression_types[expression.uid.value] = type;
        if(type.is_error())
        {
            mark_as_dependent(expression);
        }
        return type;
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
        const auto type = check(expression, expected);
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

        report_wrong_type(expression, type, expected.to_string());
        explain_similar_types(type, expected);
        explain_extended(expression, type, expected);
        if(type.underlying() == expected.underlying())
        {
            reporter->note(expression.offset, fmt::format("add #as {} to convert it", expected.to_string()));
        }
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
        result->conversions.insert({expression.uid.value, Conversion{expected.onion, *variant}});
        return true;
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
    }

    /// Two different types could look the same in a error
    void
    explain_similar_types(const Type& type, const Type& expected)
    {
        const auto is_anonymous = [](const Type& x) { return x.strong == nullptr && x.kind == TypeKind::structure && x.structure->is_anonymous(); };
        const auto find_declaration = [](const Type& x) -> const Offset*
        {
            if(x.strong != nullptr) { return &x.strong->offset; }
            if(x.kind == TypeKind::structure) { return &x.structure->offset; }
            if(x.kind == TypeKind::onion) { return &x.onion->offset; }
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

    /// Check both sides of a operator, and return their type if they agree
    Type
    check_operands(const Expression& left, TokenType op, const Offset& op_offset, const Expression& right, const std::optional<Type>& expected)
    {
        const auto left_literal = find_literal_number(left);
        const auto right_literal = find_literal_number(right);
        const auto is_strong_string = expected && expected->strong != nullptr && expected->kind == TypeKind::string;
        auto hint = expected && (expected->is_number() || is_strong_string) ? expected : std::nullopt;

        auto left_type = Type{};
        auto right_type = Type{};
        if(left_literal != LiteralNumber::none && right_literal != LiteralNumber::none)
        {
            if(hint.has_value() == false && (left_literal == LiteralNumber::has_float || right_literal == LiteralNumber::has_float))
            {
                hint = type_from_kind(TypeKind::f32);
            }
            left_type = check(left, hint);
            right_type = check(right, hint);
        }
        else if(left_literal != LiteralNumber::none || (is_string_or_bool_literal(left) && is_string_or_bool_literal(right) == false))
        {
            right_type = check(right, hint);
            left_type = check(left, right_type);
        }
        else
        {
            left_type = check(left, hint);
            right_type = check(right, left_type);
        }

        if(left_type.is_error() || right_type.is_error())
        {
            // both sides have the same type, but a literal could be many types
            if(right_literal == LiteralNumber::none) { add_expected_to_unnamed(left, right_type); }
            if(left_literal == LiteralNumber::none) { add_expected_to_unnamed(right, left_type); }
            return {};
        }

        if(left_type != right_type)
        {
            reporter->error
            (
                op_offset,
                fmt::format("'{}' needs the same type on both sides, but found {} and {}",
                    tokentype_to_string(op), left_type.to_string(), right_type.to_string())
            );
            return {};
        }

        return left_type;
    }

    /// Returns the result of the operator, or a error
    Type
    check_operator(TokenType op, const Offset& op_offset, const Type& type)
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
            case TokenType::MINUS: case TokenType::STAR: case TokenType::SLASH:
                return {type.is_number(), type};
            case TokenType::PERCENT:
                return {type.is_int(), type};
            case TokenType::LESS: case TokenType::LESS_EQUAL: case TokenType::GREATER: case TokenType::GREATER_EQUAL:
                return {type.is_number(), boolean};
            case TokenType::EQUAL_EQUAL: case TokenType::BANG_EQUAL:
                return {type.is_number() || type.kind == TypeKind::string || type.kind == TypeKind::boolean, boolean};
            default:
                assert(false && "unhandled operator");
                return {false, {}};
            }
        }();

        if(is_ok == false)
        {
            reporter->error(op_offset, fmt::format("'{}' can't be used with {}", tokentype_to_string(op), type.to_string()));
            return {};
        }

        return result_type;
    }

    Type
    check_int_literal(const Offset& offset, u64 value, bool is_negative, const std::optional<Type>& expected)
    {
        const auto type = expected && expected->is_number() ? *expected : type_from_kind(TypeKind::i64);

        const auto max = [&]() -> u64
        {
            // negative numbers have room for one more
            const u64 extra = is_negative ? 1 : 0;
            switch(type.kind)
            {
            case TypeKind::i32: return static_cast<u64>(std::numeric_limits<std::int32_t>::max()) + extra;
            case TypeKind::i64: return static_cast<u64>(std::numeric_limits<std::int64_t>::max()) + extra;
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
        if(std::holds_alternative<bool>(x.value)) { return use_expected(TypeKind::boolean); }
        if(std::holds_alternative<std::string>(x.value)) { return use_expected(TypeKind::string); }
        if(const auto* i = std::get_if<u64>(&x.value)) { return check_int_literal(x.offset, *i, false, expected_type); }

        const auto type = expected_type && expected_type->is_float() ? *expected_type : type_from_kind(TypeKind::f32);
        if(type.kind == TypeKind::f32 && std::get<double>(x.value) > static_cast<double>(std::numeric_limits<float>::max()))
        {
            reporter->error(x.offset, "The number doesn't fit in f32");
        }
        return type;
    }

    /// Only changes what the type is called, so the value is always the same.
    Type
    on_as_expression(const AsExpression& x) override
    {
        const auto target = x.type ? resolve_type(*x.type) : Type{};

        // a function that isn't decided could return any type that can be converted
        const auto is_unnamed = skip_grouping(*x.value).get_type() == ExpressionType::unnamedcall_expression;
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

        if(type.is_error() || target.is_error() || type.underlying() == target.underlying() || add_variant_conversion(*x.value, type, target))
        {
            return target;
        }

        reporter->error(x.offset, fmt::format("Can't use {} as {}, #as needs types that are declared from the same type", type.to_string(), target.to_string()));
        if(type.is_number() && target.is_number())
        {
            reporter->note(x.offset, "the functions in the convert module can change the value to another type of number");
        }
        return target;
    }

    /// The part of a expression that is passed by reference in the generated code
    const Expression&
    skip_casts(const Expression& expression) const
    {
        const auto* x = &skip_grouping(expression);
        while(x->get_type() == ExpressionType::as_expression)
        {
            const auto& value = *static_cast<const AsExpression*>(x)->value;
            if(result->conversions.contains(value.uid.value))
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
        result->pipelines.insert({x.uid.value, id});

        pipelines.emplace_back(Pipeline{id, type, false, narrow_pipelines ? find_unnamed(*x.left) : std::nullopt});
        const auto result_type = check(*x.right, expected);
        if(pipelines.back().is_used == false)
        {
            reporter->error(x.right->offset, "The right side of |> needs to use the value, write $ where it should be");
        }
        pipelines.pop_back();

        return result_type;
    }

    Type
    on_placeholder_expression(const PlaceholderExpression& x) override
    {
        if(pipelines.empty())
        {
            reporter->error(x.offset, "$ can only be used on the right side of |>");
            return {};
        }

        auto& pipeline = pipelines.back();
        pipeline.is_used = true;
        result->pipelines.insert({x.uid.value, pipeline.id});
        if(pipeline.unnamed)
        {
            unnamed_from_expression.insert({x.uid.value, *pipeline.unnamed});
            if(expected_type)
            {
                add_expected_to_unnamed(x, *expected_type);
            }
        }
        return pipeline.type;
    }

    Type
    on_grouping_expression(const GroupingExpression& x) override
    {
        return check(*x.expression, expected_type);
    }

    Type
    on_unary_expression(const UnaryExpression& x) override
    {
        if(x.op == TokenType::BANG)
        {
            check_convertible(*x.right, type_from_kind(TypeKind::boolean));
            return type_from_kind(TypeKind::boolean);
        }

        assert(x.op == TokenType::MINUS);

        // the smallest int doesn't fit without the minus
        if(x.right->get_type() == ExpressionType::literal_expression)
        {
            const auto& value = static_cast<const LiteralExpression&>(*x.right).value;
            if(const auto* i = std::get_if<u64>(&value))
            {
                const auto type = check_int_literal(x.offset, *i, true, expected_type);
                result->expression_types[x.right->uid.value] = type;
                return type;
            }
        }

        const auto type = check(*x.right, expected_type);
        if(type.is_error() == false && type.is_number() == false)
        {
            report_wrong_type(*x.right, type, "a number");
            return {};
        }
        return type;
    }

    Type
    on_binary_expression(const BinaryExpression& x) override
    {
        const auto is_calculation =
               x.op == TokenType::PLUS || x.op == TokenType::MINUS
            || x.op == TokenType::STAR || x.op == TokenType::SLASH || x.op == TokenType::PERCENT;
        const auto hint = is_calculation ? expected_type : std::nullopt;
        const auto type = check_operands(*x.left, x.op, x.op_offset, *x.right, hint);
        return check_operator(x.op, x.op_offset, type);
    }

    Type
    on_logical_expression(const LogicalExpression& x) override
    {
        const auto boolean = type_from_kind(TypeKind::boolean);
        check_convertible(*x.left, boolean);
        check_convertible(*x.right, boolean);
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
            result->variables.insert({x.uid.value, VariableInfo{nullptr, local->narrow_id}});
            return local->type;
        }

        if(report_if_hidden(x.name, x.offset))
        {
            return {};
        }

        if(const auto* constant = find_symbol<ConstInfo>(x.name))
        {
            result->variables.insert({x.uid.value, VariableInfo{constant, std::nullopt}});
            if(constant->error)
            {
                reporter->mark_as_failed(*constant->error);
            }
            return constant->type;
        }

        const auto* structure = current_structure();
        if(x.name == this_name)
        {
            reporter->error(x.offset, "'this' can only be used in functions that are declared in a struct");
        }
        else if(structure != nullptr && structure->find_path(x.name).empty() == false)
        {
            reporter->error(x.offset, fmt::format("There is no variable named '{}', write this.{} to use the field", x.name, x.name));
        }
        else
        {
            reporter->error(x.offset, fmt::format("There is no variable named '{}'", x.name));
        }
        return {};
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
        const auto type = check(*x.object, std::nullopt);
        if(type.is_error())
        {
            return {};
        }

        if(type.kind == TypeKind::onion)
        {
            reporter->error(x.name_offset, fmt::format("Use a switch with case X(name) to get values from the union '{}'", type.to_string()));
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
            if(type.kind == TypeKind::structure && type.structure->find_function(x.name).function != nullptr)
            {
                reporter->error(x.name_offset, fmt::format("'{}' is a function, add () after it to call it", x.name));
                return {};
            }
            reporter->error(x.name_offset, fmt::format("There is no field named '{}' in {}", x.name, type.to_string()));
            return {};
        }

        return path.back()->type;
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
        if(type.structure->is_anonymous() == false)
        {
            reporter->error(x.offset, fmt::format("The struct has a name, add '{}' before '{{'", type.to_string()));
            return {};
        }
        return type;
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
                reporter->error(offset, fmt::format("The field '{}' needs a value", field.name));
            }
        }
    }

    Type
    on_structliteral_expression(const StructLiteralExpression& x) override
    {
        const auto type = x.type ? resolve_type(*x.type) : find_type_of_anonymous_literal(x);
        const auto* structure = type.kind == TypeKind::structure ? type.structure : nullptr;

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
            check_convertible(*field.value, info != nullptr ? info->type : Type{});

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

        if(structure == nullptr)
        {
            return {};
        }

        // if the value to copy has a error, then we don't know what is missing
        if(is_spread_ok)
        {
            check_missing_fields(*structure, spread_type.structure, names, x.type ? x.type->offset : x.offset);
        }

        result->struct_literals.insert({x.uid.value, structure});
        return type;
    }

    Type
    on_call_expression(const CallExpression& x) override
    {
        const auto* member = x.callee->get_type() == ExpressionType::getproperty_expression
            ? static_cast<const GetPropertyExpression*>(x.callee.get())
            : nullptr;
        const auto found_member = member != nullptr ? find_member_function(*member) : FoundFunction{};
        const auto* function = member != nullptr ? found_member.function : find_callee(*x.callee);
        if(function == nullptr)
        {
            // still check the arguments to find more errors
            for(const auto& argument: x.arguments)
            {
                check(*argument.value, std::nullopt);
            }
            return {};
        }

        result->calls.insert({x.uid.value, function});
        if(current_function != nullptr)
        {
            current_function->calls.emplace_back(CallSite{function, x.offset, current_statement});
        }

        const auto& name = function->declaration->name;
        const std::size_t first_parameter = member != nullptr ? 1 : 0;
        const auto parameter_count = function->parameters.size() - first_parameter;
        if(parameter_count != x.arguments.size())
        {
            reporter->error
            (
                x.offset,
                fmt::format("'{}' needs {} argument(s) but got {}", name, parameter_count, x.arguments.size())
            );
        }

        struct Reference
        {
            Place place;
            bool is_mutable;
            Offset offset;
        };
        std::vector<Reference> references;

        if(member != nullptr)
        {
            // what is before the . is the argument for this, the type is already correct
            const auto& object = *member->object;
            const auto is_mutable = function->parameters[0].is_mutable;
            auto place = is_mutable ? check_mutable(object, "modify") : find_place(skip_casts(object));
            if(place)
            {
                for(const auto* embedded: found_member.path)
                {
                    place->path.emplace_back(embedded->name);
                }
                references.emplace_back(Reference{std::move(*place), is_mutable, object.offset});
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
            if(parameter.is_mutable == false)
            {
                if(argument.mut)
                {
                    reporter->error(*argument.mut, fmt::format("'{}' doesn't modify '{}', remove mut", name, parameter.name));
                }

                check_convertible(value, parameter.type);

                const auto is_copy = parameter.type.is_passed_by_value() || result->conversions.contains(value.uid.value);
                if(auto place = find_place(skip_casts(value)); place && is_copy == false)
                {
                    references.emplace_back(Reference{std::move(*place), false, value.offset});
                }
                continue;
            }

            if(argument.mut.has_value() == false)
            {
                reporter->error(value.offset, fmt::format("'{}' modifies '{}', add mut before the argument", name, parameter.name));
            }

            // a converted value would be a copy, so it has to be the exact type
            const auto type = check(value, parameter.type);
            if(parameter.type.is_error())
            {
                mark_as_dependent(value);
            }
            if(type.is_error() == false && parameter.type.is_error() == false && type != parameter.type)
            {
                report_wrong_type(value, type, parameter.type.to_string());
                explain_extended(value, type, parameter.type);
            }

            if(auto place = check_mutable(value, "modify"))
            {
                references.emplace_back(Reference{std::move(*place), true, value.offset});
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

        return find_return_type(function, x.offset);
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
        reporter->mark_as_failed(describe_error(x.offset, "The function to call isn't decided"));

        const auto is_expected_known = expected_type && expected_type->is_error() == false;
        auto call = UnnamedCall
        {
            x.name, x.offset, current_function, {},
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
                check_mutable(value, "modify");
            }

            const auto& source = value.offset.source->source;
            auto text = source.substr(value.offset.start, value.offset.end - value.offset.start);
            if(text.find('\n') != std::string::npos)
            {
                text = "...";
            }

            call.arguments.emplace_back(UnnamedArgument
            {
                type, find_literal_number(value), argument.mut.has_value(), std::move(text), name
            });
        }

        unnamed_from_expression.insert({x.uid.value, unnamed.calls.size()});
        unnamed.calls.emplace_back(std::move(call));
        return {};
    }

    /// needs to be called after everything is checked
    void
    find_usable_functions()
    {
        for(const auto& [name, entry]: symbols)
        {
            if(const auto* function = std::get_if<const FunctionInfo*>(&entry.symbol))
            {
                unnamed.usable.insert(*function);
            }
        }
    }

    /// Checks what is before the . and reports a error if there is no such function in it.
    FoundFunction
    find_member_function(const GetPropertyExpression& callee)
    {
        const auto type = check(*callee.object, std::nullopt);
        if(type.is_error())
        {
            return {};
        }
        if(type.kind == TypeKind::nothing)
        {
            reporter->error(callee.object->offset, "This doesn't return a value");
            return {};
        }

        const auto* structure = type.kind == TypeKind::structure ? type.structure : nullptr;
        auto found = structure != nullptr ? structure->find_function(callee.name) : FoundFunction{};
        if(found.function != nullptr)
        {
            return found;
        }

        if(structure != nullptr && structure->find_path(callee.name).empty() == false)
        {
            reporter->error(callee.name_offset, fmt::format("'{}' isn't a function", callee.name));
        }
        else if(structure != nullptr && structure->has_unknown_fields())
        {
            // the error is already reported
            mark_as_dependent(callee);
        }
        else
        {
            reporter->error(callee.name_offset, fmt::format("There is no function named '{}' in {}", callee.name, type.to_string()));
        }
        return {};
    }

    const FunctionInfo*
    find_callee(const Expression& callee)
    {
        if(callee.get_type() != ExpressionType::variable_expression)
        {
            reporter->error(callee.offset, "Only functions can be called");
            return nullptr;
        }

        const auto& name = static_cast<const VariableExpression&>(callee).name;
        if(report_if_hidden(name, callee.offset))
        {
            return nullptr;
        }

        const auto is_known = find_local(name) != nullptr || symbols.contains(name) || local_types.contains(name);
        const auto* function = find_local(name) == nullptr ? find_symbol<FunctionInfo>(name) : nullptr;
        const auto* structure = current_structure();
        if(is_known == false && structure != nullptr && structure->find_function(name).function != nullptr)
        {
            reporter->error(callee.offset, fmt::format("There is no function named '{}', write this.{}() to call the one in the struct", name, name));
        }
        else if(function == nullptr)
        {
            reporter->error
            (
                callee.offset,
                is_known ? fmt::format("'{}' isn't a function", name) : fmt::format("There is no function named '{}'", name)
            );
        }
        return function;
    }


    // --------------------------------------------------------------------------------------------
    // statements

    void
    check_statements(const std::vector<std::shared_ptr<Statement>>& statements)
    {
        for(const auto& statement: statements)
        {
            check_statement(*statement);
        }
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
            result->failed_statements.insert({statement.uid.value, std::move(*failure)});
        }
    }

    void
    on_error_statement(const ErrorStatement& x) override
    {
        // could have been a return
        auto_return.has_error = true;
        reporter->mark_as_failed(x.message);
    }

    void
    on_block_statement(const BlockStatement& x) override
    {
        scopes.emplace_back();
        check_statements(x.statements);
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
        scopes.pop_back();
        first_visible_scope = old_first_visible_scope;

        // not visible in the section, so they can have the same names as the variables in it
        for(std::size_t index = 0; index < x.exports.size(); index += 1)
        {
            const auto& variable = *x.exports[index];
            result->variable_types.insert({variable.uid.value, types[index]});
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
        const auto* last = x.expression.get();
        while(last->get_type() == ExpressionType::pipeline_expression)
        {
            last = static_cast<const PipelineExpression*>(last)->right.get();
        }

        unused_value = last;
        check(*x.expression, std::nullopt);
        unused_value = nullptr;

        if(last->get_type() != ExpressionType::call_expression && last->get_type() != ExpressionType::unnamedcall_expression)
        {
            reporter->error(x.expression->offset, "This does nothing, only calls can be used as statements");
        }
    }

    void
    on_if_statement(const IfStatement& x) override
    {
        check_convertible(*x.condition, type_from_kind(TypeKind::boolean));
        check_statement(*x.then_branch);
        if(x.else_branch)
        {
            check_statement(*x.else_branch);
        }
    }

    void
    on_while_statement(const WhileStatement& x) override
    {
        check_convertible(*x.condition, type_from_kind(TypeKind::boolean));
        check_statement(*x.body);
    }

    void
    on_return_statement(const ReturnStatement& x) override
    {
        if(is_returning_auto(*current_function->declaration))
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
        else if(expected.kind == TypeKind::nothing)
        {
            check(*x.value, std::nullopt);
            reporter->error(x.value->offset, fmt::format("'{}' has no return type, so it can't return a value", name));
        }
        else
        {
            check_convertible(*x.value, expected);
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
            if(type.kind == TypeKind::nothing)
            {
                reporter->error(offset, "This doesn't return a value");
                type = {};
            }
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
        const auto type = check_initializer(x);
        const auto kind =
            x.kind == VariableKind::var_variable ? LocalKind::var_variable :
            x.kind == VariableKind::let_variable ? LocalKind::let_variable :
            LocalKind::const_variable;

        result->variable_types.insert({x.uid.value, type});
        declare_local(x.name, Local{kind, type, x.name_offset, kind == LocalKind::var_variable, std::nullopt, std::nullopt}, check_attributes(x.attributes));
    }

    void
    on_assign_statement(const AssignStatement& x) override
    {
        if(is_ignored(x))
        {
            if(check(*x.value, std::nullopt).kind == TypeKind::nothing)
            {
                reporter->error(x.value->offset, "This doesn't return a value, so there is nothing to ignore");
            }
            return;
        }

        // assigning to a local variable isn't a use, but a mut parameter is visible to the caller
        const auto place = find_place(*x.target);
        const auto usage = place && place->root->kind != LocalKind::parameter ? place->root->usage : std::nullopt;
        const auto was_used = usage && usages[*usage].is_used;

        const auto type = check(*x.target, std::nullopt);
        check_mutable(*x.target, "change");

        if(usage)
        {
            usages[*usage].is_used = was_used;
            usages[*usage].is_assigned = true;
        }

        if(x.op == TokenType::EQUAL)
        {
            check_convertible(*x.value, type);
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
            case TokenType::PERCENTEQ: return TokenType::PERCENT;
            default: assert(false && "unhandled assignment"); return TokenType::PLUS;
            }
        }();
        if(check_operator(op, x.target->offset, type).is_error() == false)
        {
            check_convertible(*x.value, type);
        }
        else
        {
            check(*x.value, std::nullopt);
        }
    }

    void
    on_switch_statement(const SwitchStatement& x) override
    {
        const auto type = check(*x.subject, std::nullopt);
        const auto* onion = type.kind == TypeKind::onion ? type.onion : nullptr;
        if(onion == nullptr && type.is_error() == false)
        {
            report_wrong_type(*x.subject, type, "a union");
        }
        if(onion != nullptr && onion->variants.empty())
        {
            mark_as_dependent(*x.subject);
        }

        // the subject can be narrowed if it is a variable, otherwise a case needs a binding to use the value
        std::optional<Local> subject;
        std::string subject_name;
        if(x.subject->get_type() == ExpressionType::variable_expression)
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

        auto info = SwitchInfo{next_switch_id++, {}};
        std::unordered_set<std::string> handled;

        for(const auto& c: x.cases)
        {
            const auto variant = onion != nullptr ? onion->find_variant(c.variant) : std::nullopt;
            if(onion != nullptr && variant.has_value() == false)
            {
                reporter->error(c.variant_offset, fmt::format("There is no variant named '{}' in '{}'", c.variant, onion->name));
            }
            if(handled.insert(c.variant).second == false)
            {
                reporter->error(c.variant_offset, fmt::format("There is already a case for '{}'", c.variant));
            }

            const auto variant_type = variant ? type_from_struct(onion->variants[*variant]) : Type{};
            auto case_info = SwitchCaseInfo{variant.value_or(0), std::nullopt};

            scopes.emplace_back();
            if(c.binding)
            {
                declare_local
                (
                    c.binding->name,
                    Local{LocalKind::case_binding, variant_type, c.binding->offset, false, std::nullopt, std::nullopt},
                    check_attributes(c.binding->attributes)
                );
            }
            else if(subject)
            {
                case_info.narrow_id = next_narrow_id++;
                auto narrowed = *subject;
                narrowed.type = variant_type;
                narrowed.narrow_id = case_info.narrow_id;
                scopes.back().insert({subject_name, narrowed});
            }
            check_statements(c.body);
            scopes.pop_back();

            info.cases.emplace_back(case_info);
        }

        if(onion != nullptr)
        {
            for(const auto* variant: onion->variants)
            {
                if(handled.contains(variant->name) == false)
                {
                    reporter->error(x.offset, fmt::format("The switch has no case for '{}'", variant->name));
                }
            }
        }

        result->switches.insert({x.uid.value, std::move(info)});
    }
};


// --------------------------------------------------------------------------------------------
// purity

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

                if(function->cpp_code)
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
                    module->failed_statements.try_emplace(*call.statement, describe_error(call.offset, message));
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
    ErrorHandler* error_handler
)
{
    // the program doesn't use these modules, so errors in them only mean that they can't be suggested
    IgnoreErrors ignore_errors;
    std::vector<std::unique_ptr<CheckedModule>> not_imported;
    for(const auto& module: program.not_imported)
    {
        const auto has_imports = std::all_of(module->imports.begin(), module->imports.end(), [&](const ImportDeclaration& import)
        {
            return exports_from_module.contains(import.module_name);
        });
        if(has_imports == false)
        {
            continue;
        }

        auto checked = std::make_unique<CheckedModule>();
        checked->module = module;
        auto reporter = Reporter{&ignore_errors};
        auto checker = ModuleChecker{&reporter, exports_from_module, checked.get(), false, options.narrow_pipelines};
        checker.run();
        if(reporter.errors == 0)
        {
            exports_from_module.insert({module->name, std::move(checker.exports)});
            modules.emplace_back(checked.get());
            not_imported.emplace_back(std::move(checked));
        }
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
    const FunctionInfo* ret = nullptr;
    for(const auto& function: module.functions)
    {
        if(function->structure != nullptr || function->declaration->name != "main")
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
        if(type.is_error() == false && type.kind != TypeKind::nothing && type.is_int() == false)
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


std::string
function_to_string(const FunctionInfo& function)
{
    const auto& name = function.declaration->name;
    return function.structure != nullptr ? type_from_struct(function.structure).to_string() + "." + name : name;
}


CheckedProgram
check_program(const Program& program, ErrorHandler* error_handler, const SuggestionOptions& options)
{
    CheckedProgram result;
    auto reporter = Reporter{error_handler};
    std::map<std::string, ModuleExports> exports_from_module;
    std::vector<std::unique_ptr<ModuleChecker>> checkers;

    for(const auto& module: program.modules)
    {
        result.modules.emplace_back(std::make_unique<CheckedModule>());
        result.modules.back()->module = module;

        const auto is_main = module == program.modules.back();
        checkers.emplace_back(std::make_unique<ModuleChecker>(&reporter, exports_from_module, result.modules.back().get(), is_main, options.narrow_pipelines));
        checkers.back()->run();
        exports_from_module.insert({module->name, checkers.back()->exports});
    }

    std::vector<const CheckedModule*> modules;
    for(const auto& module: result.modules)
    {
        modules.emplace_back(module.get());
    }
    check_purity(result, find_impure_procs(modules), &reporter);

    const auto has_unnamed = std::any_of(checkers.begin(), checkers.end(), [](const auto& checker)
    {
        return checker->unnamed.calls.empty() == false;
    });
    if(has_unnamed)
    {
        reporter.errors += check_unnamed_calls(program, checkers, exports_from_module, std::move(modules), options, error_handler);
    }

    if(result.modules.empty() == false)
    {
        std::optional<std::string> error;
        reporter.failure = &error;
        result.main = find_main(*result.modules.back(), &reporter);
        reporter.failure = nullptr;
        result.main_error = error.value_or("");
    }

    // things could look unused because of a error
    if(reporter.errors == 0)
    {
        std::unordered_set<const FunctionInfo*> called;
        for(const auto& module: result.modules)
        {
            for(const auto& function: module->functions)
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
        }
        for(const auto& checker: checkers)
        {
            checker->mark_members_as_used(called);
            checker->report_unused();
        }
    }

    result.errors = reporter.errors;
    return result;
}


}
