#include "cz/type.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <numeric>
#include <unordered_map>


namespace cz
{


Type Type::underlying() const { return {is_fixed() ? strong->rules.storage : kind, structure, onion, nullptr, pointer, enumeration, function}; }
bool Type::is_interface() const { return kind == TypeKind::structure && structure->interface != nullptr; }
bool Type::is_error() const { return kind == TypeKind::error; }
bool Type::is_int() const { return kind == TypeKind::i8 || kind == TypeKind::i16 || kind == TypeKind::i32 || kind == TypeKind::i64 || is_unsigned(); }
bool Type::is_unsigned() const { return kind == TypeKind::u8 || kind == TypeKind::u16 || kind == TypeKind::u32 || kind == TypeKind::u64; }
bool Type::is_float() const { return kind == TypeKind::f32 || kind == TypeKind::f64; }
bool Type::is_fixed() const { return kind == TypeKind::fixed; }
bool Type::is_number() const { return is_int() || is_float() || is_fixed(); }
const NumberRules* Type::rules() const { return strong != nullptr && strong->rules.is_empty() == false ? &strong->rules : nullptr; }
bool Type::is_bitset() const { return kind == TypeKind::enumeration && enumeration->is_bitset; }
bool Type::is_passed_by_value() const { return is_number() || kind == TypeKind::boolean || kind == TypeKind::enumeration || is_view(); }


/// A array can be inside of the type of its values, so remember the arrays that are being checked
static bool
is_owner_inside(const Type& type, std::vector<const StructInfo*>* collections)
{
    const auto is_inside = [collections](const FieldInfo& field) { return is_owner_inside(field.type, collections); };
    switch(type.kind)
    {
    case TypeKind::pointer:
        return type.pointer->is_owning;
    case TypeKind::structure:
        if(type.structure->collection)
        {
            if(std::find(collections->begin(), collections->end(), type.structure) != collections->end())
            {
                return false;
            }
            collections->emplace_back(type.structure);
            return is_owner_inside(type.structure->collection->value, collections);
        }
        return std::any_of(type.structure->fields.begin(), type.structure->fields.end(), is_inside);
    case TypeKind::onion:
        return std::any_of(type.onion->variants.begin(), type.onion->variants.end(), [&](const StructInfo* variant)
        {
            return std::any_of(variant->fields.begin(), variant->fields.end(), is_inside);
        });
    default:
        return false;
    }
}


bool
Type::is_owner() const
{
    std::vector<const StructInfo*> collections;
    return is_owner_inside(*this, &collections);
}


bool
Type::can_be_undefined() const
{
    const auto is_ok = [](const FieldInfo& x) { return x.type.can_be_undefined(); };
    switch(kind)
    {
    case TypeKind::pointer: case TypeKind::function: return false;
    case TypeKind::structure: return structure->collection ? is_owner() == false : std::all_of(structure->fields.begin(), structure->fields.end(), is_ok);
    case TypeKind::onion:
        return std::all_of(onion->variants.begin(), onion->variants.end(), [&](const StructInfo* x) { return std::all_of(x->fields.begin(), x->fields.end(), is_ok); });
    default: return true;
    }
}


static bool
has_function_inside(const Type& type, std::vector<const StructInfo*>* checked)
{
    const auto is_any_field = [checked](const StructInfo& structure)
    {
        if(std::find(checked->begin(), checked->end(), &structure) != checked->end())
        {
            return false;
        }
        checked->emplace_back(&structure);
        if(structure.collection)
        {
            return has_function_inside(structure.collection->value, checked);
        }
        return std::any_of(structure.fields.begin(), structure.fields.end(), [checked](const FieldInfo& field) { return has_function_inside(field.type, checked); });
    };
    switch(type.kind)
    {
    case TypeKind::function: return true;
    case TypeKind::pointer: return has_function_inside(type.pointer->type, checked);
    case TypeKind::structure: return is_any_field(*type.structure);
    case TypeKind::onion: return std::any_of(type.onion->variants.begin(), type.onion->variants.end(), [&](const StructInfo* x) { return is_any_field(*x); });
    default: return false;
    }
}


bool
Type::has_function() const
{
    std::vector<const StructInfo*> checked;
    return has_function_inside(*this, &checked);
}


bool Type::is_nullable() const { return kind == TypeKind::pointer && pointer->is_nullable; }


bool Type::is_view() const { return kind == TypeKind::pointer && pointer->is_owning == false; }


/// Do they point to the same type?
static bool
is_same_pointee(const Type& lhs, const Type& rhs)
{
    return lhs.kind == TypeKind::pointer && rhs.kind == TypeKind::pointer
        && lhs.strong == nullptr && rhs.strong == nullptr
        && lhs.pointer->type == rhs.pointer->type;
}


bool Type::can_decay_to(const Type& other) const { return is_same_pointee(*this, other) && pointer->is_owning && other.is_view(); }


bool
Type::is_same_pointer(const Type& other) const
{
    return is_same_pointee(*this, other) && pointer->is_owning == other.pointer->is_owning;
}


bool
Type::is_local() const
{
    if(strong != nullptr)
    {
        return strong->is_local;
    }
    if(kind == TypeKind::pointer)
    {
        return pointer->type.is_local();
    }
    if(kind == TypeKind::function)
    {
        return function->result.is_local() || std::any_of
        (
            function->parameters.begin(), function->parameters.end(), [](const FunctionTypeInfo::Parameter& x) { return x.type.is_local(); }
        );
    }
    return (kind == TypeKind::structure && structure->is_local())
        || (kind == TypeKind::onion && onion->is_local())
        || (kind == TypeKind::enumeration && enumeration->is_local());
}


/// `<a, b>`, or nothing if it isn't made from a generic type
static std::string
arguments_to_string(const std::vector<Type>& arguments)
{
    std::string ret;
    for(const auto& argument: arguments)
    {
        ret += (ret.empty() ? "<" : ", ") + argument.to_string();
    }
    return ret.empty() ? "" : ret + ">";
}


static std::string
union_to_string(const UnionInfo& onion)
{
    if(onion.name.empty() == false)
    {
        return onion.name + arguments_to_string(onion.arguments);
    }
    std::string ret;
    for(const auto* variant: onion.variants)
    {
        ret += (ret.empty() ? "" : ", ") + variant->name;
    }
    return "enum union { " + ret + " }";
}


static bool
is_any_local(const std::vector<Type>& arguments)
{
    for(const auto& argument: arguments)
    {
        if(argument.is_local())
        {
            return true;
        }
    }
    return false;
}


std::string
Type::to_string() const
{
    if(strong != nullptr)
    {
        return strong->name + arguments_to_string(strong->arguments);
    }
    switch(kind)
    {
    case TypeKind::error:     return "<error>";
    case TypeKind::nothing:   return "nothing";
    case TypeKind::i8:        return "i8";
    case TypeKind::i16:       return "i16";
    case TypeKind::i32:       return "i32";
    case TypeKind::i64:       return "i64";
    case TypeKind::u8:        return "u8";
    case TypeKind::u16:       return "u16";
    case TypeKind::u32:       return "u32";
    case TypeKind::u64:       return "u64";
    case TypeKind::f32:       return "f32";
    case TypeKind::f64:       return "f64";
    case TypeKind::fixed:     assert(false && "always has a name"); return "fixed";
    case TypeKind::boolean:   return "bool";
    case TypeKind::string:    return "string";
    case TypeKind::structure:
        if(structure->is_tuple)
        {
            std::string ret;
            for(const auto& argument: structure->arguments) { ret += (ret.empty() ? "(" : ", ") + argument.to_string(); }
            return ret + ")";
        }
        if(structure->is_anonymous())
        {
            std::string ret = "struct { ";
            for(const auto& field: structure->fields)
            {
                ret += (field.is_let ? "let " : "") + field.name + ": " + field.type.to_string() + "; ";
            }
            return ret + "}";
        }
        return structure->parent != nullptr
            ? (structure->parent->name.empty() ? "" : union_to_string(*structure->parent)) + "." + structure->name
            : structure->name + arguments_to_string(structure->arguments);
    case TypeKind::onion:     return union_to_string(*onion);
    case TypeKind::enumeration: return enumeration->name;
    case TypeKind::pointer:   return pointer->type.to_string() + (pointer->is_owning ? "&" : "*") + (pointer->is_nullable ? "?" : "");
    case TypeKind::function:
        {
            std::string ret;
            for(std::size_t index = 0; index < function->parameters.size(); index += 1)
            {
                // the names aren't known, but it should look like it does in the source
                const auto& parameter = function->parameters[index];
                const auto name = index < 26 ? std::string(1, static_cast<char>('a' + index)) : "a" + std::to_string(index);
                ret += (index == 0 ? "" : ", ") + std::string{parameter.is_mutable ? "mut " : parameter.is_moved ? "move " : ""} + name + ": " + parameter.type.to_string();
            }
            return "(" + ret + ") => " + (function->result.kind == TypeKind::nothing ? "void" : function->result.to_string());
        }
    default:                  assert(false); return "???";
    }
}


bool StructInfo::is_anonymous() const { return name.empty() && is_tuple == false; }


bool
StructInfo::is_local() const
{
    if(arguments.empty() == false)
    {
        return is_any_local(arguments);
    }
    return generated_name.empty() == false || (parent != nullptr && parent->is_local());
}


bool
UnionInfo::is_local() const
{
    return arguments.empty() ? generated_name.empty() == false : is_any_local(arguments);
}


bool EnumInfo::is_local() const { return generated_name.empty() == false; }


const EnumValueInfo*
EnumInfo::find_value(const std::string& value_name) const
{
    const auto found = std::find_if(values.begin(), values.end(), [&value_name](const EnumValueInfo& x) { return x.name == value_name; });
    return found != values.end() ? &*found : nullptr;
}


const EnumValueInfo*
EnumInfo::find_first(const Integer& value) const
{
    const auto found = std::find_if(values.begin(), values.end(), [&value](const EnumValueInfo& x) { return x.value == value; });
    return found != values.end() ? &*found : nullptr;
}


u64
EnumInfo::mask() const
{
    u64 ret = 0;
    for(const auto& x: values)
    {
        ret |= x.value.magnitude;
    }
    return ret;
}


const FieldInfo*
StructInfo::find_field(const std::string& field_name) const
{
    for(const auto& field: fields)
    {
        if(field.name == field_name)
        {
            return &field;
        }
    }
    return nullptr;
}


FieldPath
StructInfo::find_path(const std::string& field_name) const
{
    if(const auto* field = find_field(field_name))
    {
        return {field};
    }

    const auto* embedded = find_embedded();
    if(embedded == nullptr || embedded->type.structure == nullptr)
    {
        return {};
    }
    auto path = embedded->type.structure->find_path(field_name);
    if(path.empty() == false)
    {
        path.insert(path.begin(), embedded);
    }
    return path;
}


FoundFunction
StructInfo::find_function(const std::string& function_name) const
{
    const auto found = find_functions(function_name);
    return found.empty() ? FoundFunction{} : found[0];
}


std::vector<FoundFunction>
StructInfo::find_functions(const std::string& function_name) const
{
    std::vector<FoundFunction> ret;
    for(const auto& member: functions)
    {
        if(member.name == function_name)
        {
            ret.emplace_back(FoundFunction{{}, this, &member});
        }
    }

    const auto* embedded = find_embedded();
    if(embedded == nullptr || embedded->type.structure == nullptr)
    {
        return ret;
    }
    for(auto& found: embedded->type.structure->find_functions(function_name))
    {
        found.path.insert(found.path.begin(), embedded);
        ret.emplace_back(std::move(found));
    }
    return ret;
}


FieldPath
StructInfo::find_extended_path(const StructInfo* other) const
{
    FieldPath ret;
    const auto* structure = this;
    while(structure != nullptr && structure != other)
    {
        const auto* embedded = structure->find_embedded();
        structure = embedded != nullptr ? embedded->type.structure : nullptr;
        if(embedded != nullptr)
        {
            ret.emplace_back(embedded);
        }
    }
    return ret;
}


const FieldInfo*
StructInfo::find_embedded() const
{
    return fields.empty() == false && fields[0].is_embedded ? &fields[0] : nullptr;
}


bool
StructInfo::has_unknown_fields() const
{
    const auto* embedded = find_embedded();
    return embedded != nullptr && (embedded->type.structure == nullptr || embedded->type.structure->has_unknown_fields());
}


bool
StructInfo::is_or_extends(const StructInfo* other) const
{
    const auto* embedded = find_embedded();
    return this == other || (embedded != nullptr && embedded->type.structure != nullptr && embedded->type.structure->is_or_extends(other));
}


std::optional<std::size_t>
UnionInfo::find_variant(const std::string& variant_name) const
{
    for(std::size_t index = 0; index < variants.size(); index += 1)
    {
        if(variants[index]->name == variant_name)
        {
            return index;
        }
    }
    return std::nullopt;
}


std::optional<std::size_t>
UnionInfo::find_variant(const StructInfo* structure) const
{
    for(std::size_t index = 0; index < variants.size(); index += 1)
    {
        if(variants[index] == structure)
        {
            return index;
        }
    }
    return std::nullopt;
}


Type type_from_kind(TypeKind kind) { return {kind, nullptr, nullptr}; }
Type type_from_struct(const StructInfo* structure) { return {TypeKind::structure, structure, nullptr}; }
Type type_from_union(const UnionInfo* onion) { return {TypeKind::onion, nullptr, onion}; }
Type type_from_enum(const EnumInfo* enumeration) { return {TypeKind::enumeration, nullptr, nullptr, nullptr, nullptr, enumeration}; }
Type type_from_pointer(const PointerInfo* pointer) { return {TypeKind::pointer, nullptr, nullptr, nullptr, pointer}; }


Type type_from_function(const FunctionTypeInfo* function) { auto ret = Type{TypeKind::function}; ret.function = function; return ret; }


Type
type_from_typedef(const TypedefInfo* info)
{
    auto ret = info->type;
    if(info->is_strong && ret.is_error() == false)
    {
        ret.strong = info;
        if(info->rules.steps > 0) { ret.kind = TypeKind::fixed; }
    }
    return ret;
}


u64 steps_in_one(const Type& type) { return type.is_fixed() ? type.rules()->steps : 1; }


std::optional<Integer>
convert_steps(const Integer& value, u64 from, u64 to)
{
    const auto whole = calculate(TokenType::STAR, Integer{value.magnitude / from, value.is_negative}, Integer{to, false});
    return whole ? calculate(TokenType::PLUS, *whole, Integer{value.magnitude % from * to / from, value.is_negative}) : std::nullopt;
}


std::optional<Integer>
fixed_from_literal(const Literal& value, bool is_negative, const NumberRules& rules)
{
    const auto* whole = std::get_if<u64>(&value);
    const auto* number = std::get_if<double>(&value);
    const auto decimal = whole != nullptr ? std::optional{Decimal{Integer{*whole, false}}} : number != nullptr ? decimal_from_double(*number) : std::nullopt;
    const auto steps = decimal ? rules.to_value(*decimal) : std::nullopt;
    return steps ? std::optional{Integer{steps->magnitude, is_negative}} : std::nullopt;
}


bool NumberRules::has_range() const { return min || max || float_min || float_max; }
bool NumberRules::is_empty() const { return has_range() == false && steps == 0; }


bool
NumberRules::is_inside(const Integer& value) const
{
    return (min.has_value() == false || value >= *min) && (max.has_value() == false || value <= *max);
}


bool
NumberRules::is_inside(double value, TypeKind kind) const
{
    // the limits are rounded in the same way as the value
    const auto round = [kind](double x) { return kind == TypeKind::f32 ? static_cast<double>(static_cast<float>(x)) : x; };
    return (float_min.has_value() == false || round(value) >= round(*float_min)) && (float_max.has_value() == false || round(value) <= round(*float_max));
}


std::string
NumberRules::range_to_string() const
{
    const auto to_text = [this](const std::optional<Integer>& value, const std::optional<double>& float_value) -> std::string
    {
        if(value) { return value_to_string(*value); }
        const auto decimal = float_value ? decimal_from_double(*float_value) : std::nullopt;
        return decimal ? decimal->to_string() + (decimal->decimals == 0 ? ".0" : "") : float_value ? std::to_string(*float_value) : "";
    };
    const auto first = to_text(min, float_min);
    const auto last = to_text(max, float_max);
    if(first.empty()) { return "at most " + last; }
    return last.empty() ? "at least " + first : first + " to " + last;
}


std::string
NumberRules::value_to_string(const Integer& value) const
{
    if(steps == 0) { return value.to_string(); }
    auto scale = u64{1};
    for(int index = 0; index < decimals; index += 1) { scale *= 10; }
    auto rest = std::to_string(value.magnitude % steps * scale / steps);
    rest.insert(0, static_cast<std::size_t>(decimals) - std::min(rest.size(), static_cast<std::size_t>(decimals)), '0');
    return (value.is_negative ? "-" : "") + std::to_string(value.magnitude / steps) + (decimals > 0 ? "." + rest : "");
}


std::string NumberRules::step_to_string() const { return value_to_string(Integer{1, false}); }


std::optional<Integer>
NumberRules::to_value(const Decimal& value) const
{
    auto scale = u64{1};
    for(int index = 0; index < value.decimals; index += 1) { scale *= 10; }
    // everything that both can be divided by, so the steps can be multiplied without being too large
    const auto common = std::gcd(scale, steps == 0 ? u64{1} : steps);
    if(value.value.magnitude % (scale / common) != 0) { return std::nullopt; }
    return calculate(TokenType::STAR, Integer{value.value.magnitude / (scale / common), value.value.is_negative}, Integer{(steps == 0 ? u64{1} : steps) / common, false});
}


u64
max_int(TypeKind kind)
{
    switch(kind)
    {
    case TypeKind::i8:  return static_cast<u64>(std::numeric_limits<std::int8_t>::max());
    case TypeKind::i16: return static_cast<u64>(std::numeric_limits<std::int16_t>::max());
    case TypeKind::i32: return static_cast<u64>(std::numeric_limits<std::int32_t>::max());
    case TypeKind::i64: return static_cast<u64>(std::numeric_limits<std::int64_t>::max());
    case TypeKind::u8:  return std::numeric_limits<std::uint8_t>::max();
    case TypeKind::u16: return std::numeric_limits<std::uint16_t>::max();
    case TypeKind::u32: return std::numeric_limits<std::uint32_t>::max();
    case TypeKind::u64: return std::numeric_limits<std::uint64_t>::max();
    default: assert(false && "not a int"); return 0;
    }
}


bool
is_in_range(const Integer& value, TypeKind kind)
{
    if(value.is_negative)
    {
        // negative numbers have room for one more
        return type_from_kind(kind).is_unsigned() == false && value.magnitude <= max_int(kind) + 1;
    }
    return value.magnitude <= max_int(kind);
}


std::optional<Type>
find_builtin_type(const std::string& name)
{
    static const std::unordered_map<std::string, TypeKind> types =
    {
        {"i8", TypeKind::i8},
        {"i16", TypeKind::i16},
        {"i32", TypeKind::i32},
        {"i64", TypeKind::i64},
        {"u8", TypeKind::u8},
        {"u16", TypeKind::u16},
        {"u32", TypeKind::u32},
        {"u64", TypeKind::u64},
        {"f32", TypeKind::f32},
        {"f64", TypeKind::f64},
        {"int", TypeKind::i64},
        {"uint", TypeKind::u64},
        {"float", TypeKind::f32},
        {"bool", TypeKind::boolean},
        {"string", TypeKind::string}
    };

    const auto found = types.find(name);
    if(found == types.end())
    {
        return std::nullopt;
    }
    return type_from_kind(found->second);
}


}
