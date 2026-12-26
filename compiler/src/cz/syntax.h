#pragma once

// Plain types that are used by the generated ast (cz_ast.h)

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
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
struct UnionDeclaration;

enum class TypeNameKind
{
    named, // `name` or `scope.name`
    anonymous, // `struct { x: int; }`, declares a new struct
    anonymous_union, // `enum union { A {}, B {} }`, declares a new union
    variant, // `.name`, a variant in the union that is expected
    automatic // `#auto`, use the type of the value
};

/// A type written in the source
/// `&`, `&?`, `*` or `*?`
struct PointerName
{
    bool is_owning;
    bool is_nullable;
};

struct TypeName
{
    std::string scope; // name of the union for a variant, otherwise empty
    std::string name;
    Offset offset;
    TypeNameKind kind = TypeNameKind::named;
    std::shared_ptr<const std::vector<FieldDeclaration>> fields = nullptr; // only if anonymous
    std::shared_ptr<const UnionDeclaration> onion = nullptr; // only if anonymous_union
    std::vector<TypeName> arguments = {}; // `name<a, b>`, they belong to the union if there is a scope
    std::vector<PointerName> pointers = {}; // the & and * after the type
};

struct FieldDeclaration
{
    std::string name;
    Offset offset;
    TypeName type;
    bool is_embedded = false; // from `#extend`, always first and has the same name as the type
    bool is_let = false; // can only change if the whole struct is replaced, the default is `var`
};

/// `struct Name`, `struct #array Name` or `struct #dictionary Name`
enum class StructKind
{
    regular, array, dictionary
};

/// The T in `struct Name<T>`, or `T: TraitA + TraitB`
struct TypeParameter
{
    std::string name;
    Offset offset;
    std::vector<TypeName> traits = {}; // that the type needs to have, it can be anything if there are none
};

struct HintName
{
    std::string name;
    Offset offset;
};

/// `a.b == .Variant` or `a.b == true`
struct HintComparison
{
    std::vector<HintName> path; // starts with `this`, `return`, the name of a parameter, or something in the struct
    bool is_equal;
    std::variant<std::string, bool, std::monostate, HintName> value; // name of the variant, the value of a bool, null, or a parameter that is the same
    Offset offset;
};

/// All of the comparisons are true
struct HintCondition
{
    std::vector<HintComparison> comparisons;
    Offset offset;
};

/// `#imply_var {name: bool => condition;}`, only used by other hints
struct HintVariable
{
    std::string name;
    Offset offset;
    HintCondition condition;
};

enum class HintKind
{
    require, // `#imply_require(condition)`, needs to be true to call the function
    result, // `#imply_result(return == true => condition)`, is true if the function returns the value
    after // `#imply_after(condition)`, is always true after the call
};

struct FunctionHint
{
    HintKind kind;
    bool result; // only if kind is result
    HintCondition condition;
    Offset offset;
};

struct ArgumentName
{
    std::string name;
    Offset offset;
};

struct Argument
{
    std::optional<ArgumentName> name; // from `name: value`
    std::optional<Offset> mut; // location of the mut keyword, if there is one
    std::shared_ptr<Expression> value;
    bool is_implicit = false; // from `value |> function`, where there is no place for a name
};

struct FieldInitializer
{
    std::string name;
    Offset name_offset;
    std::shared_ptr<Expression> value;
};

/// `(key: value)` in a dictionary
struct DictionaryEntry
{
    std::shared_ptr<Expression> key;
    std::shared_ptr<Expression> value;
};

/// The key or value in `for(container each key, value)`, or _ if it isn't used
struct LoopVariable
{
    std::string name;
    Offset offset;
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
