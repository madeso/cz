#pragma once

#include <string>
#include <string_view>

#include "cz/syntax.h"
#include "cz/type.h"


namespace cz
{

struct ParsedFormat
{
    FormatSpec spec;
    std::string error; // empty if the syntax is correct
};

/// Parse what is after the : in `f"{value:format}"`, it is the same syntax as in libfmt. A width or precision that is a expression is written as {}.
ParsedFormat
parse_format(std::string_view text);

/// The variant of TemplateValue, in the template module, that values of this type are stored in
std::string_view
template_variant_name(TypeKind kind);

/// Can values of this type be formatted?
bool
can_format(const Type& type);

/// Returns why the format can't be used with the type, or a empty string if it can.
std::string
find_format_error(const FormatSpec& spec, const Type& type);

}
