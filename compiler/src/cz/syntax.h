#pragma once

// Plain types that are used by the generated ast (cz_ast.h)

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cz/ints.h"
#include "cz/source.h"
#include "cz/token.h"


namespace cz
{

struct Expression;
struct Statement;

enum class VariableKind
{
    mut_variable, let_variable, const_variable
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

/// A type written in the source: `name` or `scope.name`.
struct TypeName
{
    std::string scope; // name of the union for a variant, otherwise empty
    std::string name;
    Offset offset;

    std::string
    to_string() const
    {
        return scope.empty() ? name : scope + "." + name;
    }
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
