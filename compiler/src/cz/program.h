#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cz_ast.h"


namespace cz
{

struct ImportedName
{
    std::vector<Attribute> attributes;
    std::string name;
    Offset offset;
};

/// Either `from a import b;` or `from a export b;`
struct ImportDeclaration
{
    bool is_export; // pass the names on to other modules, instead of using them in this module
    std::string module_name;
    Offset module_offset;
    std::vector<ImportedName> names;
    bool is_failed = false; // the module couldn't be loaded, and that is already reported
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
    std::vector<TypeName> traits = {}; // `struct Name: TraitA, TraitB`, it is a error if the struct doesn't have them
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
};

struct VariantDeclaration
{
    std::string name;
    Offset offset;
    std::optional<std::vector<FieldDeclaration>> fields; // nullopt if this refers to a existing struct
};

struct UnionDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    std::string name;
    Offset offset;
    std::vector<VariantDeclaration> variants;
    std::vector<TypeParameter> type_parameters = {}; // it is generic if there are any
};

struct ConstDeclaration
{
    bool is_exported;
    std::shared_ptr<VarStatement> variable; // has the attributes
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

    bool is_this_mutable = false; // only for functions in a struct, `proc mut name()`

    std::optional<std::string> syntax_error; // the function can't be used, but it is known that it exists
    std::vector<FunctionHint> hints = {};
    std::vector<TypeParameter> type_parameters = {}; // it is generic if there are any
    bool is_static = false; // only for functions in a struct, there is no this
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
};

/// The content of a single file.
struct Module
{
    std::string name;
    std::shared_ptr<Source> source;

    std::vector<ImportDeclaration> imports;
    std::vector<StructDeclaration> structs;
    std::vector<UnionDeclaration> unions;
    std::vector<TypedefDeclaration> typedefs;
    std::vector<TraitDeclaration> traits;
    std::vector<ConstDeclaration> consts;
    std::vector<FunctionDeclaration> functions;

    bool has_unnamed_calls = false;

    /// Set if the file is in a sub folder, like "shapes/area.cz". It needs to be moved before it can be imported.
    std::string sub_folder_path;
};

/// All files needed to build a program.
struct Program
{
    /// A module is always after the modules it imports, so the main module is last.
    std::vector<std::shared_ptr<Module>> modules;

    /// Modules that could be imported but aren't, only used for suggestions. Sorted in the same way.
    std::vector<std::shared_ptr<Module>> not_imported;
};

}
