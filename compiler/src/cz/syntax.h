#pragma once

// Plain types that are used by the generated ast (cz_ast.h)

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "cz/embed.h"
#include "cz/ints.h"
#include "cz/source.h"
#include "cz/token.h"


namespace cz
{

struct Expression;
struct Statement;
struct SwitchStatement;
struct FunctionDeclaration;

/// The name of a parameter or value that isn't used, it can be used many times but it can't be read.
constexpr std::string_view ignored_name = "_";

/// What a function in a struct uses to refer to the struct it is called on.
constexpr std::string_view this_name = "this";

/// In code from a macro the names are followed by this and where the name belongs. It can't be written in the source.
/// `name\x01` and a number is a variable, and `name\x01~` and a module is something declared outside of functions in the module of the macro.
constexpr char macro_name_separator = '\x01';

/// In a macro, a name that is written as `#(name)` starts with this.
constexpr char inserted_name_prefix = '\x02';

/// Remove what is added to names from macros, for messages and field names
std::string
hide_macro_names(const std::string& text);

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
struct FunctionTypeName;

enum class TypeNameKind
{
    named, // `name` or `scope.name`
    anonymous, // `struct { x: int; }`, declares a new struct
    anonymous_union, // `enum union { A {}, B {} }`, declares a new union
    variant, // `.name`, a variant in the union that is expected
    automatic, // `#auto`, use the type of the value
    function, // `(a: int) => int`
    tuple, // `(int, string)`, or a tuple literal if there are no arguments
    nothing // `void`, only as the result of a function type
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
    std::vector<TypeName> arguments = {}; // `name<a, b>`, they belong to the union if there is a scope. For a tuple it is the types in it
    std::vector<PointerName> pointers = {}; // the & and * after the type
    std::shared_ptr<const FunctionTypeName> function = nullptr; // only if function
};

/// The a in `(a: int) => int`. The name is only there to explain what it is.
struct FunctionTypeParameter
{
    std::string name;
    Offset offset;
    TypeName type;
    bool is_mutable;
    bool is_moved;
};

struct FunctionTypeName
{
    std::vector<FunctionTypeParameter> parameters;
    TypeName result;
};

struct Documentation;

/// The value of a field that isn't in a struct literal
enum class DefaultKind
{
    required, // there is none, so the literal needs to have the field. `= ...` or nothing at all
    value, // `= 3`
    undefined // `= #undefined`
};

struct FieldDeclaration
{
    std::string name;
    Offset offset;
    TypeName type;
    bool is_embedded = false; // from `#extend`, always first and has the same name as the type
    bool is_let = false; // can only change if the whole struct is replaced, the default is `var`
    DefaultKind default_kind = DefaultKind::required;
    std::shared_ptr<const Expression> default_value = nullptr; // only if there is a value
    std::shared_ptr<const Documentation> documentation = nullptr; // null if there is none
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

/// What is after the : in `f"{value:format}"`, this is the same as in libfmt
struct FormatSpec
{
    char sign = '\0'; // or +, - or space
    bool is_alternate = false; // #
    bool has_zero = false; // before the width
    bool has_precision = false;
    bool is_localized = false; // L
    char type = '\0'; // like x or f
};

/// `{value:format}` in a f-string or t-string
struct FormatValue
{
    std::shared_ptr<Expression> value;
    std::string source; // how the value is written
    std::string format; // the values in it are written as {}
    Offset format_offset;
    FormatSpec spec; // only for f-strings
    std::vector<std::shared_ptr<Expression>> format_values; // `{value:{width}}`
};

enum class CaptureKind
{
    copy, // `[a]`, `[a = value]` or `[=]`
    reference, // `[&a]` or `[&]`, can only be read
    mutable_reference // `[mut a]`
};

/// What a function that is a value can use from the function around it
struct Capture
{
    CaptureKind kind;
    std::string name;
    Offset offset;
    std::shared_ptr<Expression> value; // evaluated when the function is created
    bool is_default = false; // from `[=]` or `[&]`, then it is a name that is used in the body but it might not be a variable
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

enum class AssertKind
{
    assert, // stops the program, or the test
    check, // only in tests, that fails but continues
    check_false // the same, but for something that should be false
};

enum class SwitchLabelKind
{
    value, // `case value:` (or `case value =>` in a expression), the value could also be the name of a variant or enum value
    condition, // `#case condition:`
    fallback // `default:`
};

struct SwitchLabel
{
    SwitchLabelKind kind;
    Offset offset;
    std::shared_ptr<Expression> value; // null for default
    std::optional<SwitchBinding> binding; // only for variants
};

/// All labels before the code, like in `case 1: case 2: code`
struct SwitchCase
{
    std::vector<SwitchLabel> labels;
    std::vector<std::shared_ptr<Statement>> body;

    bool has_label(SwitchLabelKind kind) const;
};

/// What a macro can use while compiling
enum class MacroType
{
    int_value, bool_value, string_value,
    identifier, // `Ident`, a name
    expression, // `Expression` or `Expression<T>`
    body, // `Body`
    bodies // `{a: Body, b: Body}`
};

/// The a in `{a: Body, b: Body}`
struct MacroBodyName
{
    std::string name;
    Offset offset;
};

struct MacroParameter
{
    std::string name;
    Offset offset;
    MacroType type;
    bool is_many; // `#many`, the expression can be evaluated more than once
    bool is_mutable; // `mut`, the macro can change it
    std::optional<TypeName> value_type; // the T in Expression<T>
    std::vector<MacroBodyName> bodies; // only for bodies
};

struct MacroArgument
{
    std::optional<ArgumentName> name;
    std::optional<Offset> many; // location of #many, if there is one
    std::optional<Offset> mut; // location of mut, if there is one
    std::shared_ptr<Expression> value;
};

/// A block after a macro call. The name is empty if there only is one.
struct MacroBody
{
    std::string name;
    Offset offset;
    std::vector<std::shared_ptr<Statement>> statements;
};

/// `name(parameters): {}` in `#(body, commands: {})`, a macro that only can be used in the body
struct MacroCommand
{
    std::string name; // without the @, could also be break and continue
    Offset offset;
    std::vector<MacroParameter> parameters;
    std::vector<std::shared_ptr<Statement>> body;
};

}
