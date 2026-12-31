#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cz/constant.h"
#include "cz/source.h"
#include "cz/syntax.h"


namespace cz
{

struct StructInfo;
struct UnionInfo;
struct EnumInfo;
struct TypedefInfo;
struct NumberRules;
struct PointerInfo;
struct FunctionTypeInfo;
struct FunctionInfo;
struct HintVariable;
struct FunctionDeclaration;
struct StructDeclaration;

enum class TypeKind
{
    error, // something is wrong and it is already reported
    nothing, // no return value
    i8, i16, i32, i64,
    u8, u16, u32, u64,
    f32, f64,
    fixed, // a number with a fixed number of decimals, always a strong typedef
    boolean,
    string,
    structure,
    onion, // union is a keyword
    enumeration, // enum is a keyword
    pointer,
    function
};

struct Type
{
    TypeKind kind = TypeKind::error;
    const StructInfo* structure = nullptr; // only if kind is structure
    const UnionInfo* onion = nullptr; // only if kind is onion
    const TypedefInfo* strong = nullptr; // set if this is a type declared with `type`, the rest is from what it was declared as
    const PointerInfo* pointer = nullptr; // only if kind is pointer
    const EnumInfo* enumeration = nullptr; // only if kind is enumeration
    const FunctionTypeInfo* function = nullptr; // only if kind is function

    bool operator==(const Type&) const = default;

    /// The type without any strong typedefs, this is the type in the generated code.
    Type underlying() const;

    /// Is it a interface? It can only be used behind a pointer.
    bool is_interface() const;

    bool is_error() const;
    bool is_int() const; // both signed and unsigned
    bool is_unsigned() const;
    bool is_float() const;
    bool is_fixed() const;
    bool is_number() const;
    bool is_bitset() const;

    /// What is different from other numbers, or null if it is a regular type
    const NumberRules* rules() const;

    /// Passed by value when used as a argument, other types are passed by reference.
    bool is_passed_by_value() const;

    /// Could a value own something? Then it can't be copied, only moved.
    bool is_owner() const;

    /// Is it a pointer that could be null?
    bool is_nullable() const;

    /// Is it a pointer that doesn't own what it points to?
    bool is_view() const;

    /// Is it a owning pointer, and the other type a pointer to the same thing that doesn't own it?
    bool can_decay_to(const Type& other) const;

    /// Is it the same type, except for that only one of them could be null?
    bool is_same_pointer(const Type& other) const;

    /// Can it have any value? That isn't possible for pointers and functions.
    bool can_be_undefined() const;

    /// Could there be a function somewhere in the value? Then something that gets it could call the function.
    bool has_function() const;

    /// Is this a type that other functions can't write the name of?
    bool is_local() const;

    /// The name to use in error messages
    std::string to_string() const;
};

/// There is only one for each type, so they can be compared with ==
struct PointerInfo
{
    Type type; // of what it points to
    bool is_owning; // only one owns it, all others are only used to look at it
    bool is_nullable;
};

/// `(a: int, mut b: int) => int`, the names aren't a part of the type
struct FunctionTypeInfo
{
    struct Parameter
    {
        Type type;
        bool is_mutable;
        bool is_moved;

        bool operator==(const Parameter&) const = default;
    };
    std::vector<Parameter> parameters;
    Type result; // could be nothing
};

struct CheckedCode;
struct Expression;

struct FieldDefault
{
    DefaultKind kind;
    const Expression* value = nullptr; // only if there is a value
    std::shared_ptr<CheckedCode> code = nullptr; // for the value, which could be in another module than where it is used

    std::function<void()> check = nullptr; // null if it is checked, or if that has started
    bool is_checking = false;
    std::optional<std::string> error = std::nullopt; // then the value can't be generated
};

struct FieldInfo
{
    std::string name;
    Type type;
    Offset offset;
    bool is_embedded = false; // from #extend, the fields in it can be used as if they were declared in this struct
    bool is_let = false; // can only change if the whole struct is replaced
    std::shared_ptr<FieldDefault> default_value = nullptr; // null if there is none, and then it is required

    /// Can it be left out in a struct literal?
    bool has_default() const { return default_value != nullptr; }

    bool is_undefined() const { return default_value != nullptr && default_value->kind == DefaultKind::undefined; }
};

/// From a field in a struct, to a field in what it extends
using FieldPath = std::vector<const FieldInfo*>;

/// A function that is declared in a struct
struct MemberFunction
{
    std::string name; // there can be more than one with the same name
    const FunctionDeclaration* declaration;
    const FunctionInfo* function; // null if the struct is made from a generic type, and nothing has used the function yet
    Offset offset;
};

/// The path is to the extended struct that has the function, it is empty if it isn't in a extended struct.
struct FoundFunction
{
    FieldPath path;
    const StructInfo* structure = nullptr; // where it is declared
    const MemberFunction* member = nullptr; // null if there is no such function
};

/// What a #array or #dictionary contains
struct CollectionInfo
{
    std::string cpp_type; // where the values are stored, can use the names of the type parameters
    std::vector<std::string> cpp_includes;
    std::vector<std::string> type_parameters;
    Type key; // nothing if it is a array
    Type value;
    std::optional<std::string> error; // then it stores nothing, and the functions in it can't be called
};

struct StructInfo
{
    std::string module_name;
    std::string name; // empty for a anonymous struct
    Offset offset;
    const UnionInfo* parent; // the union this was declared in, or null
    std::string generated_name; // set if the name can't be used in the generated code, since it is anonymous or local to a function
    std::vector<FieldInfo> fields;
    std::vector<MemberFunction> functions = {};
    std::vector<Type> arguments = {}; // only if this is made from a generic struct
    const std::vector<HintVariable>* hint_variables = nullptr;
    StructKind kind = StructKind::regular;
    std::optional<CollectionInfo> collection = std::nullopt; // set if it isn't a regular struct
    bool is_nullish = false; // has it chosen to follow the Nullish trait? Structs that extend it do too
    bool is_placeholder = false; // used for a type parameter with traits, when a generic function is checked without knowing the type

    const StructDeclaration* interface = nullptr; // set if this is a interface, then it has no fields and the functions have no code
    bool is_tuple = false; // the arguments are the types in it, and the fields are named 0, 1 and so on. It isn't in any module

    bool is_anonymous() const;

    /// Can the name only be used in the function it was declared in, or not at all?
    bool is_local() const;

    /// Doesn't look in extended structs
    const FieldInfo* find_field(const std::string& field_name) const;

    /// Also looks in extended structs. Returns a empty path if there is no such field.
    FieldPath find_path(const std::string& field_name) const;

    /// Also looks in extended structs. If there are more than one with the name then it returns the first.
    FoundFunction find_function(const std::string& function_name) const;

    /// Also looks in extended structs. The argument names are what is different between them.
    std::vector<FoundFunction> find_functions(const std::string& function_name) const;

    /// The path to a struct that this extends, it is empty if it's the same struct.
    FieldPath find_extended_path(const StructInfo* other) const;

    /// The struct this extends, or null. It could be a error, then we don't know what fields there are.
    const FieldInfo* find_embedded() const;
    bool has_unknown_fields() const;

    /// Is it the same struct, or does it extend it directly or indirectly?
    bool is_or_extends(const StructInfo* other) const;
};

struct UnionInfo
{
    std::string module_name;
    std::string name;
    Offset offset;
    std::string generated_name; // set if the name can't be used in the generated code
    std::vector<const StructInfo*> variants;
    std::vector<Type> arguments = {}; // only if this is made from a generic union

    bool is_local() const;

    std::optional<std::size_t> find_variant(const std::string& variant_name) const;
    std::optional<std::size_t> find_variant(const StructInfo* structure) const;
};

struct EnumValueInfo
{
    std::string name;
    Offset offset;
    Integer value;
};

/// `enum Name {}` or `enum #bitset Name {}`
struct EnumInfo
{
    std::string module_name;
    std::string name;
    Offset offset;
    std::string generated_name; // set if the name can't be used in the generated code
    bool is_bitset;
    TypeKind size; // any type of int, but it is always unsigned for a bitset
    std::vector<EnumValueInfo> values = {}; // several could have the same value

    bool is_local() const;

    const EnumValueInfo* find_value(const std::string& value_name) const;

    /// The first one with the value, or null
    const EnumValueInfo* find_first(const Integer& value) const;

    /// All bits that are used by the values
    cz::u64 mask() const;
};

/// `type Name = int #range 0...10;`, `int #mod 10` or `int #fixed 0.01`
struct NumberRules
{
    // The values are always in this, a #fixed is counted in steps
    std::optional<Integer> min;
    std::optional<Integer> max;
    std::optional<double> float_min; // for f32 and f64
    std::optional<double> float_max;

    u64 modulus = 0; // 0 if it isn't a #mod, otherwise there is a min and max too

    u64 steps = 0; // the number of steps in 1, or 0 if it isn't a #fixed
    int decimals = 0; // what is needed to write a value of a #fixed
    TypeKind storage = TypeKind::error; // the type of int that a #fixed is stored as

    bool has_range() const;
    bool is_empty() const; // then it is a regular type

    bool is_inside(const Integer& value) const;
    bool is_inside(double value, TypeKind kind) const;

    /// `0 to 360`
    std::string range_to_string() const;
    std::string value_to_string(const Integer& value) const;
    std::string step_to_string() const;

    /// In steps if it is a #fixed. Returns nullopt if it is between two of them, or if it is too large.
    std::optional<Integer> to_value(const Decimal& value) const;
};

/// `type Name = type;` or `alias Name = type;`
struct TypedefInfo
{
    std::string module_name;
    std::string name;
    Offset offset;
    bool is_strong;
    bool is_local; // to a function
    Type type; // what it was declared as, this could also be a strong typedef
    std::vector<Type> arguments = {}; // only if this is made from a generic typedef
    NumberRules rules = {};
};

/// The largest value of a type of int
u64 max_int(TypeKind kind);
bool is_in_range(const Integer& value, TypeKind kind);

Type type_from_kind(TypeKind kind);
Type type_from_struct(const StructInfo* structure);
Type type_from_union(const UnionInfo* onion);
Type type_from_enum(const EnumInfo* enumeration);
Type type_from_pointer(const PointerInfo* pointer);
Type type_from_function(const FunctionTypeInfo* function);
Type type_from_typedef(const TypedefInfo* info);

/// The number of steps in 1, this is 1 for everything except for a #fixed.
u64 steps_in_one(const Type& type);

/// The same value with another number of steps in 1, everything after the last step is removed. Returns nullopt if it is too large.
std::optional<Integer> convert_steps(const Integer& value, u64 from, u64 to);

/// The number of steps in a number literal. Returns nullopt if it is between two of them, or if it is too large.
std::optional<Integer> fixed_from_literal(const Literal& value, bool is_negative, const NumberRules& rules);

/// returns nullopt if it isn't the name of a built in type
std::optional<Type> find_builtin_type(const std::string& name);

}
