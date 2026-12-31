#pragma once

// Declarations as CZ code, without the code in functions

#include <string>

#include "cz/program.h"


namespace cz
{

/// How something is written in the source
std::string
source_from_offset(const Offset& offset);

/// Without the state hints
std::string
function_head_to_source(const FunctionDeclaration& x);

std::string
field_to_source(const FieldDeclaration& field);

std::string
variant_to_source(const VariantDeclaration& variant);

std::string
type_to_source(const TypeName& type);

std::string
type_parameters_to_source(const std::vector<TypeParameter>& parameters);

std::string
function_to_source(const FunctionDeclaration& x);

std::string
struct_to_source(const StructDeclaration& x);

std::string
union_to_source(const UnionDeclaration& x);

std::string
enum_to_source(const EnumDeclaration& x);

/// The functions that are in the same module are also described, since they could be private
std::string
overload_to_source(const OverloadDeclaration& x, const std::vector<FunctionDeclaration>& functions);

std::string
typedef_to_source(const TypedefDeclaration& x);

/// ` #range 0...10`, with a space before each of them
std::string
number_rules_to_source(const NumberRulesDeclaration& x);

std::string
const_to_source(const ConstDeclaration& x);

std::string
macro_to_source(const MacroDeclaration& x);

}
