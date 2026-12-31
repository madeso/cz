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
        {"std/b.cz:1:15 There is no 'h' in module 'std/a'", "main.cz:1:15 There is no 'f' in module 'a'", "main.cz:1:32 There is no 'g' in module 'std/b'", "main.cz:1:1 There is no 'main' function"}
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


TEST_CASE("projects", "[modules]")
{
    const auto check = [](const Files& files, const Files& library, cz::ProgramKind kind)
    {
        const auto to_list = [](const Files& from, const std::string& root, const std::string& library_name = "")
        {
            std::vector<cz::ProgramFile> ret;
            for(const auto& [name, source]: from) { ret.emplace_back(cz::ProgramFile{name, source, root, library_name}); }
            return ret;
        };
        const auto read_file = [&](const std::filesystem::path& path) -> std::optional<std::string>
        {
            const auto name = path.generic_string();
            if(name == "std/s.cz") { return "#doc { #example { #assert false; } } export func s(): int { return 1; } #test \"in std\" {}"; }
            for(const auto* list: {&files, &library})
            {
                if(const auto found = list->find(name); found != list->end()) { return found->second; }
            }
            return std::nullopt;
        };
        CollectErrors errors;
        CheckOutput ret;
        auto loaded = cz::load_project(to_list(files, "app"), to_list(library, "lib/", "shapes"), "std", read_file, &errors, kind);
        ret.program = std::move(loaded.program);
        if(loaded.errors == 0) { ret.checked = cz::check_program(ret.program, &errors); }
        ret.errors = std::move(errors.errors);
        ret.warnings = std::move(errors.warnings);
        return ret;
    };
    const auto test_names = [](const cz::Program& program)
    {
        std::vector<std::string> ret;
        for(const auto& module: program.modules)
        {
            for(const auto& function: module->functions)
            {
                if(function.test_name) { ret.emplace_back(*function.test_name); }
            }
        }
        return ret;
    };

    // main doesn't have to be last
    const Files files =
    {
        {"app/a/first.cz", "from \"../b/c/second.cz\" import two; from \"../start.cz\" import three; export func one(): int { return two() + three(); } #test \"first\" { #check one() == 5; }"},
        {"app/b/c/second.cz", "from inner/l import l; from s import s; #doc { #example text { #assert two() == 2; } } export func two(): int { return l() + s(); }"},
        {"app/start.cz", "export func three(): int { return 3; } func main() {}"}
    };
    const Files library = {{"lib/inner/l.cz", "#doc { #example {} } export func l(): int { return 1; } func unused() {} #test \"in library\" {}"}, {"lib/not_imported.cz", ""}};
    const auto program = check(files, library, cz::ProgramKind::main);
    CHECK(StringEq(program.errors, {}));
    CHECK(StringEq(program.warnings, {}));
    CHECK(StringEq(module_names(program.program), {"lib/inner/l.cz", "std/s.cz", "app/b/c/second.cz", "app/start.cz", "app/a/first.cz", "lib/not_imported.cz"}));
    REQUIRE(program.program.main_module != nullptr);
    CHECK(program.program.main_module->name == "start");
    CHECK(program.checked.main != nullptr);

    const auto tests = check(files, library, cz::ProgramKind::tests);
    CHECK(StringEq(tests.errors, {}));
    CHECK(StringEq(test_names(tests.program), {"first", "example in b/c/second: text"}));

    const auto as_library = check(files, library, cz::ProgramKind::library);
    CHECK(StringEq(as_library.errors, {}));
    CHECK(StringEq(as_library.warnings, {"app/start.cz:1:45 The func 'main' is never used"}));
    CHECK(as_library.checked.main_module == nullptr);

    // working on the standard library
    CHECK(StringEq(test_names(check({{"app/s.cz", "#doc { #example {} } export func s(): int { return 1; } #test \"in std\" {}"}}, {}, cz::ProgramKind::tests).program), {"in std", "example in s"}));

    // generic code that nothing uses yet
    CHECK(StringEq(check({{"a.cz", "from b import f, g; export func a<T>(x: T): int { return used() + f(); } func used(): int { return 1; } func not_used(): int { return 1; } func self<T>(x: T) { self(x); }"},
        {"b.cz", "export func f(): int { return 1; } export func g() {}"}}, {}, cz::ProgramKind::library).warnings,
        {"a.cz:1:18 The import 'g' is never used", "a.cz:1:110 The func 'not_used' is never used", "a.cz:1:145 The func 'self' is never used"}));

    // what is wrong
    CHECK(StringEq(check({{"app/a.cz", "func main() {}"}, {"app/b/c.cz", "proc main() {}"}}, {}, cz::ProgramKind::main).errors, {"app/b/c.cz:1:6 There already is a 'main' function in app/a.cz"}));
    CHECK(StringEq(check({{"a.cz", "func main() {}"}, {"b/c.cz", "proc main() {}"}}, {}, cz::ProgramKind::tests).errors, {}));
    CHECK(StringEq(check({{"a.cz", ""}, {"b.cz", ""}}, {}, cz::ProgramKind::main).errors, {"b.cz:1:1 There is no 'main' function"}));
    CHECK(StringEq(check({{"app/a.cz", "func main() {}"}, {"app/b/a.cz", ""}}, {}, cz::ProgramKind::main).errors, {}));
    CHECK(StringEq(check({{"app/a.cz", "func main() {}"}}, {{"lib/a.cz", ""}}, cz::ProgramKind::main).errors, {}));
    CHECK(StringEq(check({{"app/shapes/a.cz", "func main() {}"}}, {{"lib/a.cz", ""}}, cz::ProgramKind::main).errors, {"lib/a.cz:1:1 There are two modules named 'shapes/a': app/shapes/a.cz and lib/a.cz"}));

    // a name could be in several places, and with the name of the library it is always clear
    const auto everywhere = [&](const std::string& code)
    {
        const auto ret = check({{"app/s.cz", "export func s(): string { return \"\"; }"}, {"app/b/a.cz", code + " func main() { let x: int = s(); _ = x; }"}}, {{"lib/s.cz", "export func s(): bool { return true; }"}, {"lib/d/e.cz", "export func s(): int { return 1; }"}}, cz::ProgramKind::main);
        return ret.errors;
    };
    CHECK(StringEq(everywhere("from s import s;"), {"app/b/a.cz:1:45 Expected i64 but found bool"}));
    CHECK(StringEq(everywhere("from \"../s\" import s;"), {"app/b/a.cz:1:50 Expected i64 but found string"}));
    CHECK(StringEq(everywhere("from shapes/s import s;"), {"app/b/a.cz:1:52 Expected i64 but found bool"}));
    CHECK(StringEq(everywhere("from std/s import s;"), {}));
    CHECK(StringEq(everywhere("from d/e import s;"), {}));
    CHECK(StringEq(everywhere("from shapes/d/e import s;"), {}));
    CHECK(StringEq(everywhere("from std/d/e import s;"), {"app/b/a.cz:1:6 Unable to find module 'std/d/e'"}));
    CHECK(StringEq(check({{"app/b/a.cz", "func main() {}"}, {"app/b__a.cz", ""}}, {}, cz::ProgramKind::main).errors, {"app/b__a.cz:1:1 app/b/a.cz and app/b__a.cz would have the same name in the generated C++"}));
    CHECK(StringEq(check({{"app/a.cz", "from u import f; from b/x import g; func main() {}"}, {"app/b/u.cz", ""}, {"app/my-c/u.cz", ""}}, {}, cz::ProgramKind::main).errors,
        {"app/a.cz:1:6 Unable to find module 'u', it could be b/u or \"./my-c/u\"", "app/a.cz:1:23 Unable to find module 'b/x'"}));
    // a library has to use relative imports too
    CHECK(StringEq(check({{"app/a.cz", "func main() {}"}}, {{"lib/b/c.cz", "from d import f;"}, {"lib/d.cz", "export func f() {}"}}, cz::ProgramKind::main).errors,
        {"lib/b/c.cz:1:6 Unable to find module 'd', it could be \"../d\""}));
}


TEST_CASE("modules in folders", "[modules]")
{
    const auto out = check_files
    ({
        {"main.cz", "from player/utils import clamp; from enemy/utils import clamp_enemy; from \"./my-files/a.b\" import f; from \"player/utils.cz\" export other; from \"../outside\" import o; from \"./my-files/a.b.cz\" import g; proc main() { clamp(); clamp_enemy(); f(); g(); o(); }"},
        {"player/utils.cz", "from \"../enemy/utils.cz\" import clamp_enemy; export func clamp() { clamp_enemy(); } export func other() {}"},
        {"enemy/utils.cz", "from io import print; from lines/end import eol; export func clamp_enemy() { _ = eol(); } #test { print(eol()); }"},
        {"my-files/a.b.cz", "export func f() {} export func g() {}"},
        {"../outside.cz", "export func o() {}"},
        // never the ones in the standard library
        {"std/player/utils.cz", ""}, {"std/lines/end.cz", "export func eol(): string { return \"\"; }"}, {"std/io.cz", "[cpp(code: \"\")] export proc print(message: string);"}
    });
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(module_names(out.program), {"std/io.cz", "std/lines/end.cz", "enemy/utils.cz", "player/utils.cz", "my-files/a.b.cz", "../outside.cz", "main.cz"}));
    std::vector<std::string> names;
    for(const auto& module: out.program.modules) { names.emplace_back(module->name); }
    CHECK(StringEq(names, {"std/io", "std/lines/end", "enemy/utils", "player/utils", "my-files/a.b", "../outside", "main"}));

    const auto errors = [](const std::string& code) { return check_files({{"main.cz", code + " func main() {}"}, {"std/a.cz", "export func f() {}"}, {"b/c.cz", "from \"../main.cz\" import g;"}}).errors; };
    // a file is only searched for in one place
    CHECK(StringEq(errors("from \"./a.cz\" import f;"), {"main.cz:1:6 Unable to find the file \"./a.cz\""}));
    CHECK(StringEq(errors("from \"a.cz\" import f;"), {"main.cz:1:6 Unable to find the file \"a.cz\""}));
    CHECK(StringEq(errors("from c import f;"), {"main.cz:1:6 Unable to find module 'c'"}));
    CHECK(StringEq(errors("from b/c import f;"), {"b/c.cz:1:6 Importing '../main.cz' creates a cycle"}));
    CHECK(StringEq(errors("from \"./a\" import f;"), {"main.cz:1:6 Unable to find the file \"./a\""}));
    CHECK(StringEq(errors("from \"/a.cz\" import f;"), {"main.cz:1:6 The path to a file needs to be relative to this file, like \"./name\""}));
    CHECK(StringEq(errors("from \"b\\\\a.cz\" import f;"), {"main.cz:1:6 Use / and not \\ in the path to a file"}));
    CHECK(StringEq(errors("from b/ import f;"), {"main.cz:1:9 Expected a name after '/' but found 'import'"}));
}


TEST_CASE("import everything", "[modules]")
{
    const std::string a =
        "export struct Point { x: int; static func make(): Point { return Point{x: 1}; } } export enum union Shape { Dot {}, Box { size: int } } export enum Color { Red, Green }\n"
        "export const limit = 4; export func area(p: Point): int { return p.x; } export func area(p: Point, times t: int): int { return p.x * t; } export trait Named { func name(): string; }\n"
        "export func id<T>(x: T): T { return x; } export struct Pair<T> { a: T; b: T; } export alias Whole = int; export interface Open { func size(): int; }\n"
        "export #define @twice(value: Expression<int>, mut to: Expression<int>): Body { #emit { #(to) = #(value) + limit; } } func hidden() {} export func helper(): int { hidden(); return 1; }\n";
    const auto check = [&](const std::string& code, const std::string& b = "")
    {
        return check_files({{"a.cz", a}, {"b.cz", b}, {"main.cz", code}});
    };
    const auto errors = [&](const std::string& code, const std::string& b = "") { return check(code, b).errors; };
    const auto warnings = [&](const std::string& code, const std::string& b = "")
    {
        auto ret = check(code, b).warnings;
        std::erase_if(ret, [](const std::string& x) { return x.starts_with("main.cz") == false; });
        return ret;
    };

    const auto all_names = [](const std::string& m)
    {
        const auto p = m.empty() ? m : m + ".";
        return "struct Cat: " + p + "Named { p: " + p + "Point; func name(): string { return \"\"; } func size(): int { return 1; } } struct Big #extend " + p + "Point { y: int; }\n"
            "enum union Mine { " + p + "Point, Other {} }\n"
            "func named<T: " + p + "Named>(x: T): string { return x.name(); } func open(x: " + p + "Open*): int { return x.size(); }\n"
            "func test(s: " + p + "Shape, c: " + p + "Color): int { let p = " + p + "Point{x: " + p + "limit}; let q = " + p + "Point.make(); let f = " + p + "helper; let g: (x: " + p + "Point) => int = " + p + "area;\n"
            "    let pair = " + p + "Pair<int>{a: 1, b: 2}; let other = " + p + "Pair<" + p + "Point>{a: p, b: q}; let w: " + p + "Whole = 1; let box = " + p + "Shape.Box{size: 1}; let cat = Cat{p: p}; let big = Big{x: 1, y: 2};\n"
            "    let m: Mine = p; switch(m) { case Point: break; case Other: break; }\n"
            "    let r = [=]() => " + p + "area(p) + big.x;\n"
            "    switch(s) { case Dot: return " + p + "area(p) + " + p + "area(q, times: 2); case Box: return s.size + f() + g(p) + r(); }\n"
            "    return c == " + p + "Color.Red ? 1 : 2; }\n";
    };
    // everything can be used with both, and works the same
    for(const std::string m: {"", "a", "geo"})
    {
        const auto p = m.empty() ? m : m + ".";
        auto code = all_names(m);
        code = code.substr(0, code.find("    return c == ")) + "}\nfunc color(c: " + p + "Color): bool { return c == " + p + "Color.Red; }\n";
        code += "func main() { var x = 0; " + p + "@twice(2, mut x); let p = " + p + "Point{x: x}; _ = test(" + p + "Shape.Box{size: 1}, c: .Red); _ = color(.Red); _ = named(Cat{p: p}); _ = p |> " + p + "area |> " + p + "id; _ = f\"{" + p + "limit}\"; let cat = Cat{p: p}; _ = cat; _ = open; }\n";
        CAPTURE(code);
        const auto files = Files{{"a.cz", a}, {"main.cz", (m.empty() ? "from a import #all;" : "from a import #all : " + m + ";") + code}};
        CHECK(StringEq(check_files(files).errors, {}));
    }

    // the name is only for the module
    CHECK(StringEq(errors("from a import #all : m; func main() { _ = helper(); _ = m.helper(); _ = m.hidden(); _ = m; let m = 1; }"), {
        "main.cz:1:43 There is no function named 'helper'", "main.cz:1:73 There is no function named 'm.hidden'", "main.cz:1:89 'm' is a module, write m.name to use something in it", "main.cz:1:96 There is already a module named 'm'", "main.cz:1:22 note: declared here"}));
    // fields and arguments can still have the name
    CHECK(StringEq(errors("from a import #all : m; struct In { helper: int; } struct Out { m: In; } func f(to m2: int): int { return m2; } func main() { let x = Out{m: In{helper: 1}}; _ = x.m.helper + m . helper() + f(to: 1); }"), {}));
    CHECK(StringEq(errors("from a import #all : m; func m.f() {} func main() { let m.x = 1; }"), {"main.cz:1:30 'm.f' is in another module, so it can't be declared here", "main.cz:1:57 'm.x' is in another module, so it can't be declared here"}));
    CHECK(StringEq(errors("from a import #all : m; from b import #all : m; func main() { _ = m.helper(); }", "export const c = 1;"), {"main.cz:1:46 'm' is already declared", "main.cz:1:22 note: declared here"}));

    // everything else is used before a name in #all
    CHECK(StringEq(errors("from a import #all; func helper(): string { return \"\"; } func main() { let x: string = helper(); let limit = \"\"; let y: string = limit; _ = x + y; _ = area(Point{x: 1}); }"), {}));
    CHECK(StringEq(errors("from a import #all; from b import helper; func main() { let x: string = helper(); _ = x; }", "export func helper(): string { return \"\"; }"), {}));
    CHECK(StringEq(errors("from b import helper; from a import #all; func main() { let x: string = helper(); _ = x; }", "export func helper(): string { return \"\"; }"), {}));
    // it is only a error if it is used
    const std::string two = "export func helper(): string { return \"\"; } export const limit = 1; export struct Point {}  export func only_b() {}";
    CHECK(StringEq(errors("from a import #all; from b import #all; func main() { only_b(); }", two), {}));
    CHECK(StringEq(errors("from a import #all; from b import #all; func f(p: Point) {} func main() { _ = limit; _ = helper(); }", two), {
        "main.cz:1:51 'Point' is in both 'a' and 'b', import it by name from one of them", "main.cz:1:79 'limit' is in both 'a' and 'b', import it by name from one of them", "main.cz:1:90 'helper' is in both 'a' and 'b', import it by name from one of them"}));
    // the same thing, or functions with different arguments
    CHECK(StringEq(errors("from a import #all; from b import #all; func main() { _ = helper(); _ = limit; _ = helper(more: 1); }", "from a export #all; export func helper(more x: int): int { return x; }"), {}));

    // passing on names
    CHECK(StringEq(errors("from b import #all : c; from b import Point : P; func main() { let p: P = c.Point{x: c.limit}; _ = c.area(p); }", "from a export #all;"), {}));
    CHECK(StringEq(errors("from b import new_area; from b import #all : c; func main() { _ = new_area(c.P{x: 1}); }", "from a export area : new_area, Point : P;"), {}));
    CHECK(StringEq(errors("func main() {}", "from a export #all : c;"), {}));
    CHECK(StringEq(errors("from b import x; func main() {}", "from a export #all : c;"), {"b.cz:1:22 A module can't be exported with a name, only the names in it"}));

    // what isn't used
    CHECK(StringEq(warnings("from a import #all; func main() {}"), {"main.cz:1:15 The import '#all' is never used"}));
    CHECK(StringEq(warnings("from a import #all : m; func main() {}"), {"main.cz:1:22 The import 'm' is never used"}));
    CHECK(StringEq(warnings("from a import [unused] #all : m; from a import [unused] #all; from a import [unused] helper : h; func main() {}"), {}));
    CHECK(StringEq(warnings("from a import #all : m; from a import helper; func main() { _ = m.limit; _ = helper(); }"), {}));
    CHECK(StringEq(warnings("from a import helper, helper : h; func main() { _ = h(); }"), {}));

    // syntax
    CHECK(StringEq(errors("from a import #all, limit; func main() {}"), {"main.cz:1:15 #all has to be the only thing in the import, write another import for the names"}));
    CHECK(StringEq(errors("from a import limit, #all; func main() {}"), {"main.cz:1:22 #all has to be the only thing in the import, write another import for the names"}));
    CHECK(StringEq(errors("from a import #all : 1; func main() {}"), {"main.cz:1:22 Expected a name for the module after ':' but found '1'"}));
}


TEST_CASE("import with another name", "[modules]")
{
    const auto check = [](const std::string& code)
    {
        return check_files({{"a.cz", "export func bar(): int { return 1; } export func bar(x: int): int { return x; } export struct S { x: int; static func make(): S { return S{x: 1}; } } export const c = 1; export #define @m(): Body { #emit { _ = c; } }"}, {"main.cz", code}});
    };
    CHECK(StringEq(check("from a import bar : my_bar, S : T, c : d; func main() { let x: T = T{x: d}; let y = T.make(); _ = my_bar() + my_bar(x.x + y.x); }").errors, {}));
    CHECK(StringEq(check("from a import bar : my_bar, S : T; func main() { _ = bar(); _ = S{x: 1}; _ = my_bar(); let bar = 1; _ = bar; _ = T.make(); }").errors, {
        "main.cz:1:54 There is no function named 'bar'", "main.cz:1:65 There is no type named 'S'"}));
    CHECK(StringEq(check("from a import bar : my_bar; func main() {}").warnings, {"main.cz:1:21 The import 'my_bar' is never used"}));
    CHECK(StringEq(check("from a import bar : int; from a import c : cz_c; from a import bar : c, c; func main() {}").errors, {
        "main.cz:1:21 'int' is a built in type", "main.cz:1:44 Names starting with 'cz_' are reserved for the compiler", "main.cz:1:73 'c' is already declared", "main.cz:1:70 note: declared here"}));
    CHECK(StringEq(check("from a import @m : m; func main() {}").errors, {"main.cz:1:20 Expected a new name for the macro, like @name, but found 'm'"}));
    CHECK(StringEq(check("from a import d : e; func main() {}").errors, {"main.cz:1:15 There is no 'd' in module 'a'"}));
}


TEST_CASE("embedded text", "[modules]")
{
    const auto text = [](const std::string& bytes) { return cz::text_from_bytes(bytes).value_or("not text"); };
    CHECK(StringEq(text(""), ""));
    CHECK(StringEq(text("a\r\nb\rc\n\r\n"), "a\nb\rc\n\n"));
    CHECK(text(std::string{"a\0b", 3}) == std::string{"a\0b", 3});
    // only removed at the start
    CHECK(StringEq(text("\xef\xbb\xbf" "a\xef\xbb\xbf"), "a\xef\xbb\xbf"));
    CHECK(StringEq(text("\xc3\xa5\xe2\x82\xac\xf0\x9f\x98\x80\xf4\x8f\xbf\xbf"), "\xc3\xa5\xe2\x82\xac\xf0\x9f\x98\x80\xf4\x8f\xbf\xbf"));

    for(const std::string bytes: {"\xe5", "a\xc3", "\xc3(", "\x80", "\xc0\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf8\x88\x80\x80\x80", "\xff\xfe" "a", "\xe2\x82"})
    {
        CAPTURE(bytes);
        CHECK(StringEq(text(bytes), "not text"));
    }
}
