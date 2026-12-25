#include "cz/type.h"

#include <cassert>
#include <unordered_map>


namespace cz
{


bool Type::is_error() const { return kind == TypeKind::error; }
bool Type::is_int() const { return kind == TypeKind::i32 || kind == TypeKind::i64; }
bool Type::is_float() const { return kind == TypeKind::f32 || kind == TypeKind::f64; }
bool Type::is_number() const { return is_int() || is_float(); }
bool Type::is_passed_by_value() const { return is_number() || kind == TypeKind::boolean; }


std::string
Type::to_string() const
{
    switch(kind)
    {
    case TypeKind::error:     return "<error>";
    case TypeKind::nothing:   return "nothing";
    case TypeKind::i32:       return "i32";
    case TypeKind::i64:       return "i64";
    case TypeKind::f32:       return "f32";
    case TypeKind::f64:       return "f64";
    case TypeKind::boolean:   return "bool";
    case TypeKind::string:    return "string";
    case TypeKind::structure:
        if(structure->is_anonymous())
        {
            std::string ret = "struct { ";
            for(const auto& field: structure->fields)
            {
                ret += field.name + ": " + field.type.to_string() + "; ";
            }
            return ret + "}";
        }
        return structure->parent != nullptr
            ? structure->parent->name + "." + structure->name
            : structure->name;
    case TypeKind::onion:     return onion->name;
    default:                  assert(false); return "???";
    }
}


bool StructInfo::is_anonymous() const { return name.empty(); }
bool StructInfo::is_local() const { return generated_name.empty() == false || (parent != nullptr && parent->is_local()); }
bool UnionInfo::is_local() const { return generated_name.empty() == false; }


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


std::optional<Type>
find_builtin_type(const std::string& name)
{
    static const std::unordered_map<std::string, TypeKind> types =
    {
        {"i32", TypeKind::i32},
        {"i64", TypeKind::i64},
        {"f32", TypeKind::f32},
        {"f64", TypeKind::f64},
        {"int", TypeKind::i64},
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
