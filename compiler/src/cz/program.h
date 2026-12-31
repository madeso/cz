#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cz_ast.h"


namespace cz
{

/// What the names of all modules in the standard library start with, in the same way as for other libraries
constexpr std::string_view standard_library_name = "std";

/// Has the types for t-strings
constexpr std::string_view template_module_name = "std/template";
// The test runner calls this before a test, so the same seed always gives the same values
constexpr std::string_view random_module_name = "std/random";
constexpr std::string_view set_seed_name = "set_seed";

/// What has to be implemented to use `??` and `?.`
constexpr std::string_view nullish_module_name = "std/nullish";
constexpr std::string_view nullish_trait_name = "Nullish";

struct Documentation;

/// `name` or `name : local_name`
struct ImportedName
{
    std::vector<Attribute> attributes;
    std::string name;
    Offset offset;
    std::string local_name; // what it is called in this module, the same as name if nothing is written
    Offset local_offset;
};

/// `#all` or `#all : name`
struct ImportedAll
{
    std::vector<Attribute> attributes;
    Offset offset;
    std::string name = {}; // everything is used as `name.something`, or empty if it is used directly
    Offset name_offset;
};

/// Either `from a import b;` or `from a export b;`
struct ImportDeclaration
{
    bool is_export; // pass the names on to other modules, instead of using them in this module
    std::string module_name; // what is written, until modules.cc has found the module and changes it to Module::name
    Offset module_offset;
    std::vector<ImportedName> names; // with #all it is empty until modules.cc has found the module, and then it is everything in it
    bool is_failed = false; // the module couldn't be loaded, and that is already reported
    bool is_for_templates = false; // it isn't in the source, the module has a t-string
    bool is_file = false; // `from "./a" import b;`, it is always relative to this file
    std::string written_name = {}; // what module_name was before the module was found, empty if it isn't searched for yet
    std::optional<ImportedAll> all = {};
};

struct FunctionDeclaration;

struct StructDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    std::string name;
    Offset offset;
    std::vector<FieldDeclaration> fields;
    std::vector<FunctionDeclaration> functions = {};
    std::vector<TypeParameter> type_parameters = {}; // it is generic if there are any
    std::vector<HintVariable> hint_variables = {};
    StructKind kind = StructKind::regular;
    bool is_interface = false; // `interface Name {}`, it only has functions without a body
    std::vector<TypeName> traits = {}; // `struct Name: TraitA, TraitB`, it is a error if the struct doesn't have them
    std::shared_ptr<const Documentation> documentation = nullptr;
};

/// `#range min...max`, `#mod modulus` and `#fixed step` after a type
struct NumberRulesDeclaration
{
    struct Range
    {
        Offset offset;
        std::shared_ptr<Expression> min; // both could be missing, but not at the same time
        std::shared_ptr<Expression> max;
    };
    struct Value
    {
        Offset offset;
        std::shared_ptr<Expression> value;
    };
    std::optional<Range> range;
    std::optional<Value> modulus;
    std::optional<Value> step;

    bool is_empty() const { return range.has_value() == false && modulus.has_value() == false && step.has_value() == false; }
};

/// `type Name = type;` or `alias Name = type;`
struct TypedefDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    bool is_strong; // is it a new type, or only another name?
    std::string name;
    Offset offset;
    TypeName type;
    std::vector<TypeParameter> type_parameters = {}; // it is generic if there are any
    std::shared_ptr<const Documentation> documentation = nullptr;
    NumberRulesDeclaration rules = {};
};

struct VariantDeclaration
{
    std::string name;
    Offset offset;
    std::optional<std::vector<FieldDeclaration>> fields; // nullopt if this refers to a existing struct
    std::shared_ptr<const Documentation> documentation = nullptr;
};

struct UnionDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    std::string name;
    Offset offset;
    std::vector<VariantDeclaration> variants;
    std::vector<TypeParameter> type_parameters = {}; // it is generic if there are any
    std::shared_ptr<const Documentation> documentation = nullptr;
};

struct EnumValueDeclaration
{
    std::string name;
    Offset offset;
    std::shared_ptr<Expression> value; // null if it is counted from the one before it
    std::shared_ptr<const Documentation> documentation = nullptr;
};

/// `enum Name { A, B = 4 }` or `enum #bitset Name: i32 { A, B }`
struct EnumDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    bool is_bitset;
    std::string name;
    Offset offset;
    std::optional<TypeName> size;
    std::vector<EnumValueDeclaration> values;
    std::vector<TypeParameter> type_parameters = {}; // always empty, enums can't be generic
    std::shared_ptr<const Documentation> documentation = nullptr;
};

struct ConstDeclaration
{
    bool is_exported;
    std::shared_ptr<VarStatement> variable; // has the attributes
    std::shared_ptr<const Documentation> documentation = nullptr;
};

struct ParameterDeclaration
{
    std::vector<Attribute> attributes;
    bool is_mutable;
    std::string argument_name; // that is written in the call, empty if there is no name
    std::string name; // in the function
    Offset offset;
    TypeName type;
    bool is_moved = false; // the function takes over the value, and the argument can't be used after the call
};

enum class FunctionKind
{
    func, proc
};

struct FunctionDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    FunctionKind kind;
    std::string name;
    Offset offset;
    std::vector<ParameterDeclaration> parameters;
    std::optional<TypeName> return_type;
    std::optional<std::vector<std::shared_ptr<Statement>>> body; // nullopt if there is only a declaration

    // declared anywhere in the body, can be used in all of it
    std::vector<StructDeclaration> structs;
    std::vector<UnionDeclaration> unions;
    std::vector<TypedefDeclaration> typedefs;
    std::vector<EnumDeclaration> enums;

    bool is_this_mutable = false; // only for functions in a struct, `proc mut name()`

    std::optional<std::string> syntax_error; // the function can't be used, but it is known that it exists
    std::vector<FunctionHint> hints = {};
    std::vector<TypeParameter> type_parameters = {}; // it is generic if there are any
    bool is_static = false; // only for functions in a struct, there is no this
    bool has_macro_calls = false;
    bool is_lambda = false; // it is a value and has no name, the name is only used in messages
    bool is_single_value = false; // only for a lambda, `=> value` where the value can also be a call that returns nothing
    std::shared_ptr<const Documentation> documentation = nullptr;
    std::optional<std::string> test_name = {}; // set for a `#test "name" {}`, empty if there is none. It is a proc that nothing can call
    std::vector<std::string> test_tags = {}; // `#test "name" [slow, math] {}`
};

/// `#overload func name { a, b };`, a name for several functions where the types of the arguments decide which one is called
struct OverloadDeclaration
{
    struct Function
    {
        std::string name; // could be more than one function, or another overload
        Offset offset;
    };
    std::vector<Attribute> attributes;
    bool is_exported;
    FunctionKind kind;
    std::string name;
    Offset offset;
    std::vector<Function> functions;
    std::shared_ptr<const Documentation> documentation = nullptr;
};

/// `trait Name<T> { func size(): int; }`, all structs with the functions have the trait
struct TraitDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    std::string name;
    Offset offset;
    std::vector<FunctionDeclaration> functions; // without a body
    std::vector<TypeParameter> type_parameters;
    std::shared_ptr<const Documentation> documentation = nullptr;
};

/// `#define @name(parameters): Body {}`. The body runs while compiling, and what is after #emit is the generated code.
struct MacroDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    std::string name; // starts with @
    Offset offset;
    std::vector<MacroParameter> parameters;
    std::vector<std::shared_ptr<Statement>> body;
    std::optional<std::string> error; // the macro can't be used, but it is known that it exists
    std::shared_ptr<const Documentation> documentation = nullptr;
};

/// Something that a macro uses, but that belongs to the module with the macro
struct MacroName
{
    std::string module_name;
    std::string name;
};

/// A argument that a macro has inserted, where the parameter isn't mut
struct ReadOnlyInMacro
{
    std::string name; // of the parameter
    Offset offset;
    bool is_name; // is it a Ident? The macro could also declare a variable with that name
};

/// `#example title { code }` in a #doc. The code is only checked and generated if the examples are asked for.
struct DocumentationExample
{
    Offset offset;
    std::string title;
    std::string source; // as it is written, without the indentation
    std::vector<ImportDeclaration> imports;
    std::shared_ptr<const FunctionDeclaration> function; // the code, as a proc without arguments
    std::set<std::string> names; // everything that could be declared in the module with the documentation
    std::vector<std::shared_ptr<EmbeddedFile>> embedded = {};
    bool has_unnamed_calls = false;
};

/// A tag with a name, like `#param name text`
struct DocumentationTag
{
    std::string name;
    Offset offset; // of the name
    std::string text; // markdown
};

/// `#doc { text }` in front of a declaration, or `#doc #module { text }`
struct Documentation
{
    Offset offset;
    bool is_module = false;
    bool has_error = false; // that already is reported
    std::string text = {}; // markdown
    std::vector<DocumentationTag> parameters = {};
    std::optional<DocumentationTag> result = {}; // `#return text`, it has no name
    std::vector<DocumentationTag> see = {};
    std::vector<DocumentationExample> examples = {};
};

/// The content of a single file.
struct Module
{
    std::string name;
    std::shared_ptr<Source> source;

    std::shared_ptr<const Documentation> documentation;
    std::vector<ImportDeclaration> imports;
    std::vector<StructDeclaration> structs;
    std::vector<UnionDeclaration> unions;
    std::vector<TypedefDeclaration> typedefs;
    std::vector<EnumDeclaration> enums;
    std::vector<TraitDeclaration> traits;
    std::vector<ConstDeclaration> consts;
    std::vector<FunctionDeclaration> functions;
    std::vector<OverloadDeclaration> overloads;
    std::vector<std::shared_ptr<MacroDeclaration>> macros;
    std::vector<std::shared_ptr<EmbeddedFile>> embedded; // everywhere they are used, except for the examples in the documentation

    // the first ids that aren't used
    u64 next_statement_uid = 0;
    u64 next_expression_uid = 0;

    // these are known after the macros are expanded
    std::map<std::string, MacroName> macro_names; // in the expanded code
    std::set<std::string> used_in_generic; // names that are written in generic functions and types, that aren't checked until something uses them
    std::set<std::string> used_macros; // that are called in this module
    std::set<std::string> used_in_macros; // names that are used by the macros in this module
    std::vector<std::pair<std::string, Offset>> unused_in_macros; // descriptions of variables
    std::set<std::string> read_in_macros; // variables that are declared and read in a macro, but what reads it could be in code that wasn't generated
    std::unordered_map<u64, std::set<std::string>> ignored_in_macros; // names in arguments and bodies that a macro didn't use, from the id of a block
    std::set<std::string> ignored_members; // names after a dot in those
    std::unordered_map<u64, ReadOnlyInMacro> read_only_in_macros; // from the id of a expression
    std::set<std::pair<const Source*, std::size_t>> declared_by_macros; // where the caller has written the name of a variable that the macro declares
    bool has_macro_errors = false;

    bool has_unnamed_calls = false;
    std::set<std::string> imports_in_documentation; // that are used in a #see

    /// From a library that the program uses. It is a part of the program, but its tests and examples belong to the library.
    bool is_in_library = false;
    bool is_standard = false; // from the standard library
    std::string library = {}; // the first part of the name if it is in a library, also when it is the library that is compiled

    /// The name without the library
    std::string
    short_name() const { return library.empty() ? name : name.substr(library.size() + 1); }
};

/// All files needed to build a program.
struct Program
{
    /// A module is always after the modules it imports.
    std::vector<std::shared_ptr<Module>> modules;

    /// The one with the main function, null if there isn't one.
    std::shared_ptr<Module> main_module = nullptr;

    /// The names of the modules are relative to this. For the ones in a library it is the name of the library and the path in it.
    std::filesystem::path root;

    /// Is it a error if there is no main function?
    bool needs_main = true;

    /// Modules that could be imported but aren't, only used for suggestions. Sorted in the same way.
    std::vector<std::shared_ptr<Module>> not_imported;

    /// Is it a program that runs the tests? Otherwise they are only checked.
    bool is_tests = false;
};

}
