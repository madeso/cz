#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/cpp_generator.h"
#include "cz/test.h"

using namespace catchy;


namespace
{
    std::string
    find_file(const std::vector<cz::GeneratedFile>& files, const std::string& name)
    {
        for(const auto& file: files)
        {
            if(file.name == name)
            {
                return file.content;
            }
        }
        FAIL("missing file " << name);
        return "";
    }

    std::vector<cz::GeneratedFile>
    generate(const Files& files, cz::DanglingPointers dangling = cz::DanglingPointers::stop)
    {
        const auto out = check_files(files);
        REQUIRE(StringEq(out.errors, {}));
        return cz::generate_cpp(out.checked, dangling);
    }

    /// returns the C++ code for the statements in main
    std::string
    generate_body(const std::string& body)
    {
        const auto source = find_file(generate({{"main.cz", "func main() {" + body + "}"}}), "main.cpp");
        const std::string before = "void main()\n    {\n";
        const auto start = source.find(before) + before.size();
        return source.substr(start, source.find("\n    }\n", start) - start);
    }
}


TEST_CASE("generate code with errors", "[generator]")
{
    const auto generate_source = [](const std::string& source, cz::AllowedErrors allowed = cz::AllowedErrors::non_syntax)
    {
        const auto out = check_files({{"main.cz", source}}, {}, allowed);
        CHECK(out.errors.empty() == false);
        const auto files = cz::generate_cpp(out.checked);
        return find_file(files, "main.hpp") + find_file(files, "main.cpp");
    };
    /// returns the content of main
    const auto generate_main = [&](const std::string& body, cz::AllowedErrors allowed = cz::AllowedErrors::non_syntax)
    {
        const auto source = generate_source("func f(a: i32): i32 { return a; } func main() {\n" + body + "}", allowed);
        const std::string before = "void main()\n    {\n";
        const auto start = source.find(before) + before.size();
        return source.substr(start, source.find("\n    }\n", start) - start);
    };
    const auto contains = [](const std::string& source, const std::string& text)
    {
        CAPTURE(source);
        CHECK(source.find(text) != std::string::npos);
    };

    // stops at the statement, and what is after it is never reached
    CHECK(StringEq(generate_main("f(1); f(true); f(2);"),
        "        cz_main::f(1);\n"
        "        cz_main::cz_compile_error(\"main.cz:2:9: Expected i32 but found bool\");"));

    // only the innermost statement
    CHECK(StringEq(generate_main("if(f(1) == 1) { a; } else f(2); f(3);"),
        "        if((cz_main::f(1) == 1))\n"
        "        {\n"
        "            cz_main::cz_compile_error(\"main.cz:2:17: There is no variable named 'a'\");\n"
        "        }\n"
        "        else\n"
        "        {\n"
        "            cz_main::f(2);\n"
        "        }\n"
        "        cz_main::f(3);"));
    CHECK(StringEq(generate_main("if(1) f(1);"), "        cz_main::cz_compile_error(\"main.cz:2:4: Expected bool but found i64\");"));

    // code that is skipped by the parser
    const auto all = cz::AllowedErrors::all;
    CHECK(StringEq(generate_main("f(1); let a = ; f(2);", all),
        "        cz_main::f(1);\n"
        "        cz_main::cz_compile_error(\"main.cz:2:15: Expected expression but found ';'\");"));
    // and by the scanner, even if the rest can be parsed
    CHECK(StringEq(generate_main("f(1); f(2 @); f(3);", all),
        "        cz_main::f(1);\n"
        "        cz_main::cz_compile_error(\"main.cz:2:11: Expected the name of a macro after '@'\");"));
    CHECK(StringEq(generate_main("if(f(1) == 1) { f(99999999999999999999); } f(3);", all),
        "        if((cz_main::f(1) == 1))\n"
        "        {\n"
        "            cz_main::cz_compile_error(\"main.cz:2:19: Number is too large\");\n"
        "        }\n"
        "        cz_main::f(3);"));

    // functions
    contains(generate_source("func f(a: int): int { if(a == 1) return 1; } func main() { f(1); }"),
        "        }\n        cz_main::cz_compile_error(\"main.cz:1:6: 'f' doesn't always return a value\");\n");
    contains(generate_source("func f(a: Unknown, a: int): int { return 1; } func main() {}"),
        "    std::int64_t f__a([[maybe_unused]] const std::monostate&, [[maybe_unused]] std::int64_t)\n    {\n"
        "        cz_main::cz_compile_error(\"main.cz:1:11: There is no type named 'Unknown'\");\n");
    contains(generate_source("func f() { let a = 1; func main() { f(); }", all),
        "    void f()\n    {\n        cz_main::cz_compile_error(\"main.cz:1:23: Expected '}' after block but found 'func'\");\n");
    contains(generate_source("func f() {}"), "int main()\n{\n    cz_main::cz_compile_error(\"main.cz:1:1: There is no 'main' function\");\n");

    // the error is where the value is used, but describes the cause
    contains(generate_source("const a = 1 + true; const b = a; func main() { let c = b; }"),
        "    void main()\n    {\n        cz_main::cz_compile_error(\"main.cz:1:13: '+' needs the same type on both sides, but found i64 and bool\");\n");
    contains(generate_source("struct S { a: S; b: int; } func main() { let s = S{a: 1, b: 2}; }"),
        "    struct S\n    {\n        std::monostate a;\n        std::int64_t b;\n");

    // only syntax errors need all
    CHECK(check_files({{"main.cz", "func main() { let a = ; }"}}, {}, cz::AllowedErrors::non_syntax).checked.modules.empty());
    CHECK(check_files({{"main.cz", "func main() { a(); }"}}).checked.errors == 1);
    contains(generate_source("from missing import a; func main() { a(); }"),
        "        cz_main::cz_compile_error(\"main.cz:1:38: There is no function named 'a'\");\n");
}


TEST_CASE("generate a hpp and cpp for each module", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from io import print; proc main() { print(\"hi\"); }"},
        {"std/io.cz", "[cpp(include: \"<iostream>\", code: \"std::cout << message;\")] export proc print(message: string);"}
    });
    REQUIRE(files.size() == 4);

    CHECK(StringEq(find_file(files, "std__io.hpp"),
        "// generated from std/io.cz\n"
        "#pragma once\n"
        "\n"
        "#include <cstdint>\n"
        "#include <string>\n"
        "#include <variant>\n"
        "\n"
        "namespace cz_std__io\n"
        "{\n"
        "    void print(const std::string& message);\n"
        "}\n"
    ));
    CHECK(StringEq(find_file(files, "std__io.cpp"),
        "// generated from std/io.cz\n"
        "#include \"std__io.hpp\"\n"
        "\n"
        "#include <cstdlib>\n"
        "#include <limits>\n"
        "#include <iostream>\n"
        "\n"
        "namespace cz_std__io\n"
        "{\n"
        "    void print([[maybe_unused]] const std::string& message)\n"
        "    {\n"
        "        std::cout << message;\n"
        "    }\n"
        "}\n"
    ));
    CHECK(StringEq(find_file(files, "main.cpp"),
        "// generated from main.cz\n"
        "#include \"main.hpp\"\n"
        "\n"
        "#include <cstdlib>\n"
        "#include <limits>\n"
        "\n"
        "namespace cz_main\n"
        "{\n"
        "    void main()\n"
        "    {\n"
        "        cz_std__io::print(std::string(\"hi\"));\n"
        "    }\n"
        "}\n"
        "\n"
        "int main()\n"
        "{\n"
        "    cz_main::main();\n"
        "    return 0;\n"
        "}\n"
    ));
}


TEST_CASE("generate parameters", "[generator]")
{
    const auto files = generate
    ({{
        "main.cz",
        "struct A {} enum union B { A }"
        "proc f(a: i32, b: i64, c: f32, d: f64, e: bool, f: string, g: A, h: B, mut i: int, mut j: A) {}"
        "func main() {}"
    }});
    CHECK(find_file(files, "main.hpp").find
    (
        "void f__b__c__d__e__f__g__h__i__j(std::int32_t a, std::int64_t b, float c, double d, bool e, "
        "const std::string& f, const cz_main::A& g, const cz_main::B& h, std::int64_t& i, cz_main::A& j);"
    ) != std::string::npos);
}


TEST_CASE("generate types after the types they contain", "[generator]")
{
    const auto header = find_file(generate
    ({{
        "main.cz",
        "struct First { u: Union; } enum union Union { Last, Inline { last: Last } } struct Last {} func main() {}"
    }}), "main.hpp");
    const auto last = header.find("struct Last\n");
    const auto in_union = header.find("struct Inline\n");
    const auto onion = header.find("using Union");
    const auto first = header.find("struct First\n");
    REQUIRE(first != std::string::npos);
    CHECK(last < in_union);
    CHECK(in_union < onion);
    CHECK(onion < first);
}


TEST_CASE("generate literals", "[generator]")
{
    const auto generate_value = [](const std::string& value)
    {
        const auto code = generate_body("let a" + value + ";");
        const auto start = code.find(" a = ") + 5;
        return code.substr(start, code.size() - start - 1);
    };

    CHECK(StringEq(generate_value(" = 1"), "std::int64_t{1}"));
    CHECK(StringEq(generate_value(": i32 = 1"), "1"));
    CHECK(StringEq(generate_value(": i32 = -2147483648"), "std::numeric_limits<std::int32_t>::min()"));
    CHECK(StringEq(generate_value(" = -9223372036854775808"), "std::numeric_limits<std::int64_t>::min()"));
    CHECK(StringEq(generate_value(" = 0.1"), "0.1f"));
    CHECK(StringEq(generate_value(": f32 = 1"), "1.0f"));
    CHECK(StringEq(generate_value(": f64 = 2.0"), "2.0"));
    CHECK(StringEq(generate_value(" = \"\\\"a\\\\\\n\xc3\xa5""1\""), "std::string(\"\\\"a\\\\\\n\\303\\245\" \"1\")"));
    CHECK(StringEq(generate_value(" = 'a\\0b'"), "std::string(\"a\\000b\", 3)"));
}


TEST_CASE("generate switch on a expression", "[generator]")
{
    const auto source = find_file(generate
    ({{
        "main.cz",
        "enum union A { B {}, C {} } func f(): A { return A.B{}; } func main() { switch(f()) { case C: return; case B: break; } }"
    }}), "main.cpp");
    CHECK(source.find(
        "        {\n"
        "            const auto cz_subject_0 = cz_main::f();\n"
        "            switch(cz_subject_0.index())\n"
        "            {\n"
        "                case 1: // C\n"
        "                {\n"
        "                    return;\n"
        "                }\n"
        "                case 0: // B\n"
        "                {\n"
        "                    break;\n"
        "                }\n"
        "                default:\n"
    ) != std::string::npos);
}


TEST_CASE("generate pipeline", "[generator]")
{
    CHECK(StringEq(generate_body("let a: i32 = 1; let b = a |> $ + $;"),
        "        [[maybe_unused]] const std::int32_t a = 1;\n"
        "        [[maybe_unused]] const std::int32_t b = "
        "[&](const std::int32_t cz_pipe_0) -> std::int32_t { return (cz_pipe_0 + cz_pipe_0); }(a);"
    ));

    // nothing can be captured outside of functions
    const auto header = find_file(generate({{"main.cz", "export const a = true |> !$; func main() {}"}}), "main.hpp");
    CHECK(header.find("a = [](const bool cz_pipe_0) -> bool { return (!cz_pipe_0); }(true);") != std::string::npos);
}


TEST_CASE("generate default values", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from a import A, B; func main() { let a = A{y: 1}; let b = B{y: 2}; }"},
        {"a.cz", "const c = 3; export struct A { x: int = c; y: int; z: C = {}; } export struct B { x: int = #undefined; y: int; z: bool = false; } struct C { s: string = \"\"; }"}
    });
    const auto source = find_file(files, "main.cpp");
    CHECK(source.find("a = cz_a::A{cz_a::c, std::int64_t{1}, cz_a::C{std::string(\"\")}};") != std::string::npos);
    const auto start = source.find("b = [&]() -> cz_a::B { cz_a::B ");
    REQUIRE(start != std::string::npos);
    CHECK(source.find(".x = ", start) == std::string::npos);
    CHECK(source.find(".y = std::int64_t{2}; ", start) != std::string::npos);
    CHECK(source.find(".z = false; ", start) != std::string::npos);
}


TEST_CASE("generate undefined", "[generator]")
{
    const auto files = generate({{"main.cz", "func main() { let a: int = #undefined; }"}});
    CHECK(find_file(files, "main.cpp").find("const std::int64_t a = cz_main::cz_undefined<std::int64_t>();") != std::string::npos);
}


TEST_CASE("generate anonymous structs", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from b import f; func main() { let a = f(); }"},
        {"b.cz", "from a export f;"},
        {"a.cz", "struct S {} export func f(): struct { s: S; int: int; } { return {int: 1, s: S{}}; }"}
    });

    const auto header = find_file(files, "a.hpp");
    const std::string expected =
        "    struct cz_result_f\n"
        "    {\n"
        "        cz_a::S s;\n"
        "        std::int64_t cz_int;\n"
        "    };\n"
        "\n"
        "    cz_a::cz_result_f f();\n";
    CHECK(header.find(expected) != std::string::npos);
    CHECK(find_file(files, "a.cpp").find("return cz_a::cz_result_f{cz_a::S{}, std::int64_t{1}};") != std::string::npos);
    CHECK(find_file(files, "main.cpp").find("const cz_a::cz_result_f a = cz_a::f();") != std::string::npos);
}



TEST_CASE("generate anonymous structs in parameters, variables and auto", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from a import f; func g(): #auto { return f({x: 1}); } func main() { let a: struct { y: int; } = {y: g().x}; }"},
        {"a.cz", "export func f(p: struct { x: int; }): #auto { return p; }"}
    });
    CHECK(find_file(files, "a.hpp").find("    cz_a::cz_struct_0_p f(const cz_a::cz_struct_0_p& p);\n") != std::string::npos);

    const auto source = find_file(files, "main.cpp");
    CHECK(source.find("    cz_a::cz_struct_0_p g()\n") != std::string::npos);
    CHECK(source.find("return cz_a::f(cz_a::cz_struct_0_p{std::int64_t{1}});") != std::string::npos);
    CHECK(source.find("const cz_main::cz_struct_0_a a = cz_main::cz_struct_0_a{cz_main::g().x};") != std::string::npos);
}


TEST_CASE("generate structs in functions and fields", "[generator]")
{
    const auto files = generate
    ({{
        "main.cz",
        "struct A { b: struct { x: int; }; }"
        "func main() { let l = L{m: M{x: 1}, a: A{b: {x: 1}}}; struct L { m: M; a: A; } struct M { x: int; } }"
    }});

    // in the order that they are needed
    const auto header = find_file(files, "main.hpp");
    const auto find = [&header](const std::string& name)
    {
        const auto found = header.find("    struct " + name + "\n");
        CHECK(found != std::string::npos);
        return found;
    };
    CHECK(find("cz_struct_0_b") < find("A"));
    CHECK(find("A") < find("cz_struct_1_L"));
    CHECK(find("cz_struct_2_M") < find("cz_struct_1_L"));
    CHECK(header.find("        cz_main::cz_struct_2_M m;\n        cz_main::A a;\n") != std::string::npos);
}


TEST_CASE("generate ignored", "[generator]")
{
    const auto source = find_file(generate({{"main.cz", "func f(_: int, a: string, _: string): int { _ = a; return 1; } func main() { _ = f(1, a: \"\", \"\"); }"}}), "main.cpp");
    CAPTURE(source);
    CHECK(source.find("f__a__([[maybe_unused]] std::int64_t, [[maybe_unused]] const std::string& a, [[maybe_unused]] const std::string&)") != std::string::npos);
    CHECK(source.find("        static_cast<void>(a);\n") != std::string::npos);
    CHECK(source.find("        static_cast<void>(cz_main::f__a__(std::int64_t{1}, ") != std::string::npos);
}


TEST_CASE("generate typedefs", "[generator]")
{
    CHECK(StringEq(generate_body("type A = i32; alias B = A; let a: B = 1; let b = a #as #base + 2;"),
        "        [[maybe_unused]] const std::int32_t a = 1;\n"
        "        [[maybe_unused]] const std::int32_t b = (a + 2);"
    ));
    CHECK(StringEq(generate_body("struct S {} enum union U { S } type V = U; let v = S{} #as V;"),
        "        [[maybe_unused]] const cz_main::cz_union_1_U v = cz_main::cz_union_1_U(std::in_place_index<0>, cz_main::cz_struct_0_S{});"
    ));
}


TEST_CASE("generate extend", "[generator]")
{
    const auto files = generate
    ({{
        "main.cz",
        "struct C #extend B { z: int; } struct B #extend A { y: int; } struct A { x: int; }"
        "const a = A{x: 1}; const b = B{...a, x: 2, y: 3};"
        "func main() { var c = C{...b, z: 4}; c = C{...a, y: 5, z: 6}; c = C{x: 7, y: 8, z: 9}; c = C{...c, x: c.y, z: 10}; c.x = c.B.A.x; }"
    }});

    const auto header = find_file(files, "main.hpp");
    CHECK(header.find("    struct B\n    {\n        cz_main::A A;\n        std::int64_t y;\n    };\n") != std::string::npos);
    CHECK(header.find
    (
        "cz_main::B{[](cz_main::A cz_spread_0) -> cz_main::A { cz_spread_0.x = std::int64_t{2}; return cz_spread_0; }(cz_main::a), std::int64_t{3}};"
    ) != std::string::npos);

    const auto source = find_file(files, "main.cpp");
    const auto contains = [&source](const std::string& text)
    {
        CAPTURE(source);
        CHECK(source.find(text) != std::string::npos);
    };
    contains(" c = cz_main::C{cz_main::b, std::int64_t{4}};");
    contains(" c = cz_main::C{cz_main::B{cz_main::a, std::int64_t{5}}, std::int64_t{6}};");
    contains(" c = cz_main::C{cz_main::B{cz_main::A{std::int64_t{7}}, std::int64_t{8}}, std::int64_t{9}};");
    contains("-> cz_main::C { cz_spread_3.B.A.x = c.B.y; cz_spread_3.z = std::int64_t{10}; return cz_spread_3; }(c);");
    contains("c.B.A.x = c.B.A.x;");
}


TEST_CASE("generate use sections", "[generator]")
{
    CHECK(StringEq(generate_body("var a = 1; use (mut a) { let b = a; a = 2; } with (export b = ...; export c: i32 = 3;); a = b;"),
        "        [[maybe_unused]] std::int64_t a = std::int64_t{1};\n"
        "        std::int64_t cz_export_0{};\n"
        "        std::int32_t cz_export_1{};\n"
        "        {\n"
        "            [[maybe_unused]] const std::int64_t b = a;\n"
        "            a = std::int64_t{2};\n"
        "            cz_export_0 = b;\n"
        "            cz_export_1 = 3;\n"
        "        }\n"
        "        [[maybe_unused]] const auto& b = cz_export_0;\n"
        "        [[maybe_unused]] const auto& c = cz_export_1;\n"
        "        a = b;"
    ));
}


TEST_CASE("generate unions in functions", "[generator]")
{
    const auto files = generate
    ({{
        "main.cz",
        "enum union U { A { x: int } }"
        "func main() { let a: U = U.A{x: 1}; f(); }"
        "func f() { enum union V { A { x: int }, B } struct B {} let v: V = V.A{x: 1}; }"
    }});

    const std::string expected =
        "    namespace cz_variants_cz_union_1_V\n"
        "    {\n"
        "        struct A\n";
    const auto header = find_file(files, "main.hpp");
    CHECK(header.find(expected) != std::string::npos);
    CHECK(header.find("    using cz_union_1_V = std::variant\n    <\n        cz_main::cz_variants_cz_union_1_V::A,\n        cz_main::cz_struct_0_B\n    >;\n") != std::string::npos);
    CHECK(find_file(files, "main.cpp").find
    (
        "const cz_main::cz_union_1_V v = cz_main::cz_union_1_V(std::in_place_index<0>, cz_main::cz_variants_cz_union_1_V::A{std::int64_t{1}});"
    ) != std::string::npos);
}


TEST_CASE("generate names that are reserved in C++", "[generator]")
{
    CHECK(StringEq(generate_body("var class = 1; class = 2;"),
        "        [[maybe_unused]] std::int64_t cz_class = std::int64_t{1};\n"
        "        cz_class = std::int64_t{2};"
    ));
}


TEST_CASE("generate functions in structs", "[generator]")
{
    const auto source = find_file(generate
    ({{
        "main.cz",
        "struct A { x: int; proc mut set(x: int) { this.x = x; } func get(): int { return this.x; } } struct B #extend A {}"
        "func main() { var b = B{x: 1}; b.set(b.get()); }"
    }}), "main.cpp");
    CAPTURE(source);
    CHECK(source.find("void cz_method_A_set([[maybe_unused]] cz_main::A& cz_this, [[maybe_unused]] std::int64_t x)") != std::string::npos);
    CHECK(source.find("std::int64_t cz_method_A_get([[maybe_unused]] const cz_main::A& cz_this)") != std::string::npos);
    CHECK(source.find("cz_this.x = x;") != std::string::npos);
    CHECK(source.find("cz_main::cz_method_A_set(b.A, cz_main::cz_method_A_get(b.A));") != std::string::npos);
}


TEST_CASE("generate generic types and state hints", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from a import Box; struct Foo { x: int; } func main() { let a = Box<int>{u: .Full{value: 1}}; let b = Box<Foo>{u: .Empty{}}; if(b.u == .Full) { _ = b.get().x + a.get(); } }"},
        {"a.cz", "export struct Box<T> { u: enum union { Empty {}, Full { value: T } }; func get(): T #imply_require(u == .Full) { return this.u.value; } }"}
    });

    // the type is in the first module that knows all of the arguments
    const auto a = find_file(files, "a.hpp");
    CAPTURE(a);
    CHECK(a.find("std::int64_t value;") != std::string::npos);
    CHECK(a.find("cz_main") == std::string::npos);
    const auto header = find_file(files, "main.hpp");
    CAPTURE(header);
    CHECK(header.find("#include \"a.hpp\"") != std::string::npos);
    CHECK(header.find("cz_main::Foo value;") != std::string::npos);

    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("if((b.u.index() == 1))") != std::string::npos);
    CHECK(source.find("return std::get<1>(cz_this.u).value;") != std::string::npos);
}


TEST_CASE("generate left to right", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "struct P { x: int; y: int; } proc inc(mut x: int): int { x += 1; return x; } func add(a: int, _ b: int): int { return a + b; }"
            "proc main() { var x = 0; let y = 1; _ = add(y, x); _ = add(inc(mut x), 2); _ = add(y, inc(mut x)); _ = add(x, inc(mut x)); _ = add(inc(mut x), x);"
            " _ = P{x: inc(mut x), y: x}; _ = P{y: inc(mut x), x: x}; _ = inc(mut x) - inc(mut x); }"}
    });
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    const auto has = [&source](const std::string& code) { return source.find("static_cast<void>(" + code + ");") != std::string::npos; };

    // C++ can use any order
    CHECK(has("cz_main::add(y, x)"));
    CHECK(has("cz_main::add(cz_main::inc(x), std::int64_t{2})"));
    CHECK(has("cz_main::add(y, cz_main::inc(x))"));
    CHECK(has("cz_main::P{cz_main::inc(x), x}"));

    CHECK(has("[&]() { const auto cz_value_0 = x; const auto cz_value_1 = cz_main::inc(x); return cz_main::add(cz_value_0, cz_value_1); }()"));
    CHECK(has("[&]() { const auto cz_value_2 = cz_main::inc(x); return cz_main::add(cz_value_2, x); }()"));
    CHECK(has("[&]() { const auto cz_value_3 = cz_main::inc(x); return cz_main::P{x, cz_value_3}; }()"));
    CHECK(has("[&]() { const auto cz_value_4 = cz_main::inc(x); const auto cz_value_5 = cz_main::inc(x); return (cz_value_4 - cz_value_5); }()"));
}


TEST_CASE("generate function names", "[generator]")
{
    const std::string functions[] =
    {
        "func f(a: int) { _ = a; } ", "func f(by a: int) { _ = a; } ", "func f(a: int, b: int) { _ = a + b; } ", "func f(b a: int, _ b: int) { _ = a + b; } ",
        "func f(a: int, _ b: int) { _ = a + b; } ", "func new(from a: int) { _ = a; } ", "[cpp(name: \"other\")] func named(x: int, y: int) { _ = x + y; } "
    };
    const std::string rest =
        "struct A { func f() {} func f(x x: int) { _ = x; } [cpp(name: \"in_a\")] func g() {} } struct B #extend A { func f(y y: int) { _ = y; } }"
        "func main() { f(1); f(by: 2); f(1, b: 2); f(b: 1, 2); f(1, 2); new(from: 1); named(1, y: 2); let b = B{}; b.f(); b.f(x: 3); b.f(y: 4); b.g(); }";

    std::string in_order;
    std::string reversed;
    for(const auto& function: functions)
    {
        in_order += function;
        reversed = function + reversed;
    }
    // the order they are declared in doesn't matter
    for(const auto& declarations: {in_order, reversed})
    {
        const auto source = find_file(generate({{"main.cz", declarations + rest}}), "main.cpp");
        CAPTURE(source);
        const auto has = [&source](const std::string& code) { return source.find("        cz_main::" + code + ";") != std::string::npos; };
        const std::string one = "std::int64_t{1}";
        const std::string two = "std::int64_t{2}";
        CHECK(has("f(" + one + ")"));
        CHECK(has("f__by(" + two + ")"));
        CHECK(has("f__b(" + one + ", " + two + ")"));
        CHECK(has("f__b__(" + one + ", " + two + ")"));
        CHECK(has("f(" + one + ", " + two + ")"));
        CHECK(has("cz_new__from(" + one + ")"));
        CHECK(has("other(" + one + ", " + two + ")"));
        CHECK(has("cz_method_A_f(b.A)"));
        CHECK(has("cz_method_A_f__x(b.A, std::int64_t{3})"));
        CHECK(has("cz_method_B_f__y(b, std::int64_t{4})"));
        CHECK(has("in_a(b.A)"));
    }
}


TEST_CASE("generate more than one main", "[generator]")
{
    const auto source = find_file(generate({{"main.cz", "func main(x x: int): int { return x; } [cpp(name: \"start\")] func main(): int { return main(x: 1); }"}}), "main.cpp");
    CAPTURE(source);
    CHECK(source.find("return static_cast<int>(cz_main::start());") != std::string::npos);
    CHECK(source.find("return cz_main::main__x(std::int64_t{1});") != std::string::npos);
}


TEST_CASE("generate pointers", "[generator]")
{
    const auto files = generate
    ({
        {"memory.cz",
            "[cpp(include: \"<memory>\", code: \"return std::make_unique<T>(std::move(value));\")] export func new<T>(move value: T): T&;"
            "[cpp(code: \"pointer.reset();\")] export func free<T>(move pointer: T&?);"},
        {"main.cz",
            "from memory import new, free; struct N { v: int; next: N&?; } enum union Tree { Leaf {}, Branch { left: Tree&? } } type Meter = int; "
            "func f(a: int, move b: N&?): N&? { _ = a; return move b; } func g(move a: N&?): int { free(move a); return 1; } "
            "func main() { let a = new(N{v: 1, next: null}); let b = f(a.v, b: move a); let c = f(g(move b), b: null); free(move c); "
            "let d = new(1); let e = new(2 #as Meter); _ = *d + *e #as int; free(move d); free(move e); let t: Tree = .Branch{left: null}; }"}
    }, cz::DanglingPointers::ignore);
    const auto header = find_file(files, "main.hpp");
    const auto source = find_file(files, "main.cpp");
    const auto memory = find_file(files, "memory.hpp") + find_file(files, "memory.cpp");
    CAPTURE(header, source, memory);
    const auto in_header = [&header](const std::string& text) { return header.find(text) != std::string::npos; };
    const auto in_source = [&source](const std::string& text) { return source.find(text) != std::string::npos; };

    CHECK(in_header("#include <memory>\n"));
    // declared before they are used
    CHECK(in_header("    struct N;\n    namespace cz_variants_Tree { struct Leaf; }\n    namespace cz_variants_Tree { struct Branch; }\n    using Tree = std::variant\n"));
    CHECK(in_header("std::unique_ptr<cz_main::N> next;"));
    CHECK(in_header("std::unique_ptr<cz_main::N> f__b(std::int64_t a, std::unique_ptr<cz_main::N> b);"));

    CHECK(in_source("[[maybe_unused]] std::unique_ptr<cz_main::N> a = cz_main::cz_generic_new__main_N("));
    CHECK(in_source("return std::move(b);"));
    CHECK(in_source("[&]() { const auto cz_value_0 = (*a).v; auto cz_value_1 = std::move(a); return cz_main::f__b(cz_value_0, std::move(cz_value_1)); }()"));
    CHECK(in_source("cz_main::f__b(cz_main::g(std::move(b)), nullptr)"));

    // two types that are the same in C++
    CHECK(memory.find("cz_generic_new__i64(") != std::string::npos);
    CHECK(in_header("cz_generic_new__main_Meter("));
    CHECK(in_source("        using T [[maybe_unused]] = std::int64_t;\n"));
}


TEST_CASE("generate pointers in pipelines", "[generator]")
{
    const auto files = generate({{"main.cz",
        "[cpp(code: \"\")] func make<T>(move value: T): T&; [cpp(code: \"\")] func free<T>([owns_nothing] move p: T&?); func see(a: int&?): bool { return a == null; } "
        "[cpp(code: \"\")] func a<T>(b: T): int; func main() { let p = make(1); _ = p |> see; move p |> free; make(2) |> free($); "
        "let q: int&? = null; let r = make(1); _ = a(q) + a(r); free(move q); free(move r); }"
    }}, cz::DanglingPointers::ignore);
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    // a borrowed value isn't copied
    CHECK(source.find("(const std::unique_ptr<std::int64_t>& cz_pipe_0)") != std::string::npos);
    CHECK(source.find("(std::unique_ptr<std::int64_t> cz_pipe_1)") != std::string::npos);
    CHECK(source.find("cz_generic_free__i64(std::move(cz_pipe_1))") != std::string::npos);
    CHECK(source.find("cz_generic_free__i64(std::move(cz_pipe_2))") != std::string::npos);
    // the same type in C++
    CHECK(source.find("cz_generic_a__nullable_owner_i64(") != std::string::npos);
    CHECK(source.find("cz_generic_a__owner_i64(") != std::string::npos);
}


TEST_CASE("generate non-owning pointers", "[generator]")
{
    const Files code = {{"main.cz",
        "[cpp(code: \"\")] func make<T>(move value: T): T&; [cpp(code: \"\")] func free<T>([owns_nothing] move p: T&?); struct A { x: string; } "
        "func look(q: A*?): string { if(q == null) { return \"\"; } return q.x; } proc change(_: A, mut _ o: A&) { o.x = \"\"; } func gone(move o: A&): string { free(move o); return \"\"; } "
        "func main() { var o = make(A{x: \"\"}); let q: A* = o; _ = look(o) + look(null); change(*q, mut o); _ = q.x + gone(move o); }"
    }};
    {
        const auto files = generate(code);
        const auto source = find_file(files, "main.cpp");
        CAPTURE(source);
        const auto in_source = [&source](const std::string& text) { return source.find(text) != std::string::npos; };
        CHECK(in_source("std::string look([[maybe_unused]] std::weak_ptr<const cz_main::A> q)"));
        CHECK(in_source("if((cz_main::cz_is_null(q)))"));
        CHECK(in_source(": What 'q' points to doesn't exist any more\").x;"));
        CHECK(in_source("std::weak_ptr<const cz_main::A> q = std::weak_ptr<const cz_main::A>(o);"));
        CHECK(in_source("cz_main::look(std::weak_ptr<const cz_main::A>{})"));
        // a copy, since change could change it
        CHECK(in_source("cz_main::change(cz_main::A(cz_main::cz_use(q, "));
        // evaluated before o is freed
        CHECK(in_source("[&]() { const auto cz_value_"));
    }
    {
        const auto files = generate(code, cz::DanglingPointers::ignore);
        const auto source = find_file(files, "main.cpp");
        CAPTURE(source);
        const auto in_source = [&source](const std::string& text) { return source.find(text) != std::string::npos; };
        CHECK(in_source("std::string look([[maybe_unused]] std::add_pointer_t<const cz_main::A> q)"));
        CHECK(in_source("if((q == nullptr))"));
        CHECK(in_source("return (*q).x;"));
        CHECK(in_source("std::add_pointer_t<const cz_main::A> q = o.get();"));
        CHECK(in_source("cz_use") == false);
    }
}


TEST_CASE("generate compare pointers", "[generator]")
{
    const Files correct = {{"main.cz",
        "struct A { x: int; } const nothing: A*? = null; const is_nothing = nothing == nothing; "
        "export func same(owner: A&, view: A*?): bool { return owner == view && view != owner; } func main() { _ = is_nothing; }"
    }};
    {
        const auto files = generate(correct);
        const auto header = find_file(files, "main.hpp");
        const auto source = find_file(files, "main.cpp");
        CAPTURE(header, source);
        // the const is in the header, so the function has to be there
        CHECK(header.find("inline bool cz_is_same(") != std::string::npos);
        CHECK(source.find("bool cz_is_same(") == std::string::npos);
        CHECK(source.find("(cz_main::cz_is_same(std::weak_ptr<const cz_main::A>(owner), view))") != std::string::npos);
        CHECK(source.find("(!cz_main::cz_is_same(view, std::weak_ptr<const cz_main::A>(owner)))") != std::string::npos);
    }
    {
        const auto files = generate(correct, cz::DanglingPointers::ignore);
        const auto source = find_file(files, "main.cpp");
        CAPTURE(source);
        CHECK(source.find("(owner.get() == view)") != std::string::npos);
        CHECK(source.find("cz_is_same") == std::string::npos);
    }
}


TEST_CASE("generate static functions", "[generator]")
{
    // same(a: A) and same() would be the same function in C++ if they had the same name
    const auto files = generate({{"main.cz",
        "struct A { x: int; static func make(x: int): A { return A{x: x}; } func same(): int { return this.x; } static func same(a: A): int { return a.same(); } } "
        "func main() { _ = A.same(A.make(1)); }"
    }});
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("cz_main::cz_static_A_same(cz_main::cz_static_A_make(std::int64_t{1}))") != std::string::npos);
    CHECK(source.find("return cz_main::cz_method_A_same(a);") != std::string::npos);
}

TEST_CASE("generate arrays", "[generator]")
{
    const auto files = generate({{"main.cz",
        "[cpp(type: \"std::vector<T>\", include: \"<vector>\")] struct #array Array<T> { [cpp(code: \"a\")] func has(i: int): bool; [cpp(code: \"b\")] func get(i: int): T; "
        "[cpp(code: \"c\")] proc mut set(i: int, value: T); } "
        "proc main() { var a = Array [1, 2]; a[0] = 3; }"
    }});
    const auto header = find_file(files, "main.hpp");
    const auto source = find_file(files, "main.cpp");
    CAPTURE(header, source);
    CHECK(header.find("#include <vector>\n") != std::string::npos);
    CHECK(header.find("using cz_storage_cz_generic_0_Array = std::vector<T>;") != std::string::npos);
    CHECK(header.find("struct cz_generic_0_Array : cz_main::cz_storage_cz_generic_0_Array<std::int64_t>") != std::string::npos);
    CHECK(source.find("(std::initializer_list<std::int64_t>{std::int64_t{1}, std::int64_t{2}})}") != std::string::npos);
    CHECK(source.find("There is nothing at [0] in 'a'") != std::string::npos);
}


// new is in a module that doesn't import the one with the type
TEST_CASE("generate includes for type arguments", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from a import A; from b import f; func main() { _ = f(A<int>{x: 1}); }"},
        {"a.cz", "export struct A<T> { x: T; }"},
        {"b.cz", "export func f<T>(t: T): T { return t; }"}
    });
    const auto header = find_file(files, "b.hpp");
    CAPTURE(header);
    CHECK(header.find("#include \"a.hpp\"\n") != std::string::npos);
}

TEST_CASE("generate loops", "[generator]")
{
    const auto files = generate({{"main.cz",
        "[cpp(code: \"\")] func new<T>(move value: T): T&; [cpp(code: \"\")] func free<T>([owns_nothing] move p: T&?); "
        "[cpp(type: \"std::vector<T>\")] struct #array Array<T> { [cpp(code: \"\")] func has(i: int): bool; [cpp(code: \"\")] func get(i: int): T; } "
        "func main() { for(var i = 0; i < 2; i += 1) {} let a = Array [1]; for(a each x) { _ = x; } let b = Array [new(1)]; _ = *b[0]; for(move b each y) free(move y); }"
    }});
    const auto header = find_file(files, "main.hpp");
    const auto source = find_file(files, "main.cpp");
    CAPTURE(header, source);
    CHECK(source.find("while((i < std::int64_t{2}))") != std::string::npos);
    CHECK(source.find("const cz_main::cz_generic_0_Array& cz_loop_") != std::string::npos);
    CHECK(source.find("[[maybe_unused]] const std::int64_t& x = cz_item_") != std::string::npos);
    CHECK(source.find("[[maybe_unused]] std::shared_ptr<std::int64_t>& y = cz_item_") != std::string::npos);
    CHECK(source.find("std::make_move_iterator(std::begin(") != std::string::npos);
    // values that can't be copied are returned as a reference
    CHECK(header.find("const std::shared_ptr<std::int64_t>& cz_method_Array_get(") != std::string::npos);
    CHECK(header.find("std::int64_t cz_method_Array_get(const cz_main::cz_generic_0_Array&") == std::string::npos);
}

TEST_CASE("generate break and continue", "[generator]")
{
    const auto generate_main = [](const std::string& code)
    {
        const auto files = generate({{"main.cz", "enum union U { A {}, B {} } func f(u: U) { " + code + " } func main() { f(.A{}); }"}});
        return find_file(files, "main.cpp");
    };

    const auto simple = generate_main("while(true) { if(u == .A) continue; break; }");
    CHECK(simple.find("continue;") != std::string::npos);
    CHECK(simple.find("goto") == std::string::npos);

    // break in a switch only leaves the switch
    const auto in_switch = generate_main("while(true) { switch(u) { case A: break; case B: continue; } }");
    CHECK(in_switch.find("goto cz_break_") == std::string::npos);
    CHECK(in_switch.find("goto cz_continue_") == std::string::npos);

    // the step is always done
    const auto with_step = generate_main("for(var i = 0; i < 2; i += 1) { if(i == 1) { continue; } break; }");
    CHECK(with_step.find("goto cz_continue_") != std::string::npos);
    CHECK(with_step.find("i += ") != std::string::npos);
}

TEST_CASE("generate traits", "[generator]")
{
    const auto files = generate({{"main.cz",
        "trait Sized { func size(): int; } struct A: Sized { func size(): int { return 1; } } struct Box<T: Sized> { v: T; func f(): int { return this.v.size(); } } "
        "func len<T: Sized>(t: T): int { return t.size(); } func main() { _ = len(A{}) + Box<A>{v: A{}}.f(); }"
    }});
    // only checked, so there is nothing for it
    CHECK(files.size() == 2);
    const auto header = find_file(files, "main.hpp");
    CAPTURE(header);
    CHECK(header.find("placeholder") == std::string::npos);
    CHECK(header.find("Sized") == std::string::npos);
    const auto first = header.find("cz_generic_len");
    CHECK(first != std::string::npos);
    CHECK(header.find("cz_generic_len", first + 1) == std::string::npos);
}

TEST_CASE("generate each with size and get", "[generator]")
{
    const auto files = generate({{"main.cz",
        "struct A { func size(): int { return 1; } func get(i: int): int { return i; } } struct B #extend A {} func main() { let b = B{}; for(b each x) { _ = x; } }"
    }});
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("const cz_main::B& cz_loop_") != std::string::npos);
    CHECK(source.find("cz_main::cz_method_A_size(cz_loop_") != std::string::npos);
    CHECK(source.find("[[maybe_unused]] const std::int64_t x = cz_main::cz_method_A_get(cz_loop_") != std::string::npos);
}

TEST_CASE("generate each with next", "[generator]")
{
    const auto files = generate({{"main.cz",
        "struct A { p: int*?; proc mut next(): int*? { let r = this.p; this.p = null; return r; } } func main() { let a = A{p: null}; for(a each x) { _ = *x; } }"
    }});
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("cz_main::A cz_loop_0 = a;") != std::string::npos);
    CHECK(source.find("cz_item_0 = cz_main::cz_method_A_next(cz_loop_0);") != std::string::npos);
    CHECK(source.find("{ break; }") != std::string::npos);
}

TEST_CASE("generate static functions in generic types", "[generator]")
{
    // nothing else in C++ says that they are different
    const auto files = generate({{"main.cz", "struct A<T> { static func f(): int { return 1; } x: T; } func main() { _ = A<int>.f() + A<string>.f(); }"}});
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("cz_static_A_f__i64()") != std::string::npos);
    CHECK(source.find("cz_static_A_f__string()") != std::string::npos);
}

TEST_CASE("generate generic typedefs", "[generator]")
{
    // they are the same type in C++, so the functions need different names
    const auto files = generate({{"main.cz",
        "type Id<T> = int; func f<T>(_ x: T): T { return x; } func main() { let a: Id<int> = 1; let b: Id<string> = 2; _ = f(a); _ = f(b); }"
    }});
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("cz_generic_f__main_Id_of_i64(a)") != std::string::npos);
    CHECK(source.find("cz_generic_f__main_Id_of_string(b)") != std::string::npos);
}

TEST_CASE("generate macros", "[generator]")
{
    const auto files = generate(
    {
        {"main.cz", "from a import @twice; proc f(x: int) { _ = x; } proc main() { let size = 5; @twice(size, name) { f(size); } f(name); }"},
        {"a.cz", "const one: int = 1; func f(x: int): int { return x; } export #define @twice(x: Expression<int>, n: Ident, #body b: Body): Body { #emit { let size = f(#(x)); #(b); #(b); let #(n) = size + one + #(-2); } }"}
    });
    const auto source = find_file(files, "main.cpp");
    CAPTURE(source);
    CHECK(source.find("const std::int64_t size = std::int64_t{5};") != std::string::npos);
    CHECK(source.find("cz_macro_0_size = cz_a::f(size);") != std::string::npos);
    CHECK(source.find("name = ((cz_macro_0_size + cz_a::one) + ") != std::string::npos);
}


TEST_CASE("cpp generator format errors", "[cpp_generator]")
{
    // libfmt checks the format while compiling, so a wrong one can't be generated
    const auto checked = check_files({{"main.cz", "func main() { let a = 1; _ = f\"{a:q}\"; _ = f\"{a:f}\"; _ = f\"{a:x}\"; }"}}, {}, cz::AllowedErrors::all);
    const auto files = cz::generate_cpp(checked.checked);
    CHECK(checked.errors.size() == 2);
    CHECK(files.back().content.find("{:q}") == std::string::npos);
    CHECK(files.back().content.find("{:f}") == std::string::npos);
}


TEST_CASE("cpp generator multiline code", "[cpp_generator]")
{
    const auto checked = check_files({{"main.cz", "func main() { a(); b(); } func a(); #attribute [cpp(code: \"\"\"\n        if(true)\r\n        {\n\n            return;\n        }\n    \"\"\")] func b(); #attribute [cpp(code: '''\n    R\"(\n    )\";\n''')]"}});
    CHECK(StringEq(checked.errors, {}));
    const auto code = cz::generate_cpp(checked.checked).back().content;
    CHECK(code.find("    {\n        if(true)\n        {\n\n            return;\n        }\n    }\n") != std::string::npos);
    CHECK(code.find("\n    R\"(\n    )\";\n") != std::string::npos);
}


TEST_CASE("cpp generator nullish", "[cpp_generator]")
{
    const Files files =
    {
        {"main.cz", "struct A { a: int; next: A*?; } func f(a: A*?): int { return a?.next?.a ?? 1; } proc g(mut a: A*?, b: A*) { a ??= b; } func main() {}"}
    };
    const auto checked = check_files(files);
    CHECK(StringEq(checked.errors, {}));

    // everything is only evaluated once, and a missing value goes to the end
    const auto code = cz::generate_cpp(checked.checked, cz::DanglingPointers::ignore).back().content;
    CHECK(code.find("[&]() -> std::int64_t { const auto cz_nullish_0 = a; if(cz_nullish_0 != nullptr) { const auto cz_nullish_7 = (*cz_nullish_0).next; if(cz_nullish_7 != nullptr) { auto&& cz_nullish_16 = (*cz_nullish_7).a; return cz_nullish_16; } } return std::int64_t{1}; }()") != std::string::npos);
    CHECK(code.find("if((a == nullptr))") != std::string::npos);

    // something that is freed isn't null
    const auto safe = cz::generate_cpp(checked.checked).back().content;
    CHECK(safe.find("cz_is_null(") != std::string::npos);
}


TEST_CASE("generate enums", "[generator]")
{
    const auto checked = check_files({{"main.cz", "enum A: i32 { X, Low = -2147483648 } enum #bitset B { X, Y, All = X | Y } func f(a: A, b: B): bool { let c = b | .Y; return a == .Low && ~c != B.All; } func main() { _ = f(.X, b: 0); _ = B.X #as u64; }"}});
    CHECK(StringEq(checked.errors, {}));
    const auto files = cz::generate_cpp(checked.checked);
    const auto& header = files[files.size() - 2].content;
    const auto& source = files.back().content;

    CHECK(header.find("enum class A : std::int32_t\n    {\n        X = 0,\n        Low = -2147483648,\n    };") != std::string::npos);
    CHECK(header.find("enum class B : std::uint64_t\n    {\n        X = 1,\n        Y = 2,\n        All = 3,\n    };\n    constexpr B operator|") != std::string::npos);
    // only the bits with a name
    CHECK(header.find("return static_cast<B>(~static_cast<std::uint64_t>(value) & std::uint64_t{3});") != std::string::npos);
    CHECK(header.find("operator|(A") == std::string::npos);
    CHECK(source.find("static_cast<std::uint64_t>(cz_main::B::X)") != std::string::npos);
}


TEST_CASE("generate switch", "[generator]")
{
    const auto generate = [](const std::string& code)
    {
        const auto checked = check_files({{"main.cz", "enum A { X, Y } enum #bitset B { X, Y } func f(a: A, b: B, i: int, s: string): int { var r = 0; _ = a; _ = b; _ = i; _ = s; " + code + " return r; } func main() { _ = f(.X, b: .Y, i: 1, s: \"\"); }"}});
        CHECK(StringEq(checked.errors, {}));
        return cz::generate_cpp(checked.checked).back().content;
    };

    // a regular switch when it is possible
    const auto number = generate("switch(i) { case 1: case 1 + 1: r = 1; break; default: r = 2; break; }");
    CHECK(number.find("switch(i)") != std::string::npos);
    CHECK(number.find("case std::int64_t{1}:\n") != std::string::npos);
    CHECK(number.find("case std::int64_t{2}:\n") != std::string::npos);
    CHECK(generate("switch(a) { case X: r = 1; break; case Y: break; }").find("case cz_main::A::Y:") != std::string::npos);
    // C++ compilers warn about a combination
    CHECK(generate("switch(b) { case X | Y: r = 1; break; default: break; }").find("switch(static_cast<std::uint64_t>(b))") != std::string::npos);

    // and otherwise the value is stored
    const auto text = generate("switch(s) { case \"a\": case \"b\": r = 1; break; default: r = 2; break; }");
    CHECK(text.find("switch(") == std::string::npos);
    CHECK(text.find(" = s;") != std::string::npos);
    CHECK(text.find(" == \"a\" || ") != std::string::npos);
    CHECK(text.find("goto") == std::string::npos);

    const auto condition = generate("while(r < 9) { switch(i) { #case $ > 1: if(r == 2) { break; } r = 3; break; default: r = 9; break; } r += 1; }");
    CHECK(condition.find("switch(") == std::string::npos);
    CHECK(condition.find("goto cz_break_") != std::string::npos);
}


TEST_CASE("generate int types", "[generator]")
{
    const auto checked = check_files({{"main.cz", "const largest: u64 = 18446744073709551615; const smallest: i8 = -128; enum #bitset A: u8 { X, Y } func f(a: u8, b: u8, c: u32): bool { var d = a * b; d += 1; return a + b == d && c + 1 == c && ~A.X == .Y; } func main() { let i: i16 = -5; let j = -i; _ = f(1, b: 2, c: 3) || j == i; _ = largest; _ = smallest; }"}});
    CHECK(StringEq(checked.errors, {}));
    const auto files = cz::generate_cpp(checked.checked);
    const auto& header = files[files.size() - 2].content;
    const auto& source = files.back().content;

    CHECK(header.find("largest = std::uint64_t{18446744073709551615u};") != std::string::npos);
    CHECK(header.find("smallest = std::numeric_limits<std::int8_t>::min();") != std::string::npos);
    CHECK(header.find("(~static_cast<std::uint8_t>(value) & std::uint8_t{3})") != std::string::npos);
    // C++ calculates with int for the small ones, and that isn't large enough for a u16 * u16
    CHECK(source.find("d = cz_main::cz_wrap<std::uint8_t>(std::uint32_t{1} * a * b);") != std::string::npos);
    CHECK(source.find("cz_value_1 = cz_main::cz_wrap<std::uint8_t>(cz_value_1 + cz_value_0);") != std::string::npos);
    CHECK(source.find("(cz_main::cz_wrap<std::uint8_t>(a + b) == d)") != std::string::npos);
    CHECK(source.find("((c + std::uint32_t{1}) == c)") != std::string::npos);
    CHECK(source.find("i = std::int16_t{-5};") != std::string::npos);
    CHECK(source.find("j = cz_main::cz_wrap<std::int16_t>(-i);") != std::string::npos);
    CHECK(source.find("constexpr T cz_wrap(Result result)") != std::string::npos);
}


TEST_CASE("generate switch expression", "[generator]")
{
    const auto generate = [](const std::string& code)
    {
        const auto checked = check_files({{"main.cz", "proc next(mut x: int): int { x += 1; return x; } proc f(i: int, _ s: string): int { var r = i; _ = s; " + code + " return r; } proc main() { _ = f(1, \"\"); }"}});
        CHECK(StringEq(checked.errors, {}));
        return cz::generate_cpp(checked.checked).back().content;
    };

    const auto number = generate("r = i switch { case 1 => 2, default => 3 } + 1;");
    CHECK(number.find("r = ([&]() -> std::int64_t\n") != std::string::npos);
    CHECK(number.find("switch(i)") != std::string::npos);
    CHECK(number.find("return std::int64_t{2};") != std::string::npos);
    CHECK(number.find("}() + std::int64_t{1});") != std::string::npos);
    CHECK(number.find("std::optional") == std::string::npos);

    // a lambda can't return from the function
    const auto returning = generate("r = i switch { case 1 => return 2, default => 3 };");
    CHECK(returning.find("#include <optional>\n") != std::string::npos);
    CHECK(returning.find("std::optional<std::int64_t> cz_value_0;") != std::string::npos);
    CHECK(returning.find("return std::int64_t{2};") != std::string::npos);
    CHECK(returning.find("cz_value_0.emplace(std::int64_t{3});") != std::string::npos);
    CHECK(returning.find("r = (*cz_value_0);") != std::string::npos);
    CHECK(returning.find("[&]") == std::string::npos);

    const auto nested = generate("let x = s switch { case \"a\" => i switch { case 1 => return 2, default => 3 }, default => 4 }; r = x;");
    CHECK(nested.find("cz_value_0.emplace((*cz_value_1));") != std::string::npos);
    CHECK(nested.find("goto") == std::string::npos);

    // the order matters if something is changed
    CHECK(generate("r = r + (i switch { case 1 => next(mut r), default => 3 });").find("const auto cz_value_0 = r;") != std::string::npos);
    CHECK(generate("r = r + (i switch { case 1 => 2, default => 3 });").find("cz_value_") == std::string::npos);
}

TEST_CASE("generate function values", "[generator]")
{
    const auto generate = [](const std::string& code)
    {
        const auto checked = check_files({{"main.cz", "func call(f: (x: int) => int): int { return f(1); } func one(x: int): int { return x; } proc run(f: () => void) { f(); } "
            "proc next(mut x: int): int { x += 1; return x; } func add(a: int, b: int): int { return a + b; } proc main() { " + code + " }"}});
        CHECK(StringEq(checked.errors, {}));
        return cz::generate_cpp(checked.checked).back().content;
    };

    const auto copy = generate("let b = 1; _ = call([b](x) => x + b);");
    CHECK(copy.find("::call(std::function<std::int64_t(std::int64_t)>([b = b]([[maybe_unused]] std::int64_t x) -> std::int64_t\n") != std::string::npos);
    CHECK(copy.find("return f(std::int64_t{1});") != std::string::npos);

    CHECK(generate("var b = 1; run([mut b]() { b += 1; });").find("std::function<void()>([&b = b]() -> void\n") != std::string::npos);
    CHECK(generate("let b = 1; _ = call([&b](x) => x + b);").find("[&b = std::as_const(b)]") != std::string::npos);
    CHECK(generate("let f = one; _ = f(1);").find("static_cast<std::add_pointer_t<std::int64_t(std::int64_t)>>(&") != std::string::npos);
    CHECK(generate("let f: (a: string, mut b: string, move c: string) => void = [](a, mut b, move c) { b = a + c; }; var d = \"\"; f(d + \"\", mut d, d + \"\");")
        .find("std::function<void(const std::string&, std::string&, std::string)>") != std::string::npos);

    // the copy is from before b is changed
    CHECK(generate("var b = 1; _ = add(call([b](x) => x + b), b: next(mut b));").find("const auto cz_value_0 = ") != std::string::npos);
}

TEST_CASE("generate interfaces", "[generator]")
{
    const auto files = generate({{"memory.cz", "[cpp(code: \"\")] export func new<T>(move value: T): T&; [cpp(code: \"\")] export func free<T>([owns_nothing] move pointer: T&?);"}, {"main.cz",
        "from memory import new, free; interface Shape { func area(times: int): int; proc eat(move text: string); } "
        "struct Base { func area(times: int): int { return times; } } struct Dot #extend Base { proc eat(move text: string) { _ = text; } } "
        "proc main() { let a: Shape& = new(Dot{}); let b: Shape* = a; _ = b.area(1); let c: Dot&? = null; let d: Shape*? = c; _ = d == b; free(move a); free(move c); }"
    }});
    const auto header = find_file(files, "main.hpp");
    CAPTURE(header);
    CHECK(header.find("struct cz_owner_Shape : std::shared_ptr<cz_object_Shape>\n") != std::string::npos);
    CHECK(header.find("std::int64_t (*function_0)(cz_main::cz_object_Shape*, std::int64_t);") != std::string::npos);
    CHECK(header.find("void (*function_1)(cz_main::cz_object_Shape*, std::string);") != std::string::npos);
    const auto code = find_file(files, "main.cpp");
    CAPTURE(code);
    // area is in the struct that is extended
    CHECK(code.find("cz_method_Base_area((*reinterpret_cast<cz_main::Dot*>(cz_object)).Base, cz_argument_1); },\n") != std::string::npos);
    CHECK(code.find("cz_method_Dot_eat((*reinterpret_cast<cz_main::Dot*>(cz_object)), std::move(cz_argument_1)); },\n") != std::string::npos);
    CHECK(code.find("return cz_this.functions->function_1(cz_this.value, std::move(text));") != std::string::npos);
    CHECK(code.find("const cz_main::cz_view_Shape b = cz_main::cz_view_Shape(a);") != std::string::npos);
    // the same table for both
    CHECK(code.find("cz_table_0()\n") != std::string::npos);
    CHECK(code.find("cz_table_1") == std::string::npos);
}

TEST_CASE("generate tuples", "[generator]")
{
    const auto files = generate({{"main.cz", "struct A { b: (int, string); } func f(a: (int, string)): string { return a.1; } proc main() { let a = A{b: (1, \"\")}; let (b, c) = a.b; _ = b; _ = f((2, c)); }"}});
    const auto header = find_file(files, "main.hpp");
    CAPTURE(header);
    CHECK(header.find("#include <tuple>\n") != std::string::npos);
    CHECK(header.find("std::tuple<std::int64_t, std::string> b;") != std::string::npos);
    CHECK(header.find("std::string f(const std::tuple<std::int64_t, std::string>& a);") != std::string::npos);
    const auto code = find_file(files, "main.cpp");
    CAPTURE(code);
    CHECK(code.find("return std::get<1>(a);") != std::string::npos);
    CHECK(code.find("const std::string c = std::get<1>(") != std::string::npos);
}

TEST_CASE("generate tests", "[generator]")
{
    // there is no main, and the tests in the standard library aren't included
    const Files source =
    {
        {"main.cz", "from other import f; from lib import g; #test \"a \\\"b\\\"\" { let x = #generate(1, f()); #check x == g(); #check_false x == 3, \"no\"; #assert x > 0; }"},
        {"other.cz", "export func f(): int { return 2; } #test { #check f() == 2; }"},
        {"std/lib.cz", "export func g(): int { return 2; } #test \"in the library\" { #check g() == 2; }"}
    };
    const auto result = check_files(source, {}, cz::AllowedErrors::none, cz::ProgramKind::tests);
    REQUIRE(StringEq(result.errors, std::vector<std::string>{}));
    const auto files = cz::generate_cpp(result.checked);
    CHECK(find_file(files, "cz_test.hpp").find("inline int run(") != std::string::npos);
    const auto code = find_file(files, "main.cpp");
    CAPTURE(code);
    CHECK(code.find("switch(cz_test::generate({\"1 from #generate at main.cz:1:77\", \"f() from #generate at main.cz:1:80\"}))") != std::string::npos);
    CHECK(code.find("cz_test::fail(\"main.cz:1:") != std::string::npos);
    CHECK(code.find("if((cz_left == cz_right) == true)") != std::string::npos);
    CHECK(code.find("cz_assert_failed(\"main.cz:1:138: 'x > 0' is false\"") != std::string::npos);
    CHECK(code.find("std::exit") == std::string::npos);
    CHECK(code.find("int main(") == std::string::npos);
    const auto main = find_file(files, "cz_test_main.cpp");
    CAPTURE(main);
    CHECK(main.find("#include \"other.hpp\"\n") != std::string::npos);
    CHECK(main.find("{\"test without a name\", \"\", \"other.cz:1:36\", &cz_other::cz_user_cz_test_1},\n") != std::string::npos);
    CHECK(main.find("{\"a \\\"b\\\"\", \"\", \"main.cz:1:41\", &cz_main::cz_user_cz_test_1},\n") != std::string::npos);
    CHECK(main.find("in the library") == std::string::npos);

    // and nothing of it is in a regular program
    auto regular = source;
    regular["main.cz"] += " func main() { }";
    for(const auto& file: generate(regular))
    {
        CAPTURE(file.name);
        CHECK(file.content.find("test") == std::string::npos);
    }
}

TEST_CASE("generate sections and tags", "[generator]")
{
    const auto generate_test = [](const std::string& code)
    {
        const auto result = check_files
        (
            {{"main.cz", code}, {"std/random.cz", "export proc set_seed(seed: int) { _ = seed; } export func one(): int { return 1; }"}, {"std/values.cz", "export struct #array Values<T> { func get(index: int): T; }"}},
            {}, cz::AllowedErrors::none, cz::ProgramKind::tests
        );
        CHECK(StringEq(result.errors, std::vector<std::string>{}));
        const auto files = cz::generate_cpp(result.checked);
        return find_file(files, "main.cpp") + find_file(files, "cz_test_main.cpp");
    };

    const auto sections = generate_test("#test \"a\" [slow, math] { #section \"b\" { #check true; } #section { #section \"c\" { } } #check true; }");
    CAPTURE(sections);
    CHECK(sections.find("const auto cz_section_0 = cz_test::section({\"b (main.cz:1:26)\", \"a section without a name (main.cz:1:56)\"});") != std::string::npos);
    CHECK(sections.find("if(cz_section_0 == 0)") != std::string::npos);
    CHECK(sections.find(" cz_test::section({\"c (main.cz:1:67)\"});") != std::string::npos);
    CHECK(sections.find("{\"a\", \"[slow][math]\", \"main.cz:1:1\", &cz_main::cz_user_cz_test_1},\n") != std::string::npos);
    CHECK(sections.find("}, nullptr, argc, argv);") != std::string::npos);

    const auto random = generate_test("from random import one; #test { #check one() == 1; }");
    CAPTURE(random);
    CHECK(random.find("}, &cz_std__random::set_seed, argc, argv);") != std::string::npos);
}


TEST_CASE("generate number rules", "[generator]")
{
    const auto generate_body = [](const std::string& body)
    {
        const auto code = "type D = int #range 0...360; type S = u8 #range 0...100; type W = u8 #mod 200; type P = int #fixed 0.01;\nfunc main() { let d: D = 5; let s: S = 5; let w: W = 5; let p: P = 1.25; let n = 2; " + body + " _ = d; _ = s; _ = w; _ = p; _ = n; }";
        auto ret = find_file(generate({{"main.cz", code}}), "main.cpp");
        ret = ret.substr(ret.find("n = std::int64_t{2};\n") + 21);
        return ret.substr(0, ret.find("        static_cast<void>(d);"));
    };
    CHECK(generate_body("let x = (d + 1) ./ 2; _ = x;").find("x = cz_main::cz_range(((d + std::int64_t{1}) / std::int64_t{2}), std::int64_t{0}, std::int64_t{360}, \"main.cz:2:") != std::string::npos);
    // calculated with something larger, and only the result is changed back
    CHECK(generate_body("let x = s + s * 2; _ = x;").find("x = cz_main::cz_range((static_cast<std::int64_t>(s) + static_cast<std::int64_t>((static_cast<std::int64_t>(s) * static_cast<std::int64_t>(std::uint8_t{2})))), std::uint8_t{0}, std::uint8_t{100}, ") != std::string::npos);
    CHECK(StringEq(generate_body("_ = s + 200 > 201;"), "        static_cast<void>(((static_cast<std::int64_t>(s) + static_cast<std::int64_t>(std::uint8_t{200})) > std::uint8_t{201}));\n"));
    CHECK(StringEq(generate_body("_ = w * 3;"), "        static_cast<void>(cz_main::cz_mod<std::uint8_t>(static_cast<std::int64_t>(w) * static_cast<std::int64_t>(std::uint8_t{3}), 200));\n"));
    CHECK(StringEq(generate_body("_ = p + 0.05;"), "        static_cast<void>((p + std::int64_t{5}));\n"));
    CHECK(StringEq(generate_body("_ = p * p;"), "        static_cast<void>(cz_main::cz_fixed_multiply<std::int64_t>(p, p, 100u));\n"));
    CHECK(generate_body("_ = p #as int;").find("cz_main::cz_fixed_convert<std::int64_t>(p, 100u, 1u, \"main.cz:2:") != std::string::npos);
    CHECK(StringEq(generate_body("type Same = P; _ = p #as Same;"), "        static_cast<void>(p);\n"));
    CHECK(StringEq(generate_body("_ = p / n;"), "        static_cast<void>(cz_main::cz_fixed_divide<std::int64_t>(p, n, 1u));\n"));
    CHECK(StringEq(generate_body("let x: f64 = p / n; _ = x;"), "        [[maybe_unused]] const double x = (static_cast<double>(p) / static_cast<double>(n) / 100.0);\n        static_cast<void>(x);\n"));
    CHECK(StringEq(generate_body("_ = f\"{p:8}\";"), "        static_cast<void>(::fmt::format(\"{:>8}\", cz_main::cz_fixed_to_string(p, 100u, 2)));\n"));
}


TEST_CASE("generate overloads", "[generator]")
{
    const auto files = generate({{"main.cz", "func one(x: i32): i32 { return x; } func two(x: string): string { return x; } #overload func f { one, two }; func main() { _ = f(1); _ = f(\"a\"); }"}});
    const auto code = find_file(files, "main.cpp");
    CHECK(code.find("cz_main::one(1)") != std::string::npos);
    CHECK(code.find("cz_main::two(std::string(\"a\"))") != std::string::npos);
}


TEST_CASE("generate embedded files", "[generator]")
{
    const auto generate_kind = [](const Files& files, cz::ProgramKind kind)
    {
        const auto out = check_files(files, {}, cz::AllowedErrors::none, kind);
        REQUIRE(StringEq(out.errors, {}));
        return cz::generate_cpp(out.checked);
    };
    const auto contains = [](const std::string& source, const std::string& text) { return source.find(text) != std::string::npos; };

    // each file is only there once
    const auto files = generate
    ({
        {"main.cz", "from a import Page, one; const a = #embed \"a.txt\"; func main() { let b = #embed \"./a.txt\"; let c = Page{}; _ = one(b); }"},
        {"a.cz", "from array import Array; export struct Page { x: Array<u8> = #embed \"a.txt\"; } export func one<T>(x: T): string { _ = x; return #embed \"b.txt\"; } func two<T>(x: T): string { _ = x; return #embed \"c.txt\"; }"},
        {"a.txt", "\xef\xbb\xbf" "a\r\nb\r"}, {"b.txt", ""}, {"c.txt", "c"},
        {"std/array.cz", "[cpp(type: \"std::vector<T>\", include: \"<vector>\")] export struct #array Array<T> { func get(i: int): T; #attribute [cpp(code: \"return cz_this[0];\")] }"}
    });
    const auto main = find_file(files, "main.cpp");
    CHECK(contains(find_file(files, "main.hpp"), "    std::string cz_embedded_1_text();\n    inline const std::string a = cz_main::cz_embedded_1_text();\n"));
    CHECK(contains(main, "b = cz_main::cz_embedded_1_text();"));
    CHECK(contains(main, "const auto cz_bytes = cz_a::cz_embedded_1_bytes();"));
    CHECK(StringEq(main.substr(main.find("    // \"a.txt\"")),
        "    // \"a.txt\"\n"
        "    std::string\n"
        "    cz_embedded_1_text()\n"
        "    {\n"
        "        static const char* const parts[] =\n"
        "        {\n"
        "            \"a\\nb\\015\",\n"
        "        };\n"
        "        std::string ret;\n"
        "        ret.reserve(4);\n"
        "        for(const char* part: parts) { ret.append(part, 4 - ret.size() < 4000 ? 4 - ret.size() : 4000); }\n"
        "        return ret;\n"
        "    }\n"
        "}\n"
        "\n"
        "int main()\n"
        "{\n"
        "    cz_main::main();\n"
        "    return 0;\n"
        "}\n"));
    const auto a = find_file(files, "a.cpp");
    CHECK(contains(a, "\"\\357\\273\\277a\\015\\nb\\015\""));
    CHECK(contains(a, "cz_embedded_2_text()\n    {\n        return {};\n    }"));
    CHECK(contains(a, "cz_embedded_3") == false); // it isn't used

    // what only is for the tests isn't a part of the program
    const auto with_test = Files{{"main.cz", "#doc { #example { #assert #embed \"b.txt\" != \"\"; } } export func f() {} func main() {} #test { #check #embed \"a.txt\" == \"a\"; }"}, {"a.txt", "a"}, {"b.txt", "b"}};
    CHECK(contains(find_file(generate(with_test), "main.cpp"), "cz_embedded") == false);
    const auto tests = generate_kind(with_test, cz::ProgramKind::tests);
    CHECK(contains(find_file(tests, "main.cpp"), "// \"a.txt\""));
    CHECK(contains(find_file(tests, "main_examples.cpp"), "// \"b.txt\""));
}
