#include "catch2/catch_test_macros.hpp"

#include "cz/json.h"


using namespace cz;


TEST_CASE("json is the same after parsing", "[json]")
{
    for(const std::string text:
    {
        "null", "true", "false", "0", "-12", "1.5", "\"\"", "[]", "{}", "[1,[2,\"a\"],{}]", R"({"a":1,"b":{"c":[true,null]}})", R"("\"\\\n\t\u0001")", "\"\xc3\xa5\""
    })
    {
        const auto json = parse_json(text);
        REQUIRE(json.has_value());
        CHECK(json->to_string() == text);
    }
}


TEST_CASE("json can be written in several ways", "[json]")
{
    CHECK(parse_json(" { \"a\" : [ 1 , 2 ] }\r\n")->to_string() == R"({"a":[1,2]})");
    CHECK(parse_json(R"("\u00e5\/\ud83d\ude00")")->as_string() == "\xc3\xa5/\xf0\x9f\x98\x80");
    CHECK(parse_json("1e3")->to_string() == "1000");
}


TEST_CASE("json with errors", "[json]")
{
    for(const std::string text: {"", "nul", "[1", "[1,]", "{\"a\"}", "{a:1}", "\"a", "1 2", "\"\\x\"", "-", "{\"a\":1,}", "\"\\u12\""})
    {
        CAPTURE(text);
        CHECK(parse_json(text).has_value() == false);
    }
    CHECK(parse_json(std::string(100000, '[')).has_value() == false);
}


TEST_CASE("json that is missing", "[json]")
{
    const auto json = Json::object({{"a", Json::array({1, "b"})}});
    CHECK(json["a"].items().size() == 2);
    CHECK(json["b"]["c"].is_null());
    CHECK(json["b"].items().empty());
    CHECK(json["a"].as_string().empty());
    CHECK(Json{-1}.as_size() == 0);
}
