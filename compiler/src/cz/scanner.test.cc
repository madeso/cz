#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/scanner.h"
#include "cz/test.h"

using namespace catchy;


namespace
{
    struct ScanOutput
    {
        std::vector<std::string> tokens;
        std::vector<std::string> errors;
    };

    ScanOutput
    scan(const std::string& source)
    {
        CollectErrors errors;
        const auto result = cz::scan_tokens(std::make_shared<cz::Source>("main.cz", source), &errors);
        CHECK(static_cast<std::size_t>(result.errors) == errors.errors.size());

        std::vector<std::string> tokens;
        for(const auto& token: result.tokens)
        {
            tokens.emplace_back(token.to_debug_string());
        }
        return {tokens, errors.errors};
    }
}


TEST_CASE("scanner operators", "[scanner]")
{
    const auto out = scan("a&&b||!c != %= -= |>$ #auto");
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(out.tokens,
    {
        "identifier \"a\"", "&& \"&&\"", "identifier \"b\"", "|| \"||\"", "! \"!\"", "identifier \"c\"",
        "!= \"!=\"", "%= \"%=\"", "-= \"-=\"", "|> \"|>\"", "$ \"$\"", "#auto \"#auto\"", "end of file \"\""
    }));
}


TEST_CASE("scanner literals", "[scanner]")
{
    const auto out = scan("42 2.5 'it\\'s\\n' \"\" funcs func");
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(out.tokens,
    {
        "int number \"42\" 42", "float number \"2.5\" 2.5", "string \"'it\\\\'s\\\\n'\" \"it's\\n\"",
        "string \"\\\"\\\"\" \"\"", "identifier \"funcs\"", "func \"func\"", "end of file \"\""
    }));
}


TEST_CASE("scanner comments", "[scanner]")
{
    CHECK(StringEq(scan("a./b ./= 2./3 a.//b\n./**/").tokens, scan("a ./ b ./= 2 ./ 3 a . .").tokens));
    const auto out = scan("1 // 2 /*\n/* 3\n * / */ 4 /**/ 5");
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(out.tokens, {"int number \"1\" 1", "int number \"4\" 4", "int number \"5\" 5", "end of file \"\""}));
}


TEST_CASE("scanner reserves everything that starts with #", "[scanner]")
{
    const auto out = scan("#auto #autos #let let");
    CHECK(StringEq(out.errors,
    {
        "main.cz:1:7 Unknown keyword '#autos', names starting with # are reserved for keywords",
        "main.cz:1:14 Unknown keyword '#let', names starting with # are reserved for keywords"
    }));
    CHECK(StringEq(out.tokens,
        {"#auto \"#auto\"", "identifier \"#autos\"", "identifier \"#let\"", "let \"let\"", "end of file \"\""}));
}


TEST_CASE("scanner errors", "[scanner]")
{
    CHECK(StringEq(scan("a & b && c | d || e ^ ~f << g |= h &= i ^= j |> k").errors, {}));
    CHECK(StringEq(scan("\n  \"abc\nd").errors, {"main.cz:2:3 Unterminated string"}));
    CHECK(StringEq(scan("\"a\\qb\"").errors, {"main.cz:1:3 Unknown escape sequence"}));
    CHECK(StringEq(scan("a # 1 #2").errors, {"main.cz:1:3 Expected a keyword after '#'", "main.cz:1:7 Expected a keyword after '#'"}));
    CHECK(StringEq(scan("a /* b").errors, {"main.cz:1:3 Unterminated comment"}));
    CHECK(StringEq(scan("\xc3\xa5 @").errors, {"main.cz:1:1 Unexpected character", "main.cz:1:4 Expected the name of a macro after '@'"}));
    CHECK(StringEq(scan("99999999999999999999").errors, {"main.cz:1:1 Number is too large"}));
}

TEST_CASE("scanner macros", "[scanner]")
{
    const auto tokens = scan("@a_1 #(a) #body #define #emit #many a@b");
    CHECK(StringEq(tokens.errors, {}));
    CHECK(StringEq(scan("@1 #[").errors, {"main.cz:1:1 Expected the name of a macro after '@'", "main.cz:1:4 Expected a keyword after '#'"}));
}


TEST_CASE("scanner format", "[scanner]")
{
    const auto tokens = scan("f\"a{b}\" t'{{x}} {c({1}):>{d}.2}\\n' f''");
    CHECK(tokens.errors.empty());
    CHECK(StringEq(tokens.tokens, {"start of format \"f\\\"\" false", "format text \"a\" \"a\"", "format { \"{\"", "identifier \"b\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"\\\"\"", "start of format \"t'\" true", "format text \"{{x}} \" \"{x} \"", "format { \"{\"", "identifier \"c\"", "( \"(\"", "{ \"{\"", "int number \"1\" 1", "} \"}\"", ") \")\"", "format : \":\"", "format text \">\" \">\"", "format { \"{\"", "identifier \"d\"", "format } \"}\"", "format text \".2\" \".2\"", "format } \"}\"", "format text \"\\\\n\" \"\\n\"", "end of format \"'\"", "start of format \"f'\" false", "format text \"\" \"\"", "end of format \"'\"", "end of file \"\""}));

    // they are always complete
    const std::vector<std::string> wrong = {"f\"a", "f\"a\nb", "f\"{a", "f\"{a\" b", "f\"{a:b", "f\"{a:{b", "f\"{a:{b\"", "f\"a}\"", "f\"{\"", "f\"{f\"{a", "f\"{a // b}\"", "f\"\\q\""};
    std::vector<std::string> errors;
    for(const auto& code: wrong)
    {
        const auto scanned = scan(code);
        errors.insert(errors.end(), scanned.errors.begin(), scanned.errors.end());
    }
    CHECK(StringEq(errors, {"main.cz:1:1 Unterminated string", "main.cz:1:1 Unterminated string", "main.cz:1:3 There is no } for this {, write {{ to get a { in the string", "main.cz:1:3 There is no } for this {, write {{ to get a { in the string", "main.cz:1:3 There is no } for this {, write {{ to get a { in the string", "main.cz:1:6 There is no } for this {, write {{ to get a { in the string", "main.cz:1:6 There is no } for this {, write {{ to get a { in the string", "main.cz:1:4 Write }} to get a } in the string", "main.cz:1:3 There is no } for this {, write {{ to get a { in the string", "main.cz:1:6 There is no } for this {, write {{ to get a { in the string", "main.cz:1:3 There is no } for this {, write {{ to get a { in the string", "main.cz:1:3 Unknown escape sequence"}));
}


TEST_CASE("scanner multiline strings", "[scanner]")
{
    // new lines are always \n, and a \ last on a line removes it
    const auto tokens = scan("\"\"\"a\r\n  \"b\" \"\"\\\"\"\"c\\\r\nd\\\ne\\n\"\"\" '''\"\"\"''' '' \"\" 'a\"' \"'''\" \"\"\"\"\"\" 1");
    CHECK(StringEq(tokens.errors, {}));
    CHECK(StringEq(tokens.tokens, {"string \"\\\"\\\"\\\"a\\r\\n  \\\"b\\\" \\\"\\\"\\\\\\\"\\\"\\\"c\\\\\\r\\nd\\\\\\ne\\\\n\\\"\\\"\\\"\" \"a\\n  \\\"b\\\" \\\"\\\"\\\"\\\"\\\"cde\\n\"", "string \"'''\\\"\\\"\\\"'''\" \"\\\"\\\"\\\"\"", "string \"''\" \"\"", "string \"\\\"\\\"\" \"\"", "string \"'a\\\"'\" \"a\\\"\"", "string \"\\\"'''\\\"\" \"'''\"", "string \"\\\"\\\"\\\"\\\"\\\"\\\"\" \"\"", "int number \"1\" 1", "end of file \"\""}));

    const auto format = scan("f\"\"\"a \"b\"\n{\nc\n}{d(\"\"):>{\n1}}\"\"\" t'''{f'{1}'}\n''' f\"{'''a\nb'''}\" f\"\"\"{f'''{1}\n'''}\"\"\" 1");
    CHECK(StringEq(format.errors, {}));
    CHECK(StringEq(format.tokens, {"start of format \"f\\\"\\\"\\\"\" false", "format text \"a \\\"b\\\"\\n\" \"a \\\"b\\\"\\n\"", "format { \"{\"", "identifier \"c\"", "format } \"}\"", "format text \"\" \"\"", "format { \"{\"", "identifier \"d\"", "( \"(\"", "string \"\\\"\\\"\" \"\"", ") \")\"", "format : \":\"", "format text \">\" \">\"", "format { \"{\"", "int number \"1\" 1", "format } \"}\"", "format text \"\" \"\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"\\\"\\\"\\\"\"", "start of format \"t'''\" true", "format text \"\" \"\"", "format { \"{\"", "start of format \"f'\" false", "format text \"\" \"\"", "format { \"{\"", "int number \"1\" 1", "format } \"}\"", "format text \"\" \"\"", "end of format \"'\"", "format } \"}\"", "format text \"\\n\" \"\\n\"", "end of format \"'''\"", "start of format \"f\\\"\" false", "format text \"\" \"\"", "format { \"{\"", "string \"'''a\\nb'''\" \"a\\nb\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"\\\"\"", "start of format \"f\\\"\\\"\\\"\" false", "format text \"\" \"\"", "format { \"{\"", "start of format \"f'''\" false", "format text \"\" \"\"", "format { \"{\"", "int number \"1\" 1", "format } \"}\"", "format text \"\\n\" \"\\n\"", "end of format \"'''\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"\\\"\\\"\\\"\"", "int number \"1\" 1", "end of file \"\""}));

    const std::vector<std::string> wrong = {"a\n \"\"\"b\nc\"\"\nd", "'''a\"\"\"", "\"\"\"a\n\\q\"\"\"", "\"\"\"a\"\"\"\"", "f\"\"\"a\nb", "f\"\"\"{a\nb\"\"\" c", "f\"\"\"{a:\nb\"\"\" c", "f\"\"\"{a:{b\"\"\" c", "f'''{", "f\"\"\"{f\"{a}\n\"\"\"", "\"\"\"\\", "'''a\\\r"};
    std::vector<std::string> errors;
    for(const auto& code: wrong)
    {
        const auto scanned = scan(code);
        errors.insert(errors.end(), scanned.errors.begin(), scanned.errors.end());
        errors.emplace_back("-");
    }
    CHECK(StringEq(errors, {"main.cz:2:2 Unterminated string, there is no \"\"\" that ends it", "-", "main.cz:1:1 Unterminated string, there is no ''' that ends it", "-", "main.cz:2:1 Unknown escape sequence", "-", "main.cz:1:8 Unterminated string", "-", "main.cz:1:1 Unterminated string, there is no \"\"\" that ends it", "-", "main.cz:1:5 There is no } for this {, write {{ to get a { in the string", "-", "main.cz:1:5 There is no } for this {, write {{ to get a { in the string", "-", "main.cz:1:8 There is no } for this {, write {{ to get a { in the string", "-", "main.cz:1:5 There is no } for this {, write {{ to get a { in the string", "-", "main.cz:1:6 Unterminated string", "-", "main.cz:1:1 Unterminated string, there is no \"\"\" that ends it", "-", "main.cz:1:5 Unknown escape sequence", "main.cz:1:1 Unterminated string, there is no ''' that ends it", "-"}));
}


TEST_CASE("scanner raw strings", "[scanner]")
{
    const auto tokens = scan("r\"\\n\\\"\\\\\" r'\\q\"' r\"\"\"a\\\r\nb\\\"\"\"\" rf\"\\{a}\\n{{\" fr'{b:\\d}' tr\"\\\\\" rt\"\"\"\n\\\"{r'\\d'}\"\"\" r rr f1 fr rrf");
    CHECK(StringEq(tokens.errors, {}));
    CHECK(StringEq(tokens.tokens, {"string \"r\\\"\\\\n\\\\\\\"\\\\\\\\\\\"\" \"\\\\n\\\\\\\"\\\\\\\\\"", "string \"r'\\\\q\\\"'\" \"\\\\q\\\"\"", "string \"r\\\"\\\"\\\"a\\\\\\r\\nb\\\\\\\"\\\"\\\"\\\"\" \"a\\\\\\nb\\\\\\\"\"", "start of format \"rf\\\"\" false", "format text \"\\\\\" \"\\\\\"", "format { \"{\"", "identifier \"a\"", "format } \"}\"", "format text \"\\\\n{{\" \"\\\\n{\"", "end of format \"\\\"\"", "start of format \"fr'\" false", "format text \"\" \"\"", "format { \"{\"", "identifier \"b\"", "format : \":\"", "format text \"\\\\d\" \"\\\\d\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"'\"", "start of format \"tr\\\"\" true", "format text \"\\\\\\\\\" \"\\\\\\\\\"", "end of format \"\\\"\"", "start of format \"rt\\\"\\\"\\\"\" true", "format text \"\\n\\\\\\\"\" \"\\n\\\\\\\"\"", "format { \"{\"", "string \"r'\\\\d'\" \"\\\\d\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"\\\"\\\"\\\"\"", "identifier \"r\"", "identifier \"rr\"", "identifier \"f1\"", "identifier \"fr\"", "identifier \"rrf\"", "end of file \"\""}));

    // a \ before the quote is a part of the string
    CHECK(StringEq(scan("r\"\\\"").errors, {"main.cz:1:1 Unterminated string"}));
    CHECK(StringEq(scan("a r\"\"\"b\n\\\"\"\"").errors, {"main.cz:1:3 Unterminated string, there is no \"\"\" that ends it"}));
}


TEST_CASE("scanner nullish", "[scanner]")
{
    CHECK(StringEq(scan("a?.b ?? c ??= d *?= ???=").tokens, {"identifier \"a\"", "?. \"?.\"", "identifier \"b\"", "?? \"??\"", "identifier \"c\"", "??= \"??=\"", "identifier \"d\"", "* \"*\"", "? \"?\"", "= \"=\"", "?? \"??\"", "? \"?\"", "= \"=\"", "end of file \"\""}));
}


TEST_CASE("scanner documentation", "[scanner]")
{
    // text can have anything in it, as long as the braces match
    CHECK(StringEq(scan("#doc { It's a \"text\" with #array, // {braces} and `a[0]` } func").tokens, {"#doc \"#doc {\" false", "doc text \" It's a \\\"text\\\" with #array, // {braces} and `a[0]` \" \"It's a \\\"text\\\" with #array, // {braces} and `a[0]`\"", "end of doc \"}\"", "func \"func\"", "end of file \"\""}));
    CHECK(StringEq(scan("#doc #module\r\n{\r\n    First\r\n      indented\r\n\r\n    last\r\n}").tokens, {"#doc \"#doc #module\\r\\n{\" true", "doc text \"\\r\\n    First\\r\\n      indented\\r\\n\\r\\n    last\\r\\n\" \"First\\n  indented\\n\\nlast\"", "end of doc \"}\"", "end of file \"\""}));
    CHECK(StringEq(scan("#doc\n{\n    Text.\n\n    #param start  the first\n                  value\n    #return nothing\n    #see A.b and more\n    #see https://a.b/c#d\n}").tokens, {"#doc \"#doc\\n{\" false", "doc text \"\\n    Text.\\n\\n    \" \"Text.\"", "#param \"start\" \"start\"", "doc text \"  the first\\n                  value\\n    \" \"the first\\nvalue\"", "#return \"#return\"", "doc text \" nothing\\n    \" \"nothing\"", "#see \"A.b\" \"A.b\"", "doc text \" and more\\n    \" \"and more\"", "#see \"https://a.b/c#d\" \"https://a.b/c#d\"", "doc text \"\\n\" \"\"", "end of doc \"}\"", "end of file \"\""}));
    CHECK(StringEq(scan("#doc { #param a #return b }").tokens, {"#doc \"#doc {\" false", "doc text \" \" \"\"", "#param \"a\" \"a\"", "doc text \" #return b \" \"#return b\"", "end of doc \"}\"", "end of file \"\""}));
    // the code in a example is regular tokens, so a } in a string doesn't end it
    CHECK(StringEq(scan("#doc { #example { a('}'); { } /* } */ } #example the title { f'{b}' } } c").tokens, {"#doc \"#doc {\" false", "doc text \" \" \"\"", "#example \"#example {\" \"\"", "identifier \"a\"", "( \"(\"", "string \"'}'\" \"}\"", ") \")\"", "; \";\"", "{ \"{\"", "} \"}\"", "end of example \"}\"", "doc text \" \" \"\"", "#example \"#example the title {\" \"the title\"", "start of format \"f'\" false", "format text \"\" \"\"", "format { \"{\"", "identifier \"b\"", "format } \"}\"", "format text \"\" \"\"", "end of format \"'\"", "end of example \"}\"", "doc text \" \" \"\"", "end of doc \"}\"", "identifier \"c\"", "end of file \"\""}));
    CHECK(StringEq(scan("#doc { one \\{ and \\} two \\n\n \\#param\n # Header\n { #param }\n```\n#include <a>\n```\n}").tokens, {"#doc \"#doc {\" false", "doc text \" one \\\\{ and \\\\} two \\\\n\\n \\\\#param\\n # Header\\n { #param }\\n```\\n#include <a>\\n```\\n\" \"one { and } two \\\\n\\n \\\\#param\\n # Header\\n { #param }\\n```\\n#include <a>\\n```\"", "end of doc \"}\"", "end of file \"\""}));

    std::vector<std::string> errors;
    for(const std::string code:
    {
        "#doc text", "#doc #module", "#doc { text", "#doc { a { b }", "#doc { #param }", "#doc { #see }", "#doc { #parm a text }", "#doc { #example a }", "#doc { #example { a }", "#doc { #example { '} } }",
        "#param a", "#module"
    })
    {
        const auto scanned = scan(code);
        errors.insert(errors.end(), scanned.errors.begin(), scanned.errors.end());
        errors.emplace_back("-");
        const auto count = [&scanned](const std::string& start) { return std::count_if(scanned.tokens.begin(), scanned.tokens.end(), [&start](const auto& x) { return x.starts_with(start); }); };
        CAPTURE(code);
        CHECK(count("#doc") == count("end of doc"));
        CHECK(count("#example") == count("end of example"));
    }
    CHECK(StringEq(errors, {"main.cz:1:1 Expected '{' after #doc", "-", "main.cz:1:1 Expected '{' after #module", "-", "main.cz:1:6 There is no } for this {, write \\{ or \\} if there only is one of them in the text", "-", "main.cz:1:6 There is no } for this {, write \\{ or \\} if there only is one of them in the text", "-", "main.cz:1:8 Expected the name of a parameter after #param", "-", "main.cz:1:8 Expected a name or a link after #see", "-", "main.cz:1:8 Unknown tag '#parm' in #doc, write \\#parm if it is a part of the text", "-", "main.cz:1:8 Expected a optional title and then '{' after #example", "-", "main.cz:1:6 There is no } for this {, write \\{ or \\} if there only is one of them in the text", "-", "main.cz:1:19 Unterminated string", "main.cz:1:17 There is no } for this {, write \\{ or \\} if there only is one of them in the text", "main.cz:1:6 There is no } for this {, write \\{ or \\} if there only is one of them in the text", "-", "main.cz:1:1 '#param' can only be used in a #doc", "-", "main.cz:1:1 '#module' can only be used in a #doc", "-"}));
}
