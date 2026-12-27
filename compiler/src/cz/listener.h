#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cz/program.h"
#include "cz/type.h"


namespace cz
{

/// A variable that can be used at some place in a function
struct VisibleVariable
{
    std::string name;
    Type type;
};

/// A name that doesn't exist. A editor asks about one of those to find out what could be written instead.
struct UnknownName
{
    enum class Kind
    {
        value, // a variable or function
        type,
        trait,
        member, // `value.name`, or the name in `Name{name: value}`
        static_member // `Type.name`
    };
    Kind kind;
    std::string name;
    Offset offset;
    Type owner = {}; // only for members, a error if it isn't known
    std::vector<VisibleVariable> variables = {}; // only for values
    std::vector<std::string> local_types = {}; // the type parameters, and the types that are declared in the function
    bool is_field = false; // the name of a field in a struct literal, then the functions can't be used
};

/// Gets everything that the checker finds out about the code, for tools like a language server. Nothing is told in a specific order.
/// Generic code is checked more than once, and can mean different things.
struct CheckListener
{
    virtual ~CheckListener() = default;

    /// The name refers to something that is declared somewhere else, and both have the same name. The name is the first one with
    /// that name in the range, or the first after a dot if it is a member.
    virtual void on_name(const std::string& name, const Offset& where, const Offset& declaration, bool is_member) = 0;

    /// Something in the closest declaration around it with a type parameter that has the name
    virtual void on_type_parameter(const std::string& name, const Offset& where) = 0;

    /// The function in a struct is the one that a trait asks for
    virtual void on_implements(const Offset& function, const Offset& function_in_trait) = 0;

    virtual void on_value(const Offset& where, const Type& type) = 0;
    virtual void on_variable(const std::string& name, const Offset& where, const Type& type) = 0;

    /// All statements in the same block
    virtual void on_statements(const std::vector<std::shared_ptr<Statement>>& statements) = 0;

    /// What the enum or union needs to be for `.Name`, or for the name in a case
    virtual void on_expected(const Offset& where, const Type& type) = 0;

    /// All functions with a name that is called, also if none of them can be called with the arguments
    virtual void on_call(const Offset& name, const std::vector<const FunctionDeclaration*>& functions) = 0;

    virtual void on_unknown(const UnknownName& name) = 0;
};

}
