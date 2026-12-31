#include <iostream>
#include <fstream>
#include <string>
#include <string_view>
#include <algorithm>
#include <vector>

#include <fmt/format.h>

#include "exit_codes/exit_codes.h"




struct Var { std::string type; std::string name; };
struct Sub { std::string name; std::vector<Var> members;};
struct Vis { std::string name; std::string type; };

constexpr std::string_view INDENT = "    ";


bool
starts_with(const std::string& lhs, const std::string& in)
{
    return lhs.substr(0, in.length()) == in;
}

bool
is_value_type(const std::string& type)
{
    return type == "Token"
        || type == "TokenType"
        || type == "bool"
        || type == "Offset"
        || type == "TypeName"
        || type == "Literal"
        || type == "VariableKind"
        || type == "AssertKind"
        || type == "std::string"
        || starts_with(type, "std::optional<")
        || starts_with(type, "std::vector<")
        ;
}

char ascii_to_lower(char in)
{
    if (in <= 'Z' && in >= 'A')
    {
        return static_cast<char>(in - ('Z' - 'z'));
    }
    return in;
}

std::string
to_lower(std::string data)
{
    std::transform(data.begin(), data.end(), data.begin(), ascii_to_lower);
    return data;
}

std::string
get_fun_visit_name(const std::string& name, const std::string& base)
{
    return fmt::format("on_{}_{}", to_lower(name), to_lower(base));
}

void
define_type
(
    std::ofstream& source, std::ofstream& header,
    const std::string& base_name,
    const Sub& sub,
    const std::vector<Vis>& visitors
)
{
    header << "struct " << sub.name << base_name << " : " << base_name << "\n";
    header << "{\n";

    source << "////////////////////////////////////////////////////////////\n";
    source << "// " << sub.name << base_name << "\n";
    source << "\n";
    

    header << INDENT << sub.name << base_name << "\n";
    header << INDENT << "(\n";
    source << sub.name << base_name << "::" << sub.name << base_name << "\n";
    source << "(\n";
    header << INDENT << INDENT << "const Offset&" << " " << "offset" << ",\n";
    source << INDENT << "const Offset&" << " " << "the_offset" << ",\n";
    header << INDENT << INDENT << "const " << base_name << "Id&" << " " << "id";
    source << INDENT << "const " << base_name << "Id&" << " " << "the_id";
    for(const auto& m: sub.members)
    {
        
        header << ",\n";
        source << ",\n";
        const std::string type = is_value_type(m.type) ? m.type : fmt::format("std::shared_ptr<{}>&&", m.type);
        header << INDENT << INDENT << type << " " << m.name;
        source << INDENT << type << " " << "a" << m.name;
    } header << "\n"; source << "\n";
    header << INDENT << ");\n";
    header << "\n";

    source << ")\n";
    source << INDENT << ':' << " " << base_name << "(the_offset, the_id)\n";
    for(const auto& m: sub.members)
    {
        source << INDENT << ',' << " " << m.name << "(a" << m.name << ")\n";
    }
    source << "{\n";
    source << "}\n";
    source << "\n\n";

    for(const auto& m: sub.members)
    {
        const std::string type = is_value_type(m.type) ? m.type : fmt::format("std::shared_ptr<{}>", m.type);
        header << INDENT << type << " " << m.name << ";\n";
    }

    header << "\n";
    header << INDENT << base_name << "Type get_type() const override;\n";
    source << base_name << "Type " << sub.name << base_name << "::get_type() const\n";
    source << "{\n";
    source << INDENT << "return " << base_name << "Type::" << to_lower(sub.name) << "_" << to_lower(base_name) << ";\n";
    source << "}\n";
    source << "\n\n";

    // header << "\n";
    for(const auto& v: visitors)
    {
        header << INDENT << v.type << " accept" << "(" << base_name << v.name << "* vis) const override;\n";
        
        source << v.type << " " << sub.name << base_name << "::accept(" << base_name << v.name << "* vis) const\n";
        source << "{\n";
        const std::string ret = v.type == "void" ? "" : "return ";
        source << INDENT << ret << "vis->" << get_fun_visit_name(sub.name, base_name) << "(*this);\n";
        source << "}\n";
        source << "\n\n";
    }

    header << "};\n";
    header << "\n\n";
}


void
define_visitor
(
    std::ofstream& header,
    const std::string& base_name,
    const Vis& vis, const std::vector<Sub>& subs
)
{
    header << "struct " << base_name << vis.name << "\n";
    header << "{\n";
    header << INDENT << "virtual ~" << base_name << vis.name << "() = default;\n";
    header << "\n";
    for(const auto& s: subs)
    {
        header
            << INDENT << "virtual " << vis.type << " " << get_fun_visit_name(s.name, base_name)
            << "(const "<< s.name << base_name <<"&) = 0;\n";
    }
    header << "};\n";
    header << "\n\n";
}


void
define_ast
(
    std::ofstream& source, std::ofstream& header,
    const std::string& base_name,
    const std::vector<Sub>& subs,
    const std::vector<Vis>& visitors
)
{
    for(const auto& sub: subs)
    {
        header << "struct " << sub.name << base_name << ";\n";
    }
    header << "\n\n";
    header << "enum class " << base_name << "Type\n";
    header << "{\n";
    {bool first = true;
    for(const auto& sub: subs)
    {
        if(first) first = false;
        else header << ",\n";
        header << INDENT << to_lower(sub.name) << "_" << to_lower(base_name);
    }}
    header << "\n};\n";
    header << "\n\n";
    for(const auto& vis: visitors)
    {
        define_visitor(header, base_name, vis, subs);
    }
    header << "// ---------------------------------------------------------\n";
    header << "\n\n";

    source << "//////////////////////////////////////////////////////////////\n";
    source << "// " << base_name << " \n\n";
    source << base_name << "::" << base_name << "(const Offset& o, const " << base_name << "Id& i) : offset(o), uid(i) {}\n";
    source << "\n\n\n";

    header << "struct " << base_name << "Id { u64 value; };\n";
    header << "\n\n";
    header << "struct " << base_name << "\n";
    header << "{\n";
    header << INDENT << "" << base_name << "(const Offset& o, const " << base_name << "Id& i);\n";
    header << INDENT << "virtual ~" << base_name << "() = default;\n";
    header << "\n";
    header << INDENT << "virtual " << base_name << "Type get_type() const = 0;\n";
    header << "\n";
    header << INDENT << "Offset offset;\n";
    header << INDENT << base_name << "Id uid;\n";
    header << "\n";
    for(const auto& vis: visitors)
    {
        header << INDENT << "virtual " << vis.type << " accept(" << base_name << vis.name << "* vis) const = 0;\n";
    }
    header << "};\n";
    header << "\n\n";

    
    
    header << "// ---------------------------------------------------------\n";
    header << "\n\n";

    for(const auto& sub: subs)
    {
        define_type(source, header, base_name, sub, visitors);
    }
}



void
write_code
(
    std::ofstream& source, std::ofstream& header,
    const std::string& header_name
)
{
    header << "#pragma once\n";
    header << "\n";
    header << "#include <memory>\n";
    header << "#include <string>\n";
    header << "\n";
    header << "#include \"cz/syntax.h\"\n";
    header << "#include \"cz/type.h\"\n";
    header << "\n\n";
    header << "namespace cz\n";
    header << "{\n";
    header << "\n\n";

    source << "#include \"" << header_name << "\"\n";
    source << "\n\n";
    source << "namespace cz\n";
    source << "{\n";
    source << "\n\n";

    define_ast
    (
        source, header, "Expression",
        {
            {
                "Binary",
                {
                    {"Expression", "left"},
                    {"TokenType", "op"},
                    {"Offset", "op_offset"},
                    {"Expression", "right"}
                }
            },
            {
                "Logical",
                {
                    {"Expression", "left"},
                    {"TokenType", "op"},
                    {"Expression", "right"}
                }
            },
            {
                "Unary",
                {
                    {"TokenType", "op"},
                    {"Expression", "right"}
                }
            },
            {
                "Literal",
                {
                    {"Literal", "value"}
                }
            },
            {
                "Null",
                {
                }
            },
            {
                // `#undefined`, only where a value is stored
                "Undefined",
                {
                }
            },
            {
                // `#embed "file"`
                "Embed",
                {
                    {"EmbeddedFile", "file"}
                }
            },
            {
                // The index of the value to use, `#generate(a, b)` is a switch expression with this as the subject
                "GeneratedIndex",
                {
                    {"std::vector<Offset>", "values"}
                }
            },
            {
                // `#generate(a, each b)`, where the statements add the values: a AddGenerated for a, and a loop with one in it for b
                "GeneratedValues",
                {
                    {"std::vector<std::shared_ptr<Statement>>", "statements"}
                }
            },
            {
                // `move variable`, the variable can't be used after it
                "Move",
                {
                    {"Expression", "value"}
                }
            },
            {
                // `*pointer`
                "Dereference",
                {
                    {"Expression", "value"}
                }
            },
            {
                "Pipeline",
                {
                    {"Expression", "left"},
                    {"Expression", "right"}
                }
            },
            {
                "Placeholder",
                {
                }
            },
            {
                // `left ?? right`, the right side is only evaluated if there is nothing in the left
                "Nullish",
                {
                    {"Expression", "left"},
                    {"Offset", "op_offset"},
                    {"Expression", "has"}, // `left.has_value()`, only used for structs
                    {"Expression", "present"}, // the value if there is one
                    {"Expression", "right"}
                }
            },
            {
                // `object?.rest`, nothing in the rest is evaluated if there is nothing in the object
                "SafeAccess",
                {
                    {"Expression", "object"},
                    {"Offset", "op_offset"},
                    {"Expression", "has"}, // `object.has_value()`, only used for structs
                    {"Expression", "rest"} // everything after the ?. where the object is a present expression
                }
            },
            {
                // The object in one of the two above, that already is evaluated. The object is shared with it.
                "NullishValue",
                {
                    {"Expression", "object"}
                }
            },
            {
                // What is in a nullish value, when it is known that there is something. It is the same value for a pointer.
                "Present",
                {
                    {"Expression", "value"}, // always a nullish value
                    {"Expression", "get"} // `value.get()`, only used for structs
                }
            },
            {
                // `.name`, a variant to compare with
                "VariantName",
                {
                    {"std::string", "name"}
                }
            },
            {
                "Grouping",
                {
                    {"Expression", "expression"},
                    {"std::optional<TypeName>", "expected"} // only from macros, the expression needs to have this type
                }
            },
            {
                // `#(value)` in a macro, the value is calculated while compiling
                "Insert",
                {
                    {"Expression", "value"}
                }
            },
            {
                "Variable",
                {
                    {"std::string", "name"}
                }
            },
            {
                // `name<arguments>`, what a static function is called on. Without the arguments it is a variable.
                "Type",
                {
                    {"TypeName", "type"}
                }
            },
            {
                // Either `Type[value, value]` or `object[index]`, depending on if it is a type
                // `Array<int> #values` in a default case, all values that the switch has a case for
                "Values",
                {
                    {"Expression", "object"} // the type
                }
            },
            {
                "Index",
                {
                    {"Expression", "object"},
                    {"std::vector<std::shared_ptr<Expression>>", "values"},
                    {"Expression", "get"} // `object.get(index)`, null if there isn't exactly one value
                }
            },
            {
                // `Type{(key: value), (key: value)}`
                "Dictionary",
                {
                    {"TypeName", "type"},
                    {"std::vector<DictionaryEntry>", "entries"}
                }
            },
            {
                // `f"text {value:format} text"`, there is one more text than there are values
                "Format",
                {
                    {"bool", "is_template"}, // it starts with t instead of f
                    {"std::vector<std::string>", "texts"},
                    {"std::vector<FormatValue>", "values"}
                }
            },
            {
                "GetProperty",
                {
                    {"Expression", "object"},
                    {"std::string", "name"},
                    {"Offset", "name_offset"}
                }
            },
            {
                "Call",
                {
                    {"Expression", "callee"},
                    {"std::vector<Argument>", "arguments"}
                }
            },
            {
                "UnnamedCall",
                {
                    {"std::string", "name"},
                    {"std::vector<Argument>", "arguments"}
                }
            },
            {
                "As",
                {
                    {"Expression", "value"},
                    {"std::optional<TypeName>", "type"}, // nullopt for #base
                    {"Offset", "type_offset"}
                }
            },
            {
                // `value switch : type { case 1 => 2, default => return }`, where the type is optional.
                // The code in each case is either a case value or a return.
                "Switch",
                {
                    {"std::optional<TypeName>", "type"},
                    {"SwitchStatement", "body"}
                }
            },
            {
                // `[captures](parameters) => value` or `[captures](parameters) { }`
                "Lambda",
                {
                    {"std::vector<Capture>", "captures"},
                    {"FunctionDeclaration", "function"} // for `=> value` the body is a single return
                }
            },
            {
                "StructLiteral",
                {
                    {"std::optional<TypeName>", "type"},
                    {"Expression", "spread"}, // null if there is no ...value
                    {"std::vector<FieldInitializer>", "fields"}
                }
            }
        },
        {
            {"StringVisitor", "std::string"},
            {"TypeVisitor", "Type"}
        }
    );

    define_ast
    (
        source, header, "Statement",
        {
            {
                "Block",
                {
                    {"std::vector<std::shared_ptr<Statement>>", "statements"}
                }
            },
            {
                "Expression",
                {
                    {"Expression", "expression"}
                }
            },
            {
                "If",
                {
                    {"Expression", "condition"},
                    {"Statement", "then_branch"},
                    {"Statement", "else_branch"}
                }
            },
            {
                // leaves the loop or switch that it is in
                "Break",
                {
                }
            },
            {
                "Continue",
                {
                }
            },
            {
                "Return",
                {
                    {"Expression", "value"}
                }
            },
            {
                "Var",
                {
                    {"std::vector<Attribute>", "attributes"},
                    {"VariableKind", "kind"},
                    {"std::string", "name"},
                    {"Offset", "name_offset"},
                    {"std::optional<TypeName>", "type"},
                    {"Expression", "initializer"}
                }
            },
            {
                "Use",
                {
                    {"std::vector<UsedVariable>", "variables"},
                    {"std::vector<std::shared_ptr<Statement>>", "body"},
                    {"std::vector<std::shared_ptr<VarStatement>>", "exports"}
                }
            },
            {
                // something that couldn't be parsed
                "Error",
                {
                    {"std::string", "message"}
                }
            },
            {
                "While",
                {
                    {"Expression", "condition"},
                    {"Statement", "body"}
                }
            },
            {
                // `for(var a = 0; a < 10; a += 1) {}`, everything except for the body could be null
                "For",
                {
                    {"Statement", "initializer"},
                    {"Expression", "condition"},
                    {"Statement", "step"},
                    {"Statement", "body"}
                }
            },
            {
                // `for(container each value) {}` or `for(container each key, value) {}`
                "ForEach",
                {
                    {"Expression", "container"},
                    {"std::vector<LoopVariable>", "variables"},
                    {"Statement", "body"}
                }
            },
            {
                "Assign",
                {
                    {"Expression", "target"},
                    {"TokenType", "op"},
                    {"Expression", "value"},
                    {"Expression", "set"} // null, or `object.set(index, value: value)` if the target is `object[index]`
                }
            },
            {
                // `target ??= value`, only one of the statements is used depending on the type
                "NullishAssign",
                {
                    {"Expression", "target"},
                    {"Offset", "op_offset"},
                    {"Expression", "value"},
                    {"Statement", "for_pointer"}, // `if(target == null) target = value;`
                    {"Statement", "for_struct"} // `if(target.has_value() == false) target.set(value);`
                }
            },
            {
                "Switch",
                {
                    {"Expression", "subject"},
                    {"std::vector<SwitchCase>", "cases"}
                }
            },
            {
                // `#assert condition;` or `#assert condition, message;`, and the same for #check and #check_false
                "Assert",
                {
                    {"AssertKind", "kind"},
                    {"Expression", "condition"},
                    {"Expression", "message"} // could be null
                }
            },
            {
                // `=> value`, the result of the switch expression that it is in
                "CaseValue",
                {
                    {"Expression", "value"}
                }
            },
            {
                // adds a value to the GeneratedValues expression that it is in
                "AddGenerated",
                {
                    {"Expression", "value"}
                }
            },
            {
                // `#section "name" {}`, the test runs once for each of them. The body is always a block
                "Section",
                {
                    {"std::string", "name"}, // empty if there is none
                    {"Statement", "body"}
                }
            },
            {
                // `@name(arguments) {}`, replaced by the generated code before anything is checked
                "MacroCall",
                {
                    {"std::string", "name"},
                    {"Offset", "name_offset"},
                    {"std::vector<MacroArgument>", "arguments"},
                    {"std::vector<MacroBody>", "bodies"}
                }
            },
            {
                // `#emit {}`, only in macros
                "Emit",
                {
                    {"std::vector<std::shared_ptr<Statement>>", "statements"}
                }
            },
            {
                // `#(value);` in a macro, that could be a body
                "Insert",
                {
                    {"Expression", "value"},
                    {"std::vector<MacroCommand>", "commands"}
                }
            }
        },
        {
            {"VoidVisitor", "void"},
            {"StringVisitor", "std::string"}
        }
    );

    header << "}\n";
    source << "}\n";
}


int
main(int argc, char** argv)
{
    if(argc != 3)
    {
        std::cerr << "Invalid usage!\n";
        std::cout << "Usage " << argv[0] << " source header\n";
        return exit_codes::bad_input;
    }

    const std::string source_path = argv[1];
    const std::string header_path = argv[2];

    std::ofstream source(source_path.c_str());
    std::ofstream header(header_path.c_str());

    if(source.good() == false || header.good() == false)
    {
        std::cerr << "Failed to either open " << source_path << " or " << header_path << " for writing\n";
        return exit_codes::cant_create_output;
    }
    
    write_code(source, header, "cz_ast.h");

    return exit_codes::no_error;
}
