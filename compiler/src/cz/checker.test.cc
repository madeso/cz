#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/test.h"

using namespace catchy;
using Errors = std::vector<std::string>;


namespace
{
    const std::string shapes =
        "struct P { x: int; y: int; } enum union S { P, C { r: int }, E {} } func s(): S { return P{x: 1, y: 2}; }\n";

    /// the body is on line 3
    Errors
    check_shapes(const std::string& body)
    {
        return check_errors(shapes + "proc main() {\n" + body + "\n}");
    }
}


TEST_CASE("checker accepts valid code", "[checker]")
{
    CHECK(StringEq(check_errors
    (R"cz(
        from io import print;

        const a = 1 + 2;
        const b: f64 = 2 * 1.5;

        struct Point { x: int; y: int; }
        enum union Shape { Point, Circle { radius: int }, Empty {} }

        func area(s: Shape): int
        {
            switch(s)
            {
                case Point: return s.x * s.y;
                case Circle(c): return c.radius * 3;
                case Empty: return 0;
            }
        }

        proc grow(mut p: Point) { p.x += 1; }
        proc swap(mut a: int, mut b: int) { let c = a; a = b; b = c; }
        func forever(): int { while(true) {} }
        func sign(x: i32): i32 { if(x < 0) { return -1; } else return 1; }

        proc main()
        {
            mut p = Point{y: a, x: 2};
            grow(mut p);
            swap(mut p.x, mut p.y);
            mut s: Shape = p;
            s = Shape.Circle{radius: area(p)};
            switch(s) { case Point: s.x = 1; grow(mut s); case Circle: s.radius -= 1; case Empty: }
            let same: Shape.Circle = Shape.Circle{radius: -(1)};
            if(area(same) == 3 && !(sign(1) != 1) || "a" + "b" == "ab") print("ok");
            let c = b / 2;
            let d: f32 = 1;
        }
    )cz"), {}));
}


TEST_CASE("checker names", "[checker]")
{
    CHECK(StringEq(check_body("let a = b;"), {"main.cz:2:9 There is no variable named 'b'"}));
    CHECK(StringEq(check_body("f();"), {"main.cz:2:1 There is no function named 'f'"}));
    CHECK(StringEq(check_body("let a = 1; a();"), {"main.cz:2:12 'a' isn't a function"}));
    CHECK(StringEq(check_body("let a: A = 1;"), {"main.cz:2:8 There is no type named 'A'"}));
    CHECK(StringEq(check_body("let a = 1;\n{ let a = 2; }"),
        {"main.cz:3:7 There is already a variable named 'a'", "main.cz:2:5 note: declared here"}));
    CHECK(StringEq(check_body("let cz_a = 1;"), {"main.cz:2:5 Names starting with 'cz_' are reserved for the compiler"}));
    CHECK(StringEq(check_body("{ let a = 1; } let b = a;"), {"main.cz:2:24 There is no variable named 'a'"}));
    CHECK(StringEq(check_errors("func main() {}\nstruct main {}"),
        {"main.cz:1:6 'main' is already declared", "main.cz:2:8 note: declared here"}));
    CHECK(StringEq(check_errors("func main() {} struct int {}"), {"main.cz:1:23 'int' is a built in type"}));
}


TEST_CASE("checker types", "[checker]")
{
    CHECK(StringEq(check_body("let a: int = \"b\";"), {"main.cz:2:14 Expected i64 but found string"}));
    CHECK(StringEq(check_body("let a: int = 1.5;"), {"main.cz:2:14 Expected i64 but found f32"}));
    CHECK(StringEq(check_body("let a: i32 = 1; let b = a + 1; let c: i64 = b;"), {"main.cz:2:45 Expected i64 but found i32"}));
    CHECK(StringEq(check_body("let a: i64 = 1; let b: int = a; let c: float = 1; let d: f32 = c;"), {}));
    CHECK(StringEq(check_body("let a = 1 + true;"), {"main.cz:2:11 '+' needs the same type on both sides, but found i64 and bool"}));
    CHECK(StringEq(check_body("let a = 1 < 1.5; let b = 1.5 % 2;"), {"main.cz:2:30 '%' can't be used with f32"}));
    CHECK(StringEq(check_body("let a = 1 && true;"), {"main.cz:2:9 Expected bool but found i64"}));
    CHECK(StringEq(check_body("if(1) {}"), {"main.cz:2:4 Expected bool but found i64"}));
    CHECK(StringEq(check_body("let a = -true;"), {"main.cz:2:10 Expected a number but found bool"}));
    CHECK(StringEq(check_body("mut a = true; a += true;"), {"main.cz:2:15 '+' can't be used with bool"}));
    CHECK(StringEq(check_body("let a = main();"), {"main.cz:2:9 This doesn't return a value"}));
    CHECK(StringEq(check_body("1 + 2;"), {"main.cz:2:1 This does nothing, only calls can be used as statements"}));
}


TEST_CASE("checker literals", "[checker]")
{
    CHECK(StringEq(check_body("let a: i32 = 2147483647; let b: i32 = -2147483648;"), {}));
    CHECK(StringEq(check_body("let a: i32 = 2147483648;"), {"main.cz:2:14 2147483648 doesn't fit in i32"}));
    CHECK(StringEq(check_body("let a: i32 = -2147483649;"), {"main.cz:2:14 -2147483649 doesn't fit in i32"}));
    CHECK(StringEq(check_body("let a = 9223372036854775808;"), {"main.cz:2:9 9223372036854775808 doesn't fit in i64"}));
    CHECK(StringEq(check_body("let a: f32 = 16777217;"), {"main.cz:2:14 16777217 doesn't fit in f32"}));
}


TEST_CASE("checker consts", "[checker]")
{
    CHECK(StringEq(check_errors("func f(): int { return 1; } const a = f(); func main() {}"),
        {"main.cz:1:39 There is no function named 'f'", "main.cz:1:39 A const can't call functions"}));
    CHECK(StringEq(check_body("let a = 1; const b = a;"), {"main.cz:2:22 'a' isn't a const, so it can't be used in one"}));
}


TEST_CASE("checker mutability", "[checker]")
{
    CHECK(StringEq(check_body("let a = 1; a = 2;"), {"main.cz:2:12 Can't change 'a', it is declared with let"}));
    CHECK(StringEq(check_body("const a = 1; a += 2;"), {"main.cz:2:14 Can't change 'a', it is declared with const"}));
    CHECK(StringEq(check_body("1 = 2;"), {"main.cz:2:1 Can't change this, it isn't a mut variable"}));
    CHECK(StringEq(check_errors("proc f(a: int) { a = 1; } func main() {}"),
        {"main.cz:1:18 Can't change 'a', the parameter isn't marked with mut"}));
    CHECK(StringEq(check_shapes("switch(s()) { case P(p): p.x = 1; case C(c): case E(e): }"),
        {"main.cz:3:26 Can't change 'p', it is a copy of the value in the switch"}));
    CHECK(StringEq(check_shapes("let a = s(); switch(a) { case P: a.x = 1; case C: case E: }"),
        {"main.cz:3:34 Can't change 'a', it is declared with let"}));
}


TEST_CASE("checker mut arguments", "[checker]")
{
    const auto check_call = [](const std::string& body)
    {
        return check_errors
        (
            "struct P { x: int; y: int; } proc f(mut a: int, b: int) {} proc g(mut a: P, b: P) {} proc h(mut a: P, mut b: int) {}\n"
            "proc main() { mut p = P{x: 1, y: 2}; mut i = 1; let l = 1;\n" + body + "\n}"
        );
    };

    CHECK(StringEq(check_call("f(mut i, 1); f(mut p.x, p.x); f(mut i, i);"), {}));
    CHECK(StringEq(check_call("f(i, 1);"), {"main.cz:3:3 'f' modifies 'a', add mut before the argument"}));
    CHECK(StringEq(check_call("f(mut i, mut i);"), {"main.cz:3:10 'f' doesn't modify 'b', remove mut"}));
    CHECK(StringEq(check_call("f(mut l, 1);"), {"main.cz:3:7 Can't modify 'l', it is declared with let"}));
    CHECK(StringEq(check_call("f(mut 1, 1);"), {"main.cz:3:7 Can't modify this, it isn't a mut variable"}));
    CHECK(StringEq(check_call("f(mut i);"), {"main.cz:3:1 'f' needs 2 argument(s) but got 1"}));
    CHECK(StringEq(check_call("f(mut p, 1);"), {"main.cz:3:7 Expected i64 but found P"}));
    CHECK(StringEq(check_call("g(mut p, p);"), {"main.cz:3:10 'p' is used by more than one argument, and one of them is mut"}));
    CHECK(StringEq(check_call("g(mut p, (p));"), {"main.cz:3:10 'p' is used by more than one argument, and one of them is mut"}));
    CHECK(StringEq(check_call("h(mut p, mut p.x);"), {"main.cz:3:14 'p' is used by more than one argument, and one of them is mut"}));
}


TEST_CASE("checker returns", "[checker]")
{
    CHECK(StringEq(check_errors("func f(a: bool): int { if(a) return 1; } func main() {}"),
        {"main.cz:1:6 'f' doesn't always return a value"}));
    CHECK(StringEq(check_errors("func f(): int { return; } func main() {}"), {"main.cz:1:17 'f' needs to return i64"}));
    CHECK(StringEq(check_body("return 1;"), {"main.cz:2:8 'main' has no return type, so it can't return a value"}));
}


TEST_CASE("checker structs", "[checker]")
{
    CHECK(StringEq(check_shapes("let p = P{x: 1};"), {"main.cz:3:9 The field 'y' needs a value"}));
    CHECK(StringEq(check_shapes("let p = P{x: 1, y: 2, z: 3};"), {"main.cz:3:23 There is no field named 'z' in P"}));
    CHECK(StringEq(check_shapes("let p = P{x: 1, y: 2, x: 3};"), {"main.cz:3:23 'x' already has a value"}));
    CHECK(StringEq(check_shapes("let p = P{x: 1, y: true};"), {"main.cz:3:20 Expected i64 but found bool"}));
    CHECK(StringEq(check_shapes("let p = S.X{};"), {"main.cz:3:9 There is no variant named 'X' in 'S'"}));
    CHECK(StringEq(check_shapes("let p = s().x;"), {"main.cz:3:13 Use a switch with case X(name) to get values from the union 'S'"}));
    CHECK(StringEq(check_errors("struct A { a: int; a: int; } func main() {}"), {"main.cz:1:20 There is already a field named 'a'"}));
    CHECK(StringEq(check_errors("struct A { b: B; } struct B { a: A; } func main() {}"), {"main.cz:1:27 'B' contains itself"}));
    CHECK(StringEq(check_errors("enum union A { B { a: A } } func main() {}"), {"main.cz:1:12 'A' contains itself"}));
}


TEST_CASE("checker unions", "[checker]")
{
    CHECK(StringEq(check_shapes("let a = s(); switch(a) { case P: case P: case X: case C: }"),
    {
        "main.cz:3:39 There is already a case for 'P'",
        "main.cz:3:47 There is no variant named 'X' in 'S'",
        "main.cz:3:14 The switch has no case for 'E'"
    }));
    CHECK(StringEq(check_shapes("switch(1) {}"), {"main.cz:3:8 Expected a union but found i64"}));

    // the value only needs a name if it is used
    CHECK(StringEq(check_files({{"main.cz", shapes + "func main() { switch(s()) { case P: case C(a): let b = a; main(); case E: } }"}}).warnings,
        {"main.cz:2:52 The variable 'b' is never used"}));
    CHECK(StringEq(check_errors(shapes + "struct H { s: S; } func main() { let h = H{s: s()}; switch(h.s) { case P: let x = h.s.x; case C: case E: } }"),
        {"main.cz:2:87 Use a switch with case X(name) to get values from the union 'S'"}));

    CHECK(StringEq(check_errors("enum union A {} func main() {}"), {"main.cz:1:12 A union needs at least one variant"}));
    CHECK(StringEq(check_errors("enum union A { B } func main() {}"),
        {"main.cz:1:16 There is no struct named 'B', add {} after the name to declare it here"}));
    CHECK(StringEq(check_errors("enum union A { B {}, B {} } func main() {}"), {"main.cz:1:22 There is already a variant named 'B'"}));
}


TEST_CASE("checker purity", "[checker]")
{
    CHECK(StringEq(check_errors("func f(mut a: int) {} func main() {}"),
        {"main.cz:1:12 A func can't modify its arguments, make 'f' a proc to use mut"}));
    CHECK(StringEq(check_errors("from io import print; func main() { print(\"\"); }"),
        {"main.cz:1:37 func 'main' can't call proc 'print', since it affects more than its arguments"}));
    CHECK(StringEq(check_errors
    (
        "from io import print;\n"
        "func main() { a(); }\n"
        "proc a() { b(); }\n"
        "proc b() { a(); print(\"\"); }\n"
    ),
    {
        "main.cz:2:15 func 'main' can't call proc 'a', since it affects more than its arguments",
        "main.cz:3:6 note: 'a' calls 'b'",
        "main.cz:4:6 note: 'b' calls 'print'"
    }));

    // a proc that only changes its arguments is ok, and so is a func in C++
    CHECK(StringEq(check_errors
    (
        "[cpp(code: \"\")] func native(); proc inc(mut a: int) { native(); a += 1; } func main() { mut a = 1; inc(mut a); }"
    ), {}));
}


TEST_CASE("checker attributes", "[checker]")
{
    const auto check_function = [](const std::string& function) { return check_errors("func main() {}\n" + function); };
    CHECK(StringEq(check_function("func f();"), {"main.cz:2:6 'f' needs a body, or a cpp attribute with code"}));
    CHECK(StringEq(check_function("[cpp(include: '<a>')] func f();"), {"main.cz:2:28 The cpp attribute for 'f' has no code"}));
    CHECK(StringEq(check_function("[cpp(code: '')] func f() {}"), {"main.cz:2:22 'f' can't have a body, since it is implemented in C++"}));
    CHECK(StringEq(check_function("[cpp(code: 1)] func f();"),
        {"main.cz:2:6 'code' needs to be a string", "main.cz:2:21 The cpp attribute for 'f' has no code"}));
    CHECK(StringEq(check_function("[cpp(include: 'a', code: '')] func f();"),
        {"main.cz:2:6 The include needs to be surrounded by <> or \"\""}));
    CHECK(StringEq(check_function("[a] func f() {}"), {"main.cz:2:2 Unknown attribute 'a'"}));
    CHECK(StringEq(check_function("[cpp(a: 1, code: '')] func f();"), {"main.cz:2:6 Unknown argument 'a', cpp has include and code"}));
}


TEST_CASE("checker main", "[checker]")
{
    CHECK(StringEq(check_errors(""), {"main.cz:1:1 There is no 'main' function"}));
    CHECK(StringEq(check_errors("func main(a: int) {}"), {"main.cz:1:6 'main' can't have parameters"}));
    CHECK(StringEq(check_errors("func main(): bool { return true; }"), {"main.cz:1:6 'main' can only return i32, i64 or nothing"}));
    CHECK(StringEq(check_errors("func main(): i32 { return 1; }"), {}));
}


TEST_CASE("checker unused", "[checker]")
{
    const auto check_warnings = [](const std::string& source)
    {
        const auto out = check_files
        ({
            {"main.cz", source},
            {"a.cz", "export func f() {} export func g() {} export struct S {} func hidden() {}"}
        });
        CHECK(StringEq(out.errors, {}));

        // a.cz is always the same and checked before main.cz
        auto ret = out.warnings;
        if(ret.empty() == false && ret[0] == "a.cz:1:63 The func 'hidden' is never used")
        {
            ret.erase(ret.begin());
        }
        return ret;
    };

    // declarations and imports, sorted by location
    CHECK(StringEq(check_warnings
    (
        "from a import f, g, S;\n"
        "struct A {}\n"
        "enum union B { C {} }\n"
        "const c = 1;\n"
        "func d() {}\n"
        "proc e() {}\n"
        "func main() { f(); }"
    ),
    {
        "main.cz:1:18 The import 'g' is never used",
        "main.cz:1:21 The import 'S' is never used",
        "main.cz:2:8 The struct 'A' is never used",
        "main.cz:3:12 The union 'B' is never used",
        "main.cz:4:7 The const 'c' is never used",
        "main.cz:5:6 The func 'd' is never used",
        "main.cz:6:6 The proc 'e' is never used"
    }));

    // attribute, export and use
    CHECK(StringEq(check_warnings
    (
        "from a import f, [unused] g, S; from a export g;"
        "[unused] struct A {} export struct A2 {} struct A3 {}"
        "[unused] enum union B { A3 } export enum union B2 { A3 }"
        "[unused] const c = 1; export const c2 = 1; const c3 = 1;"
        "[unused] func d() {}\n"
        "export func d2(s: S) {}\n"
        "func d3(a: int) {}\n"
        "func main() { f(); d3(c3); }"
    ),
    {
        "main.cz:2:16 The parameter 's' is never used",
        "main.cz:3:9 The parameter 'a' is never used"
    }));

    // a function that only is used by itself
    CHECK(StringEq(check_warnings("func a() { a(); } func main() {}"), {"main.cz:1:6 The func 'a' is never used"}));

    // locals
    CHECK(StringEq(check_warnings("func main() {\nlet a = 1;\nmut b = 1; b = 2; b += 1;\nmut c = 1; c = c + 1;\n[unused] let d = 1;\n}"),
        {"main.cz:2:5 The variable 'a' is never used", "main.cz:3:5 The variable 'b' is assigned but never read"}));

    // parameters
    CHECK(StringEq(check_warnings
    (
        "func a(b: int, [unused] c: int) {}\n"
        "proc d(mut e: int) { e = 1; }\n"
        "[cpp(code: \"\")] func f(g: int);\n"
        "func main() { mut x = 1; d(mut x); a(1, 2); f(1); }"
    ), {"main.cz:1:8 The parameter 'b' is never used"}));

    // cases
    CHECK(StringEq(check_warnings
    (
        "enum union A { B { b: int }, C {}, D { d: int } }\n"
        "func f(): A { return A.C{}; }\n"
        "func main() { switch(f()) {\n"
        "case B(b):\n"
        "case C([unused] c):\n"
        "case D(d): [unused] let e = d.d;\n"
        "}\n"
        "mut g = f(); switch(g) { case B: g.b = 1; case C: case D: } }"
    ), {"main.cz:4:8 The variable 'b' is never used"}));

    // errors hide the warnings
    CHECK(StringEq(check_files({{"main.cz", "func main() { let a = 1; b(); }"}}).warnings, {}));
}


TEST_CASE("checker unused attribute errors", "[checker]")
{
    CHECK(StringEq(check_body("[unused(a: 1)] let a = 1;"), {"main.cz:2:9 unused has no arguments"}));
    CHECK(StringEq(check_body("[cpp(code: '')] let a = 1;"), {"main.cz:2:2 cpp can only be used on functions"}));
    CHECK(StringEq(check_errors("[a] struct A {} func main([b] c: int) {}"),
        {"main.cz:1:2 Unknown attribute 'a'", "main.cz:1:28 Unknown attribute 'b'", "main.cz:1:22 'main' can't have parameters"}));
}


TEST_CASE("checker pipeline", "[checker]")
{
    const auto check_pipeline = [](const std::string& body)
    {
        return check_errors(shapes + "proc nothing() {} proc inc(mut a: int) { a += 1; } func add(a: int, b: int): int { return a + b; }\nproc main() {\n" + body + "\n}");
    };

    // the type is from the left side, and a struct can still be converted to a union
    CHECK(StringEq(check_pipeline("let a: int = 1 |> add($, $) |> $ * 2; let b: S = 1 |> P{x: $, y: $}; add(1, 2) |> add($, 1); const c = 1 |> $ + 1;"), {}));

    // the inner $ is from the inner pipeline, except for on its left side
    CHECK(StringEq(check_pipeline("let a: int = true |> add(1 |> $ + 1, $ |> (!$ |> 2 |> $));"),
        {"main.cz:4:50 The right side of |> needs to use the value, write $ where it should be"}));
    CHECK(StringEq(check_pipeline("let a: int = P{x: 1, y: 2} |> add($.x |> $ + 1, $.y);"), {}));

    CHECK(StringEq(check_pipeline("let a = $;"), {"main.cz:4:9 $ can only be used on the right side of |>"}));
    CHECK(StringEq(check_pipeline("let a = $ |> add($, 1);"), {"main.cz:4:9 $ can only be used on the right side of |>"}));
    CHECK(StringEq(check_pipeline("let a = 1 |> add(1, 2);"),
        {"main.cz:4:14 The right side of |> needs to use the value, write $ where it should be"}));
    CHECK(StringEq(check_pipeline("nothing() |> add($, 1);"), {"main.cz:4:1 This doesn't return a value"}));
    CHECK(StringEq(check_pipeline("1 |> $ + 1;"), {"main.cz:4:1 This does nothing, only calls can be used as statements"}));
    CHECK(StringEq(check_pipeline("true |> add($, 1);"), {"main.cz:4:13 Expected i64 but found bool"}));
    CHECK(StringEq(check_pipeline("let a = 1; 2 |> a;"), {"main.cz:4:17 'a' isn't a function"}));
    CHECK(StringEq(check_pipeline("mut a = 1; a |> inc(mut $);"), {"main.cz:4:25 Can't modify this, it isn't a mut variable"}));

    // purity is also checked in pipelines
    CHECK(StringEq(check_errors("from io import print; func main() { \"\" |> print; }"),
        {"main.cz:1:43 func 'main' can't call proc 'print', since it affects more than its arguments"}));
}
