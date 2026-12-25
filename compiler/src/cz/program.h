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
};

struct FieldDeclaration
{
    std::string name;
    Offset offset;
    TypeName type;
};

struct StructDeclaration
{
    std::vector<Attribute> attributes;
    bool is_exported;
    std::string name;
    Offset offset;
    std::vector<FieldDeclaration> fields;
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
};

struct ConstDeclaration
{
    bool is_exported;
    std::shared_ptr<VarStatement> variable; // has the attributes
};

struct ParameterDeclaration
{
    std::vector<Attribute> attributes;
    bool is_mut;
    std::string name;
    Offset offset;
    TypeName type;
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
};

/// The content of a single file.
struct Module
{
    std::string name;
    std::shared_ptr<Source> source;

    std::vector<ImportDeclaration> imports;
    std::vector<StructDeclaration> structs;
    std::vector<UnionDeclaration> unions;
    std::vector<ConstDeclaration> consts;
    std::vector<FunctionDeclaration> functions;
};

/// All files needed to build a program.
struct Program
{
    /// A module is always after the modules it imports, so the main module is last.
    std::vector<std::shared_ptr<Module>> modules;
};

}
