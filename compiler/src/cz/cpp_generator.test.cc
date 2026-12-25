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
    generate(const Files& files)
    {
        const auto out = check_files(files);
        REQUIRE(StringEq(out.errors, {}));
        return cz::generate_cpp(out.checked);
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


TEST_CASE("generate a hpp and cpp for each module", "[generator]")
{
    const auto files = generate
    ({
        {"main.cz", "from io import print; proc main() { print(\"hi\"); }"},
        {"std/io.cz", "[cpp(include: \"<iostream>\", code: \"std::cout << message;\")] export proc print(message: string);"}
    });
    REQUIRE(files.size() == 4);

    CHECK(StringEq(find_file(files, "io.hpp"),
        "// generated from io.cz\n"
        "#pragma once\n"
        "\n"
        "#include <cstdint>\n"
        "#include <string>\n"
        "#include <variant>\n"
        "\n"
        "namespace cz_io\n"
        "{\n"
        "    void print(const std::string& message);\n"
        "}\n"
    ));
    CHECK(StringEq(find_file(files, "io.cpp"),
        "// generated from io.cz\n"
        "#include \"io.hpp\"\n"
        "\n"
        "#include <cstdlib>\n"
        "#include <limits>\n"
        "#include <iostream>\n"
        "\n"
        "namespace cz_io\n"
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
        "        cz_io::print(std::string(\"hi\"));\n"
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
        "void f(std::int32_t a, std::int64_t b, float c, double d, bool e, "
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
    CHECK(StringEq(generate_value(" = \"\\\"a\\\\\\n\xc3\xa5""1\""), "std::string(\"\\\"a\\\\\\n\\303\\2451\")"));
    CHECK(StringEq(generate_value(" = 'a\\0b'"), "std::string(\"a\\000b\", 3)"));
}


TEST_CASE("generate switch on a expression", "[generator]")
{
    const auto source = find_file(generate
    ({{
        "main.cz",
        "enum union A { B {}, C {} } func f(): A { return A.B{}; } func main() { switch(f()) { case C: return; case B: } }"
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


TEST_CASE("generate names that are reserved in C++", "[generator]")
{
    CHECK(StringEq(generate_body("mut class = 1; class = 2;"),
        "        [[maybe_unused]] std::int64_t cz_class = std::int64_t{1};\n"
        "        cz_class = std::int64_t{2};"
    ));
}
