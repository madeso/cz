#pragma once

// Plain types that are used by the generated ast (cz_ast.h)

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cz/ints.h"
#include "cz/source.h"
#include "cz/token.h"


namespace cz
{

struct Expression;
struct Statement;

/// The name of a parameter or value that isn't used, it can be used many times but it can't be read.
constexpr std::string_view ignored_name = "_";

/// What a function in a struct uses to refer to the struct it is called on.
constexpr std::string_view this_name = "this";

enum class VariableKind
{
    var_variable, let_variable, const_variable
};

struct AttributeArgument
{
    std::string name;
    Offset offset;
    Literal value;
};

struct Attribute
{
    std::string name;
    Offset offset;
    std::vector<AttributeArgument> arguments;
};

struct FieldDeclaration;

enum class TypeNameKind
{
    named, // `name` or `scope.name`
    anonymous, // `struct { x: int; }`, declares a new struct
    automatic // `#auto`, use the type of the value
};

/// A type written in the source
struct TypeName
{
    std::string scope; // name of the union for a variant, otherwise empty
    std::string name;
    Offset offset;
    TypeNameKind kind = TypeNameKind::named;
    std::shared_ptr<const std::vector<FieldDeclaration>> fields = nullptr; // only if anonymous
};

struct FieldDeclaration
{
    std::string name;
    Offset offset;
    TypeName type;
    bool is_embedded = false; // from `#extend`, always first and has the same name as the type
    bool is_let = false; // can only change if the whole struct is replaced, the default is `var`
};

struct Argument
{
    std::optional<Offset> mut; // location of the mut keyword, if there is one
    std::shared_ptr<Expression> value;
};

struct FieldInitializer
{
    std::string name;
    Offset name_offset;
    std::shared_ptr<Expression> value;
};

/// A variable that can be used inside of a use section
struct UsedVariable
{
    std::vector<Attribute> attributes;
    bool is_mutable;
    std::string name;
    Offset offset;
};

struct SwitchBinding
{
    std::vector<Attribute> attributes;
    std::string name;
    Offset offset;
};

struct SwitchCase
{
    std::string variant;
    Offset variant_offset;
    std::optional<SwitchBinding> binding;
    std::vector<std::shared_ptr<Statement>> body;
};

}
