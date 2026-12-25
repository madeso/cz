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
    CHECK(StringEq(scan("a & b").errors, {"main.cz:1:3 Expected '&&'"}));
    CHECK(StringEq(scan("a | b").errors, {"main.cz:1:3 Expected '||' or '|>'"}));
    CHECK(StringEq(scan("\n  \"abc\nd").errors, {"main.cz:2:3 Unterminated string"}));
    CHECK(StringEq(scan("\"a\\qb\"").errors, {"main.cz:1:3 Unknown escape sequence"}));
    CHECK(StringEq(scan("a # 1 #2").errors, {"main.cz:1:3 Expected a keyword after '#'", "main.cz:1:7 Expected a keyword after '#'"}));
    CHECK(StringEq(scan("a /* b").errors, {"main.cz:1:3 Unterminated comment"}));
    CHECK(StringEq(scan("\xc3\xa5 @").errors, {"main.cz:1:1 Unexpected character", "main.cz:1:4 Unexpected character"}));
    CHECK(StringEq(scan("99999999999999999999").errors, {"main.cz:1:1 Number is too large"}));
}
