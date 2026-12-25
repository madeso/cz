#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/test.h"

using namespace catchy;


namespace
{
    std::vector<std::string>
    module_names(const cz::Program& program)
    {
        std::vector<std::string> ret;
        for(const auto& module: program.modules)
        {
            ret.emplace_back(module->source->filename);
        }
        return ret;
    }
}


TEST_CASE("modules are sorted and only loaded once", "[modules]")
{
    const auto out = check_files
    ({
        {"main.cz", "from a import f; from b import g; func main() { f(); g(); }"},
        {"a.cz", "from b import g; export func f() { g(); }"},
        {"b.cz", "export func g() {}"}
    });
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(module_names(out.program), {"b.cz", "a.cz", "main.cz"}));
}


TEST_CASE("local modules are used before the standard modules", "[modules]")
{
    const auto out = check_files
    ({
        {"main.cz", "from a import f; from b import g; func main() { f(); g(); }"},
        {"a.cz", "export func f() {}"},
        {"std/a.cz", ""},
        {"std/b.cz", "export func g() {}"}
    });
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(module_names(out.program), {"a.cz", "std/b.cz", "main.cz"}));
}


TEST_CASE("module errors", "[modules]")
{
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a import f;"}}).errors,
        {"main.cz:1:6 Unable to find module 'a'"}
    ));
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a import f;"}, {"a.cz", "from main import g;"}}).errors,
        {"a.cz:1:6 Importing 'main' creates a cycle"}
    ));
    CHECK(StringEq
    (
        check_files
        ({
            {"main.cz", "from a import f; from b import g;"},
            {"a.cz", ""}, {"std/a.cz", ""}, {"std/b.cz", "from a import h;"}
        }).errors,
        {"std/b.cz:1:6 There are two modules named 'a': a.cz and std/a.cz"}
    ));
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a import f, g; func main() {}"}, {"a.cz", "from b import f;"}, {"b.cz", "export func f() {}"}}).errors,
        {"main.cz:1:15 There is no 'f' in module 'a'", "main.cz:1:18 There is no 'g' in module 'a'"}
    ));
}


TEST_CASE("modules can export names from other modules", "[modules]")
{
    const std::string a = "export struct S { x: int; } export enum union U { S } export const c = 1; export func f(): S { return S{x: c}; }";

    // through more than one module, and all kinds of names
    CHECK(StringEq
    (
        check_files
        ({
            {"main.cz", "from c import S, U, c, f; func main() { let s: S = f(); let u: U = S{x: c}; }"},
            {"a.cz", a}, {"b.cz", "from a export S, U, c, f;"}, {"c.cz", "from b export S, U, c, f;"}
        }).errors,
        {}
    ));

    // the same name via different modules is the same thing
    CHECK(StringEq
    (
        check_files
        ({
            {"main.cz", "from a import f; from b import S; func main() { let s: S = f(); }"},
            {"a.cz", a}, {"b.cz", "from a export S;"}
        }).errors,
        {}
    ));

    // import is needed to use it in the exporting module, both is ok
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a export f; func main() { f(); }"}, {"a.cz", a}}).errors,
        {"main.cz:1:32 There is no function named 'f'"}
    ));
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a import f; from a export f; func main() { f(); }"}, {"a.cz", a}}).errors,
        {}
    ));
}


TEST_CASE("export errors", "[modules]")
{
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a export g; func main() {}"}, {"a.cz", ""}}).errors,
        {"main.cz:1:15 There is no 'g' in module 'a'"}
    ));
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a export f, f; func main() {}"}, {"a.cz", "export func f() {}"}}).errors,
        {"main.cz:1:18 'f()' is already exported", "main.cz:1:15 note: exported here"}
    ));
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a export f; export func f() {} func main() {}"}, {"a.cz", "export func f() {}"}}).errors,
        {"main.cz:1:30 'f()' is already exported", "main.cz:1:15 note: exported here"}
    ));
}


TEST_CASE("only exported names can be imported", "[modules]")
{
    CHECK(StringEq
    (
        check_files
        ({
            {"main.cz", "from a import S, c; from a export f; func main() {}"},
            {"a.cz", "struct S {}\nconst c = 1;\nfunc f() {}"}
        }).errors,
        {
            "main.cz:1:15 'S' isn't exported from module 'a'", "a.cz:1:8 note: add export here",
            "main.cz:1:18 'c' isn't exported from module 'a'", "a.cz:2:7 note: add export here",
            "main.cz:1:35 'f' isn't exported from module 'a'", "a.cz:3:6 note: add export here"
        }
    ));

    // the import is the only error
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a import f; func main() { f(); }"}, {"a.cz", "func f() {}"}}).errors,
        {"main.cz:1:15 'f' isn't exported from module 'a'", "a.cz:1:6 note: add export here"}
    ));

    // a private name doesn't block the export of the same name from another module
    CHECK(StringEq
    (
        check_files({{"main.cz", "from a export f; func f() {} func main() { f(); }"}, {"a.cz", "export func f() {}"}}).errors,
        {}
    ));
}
