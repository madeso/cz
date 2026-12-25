#include "cz/token.h"

#include <fmt/format.h>


namespace cz
{


std::string
Token::to_debug_string() const
{
    if(std::holds_alternative<std::monostate>(literal))
    {
        return fmt::format("{} {}", tokentype_to_string(type), quote_string(lexeme));
    }
    return fmt::format("{} {} {}", tokentype_to_string(type), quote_string(lexeme), literal_to_string(literal));
}


std::string
quote_string(std::string_view str)
{
    std::string ret = "\"";
    for(const char c: str)
    {
        switch(c)
        {
        case '\n': ret += "\\n"; break;
        case '\r': ret += "\\r"; break;
        case '\t': ret += "\\t"; break;
        case '\0': ret += "\\0"; break;
        case '\\': ret += "\\\\"; break;
        case '"': ret += "\\\""; break;
        default: ret += c; break;
        }
    }
    ret += "\"";
    return ret;
}


std::string
literal_to_string(const Literal& literal)
{
    struct Visitor
    {
        std::string operator()(std::monostate) const { return "<none>"; }
        std::string operator()(bool b) const { return b ? "true" : "false"; }
        std::string operator()(u64 i) const { return fmt::format("{}", i); }
        std::string operator()(double f) const { return fmt::format("{:#}", f); }
        std::string operator()(const std::string& s) const { return quote_string(s); }
    };
    return std::visit(Visitor{}, literal);
}


}
