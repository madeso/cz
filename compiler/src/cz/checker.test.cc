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
        proc swap(mut x: int, mut _ y: int) { let z = x; x = y; y = z; }
        func forever(): int { while(true) {} }
        func sign(x: i32): i32 { if(x < 0) { return -1; } else return 1; }

        proc main()
        {
            var p = Point{y: a, x: 2};
            grow(mut p);
            swap(mut p.x, mut p.y);
            var s: Shape = p;
            s = Shape.Circle{radius: area(p)};
            switch(s) { case Point: s.x = 1; grow(mut s); break; case Circle: s.radius -= 1; break; case Empty: break; }
            let same: Shape.Circle = Shape.Circle{radius: -(1)};
            if(area(same) == 3 && !(sign(1) != 1) || "a" + "b" == "ab") print("ok");
            let c = b / 2;
            let d: f32 = 1;
        }
    )cz"), {}));
}


TEST_CASE("checker division", "[checker]")
{
    const std::string f = "func half(x: int): f64 { return x / 2; } type Ratio = float; type Meter = int; ";
    const auto check_with_f = [&f](const std::string& body)
    {
        return check_errors(f + "\nfunc main() { half(1); " + body + " }");
    };
    const std::string note = " note: '/' always returns a float, use './' to divide ints";

    CHECK(StringEq(check_with_f("let a = 7; var b: float = a / 2; b /= 2; b = 1 / 2 + a / 3; let c: f64 = 1.0 + a / 2; let d: Ratio = 1 / 2; b = 7.0 / 2;"), {}));
    CHECK(StringEq(check_with_f("var a = 7 ./ 2; a ./= 2; let b: u8 = 7 ./ 2; let c: u8 = b + b ./ 2; let d: Meter = 5; let e: Meter = d ./ 2; let g: float = d / e;"), {}));
    // too large for a f32
    CHECK(StringEq(check_with_f("let a = 16777217 / 2; let b: float = 16777217 / 2;"), {}));

    CHECK(StringEq(check_with_f("let a: int = 1 / 2;"), {"main.cz:2:37 Expected i64 but found f32", "main.cz:2:39" + note}));
    CHECK(StringEq(check_with_f("let a = 4; half(a / 2);"), {"main.cz:2:40 Expected i64 but found f32", "main.cz:2:42" + note}));
    CHECK(StringEq(check_with_f("let a = 4; let b = a + a / 2;"), {"main.cz:2:45 '+' needs the same type on both sides, but found i64 and f32", "main.cz:2:49" + note}));
    CHECK(StringEq(check_with_f("let a = 4; let b = a / 1.5;"), {"main.cz:2:45 '/' needs the same type on both sides, but found i64 and f32"}));
    CHECK(StringEq(check_with_f("let a: f64 = 4; let b = (1 / 2) + 1; let c = b * a;"), {"main.cz:2:71 '*' needs the same type on both sides, but found f32 and f64"}));
    CHECK(StringEq(check_with_f("var a = 4; a /= 2;"), {"main.cz:2:35 '/=' can't be used with i64, since '/' always returns a float", "main.cz:2:35 note: use './=' to divide ints"}));

    CHECK(StringEq(check_with_f("let a = 1.0 ./ 2;"), {"main.cz:2:36 './' can't be used with f32", "main.cz:2:36 note: it is only for ints, use '/' to divide floats"}));
    CHECK(StringEq(check_with_f("let a: float = 1 ./ 2;"), {"main.cz:2:39 Expected f32 but found i64"}));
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
    CHECK(StringEq(check_body("var a = true; a += true;"), {"main.cz:2:15 '+' can't be used with bool"}));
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
    CHECK(StringEq(check_body("1 = 2;"), {"main.cz:2:1 Can't change this, it isn't a var"}));
    CHECK(StringEq(check_errors("proc f(a: int) { a = 1; } func main() {}"),
        {"main.cz:1:18 Can't change 'a', the parameter isn't marked with mut"}));
    CHECK(StringEq(check_shapes("switch(s()) { case P(p): p.x = 1; break; case C(c): break; case E(e): break; }"),
        {"main.cz:3:26 Can't change 'p', it is a copy of the value in the switch"}));
    CHECK(StringEq(check_shapes("let a = s(); switch(a) { case P: a.x = 1; break; case C: break; case E: break; }"),
        {"main.cz:3:34 Can't change 'a', it is declared with let"}));
}


TEST_CASE("checker mut arguments", "[checker]")
{
    const auto check_call = [](const std::string& body)
    {
        return check_errors
        (
            "struct P { x: int; y: int; } proc f(mut a: int, _ b: int) {} proc g(mut a: P, _ b: P) {} proc h(mut a: P, mut _ b: int) {}\n"
            "proc main() { var p = P{x: 1, y: 2}; var i = 1; let l = 1;\n" + body + "\n}"
        );
    };

    CHECK(StringEq(check_call("f(mut i, 1); f(mut p.x, p.x); f(mut i, i);"), {}));
    CHECK(StringEq(check_call("f(i, 1);"), {"main.cz:3:3 'f' modifies 'a', add mut before the argument"}));
    CHECK(StringEq(check_call("f(mut i, mut i);"), {"main.cz:3:10 'f' doesn't modify 'b', remove mut"}));
    CHECK(StringEq(check_call("f(mut l, 1);"), {"main.cz:3:7 Can't modify 'l', it is declared with let"}));
    CHECK(StringEq(check_call("f(mut 1, 1);"), {"main.cz:3:7 Can't modify this, it isn't a var"}));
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
    CHECK(StringEq(check_shapes("let p = s().x;"), {"main.cz:3:13 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'S'"}));
    CHECK(StringEq(check_errors("struct A { a: int; a: int; } func main() {}"), {"main.cz:1:20 There is already a field named 'a'"}));
    CHECK(StringEq(check_errors("struct A { b: B; } struct B { a: A; } func main() {}"), {"main.cz:1:27 'B' contains itself"}));
    CHECK(StringEq(check_errors("enum union A { B { a: A } } func main() {}"), {"main.cz:1:12 'A' contains itself"}));
}


TEST_CASE("checker anonymous structs", "[checker]")
{
    const std::string f = "func f(): struct { x: i32; b: bool; } { return {b: true, x: 1}; }\n";
    const auto check_with_f = [&f](const std::string& body)
    {
        return check_errors(f + "func main() { " + body + " }");
    };

    CHECK(StringEq(check_with_f("var a = f(); a.x += 2; a = f(); a = ({x: 3, b: a.b}); let c: i32 = a.x;"), {}));
    CHECK(StringEq(check_with_f("var a = f(); a = 1 |> {x: 3, b: $ == 1}; let c = f().x;"), {}));

    // the content
    CHECK(StringEq(check_with_f("let a = f().y;"), {"main.cz:2:27 There is no field named 'y' in struct { x: i32; b: bool; }"}));
    CHECK(StringEq(check_errors("func f(): struct { x: int; } { return {}; } func main() { f(); }"),
        {"main.cz:1:39 The field 'x' needs a value"}));
    CHECK(StringEq(check_errors("func f(): struct { x: int; } { return {x: true, y: 1}; } func main() { f(); }"),
    {
        "main.cz:1:43 Expected i64 but found bool",
        "main.cz:1:49 There is no field named 'y' in struct { x: i64; }"
    }));
    CHECK(StringEq(check_errors("func f(): struct { x: int; x: Unknown; } { return {x: 1}; } func main() { f(); }"),
        {"main.cz:1:28 There is already a field named 'x'"}));
    CHECK(StringEq(check_errors("func f(): struct { x: Unknown; } { return {x: 1}; } func main() { f(); }"),
        {"main.cz:1:23 There is no type named 'Unknown'"}));

    // the type needs to be known
    CHECK(StringEq(check_with_f("let a = {x: 1};"), {"main.cz:2:23 It isn't known what struct this is, add the name before '{' or write the type"}));
    CHECK(StringEq(check_with_f("let a: int = {x: 1};"), {"main.cz:2:28 Expected i64 but found a struct without a name"}));

    // the struct belongs to the function
    CHECK(StringEq(check_errors("func f(): struct { x: int; } { return {x: 1}; } func g(): struct { x: int; } { return f(); } func main() { g(); }"),
    {
        "main.cz:1:87 Expected struct { x: i64; } but found struct { x: i64; }",
        "main.cz:1:11 note: this is a new type, even if the fields are the same. Use #auto to get the type from the value, or give the struct a name"
    }));
    CHECK(StringEq(check_with_f("let a: f = f();"), {"main.cz:2:22 There is no type named 'f'"}));
    CHECK(StringEq(check_errors("func main(): struct { x: int; } { return {x: 1}; }"), {"main.cz:1:6 'main' can only return i32, i64 or nothing"}));
    CHECK(StringEq(check_errors("func f(): struct { x: int; } {} func main() { f(); }"), {"main.cz:1:6 'f' doesn't always return a value"}));
}



TEST_CASE("checker default values", "[checker]")
{
    const std::vector<std::string> correct =
    {
        "struct A { x: int = 1 + c; y: B = {z: c}; e: E = .X; o: U = .V{x: 1}; } const c = 2; struct B { z: int; } enum E { X = 1 } enum union U { V { x: int } } func main() { _ = A{}; }",
        "struct A { x: int = #undefined; s: string = #undefined; b: B = #undefined; } struct B { x: float; } func main() { var a = A{}; a.x = 1; _ = a; }",
        "struct A<T> { value: T; other: T = #undefined; count: int = 2; } struct P { x: int = 1; } func main() { _ = A<P>{value: {}}; _ = A<string>{value: \"\"}; }",
        "func main() { struct A { b: B = {}; x: int = 2; } struct B { y: int = 3; } _ = A{}; }",
        "enum union U { V { x: int = 1, y: int } } func main() { let u: U = .V{y: 2}; _ = u; }",
        "const a: A = {}; struct A { x: int = 1; } func main() { _ = a; }",
        "struct A { x: int = 1; } struct B #extend A { y: int = 2; z: int; } func main() { _ = B{z: 1}; _ = B{...A{}, z: 1}; }",
        // it is known what the default values are, so there is nothing to free
        "struct A { p: int&? = null; } struct B { a: A = {}; n: int&? = null; } func main() { let b = B{}; let c = B{a: {}}; _ = b.n == null; _ = c.n == null; }",
        "struct A { p: int*? = null; b: bool = true; } func main() { let a = A{}; if(a.b) { _ = a.p; } }"
    };
    for(const auto& code: correct)
    {
        INFO(code);
        CHECK(StringEq(check_errors(code), {}));
    }

    CHECK(StringEq(check_errors("struct A #extend int { y: int = 2; } func main() { let a = A{y: 1}; _ = a; }"), {"main.cz:1:18 Only structs can be extended, but i64 isn't a struct"}));

    // these are all the same
    CHECK(StringEq(check_errors("struct A { a: int; b: int = ...; c: int = ...; d: B; e: int*?; } struct B { x: int = 1; } func main() { _ = A{}; }"),
    {
        "main.cz:1:109 The field 'a' needs a value",
        "main.cz:1:109 The field 'b' needs a value",
        "main.cz:1:109 The field 'c' needs a value",
        "main.cz:1:109 The field 'd' needs a value",
        "main.cz:1:109 The field 'e' needs a value"
    }));

    const std::string struct_start = "struct A { x: ";
    const std::vector<std::pair<std::string, std::vector<std::string>>> wrong =
    {
        {"int = _; } func main() { }", {"main.cz:1:21 '_' is ignored, so it has no value"}},
        {"int = true; } func main() { _ = A{}; }", {"main.cz:1:21 Expected i64 but found bool"}},
        {"int = f(); } func f(): int { return 1; } func main() { }", {"main.cz:1:21 There is no function named 'f'", "main.cz:1:21 A default value can't call functions"}},
        {"int = A{}.x; } func main() { _ = A{}; }", {"main.cz:1:21 The default value of 'x' can't be used here, since it depends on this"}},
        {"int = b; } const a: A = {}; const b = 1; func main() { _ = a; }", {"main.cz:1:21 There is no variable named 'b'", "main.cz:1:39 note: the default value is used by this const, that only can use the ones before it"}},
        {"int = 1 |> $; } func main() { }", {"main.cz:1:21 |> can't be used in a default value"}},
        {"int*? = #undefined; } func main() { }", {"main.cz:1:12 'x' can't be #undefined, since i64*? could have a pointer or a function in it"}},
        {"int*? = null; } func main() { let a = A{}; _ = *a.x; }", {"main.cz:1:63 'a.x' could be null, check that a.x != null first"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        INFO(code);
        CHECK(StringEq(check_errors(struct_start + code), errors));
    }
    CHECK(StringEq(check_errors("func main() { let c = 1; struct A { x: int = c; } _ = A{}; _ = c; }"), {"main.cz:1:46 There is no variable named 'c'"}));
    CHECK(StringEq(check_errors("struct A<T> { x: T = 1; } func main() { _ = A<int>{}; _ = A<string>{}; }"),
        {"main.cz:1:22 Expected string but found i64", "main.cz:1:59 note: in 'A<string>' that is used here"}));

    // the default value can use what is private in its module, and that counts as used
    const auto files = check_files
    ({
        {"main.cz", "from a import A; func main() { _ = A{}; }"},
        {"a.cz", "const b = 1; export struct A { x: int = b; }"}
    });
    CHECK(StringEq(files.errors, {}));
    CHECK(StringEq(files.warnings, {}));
}


TEST_CASE("checker undefined", "[checker]")
{
    CHECK(StringEq(check_body("let a: int = #undefined; var b: string = #undefined; b = \"\"; b = #undefined; _ = a; _ = b;"), {}));
    CHECK(StringEq(check_errors("type N = int; struct A { x: N; y: float = 2; } struct B { a: A = {x: #undefined}; } func main() { let a = A{x: #undefined, y: #undefined}; let b: A = #undefined; let c: B = {}; _ = a.x; _ = b.y; _ = c; }"), {}));

    // nothing is known about the value
    CHECK((check_errors("struct P { x: int; } enum union U { P, E {} } func main() { var u: U = P{x: 1}; _ = u.x; u = #undefined; _ = u.x; }").size() == 1));

    CHECK(StringEq(check_body("let a = #undefined; _ = a;"), {"main.cz:2:9 It isn't known what type this #undefined has"}));
    CHECK(StringEq(check_body("let a: int*? = #undefined; _ = a;"), {"main.cz:2:16 This can't be #undefined, since i64*? could have a pointer or a function in it"}));
    CHECK(StringEq(check_errors("[cpp(type: \"std::vector<T>\")] struct #array List<T> { [cpp(code: \"\")] func get(i: int): T; }\nfunc main() { let a: List<int&> = #undefined; _ = a; }"),
        {"main.cz:2:35 This can't be #undefined, since List<i64&> could have a pointer or a function in it"}));
    CHECK(StringEq(check_errors("const a: int = #undefined; func main() { _ = a; }"), {"main.cz:1:16 A const can't be #undefined"}));
}


TEST_CASE("checker struct literals without the name", "[checker]")
{
    const std::string s = "struct S { x: int; y: int; } func f(s: S): int { return s.x; }\n";
    const auto check_with_s = [&s](const std::string& body)
    {
        return check_errors(s + "func main() { " + body + " }");
    };

    CHECK(StringEq(check_with_s("f({x: 1, y: 2}); var a: S = {y: 1, x: 2}; a = {...a, x: 3}; f({...a, y: f({x: 1, y: 2})});"), {}));
    CHECK(StringEq(check_errors(s + "struct T { s: S; } func g(): T { return {s: {x: 1, y: 2}}; } func main() { g(); }"), {}));
    CHECK(StringEq(check_errors(s + "type D = S; func g(d: D): int { return d.x; } func main() { g({x: 1, y: 2}); }"), {}));
    CHECK(StringEq(check_errors(s + "struct E #extend S { z: int; } func g(e: E): int { return e.z; } func main() { let a: S = {x: 1, y: 2}; g({...a, z: 3}); }"), {}));
    CHECK(StringEq(check_errors("struct B<T> { v: T; } func g(b: B<int>): int { return b.v; } func main() { g({v: 1}); }"), {}));
    CHECK(StringEq(check_errors(s + "func g<T>(s: S, t: T): T { f(s); return t; } func main() { g({x: 1, y: 2}, t: 3); }"), {}));

    // the type isn't imported
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import f; func main() { f({x: 1}); }"},
        {"a.cz", "from b import S; export func f(s: S): int { return s.x; }"},
        {"b.cz", "export struct S { x: int; }"}
    }).errors, {}));

    CHECK(StringEq(check_with_s("f({x: 1});"), {"main.cz:2:17 The field 'y' needs a value"}));
    CHECK(StringEq(check_with_s("f({x: 1, y: true, z: 1});"), {"main.cz:2:27 Expected i64 but found bool", "main.cz:2:33 There is no field named 'z' in S"}));

    // nothing else is guessed
    CHECK(StringEq(check_errors("struct B<T> { v: T; } func g<T>(b: B<T>): T { return b.v; } func main() { g({v: 1}); }"),
        {"main.cz:1:77 It isn't known what struct this is, add the name before '{' or write the type"}));
    CHECK(StringEq(check_errors(s + "enum union U { S, E {} } func g(u: U): bool { return u == .E; } func main() { g({x: 1, y: 2}); }"),
        {"main.cz:2:81 Expected U but found a struct without a name"}));
    CHECK(StringEq(check_errors(s + "func g(s: S*): int { return s.x; } func main() { g({x: 1, y: 2}); }"),
        {"main.cz:2:52 Expected S* but found a struct without a name"}));
    CHECK(StringEq(check_errors("[cpp(type: \"std::vector<int>\")] struct #array A { [cpp(code: \"\")] func get(i: int): int; }\nfunc g(a: A): int { _ = a; return 1; } func main() { g({}); }"),
        {"main.cz:2:56 A is a #array, add the name before '{'"}));
}


TEST_CASE("checker anonymous structs in parameters and variables", "[checker]")
{
    CHECK(StringEq(check_errors
    (
        "const c: struct { x: int; } = {x: 1};\n"
        "func f(p: struct { x: int; }): int { return p.x; }\n"
        "func main() { var a: struct { x: int; } = {x: f({x: 1})}; a = {x: c.x}; let b: #auto = a; a = b; }"
    ), {}));

    CHECK(StringEq(check_errors("func f(p: struct { x: int; }): int { return p.x; } func main() { let a: struct { x: int; } = {x: 1}; f(a); }"),
    {
        "main.cz:1:104 Expected struct { x: i64; } but found struct { x: i64; }",
        "main.cz:1:73 note: this is a new type, even if the fields are the same. Use #auto to get the type from the value, or give the struct a name"
    }));
    CHECK(StringEq(check_errors("proc f(mut p: struct { x: int; }) { p.x = 1; } func main() {}"),
        {"main.cz:1:15 The struct needs a name since 'p' is mut, or there can't be a variable to call 'f' with"}));
    CHECK(StringEq(check_errors("func main() { let a: struct { x: int; } = {x: true}; }"), {"main.cz:1:47 Expected i64 but found bool"}));
    CHECK(StringEq(check_errors("func main() { let a: #auto = {x: 1}; }"),
        {"main.cz:1:30 It isn't known what struct this is, add the name before '{' or write the type"}));
}


TEST_CASE("checker anonymous structs in fields", "[checker]")
{
    CHECK(StringEq(check_errors
    (
        "struct S { a: struct { x: struct { t: T; }; }; b: struct { x: int; }; } struct T { y: i32; }\n"
        "enum union U { V { a: struct { x: int; } } }\n"
        "func main()\n"
        "{\n"
        "  var s = S{a: {x: {t: T{y: 1}}}, b: {x: 2}}; s.a.x.t.y = 3; s.b = {x: 4}; let b = s.b; s.b = b;\n"
        "  let u: U = U.V{a: {x: b.x}}; switch(u) { case V: s.b.x = u.a.x; break; }\n"
        "}"
    ), {}));

    CHECK(StringEq(check_errors("struct A { a: struct { x: int; }; b: struct { x: int; }; } func main() { var a = A{a: {x: 1}, b: {x: 1}}; a.a = a.b; }"),
    {
        "main.cz:1:113 Expected struct { x: i64; } but found struct { x: i64; }",
        "main.cz:1:38 note: this is a new type, even if the fields are the same. Use #auto to get the type from the value, or give the struct a name"
    }));
    CHECK(StringEq(check_errors("struct A { b: struct { a: A; }; } func main() {}"), {"main.cz:1:15 This struct contains itself"}));
}


TEST_CASE("checker structs in functions", "[checker]")
{
    // can be used before the declaration and outside of the block, and different functions can use the same name
    CHECK(StringEq(check_errors
    (
        "struct G { x: int; }\n"
        "func f(): #auto { let a = A{b: B{x: 1, c: {g: G{x: 1}}}}; if(true) { struct A { b: B; } } struct B { x: int; c: struct { g: G; }; } return a; }\n"
        "func g(): int { struct A { y: int; } return A{y: 2}.y; }\n"
        "func main() { var a = f(); a = f(); let b: int = a.b.c.g.x + g(); }"
    ), {}));
    // f is checked in the middle of main
    CHECK(StringEq(check_errors("func main() { struct A { x: int; } let a = A{x: f().y}; let b = A{x: a.x}; } func f(): #auto { struct A { y: int; } return A{y: 1}; }"), {}));

    // only in the function
    CHECK(StringEq(check_errors("func f() { struct A {} let a = A{}; } func main() { f(); let a = A{}; }"), {"main.cz:1:66 There is no type named 'A'"}));
    CHECK(StringEq(check_errors("func f(a: A): A { struct A {} return A{}; } func main() {}"),
        {"main.cz:1:15 There is no type named 'A'", "main.cz:1:11 There is no type named 'A'"}));
    CHECK(StringEq(check_errors("func main() { struct A { x: int; } let a: A = f(); } func f(): #auto { struct A { x: int; } return A{x: 1}; }"),
    {
        "main.cz:1:47 Expected A but found A",
        "main.cz:1:79 note: this 'A' was found",
        "main.cz:1:22 note: but this 'A' was expected"
    }));

    // names
    CHECK(StringEq(check_errors("struct A {} func main() { struct A {} }"),
        {"main.cz:1:34 'A' is already declared", "main.cz:1:8 note: declared here"}));
    CHECK(StringEq(check_errors("func main() { struct A {} struct A {} }"),
        {"main.cz:1:34 'A' is already declared", "main.cz:1:22 note: declared here"}));
    CHECK(StringEq(check_errors("func main() { struct cz_a {} struct int {} }"),
        {"main.cz:1:22 Names starting with 'cz_' are reserved for the compiler", "main.cz:1:37 'int' is a built in type"}));
    CHECK(StringEq(check_errors("func main() { struct A {} A(); }"), {"main.cz:1:27 'A' isn't a function"}));

    // content
    CHECK(StringEq(check_errors("func main() { struct A { b: B; } struct B { a: struct { a: A; }; } }"), {"main.cz:1:48 This struct contains itself"}));
    CHECK(StringEq(check_files({{"main.cz", "func main() { struct A {} [unused] struct B {} struct C {} let c = C{}; }"}}).warnings,
        {"main.cz:1:22 The struct 'A' is never used", "main.cz:1:64 error: The variable 'c' is never used"}));
}


TEST_CASE("checker unions in functions", "[checker]")
{
    // with structs from outside, structs from the function, and its own. Can be used before the declaration.
    CHECK(StringEq(check_errors
    (
        "struct G { x: int; }\n"
        "func f(p: int): #auto {\n"
        "  var u: U = G{x: p}; if(p == 1) { u = L{u: V.A{}}; } if(p == 2) { u = U.I{s: {x: 1}}; }\n"
        "  switch(u) { case G: return u.x; case L: switch(u.u) { case A: return 1; } case I(i): return i.s.x; }\n"
        "  enum union U { G, L, I { s: struct { x: int; } } } struct L { u: V; } enum union V { A {} }\n"
        "}\n"
        "func g(): #auto { enum union U { A {} } let u: U = U.A{}; return u; }\n"
        "func main() { var u = g(); u = g(); let x: int = f(1); switch(u) { case A: break; } }"
    ), {}));

    // only in the function
    CHECK(StringEq(check_errors("func f() { enum union U { A {} } let u: U = U.A{}; } func main() { f(); let u: U = U.A{}; }"),
        {"main.cz:1:80 There is no type named 'U'", "main.cz:1:84 There is no union named 'U'"}));
    CHECK(StringEq(check_errors("func main() { enum union U { A {} } var u: U = U.A{}; u = f(); } func f(): #auto { enum union U { A {} } let u: U = U.A{}; return u; }"),
    {
        "main.cz:1:59 Expected U but found U",
        "main.cz:1:95 note: this 'U' was found",
        "main.cz:1:26 note: but this 'U' was expected"
    }));
    CHECK(StringEq(check_errors("func main() { enum union U { A {} } var a = U.A{}; a = f(); } func f(): #auto { enum union U { A {} } return U.A{}; }"),
    {
        "main.cz:1:56 Expected U.A but found U.A",
        "main.cz:1:96 note: this 'U.A' was found",
        "main.cz:1:30 note: but this 'U.A' was expected"
    }));

    // names and content
    CHECK(StringEq(check_errors("func main() { struct A {} enum union A { B {} } }"),
        {"main.cz:1:38 'A' is already declared", "main.cz:1:22 note: declared here"}));
    CHECK(StringEq(check_errors("func main() { enum union main { B {} } }"),
        {"main.cz:1:26 'main' is already declared", "main.cz:1:6 note: declared here"}));
    CHECK(StringEq(check_errors("func main() { enum union A {} enum union B { C, D {}, D {} } }"),
    {
        "main.cz:1:26 A union needs at least one variant",
        "main.cz:1:46 There is no struct named 'C', add {} after the name to declare it here",
        "main.cz:1:55 There is already a variant named 'D'"
    }));
    CHECK(StringEq(check_errors("func main() { struct A { b: B; } enum union B { A } }"), {"main.cz:1:45 'B' contains itself"}));
    CHECK(StringEq(check_files({{"main.cz", "func main() { enum union A { B {} } [unused] enum union C { D {} } }"}}).warnings,
        {"main.cz:1:26 The union 'A' is never used"}));
}


TEST_CASE("checker continues after errors that are allowed", "[checker]")
{
    const auto check = [](const Files& files) { return check_files(files, {}, cz::AllowedErrors::all).errors; };

    // modules that can't be used
    CHECK(StringEq(check
    ({
        {"main.cz", "from a import f; func main() { f(); .(1); }"},
        {"a.cz", "from main import main; export func f() {}"}
    }),
    {
        "a.cz:1:6 Importing 'main' creates a cycle",
        "main.cz:1:37 The function to call isn't decided",
        "main.cz:1:37 note: no function matches, it could be declared as: proc new_function(arg1: i64)"
    }));

    // the type of a function with a syntax error isn't known, so there are no more errors about it
    CHECK(StringEq(check({{"main.cz", "func f(): #auto { let a = ; } func g(a: #auto): int { return a; } func main() { let a: int = f(); let b: int = g(1); }"}}),
    {
        "main.cz:1:27 Expected expression but found ';'",
        "main.cz:1:41 #auto can only be used for variables and return types"
    }));
}


TEST_CASE("checker variables with the same name as a const", "[checker]")
{
    const std::string message = " There is already a const named 'b'";
    const std::string note = "main.cz:1:7 note: declared here";
    const auto check_const = [](const std::string& code)
    {
        return check_errors("const b = 1; enum union U { A { x: int } }\n" + code);
    };

    // the type is from the variable, so there are no other errors
    CHECK(StringEq(check_const("func f(b: string): string { return b; } func main() {}"), {"main.cz:2:8" + message, note}));
    CHECK(StringEq(check_const("func main() { let b = true; if(b) { } }"), {"main.cz:2:19" + message, note}));
    CHECK(StringEq(check_const("func main() { const b = 2; }"), {"main.cz:2:21" + message, note}));
    CHECK(StringEq(check_const("func f(u: U): int { switch(u) { case A(b): return b.x; } } func main() {}"), {"main.cz:2:40" + message, note}));
    CHECK(StringEq(check_const("func main() { use () { } with (export b = 1;); }"), {"main.cz:2:39" + message, note}));

    // fields are fine
    CHECK(StringEq(check_const("struct S { b: int; } func main() { let s = S{b: b}; }"), {}));

    // imported
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import b; func main() { let b = 2; }"},
        {"a.cz", "export const b = 1; const c = 1; func f() { let d = c; }"}
    }).errors, {"main.cz:1:36" + message, "main.cz:1:15 note: declared here"}));
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import b; func main() { let c = b; }"},
        {"a.cz", "export const b = 1; const c = 1;"}
    }).errors, {}));
}


TEST_CASE("checker aliases", "[checker]")
{
    CHECK(StringEq(check_errors
    (
        "alias B = A; alias A = int; alias P = struct { x: B; }; alias U = V; alias C = U.C; enum union V { C { p: P } }\n"
        "struct E #extend P { y: A; } const k: A = 1; func f(a: A, _ p: P): B { return a + p.x; }\n"
        "func main() { var a: B = 1; let b = 10; a = b; let i: int = a; let p = P{x: a}; let u: U = U.C{p: p}; let c: C = V.C{p: p};\n"
        "switch(u) { case C: let j: int = f(1, u.p) + k + i + c.p.x; break; } let e = E{...p, y: 2}; let q: P = e.P; alias L = int; let l: L = a; }"
    ), {}));

    CHECK(StringEq(check_errors("alias A = B; alias B = A; alias C = C; type D = struct { d: D; }; alias int = f32; func main() { let a: A = 1; }"),
    {
        "main.cz:1:73 'int' is a built in type",
        "main.cz:1:24 'A' is declared as itself",
        "main.cz:1:37 'C' is declared as itself",
        "main.cz:1:61 'D' is declared as itself"
    }));
    CHECK(StringEq(check_errors("alias A = Missing; alias B = A.C; struct S {} alias T = S; enum union U { T, S } func main() { let a: A = 1; let b = B{x: 1}; let t = T.S{}; }"),
    {
        "main.cz:1:75 'T' isn't a struct, variants need the real name of the struct",
        "main.cz:1:11 There is no type named 'Missing'",
        "main.cz:1:135 There is no union named 'T'"
    }));
}


TEST_CASE("checker strong typedefs", "[checker]")
{
    const auto check_strong = [](const std::string& body)
    {
        return check_errors
        (
            "type MyInt = int; type Other = int; type Sub = MyInt; type Name = string; type Flag = bool; type Small = i32; type Pos = Point; type S2 = Shape;\n"
            "struct Point { x: int; } enum union Shape { Point, Circle { r: MyInt } } func f(a: MyInt): MyInt { return a + 1; } proc inc(mut a: MyInt, _ b: Pos, _ c: Point) { a += b.x #as MyInt; }\n"
            "proc main() { var a: MyInt = 42; var b = 10; var p = Pos{x: 1}; var name: Name = \"a\" + \"b\"; let flag: Flag = true; let small: Small = -3; var s: S2 = Point{x: 1};\n" + body + "\n}"
        );
    };

    // the example from the idea
    CHECK(StringEq(check_strong("let c = a; a = c; a = b #as MyInt; b = a #as int; b = a #as #base;"), {}));
    CHECK(StringEq(check_strong("a = b; b = a;"),
    {
        "main.cz:4:5 Expected MyInt but found i64",
        "main.cz:4:5 note: add #as MyInt to convert it",
        "main.cz:4:12 Expected i64 but found MyInt",
        "main.cz:4:12 note: add #as i64 to convert it"
    }));

    // operators keep the type, and literals can be used as any type
    CHECK(StringEq(check_strong("a = f(a * 2 - -1) % 3; a += 1; name = \"x\" + name + \"y\"; if(1 < a && \"a\" == name && true != flag && small == 1) {} let i: i32 = small #as #base;"), {}));
    CHECK(StringEq(check_strong("let c = a + b;"), {"main.cz:4:11 '+' needs the same type on both sides, but found MyInt and i64"}));
    CHECK(StringEq(check_strong("if(flag) {} if(flag #as bool) {}"), {"main.cz:4:4 Expected bool but found Flag", "main.cz:4:4 note: add #as bool to convert it"}));

    // between types
    CHECK(StringEq(check_strong("let o: Other = a #as Other; let u: Sub = 1; a = u #as #base; b = u #as #base #as #base; b = u #as int; let n = 1 #as Small;"), {}));
    CHECK(StringEq(check_strong("b = b #as #base; let c = small #as MyInt; let d = name #as Flag; let e = 1.5 #as int;"),
    {
        "main.cz:4:11 i64 has no base, only types declared with 'type' have one",
        "main.cz:4:26 Can't use Small as MyInt, #as needs types that are declared from the same type",
        "main.cz:4:26 note: the functions in the convert module can change the value to another type of number",
        "main.cz:4:51 Can't use Name as Flag, #as needs types that are declared from the same type",
        "main.cz:4:74 Can't use f32 as i64, #as needs types that are declared from the same type",
        "main.cz:4:74 note: the functions in the convert module can change the value to another type of number"
    }));

    // structs and unions
    CHECK(StringEq(check_strong("p.x = 2; p = Pos{...p, x: 3}; let q: Point = p #as Point; s = S2.Circle{r: 1}; s = q; s = p #as Point; let t = q #as Shape; s = t #as S2; switch(s) { case Point: b = s.x; break; case Circle: a = s.r; break; }"), {}));
    CHECK(StringEq(check_strong("p = Point{x: 1}; s = p; let t: Shape = s;"),
    {
        "main.cz:4:5 Expected Pos but found Point",
        "main.cz:4:5 note: add #as Pos to convert it",
        "main.cz:4:22 Expected S2 but found Pos",
        "main.cz:4:40 Expected Shape but found S2",
        "main.cz:4:40 note: add #as Shape to convert it"
    }));

    // mut needs a variable of the same type
    CHECK(StringEq(check_strong("inc(mut a, p, p #as Point);"), {}));
    CHECK(StringEq(check_strong("inc(mut b, p, Point{x: 1}); inc(mut b #as MyInt, p, Point{x: 1});"),
        {"main.cz:4:9 Expected MyInt but found i64", "main.cz:4:37 Can't modify this, it isn't a var"}));
    CHECK(StringEq(check_errors("struct A { x: string; } type B = A; proc f(mut a: A, _ b: B) { a.x = b.x; } proc main() { var a = A{x: \"\"}; f(mut a, (a #as B)); }"),
        {"main.cz:1:118 'a' is used by more than one argument, and one of them is mut"}));

    // consts, functions and modules
    CHECK(StringEq(check_errors("type A = int; const a: A = 1; const b = a #as int; func f(): #auto { type L = A; let l: L = 2; return l #as #base; } func main() { let c: A = f(); }"), {}));
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import A, make; type B = A; func main(): int { let a: A = make(); let b: B = a #as B; return b #as int; }"},
        {"a.cz", "export type A = int; export func make(): A { return 1; }"}
    }).errors, {}));

    // extend
    CHECK(StringEq(check_errors("struct A { x: int; } type B = A; struct C #extend B { y: int; } func f(b: B): int { return b.x; } func main() { let c = C{...A{x: 1}, y: 2}; f(c.B); f(c); }"),
    {
        "main.cz:1:152 Expected B but found C",
        "main.cz:1:152 note: C extends B, add .B after the value to use only that part"
    }));

    // unused
    CHECK(StringEq(check_files({{"main.cz", "type A = int; alias B = int; [unused] type C = int; func main() { alias D = int; }"}}).warnings,
    {
        "main.cz:1:6 The type 'A' is never used",
        "main.cz:1:21 The alias 'B' is never used",
        "main.cz:1:73 The alias 'D' is never used"
    }));
}


TEST_CASE("checker extend", "[checker]")
{
    const auto check_extend = [](const std::string& body)
    {
        return check_errors
        (
            "struct A { x: int; } struct B #extend A { y: int; } struct C #extend B { z: A; } struct Other {} proc inc(mut a: A, _ b: int, _ c: A) { a.x += b + c.x; }\n"
            "proc main() { let a = A{x: 1}; var b = B{...a, y: 2}; var c = C{...b, z: a};\n" + body + "\n}"
        );
    };

    CHECK(StringEq(check_extend("b.x = b.y + c.x + c.A.x + c.B.A.x; b.A = a; c.B = b; b = B{x: 1, y: 2}; b = c.B; let d: A = c.A; inc(mut b.A, b.y, c.A);"), {}));
    CHECK(StringEq(check_extend("c = C{...a, y: 1, z: a}; c = C{x: 1, y: 1, z: a}; c = C{...c}; c = C{...c, x: 3, z: A{...c.A}}; c = C{...b, x: 1, z: a};"), {}));
    CHECK(StringEq(check_errors("struct A { x: int; } const a = A{x: 1}; const b = A{...a}; func main() { let s: struct { x: int; y: int; } = {x: 1, y: 2}; let t: #auto = s; var u = s; u = {...t, x: 2}; }"), {}));

    // values
    CHECK(StringEq(check_extend("c = C{...a}; c = C{y: 1};"),
    {
        "main.cz:3:5 The field 'y' needs a value",
        "main.cz:3:5 The field 'z' needs a value",
        "main.cz:3:18 The field 'x' needs a value",
        "main.cz:3:18 The field 'z' needs a value"
    }));
    CHECK(StringEq(check_extend("b = B{...c, y: 1}; b = B{...1, y: 1}; b = B{...d, y: 1}; b = B{...Other{}, y: 1};"),
    {
        "main.cz:3:10 Can't copy the fields, C isn't the same as B or something it extends",
        "main.cz:3:29 Can't copy the fields, i64 isn't the same as B or something it extends",
        "main.cz:3:48 There is no variable named 'd'",
        "main.cz:3:67 Can't copy the fields, Other isn't the same as B or something it extends"
    }));
    CHECK(StringEq(check_extend("b = B{A: a, x: 1, y: 2};"), {"main.cz:3:7 'A' is extended, start with ...value to copy all fields from it"}));
    CHECK(StringEq(check_errors("struct A { x: int; } func f(): A { return A{x: 1}; } const a = A{...f()}; func main() { let b = a; f(); }"),
        {"main.cz:1:69 There is no function named 'f'", "main.cz:1:69 A const can't call functions"}));

    // it isn't the same type
    CHECK(StringEq(check_extend("let d: A = c; inc(mut b, 1, a);"),
    {
        "main.cz:3:12 Expected A but found C",
        "main.cz:3:12 note: C extends A, add .A after the value to use only that part",
        "main.cz:3:23 Expected A but found B",
        "main.cz:3:23 note: B extends A, add .A after the value to use only that part"
    }));

    // a field is a part of the extended struct
    CHECK(StringEq(check_extend("inc(mut c.A, 1, c.B.A); inc(mut c.A, 1, c.z);"),
        {"main.cz:3:17 'c' is used by more than one argument, and one of them is mut"}));
    CHECK(StringEq(check_errors("struct A { s: string; } struct B #extend A {} proc f(mut a: A, _ s: string) { a.s = s; } func main() { var b = B{s: \"\"}; f(mut b.A, b.s); }"),
        {"main.cz:1:133 'b' is used by more than one argument, and one of them is mut"}));

    // declarations
    CHECK(StringEq(check_errors("struct A { x: int; } struct B #extend A { } struct C #extend B { x: int; A: int; B: int; } func main() { let c = C{x: 1}; }"),
    {
        "main.cz:1:82 There is already a field named 'B'",
        "main.cz:1:66 There is already a field named 'x' in the extended 'B'",
        "main.cz:1:12 note: declared here",
        "main.cz:1:74 There is already a field named 'A' in the extended 'B'",
        "main.cz:1:39 note: declared here",
        "main.cz:1:114 The field 'A' needs a value"
    }));
    CHECK(StringEq(check_errors("enum union U { V { x: int } } struct A #extend U {} struct B #extend int {} struct C #extend U.V {} func main() { let c = C{x: 1}; let v = c.V.x + c.x; }"),
    {
        "main.cz:1:48 Only structs can be extended, but U isn't a struct",
        "main.cz:1:70 Only structs can be extended, but i64 isn't a struct"
    }));
    CHECK(StringEq(check_errors("struct A #extend B {} struct B #extend A {} struct C #extend C {} func main() {}"),
        {"main.cz:1:30 'B' contains itself", "main.cz:1:52 'C' contains itself"}));

    // only one error if it isn't known what is extended
    CHECK(StringEq(check_errors("struct A #extend B { x: int; } func main() { let a = A{x: 1, y: 2}; let b = A{...a}; let c = a.z + 1; }"),
        {"main.cz:1:18 There is no type named 'B'"}));

    // structs in functions and other modules
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import B, get; func main() { struct D #extend C { d: int; } struct C #extend B { c: int; } let d = D{...get(), c: 1, d: 2}; let x: int = d.x + d.A.x + d.C.c; }"},
        {"a.cz", "export struct A { x: int; } export struct B #extend A { y: int; } export func get(): B { return B{x: 1, y: 2}; }"}
    }).errors, {}));
}


TEST_CASE("checker use sections", "[checker]")
{
    const auto check_use = [](const std::string& body)
    {
        return check_errors
        (
            "const k = 1; func same(a: int): int { return a; } proc inc(mut a: int) { a += 1; }\n"
            "func f(p: int): int { var v = 1; let l = 2; const c = 3;\n" + body + "\nreturn v + l + c + p; } func main() {}"
        );
    };

    CHECK(StringEq(check_use("use (mut v, l, p, c) { v = l + p + c; inc(mut v); if(v == k) return same(v); let x = 1; } with (export x = ...; export y: i64 = x + v;); v = x + y;"), {}));
    CHECK(StringEq(check_use("use (mut v) { use (mut v) { v = 1; } with (export a = v;); } use () {} with (export a = 1; export b: struct { x: int; } = {x: 1};); v = b.x + a;"), {}));

    // variables that aren't listed
    CHECK(StringEq(check_use("use (l) { v = l; }"),
        {"main.cz:3:11 'v' can't be used here, add it to the variables after use", "main.cz:2:27 note: declared here"}));
    CHECK(StringEq(check_use("use () { } with (export x = v;); v = x;"),
        {"main.cz:3:29 'v' can't be used here, add it to the variables after use", "main.cz:2:27 note: declared here"}));
    CHECK(StringEq(check_use("use (v) { use (l, v) {} }"),
        {"main.cz:3:16 'l' can't be used here, add it to the variables after use", "main.cz:2:38 note: declared here"}));
    CHECK(StringEq(check_use("use () { let v = 1; }"),
        {"main.cz:3:14 There is already a variable named 'v'", "main.cz:2:27 note: declared here"}));

    // listing
    CHECK(StringEq(check_use("use (a, v, v, k, same) { }"),
    {
        "main.cz:3:6 There is no variable named 'a'",
        "main.cz:3:12 'v' is already listed",
        "main.cz:3:15 'k' isn't a variable in this function, so it can be used without listing it",
        "main.cz:3:18 'same' isn't a variable in this function, so it can be used without listing it"
    }));

    // mutability
    CHECK(StringEq(check_use("use (v) { v = 1; use (mut v) {} }"),
    {
        "main.cz:3:11 Can't change 'v', it isn't marked with mut after use",
        "main.cz:3:27 Can't modify 'v', it isn't marked with mut after use"
    }));
    CHECK(StringEq(check_use("use (mut l, mut p, mut c) { l = 1; }"),
    {
        "main.cz:3:10 Can't modify 'l', it is declared with let",
        "main.cz:3:17 Can't modify 'p', the parameter isn't marked with mut",
        "main.cz:3:24 Can't modify 'c', it is declared with const"
    }));

    // exports
    CHECK(StringEq(check_use("use () { let x = 1; } v = x;"), {"main.cz:3:27 There is no variable named 'x'"}));
    CHECK(StringEq(check_use("use () { } with (export x = ...;);"), {"main.cz:3:29 There is no variable named 'x'"}));
    CHECK(StringEq(check_use("use () { } with (export v = 1; export x: bool = 1; export y = 1; export y = 2;); y = 3;"),
    {
        "main.cz:3:49 Expected bool but found i64",
        "main.cz:3:25 There is already a variable named 'v'",
        "main.cz:2:27 note: declared here",
        "main.cz:3:73 There is already a variable named 'y'",
        "main.cz:3:59 note: declared here",
        "main.cz:3:82 Can't change 'y', it is declared with let"
    }));

    // returns are from the function
    CHECK(StringEq(check_errors("func f(a: int): int { use (a) { return a; } } func main() {}"), {}));
    CHECK(StringEq(check_errors("func f(a: int): int { use (a) { if(a == 1) return a; } } func main() {}"),
        {"main.cz:1:6 'f' doesn't always return a value"}));
    CHECK(StringEq(check_errors("func main() { use () { return 1; } }"), {"main.cz:1:31 'main' has no return type, so it can't return a value"}));

    // a function that is checked in the middle of a section has nothing hidden
    CHECK(StringEq(check_errors("func main() { let a = 1; use (a) { let b: int = f(a); } } func f(a: int): #auto { let b = a; return b; }"), {}));

    // unused
    CHECK(StringEq(check_files({{"main.cz",
        "func main() { var a = 1; var b = 1; let c = 1;\nuse (a, mut b, c, [unused] c2) { b = 1; use (c) {} let d = 1; } with (export e = 1; [unused] export f = a;); }"}}).errors,
        {"main.cz:2:28 There is no variable named 'c2'"}));
    CHECK(StringEq(check_files({{"main.cz",
        "func main() { var a = 1; var b = 1; let c = 1;\nuse (a, mut b, c) { b = 1; use (c) {} let d = 1; } with (export e = 1; [unused] export f = 1;); if(a + c == 1) return; }"}}).warnings,
    {
        "main.cz:1:30 error: The variable 'b' is assigned but never read",
        "main.cz:2:6 error: The variable 'a' in the use section is never used",
        "main.cz:2:33 error: The variable 'c' in the use section is never used",
        "main.cz:2:43 error: The variable 'd' is never used",
        "main.cz:2:65 error: The variable 'e' is never used"
    }));
}


TEST_CASE("checker auto return types", "[checker]")
{
    // the functions can be in any order
    CHECK(StringEq(check_errors
    (
        "func main() { var a = g(1); a = f(2); a.x = same(true); let b: string = 1 |> text($); nothing(); }\n"
        "func g(p: int): #auto { if(p == 1) return f(p); return {x: 1}; }\n"
        "func f(p: int): struct { x: i32; } { let q = p; if(q == 1) return {x: 2}; return {x: 1}; }\n"
        "func same(b: bool): #auto { let r: i32 = 1; if(b) return r; return 2; }\n"
        "func text(p: int): #auto { if(p == 1) return \"\"; return p |> text($); }\n"
        "func nothing(): #auto { return; }"
    ), {}));

    // the type can be from a variable or a parameter
    CHECK(StringEq(check_errors
    (
        "func f(p: struct { x: int; }): #auto { return p; }\n"
        "func g(): #auto { let a: struct { y: int; } = {y: 1}; return a; }\n"
        "func main() { let a: int = f({x: 1}).x + g().y; }"
    ), {}));

    // all returns need to match
    CHECK(StringEq(check_errors("func f(b: bool): #auto { if(b) return 1; return \"\"; } func main() { f(true); }"),
    {
        "main.cz:1:49 All returns in 'f' need the same type, expected i64 but found string",
        "main.cz:1:39 note: the type is from this return"
    }));
    CHECK(StringEq(check_errors("func f(b: bool): #auto { if(b) return; return 1; } func main() { f(true); }"),
    {
        "main.cz:1:47 All returns in 'f' need the same type, expected nothing but found i64",
        "main.cz:1:32 note: the type is from this return"
    }));
    CHECK(StringEq(check_errors("struct A {} enum union U { A } func f(u: U): #auto { if(true) return u; return A{}; } func main() { f(A{}); }"),
    {
        "main.cz:1:80 All returns in 'f' need the same type, expected U but found A",
        "main.cz:1:70 note: the type is from this return"
    }));
    CHECK(StringEq(check_errors("func f(b: bool): #auto { if(b) return 1; } func main() { f(true); }"),
        {"main.cz:1:6 'f' doesn't always return a value"}));

    // the result has the type
    CHECK(StringEq(check_errors("func main() { let a: string = f(); } func f(): #auto { return 1; }"),
        {"main.cz:1:31 Expected string but found i64"}));

    // recursion, without a known type
    const std::string error = "depends on this call, write the type instead of #auto";
    CHECK(StringEq(check_errors("func f(): #auto { return f(); } func main() { f(); }"),
        {"main.cz:1:26 The return type of 'f' " + error}));
    CHECK(StringEq(check_errors("func f(): #auto { return g(); } func g(): #auto { return f(); } func main() { f(); }"),
        {"main.cz:1:58 The return type of 'f' " + error}));

    // errors are only reported once, also when the function is called before it is declared
    CHECK(StringEq(check_errors("func main() { let a: int = f(); f(); } func f(): #auto { return x; }"),
        {"main.cz:1:65 There is no variable named 'x'"}));
    // the pipeline and variables in the caller aren't used
    CHECK(StringEq(check_errors("func main() { let a = 1; a |> f($); } func f(p: int): #auto { return a + $ + p; }"),
    {
        "main.cz:1:70 There is no variable named 'a'",
        "main.cz:1:74 $ can only be used on the right side of |> and in a #case"
    }));

    CHECK(StringEq(check_errors("[cpp(code: \"\")] func f(): #auto; func main() { f(); }"),
        {"main.cz:1:27 'f' has no body, so it can't return #auto"}));
    CHECK(StringEq(check_errors("func main(): #auto { return \"\"; }"), {"main.cz:1:6 'main' can only return i32, i64 or nothing"}));
}


TEST_CASE("checker unions", "[checker]")
{
    CHECK(StringEq(check_shapes("let a = s(); switch(a) { case P: break; case P: break; case X: break; case C: break; }"),
    {
        "main.cz:3:46 There is already a case for 'P'",
        "main.cz:3:61 There is no variant named 'X' in 'S'",
        "main.cz:3:14 The switch has no case for 'E'"
    }));
    CHECK(StringEq(check_shapes("switch(1) {}"), {"main.cz:3:1 A switch over i64 needs a default, since there could be other values"}));

    // the value only needs a name if it is used
    CHECK(StringEq(check_files({{"main.cz", shapes + "func main() { switch(s()) { case P: break; case C(a): let b = a; main(); break; case E: break; } }"}}).warnings,
        {"main.cz:2:59 error: The variable 'b' is never used"}));
    CHECK(StringEq(check_errors(shapes + "struct H { s: S; } func main() { let h = H{s: s()}; switch(h.s) { case P: let x = h.s.x; break; case C: break; case E: break; } }"),
        {}));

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
        "[cpp(code: \"\")] func native(); proc inc(mut a: int) { native(); a += 1; } func main() { var a = 1; inc(mut a); }"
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
    CHECK(StringEq(check_function("[cpp(a: 1, code: '')] func f();"), {"main.cz:2:6 Unknown argument 'a', cpp has include, code, name and pure"}));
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
        "main.cz:2:16 error: The parameter 's' is never used",
        "main.cz:3:9 error: The parameter 'a' is never used"
    }));

    // a function that only is used by itself
    CHECK(StringEq(check_warnings("func a() { a(); } func main() {}"), {"main.cz:1:6 The func 'a' is never used"}));

    // locals
    CHECK(StringEq(check_warnings("func main() {\nlet a = 1;\nvar b = 1; b = 2; b += 1;\nvar c = 1; c = c + 1;\n[unused] let d = 1;\n}"),
        {"main.cz:2:5 error: The variable 'a' is never used", "main.cz:3:5 error: The variable 'b' is assigned but never read"}));

    // parameters
    CHECK(StringEq(check_warnings
    (
        "func a(b: int, [unused] _ c: int) {}\n"
        "proc d(mut e: int) { e = 1; }\n"
        "[cpp(code: \"\")] func f(g: int);\n"
        "func main() { var x = 1; d(mut x); a(1, 2); f(1); }"
    ), {"main.cz:1:8 error: The parameter 'b' is never used"}));

    // cases
    CHECK(StringEq(check_warnings
    (
        "enum union A { B { b: int }, C {}, D { d: int } }\n"
        "func f(): A { return A.C{}; }\n"
        "func main() { switch(f()) {\n"
        "case B(b): break;\n"
        "case C([unused] c): break;\n"
        "case D(d): [unused] let e = d.d; break;\n"
        "}\n"
        "var g = f(); switch(g) { case B: g.b = 1; break; case C: break; case D: break; } }"
    ), {"main.cz:4:8 error: The variable 'b' is never used"}));

    // errors hide the warnings
    CHECK(StringEq(check_files({{"main.cz", "func main() { let a = 1; b(); }"}}).warnings, {}));
}


TEST_CASE("checker ignored", "[checker]")
{
    const auto check_ignored = [](const std::string& body)
    {
        return check_files
        ({{
            "main.cz",
            "enum union U { A {}, B { x: int } } func f(_: int, _: string, _ c: int): int { return c; } proc nothing() {} proc inc(mut _: int) {}\n"
            "proc main() {\n" + body + "\n}"
        }}, {}, cz::AllowedErrors::all);
    };

    const auto ok = check_ignored("_ = f(1, \"\", 2); _ = 1 |> f($, \"\", $); let u: U = U.A{}; switch(u) { case A(_): break; case B(_): break; } var a = 1; inc(mut a); _ = 1; nothing();");
    CHECK(StringEq(ok.errors, {}));
    CHECK(StringEq(ok.warnings, {}));

    CHECK(StringEq(check_ignored("_ = nothing();").errors, {"main.cz:3:5 This doesn't return a value, so there is nothing to ignore"}));
    CHECK(StringEq(check_ignored("let a = _; _ += 1; _.x = 1; _(); inc(mut _); use (_) {}").errors,
    {
        "main.cz:3:9 '_' is ignored, so it has no value",
        "main.cz:3:12 '_' is ignored, so it has no value",
        "main.cz:3:20 '_' is ignored, so it has no value",
        "main.cz:3:29 '_' is ignored, so it has no value",
        "main.cz:3:42 '_' is ignored, so it has no value",
        "main.cz:3:51 '_' is ignored, so it has no value"
    }));
    CHECK(StringEq(check_ignored("let _ = 1; var _ = 2;").errors,
    {
        "main.cz:3:5 A variable can't be named '_', write _ = value; to ignore a value",
        "main.cz:3:16 A variable can't be named '_', write _ = value; to ignore a value"
    }));

    const std::string name = " '_' can't be used as a name here, it is only for things that are ignored";
    CHECK(StringEq(check_errors("func _() {} func main() {}"), {"main.cz:1:6" + name}));
    CHECK(StringEq(check_errors("struct S { _: int; } func main() {}"), {"main.cz:1:12" + name}));

    // unused variables are errors, unlike other unused things
    const auto unused = check_files({{"main.cz", "func f(a: int) {} func main() { let b = 1; f(1); }"}});
    CHECK(unused.checked.errors == 2);
    CHECK(StringEq(unused.warnings, {"main.cz:1:8 error: The parameter 'a' is never used", "main.cz:1:37 error: The variable 'b' is never used"}));
    CHECK(check_files({{"main.cz", "func f() {} func main() {}"}}).checked.errors == 0);
}


TEST_CASE("checker unused attribute errors", "[checker]")
{
    CHECK(StringEq(check_body("[unused(a: 1)] let a = 1;"), {"main.cz:2:9 unused has no arguments"}));
    CHECK(StringEq(check_body("[cpp(code: '')] let a = 1;"), {"main.cz:2:2 cpp can only be used on functions, and on a #array or #dictionary"}));
    CHECK(StringEq(check_errors("[a] struct A {} func main([b] c: int) {}"),
        {"main.cz:1:2 Unknown attribute 'a'", "main.cz:1:28 Unknown attribute 'b'", "main.cz:1:22 'main' can't have parameters"}));
}


TEST_CASE("checker pipeline", "[checker]")
{
    const auto check_pipeline = [](const std::string& body)
    {
        return check_errors(shapes + "proc nothing() {} proc inc(mut a: int) { a += 1; } func add(a: int, _ b: int): int { return a + b; }\nproc main() {\n" + body + "\n}");
    };

    // the type is from the left side, and a struct can still be converted to a union
    CHECK(StringEq(check_pipeline("let a: int = 1 |> add($, $) |> $ * 2; let b: S = 1 |> P{x: $, y: $}; add(1, 2) |> add($, 1); const c = 1 |> $ + 1;"), {}));

    // the inner $ is from the inner pipeline, except for on its left side
    CHECK(StringEq(check_pipeline("let a: int = true |> add(1 |> $ + 1, $ |> (!$ |> 2 |> $));"),
        {"main.cz:4:50 The right side of |> needs to use the value, write $ where it should be"}));
    CHECK(StringEq(check_pipeline("let a: int = P{x: 1, y: 2} |> add($.x |> $ + 1, $.y);"), {}));

    CHECK(StringEq(check_pipeline("let a = $;"), {"main.cz:4:9 $ can only be used on the right side of |> and in a #case"}));
    CHECK(StringEq(check_pipeline("let a = $ |> add($, 1);"), {"main.cz:4:9 $ can only be used on the right side of |> and in a #case"}));
    CHECK(StringEq(check_pipeline("let a: int = 1 |> add(2) |> add(3) |> add(4, $); let b = P{x: 1, y: 2} |> add($.x, 1); const c = 1 |> $ + 1;"), {}));
    CHECK(StringEq(check_pipeline("let a = 1 |> add(1, 2); let b = 1 |> add(1) + 1; let c = 1 |> (add(1, 2)); let d = 1 |> add([](x: int) => $);"), {"main.cz:4:14 'add' needs 2 argument(s) but got 3", "main.cz:4:14 note: the value before |> is the first argument, write $ to use it somewhere else", "main.cz:4:38 'add' needs 2 argument(s) but got 1", "main.cz:4:38 The right side of |> needs to use the value, write $ where it should be", "main.cz:4:63 The right side of |> needs to use the value, write $ where it should be", "main.cz:4:107 $ can only be used on the right side of |> and in a #case"}));
    CHECK(StringEq(check_pipeline("nothing() |> add($, 1);"), {"main.cz:4:1 This doesn't return a value"}));
    CHECK(StringEq(check_pipeline("1 |> $ + 1;"), {"main.cz:4:1 This does nothing, only calls can be used as statements"}));
    CHECK(StringEq(check_pipeline("true |> add($, 1);"), {"main.cz:4:13 Expected i64 but found bool"}));
    CHECK(StringEq(check_pipeline("let a = 1; 2 |> a;"), {"main.cz:4:17 'a' isn't a function"}));
    CHECK(StringEq(check_pipeline("var a = 1; a |> inc(mut $);"), {"main.cz:4:25 Can't modify this, it isn't a var"}));

    // purity is also checked in pipelines
    CHECK(StringEq(check_errors("from io import print; func main() { \"\" |> print; }"),
        {"main.cz:1:43 func 'main' can't call proc 'print', since it affects more than its arguments"}));
}


TEST_CASE("checker functions in structs", "[checker]")
{
    const std::string foo =
        "struct Foo { x: int; y: int; "
        "func sum(): int { return this.x + this.y; } "
        "func add(a: int): int { return this.sum() + a; } "
        "proc mut move(by: int) { this.x += by; } "
        "proc mut copy(o: Foo) { this.x = o.x; } "
        "func twice(): #auto { return this.add(this.sum()); } }\n";
    const auto check_foo = [&](const std::string& body)
    {
        return check_errors(foo + "struct Bar #extend Foo { z: int; func all(): int { return this.sum() + this.z; } } type Strong = Foo; func make(): Foo { return Foo{x: 1, y: 2}; }\nfunc main() {\n" + body + "\n}");
    };

    CHECK(StringEq(check_foo("var a = make(); a.move(42); let b: int = a.add(1) + a.twice(); make().sum(); a |> $.add(1); a.copy(make());"), {}));
    CHECK(StringEq(check_foo("var a = Bar{x: 1, y: 2, z: 3}; a.move(1); a.Foo.move(1); a.all(); let s = make() #as Strong; s.sum();"), {}));

    // this is a argument
    CHECK(StringEq(check_foo("let a = make(); a.move(1);"), {"main.cz:4:17 Can't modify 'a', it is declared with let"}));
    CHECK(StringEq(check_foo("make().move(1);"), {"main.cz:4:1 Can't modify this, it isn't a var"}));
    CHECK(StringEq(check_foo("var a = make(); a.copy(a);"), {"main.cz:4:24 'a' is used by more than one argument, and one of them is mut"}));
    CHECK(StringEq(check_foo("var a = Bar{x: 1, y: 2, z: 3}; a.copy(a.Foo);"), {"main.cz:4:39 'a' is used by more than one argument, and one of them is mut"}));
    CHECK(StringEq(check_foo("make().add(); make().add(true);"),
        {"main.cz:4:1 'add' needs 1 argument(s) but got 0", "main.cz:4:26 Expected i64 but found bool"}));

    CHECK(StringEq(check_foo("make().foo(); make().x(); let a = make().sum; 1.foo(); sum(make());"),
    {
        "main.cz:4:8 There is no function named 'foo' in Foo",
        "main.cz:4:22 'x' isn't a function",
        "main.cz:4:42 'sum' is a function, add () after it to call it",
        "main.cz:4:49 There is no function named 'foo' in i64",
        "main.cz:4:56 There is no function named 'sum'"
    }));

    // using this
    CHECK(StringEq(check_errors("struct A { x: int; func f() { this.x = 1; x; f(); } func mut g() {} } func main() { this; }"),
    {
        "main.cz:1:62 A func can't modify its arguments, make 'g' a proc to use mut",
        "main.cz:1:31 Can't change 'this', only a proc with mut before its name can do that",
        "main.cz:1:43 There is no variable named 'x', write this.x to use the field",
        "main.cz:1:43 This does nothing, only calls can be used as statements",
        "main.cz:1:46 There is no function named 'f', write this.f() to call the one in the struct",
        "main.cz:1:85 'this' can only be used in functions that are declared in a struct",
        "main.cz:1:85 This does nothing, only calls can be used as statements"
    }));
    CHECK(StringEq(check_errors("func f(this: int) {} func main() {}"),
        {"main.cz:1:8 'this' can't be used as a name, it is the struct that a function is called on"}));

    // names
    CHECK(StringEq(check_errors("struct A { x: int; func x() {} func f() {} func f() {} func g() {} } struct B #extend A { f: int; func g() {} } func f() {} func main() {}"),
    {
        "main.cz:1:49 'f()' is already declared in 'A'",
        "main.cz:1:37 note: declared here",
        "main.cz:1:25 There is already a field named 'x' in 'A'",
        "main.cz:1:12 note: declared here",
        "main.cz:1:104 'g()' is already declared in the extended 'A'",
        "main.cz:1:61 note: declared here",
        "main.cz:1:91 There is already a function named 'f' in the extended 'A'",
        "main.cz:1:37 note: declared here"
    }));

    // purity
    CHECK(StringEq(check_errors("from io import print; struct A { proc p() { print(\"\"); } } func main() { A{}.p(); }"),
    {
        "main.cz:1:74 func 'main' can't call proc 'A.p', since it affects more than its arguments",
        "main.cz:1:39 note: 'A.p' calls 'print'"
    }));

    // local structs can use the other types in the function
    CHECK(StringEq(check_body("struct A { x: int; func f(b: B): #auto { return B{y: this.x + b.y}; } } struct B { y: int; } let b: B = A{x: 1}.f(B{y: 1});"), {}));
    CHECK(StringEq(check_errors("func f() { struct B {} } struct A { func f(b: B) {} } func main() {}"), {"main.cz:1:47 There is no type named 'B'"}));

    // unused, also when it is used from another module
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import make; struct B { func f(a: int) { this.f(a); } proc g() {} [unused] func h() {} } func main() { make().f(); B{}.g(); }"},
        {"a.cz", "struct A { func f() {} func g() {} } export struct C { func f() {} } export func make(): A { return A{}; }"}
    }).warnings,
    {
        "a.cz:1:29 The func 'A.g' is never used",
        "main.cz:1:37 The func 'B.f' is never used"
    }));
}


TEST_CASE("checker let fields", "[checker]")
{
    const auto check_let = [](const std::string& body)
    {
        return check_errors
        (
            "struct P { x: int; proc mut move() { this.x += 1; } } struct A { let id: int; var y: int; z: int; let p: P; proc mut set() { this.y = 1; } }"
            "struct B #extend A { b: int; } struct C { a: A; } enum union U { A, P } type S = A;"
            "proc inc(mut i: int) { i += 1; } proc use_a(mut a: A) { a.y += 1; } func make(): A { return A{id: 1, y: 2, z: 3, p: P{x: 1}}; }\n"
            "proc main() {\n" + body + "\n}"
        );
    };

    // everything else can change, and new values can be created
    CHECK(StringEq(check_let("var a = make(); a.y = 2; a.z += 1; inc(mut a.y); a.set(); use_a(mut a); let b = A{...a, id: 2}; var c = C{a: b}; c.a.y = a.id; var p = a.p; p.x = 1; p = a.p;"), {}));

    const auto let_error = [](int column, const std::string& action, const std::string& name, const std::string& declared)
    {
        return std::vector<std::string>
        {
            "main.cz:3:" + std::to_string(column) + " Can't " + action + " '" + name + "', it is a let field",
            "main.cz:1:" + declared + " note: declared here"
        };
    };
    CHECK(StringEq(check_let("var a = make(); a.id = 2;"), let_error(17, "change", "id", "70")));
    CHECK(StringEq(check_let("var a = make(); a.id += 2;"), let_error(17, "change", "id", "70")));
    CHECK(StringEq(check_let("var a = make(); inc(mut a.id);"), let_error(25, "modify", "id", "70")));
    // also what is in the field, and in extended structs
    CHECK(StringEq(check_let("var a = make(); a.p.x = 2;"), let_error(17, "change", "p", "103")));
    CHECK(StringEq(check_let("var a = make(); a.p.move();"), let_error(17, "modify", "p", "103")));
    CHECK(StringEq(check_let("var b = B{...make(), b: 1}; b.id = 1;"), let_error(29, "change", "id", "70")));
    CHECK(StringEq(check_let("var c = C{a: make()}; c.a.id = 1;"), let_error(23, "change", "id", "70")));
    // only one error
    CHECK(StringEq(check_let("let a = make(); a.id = 2;"), {"main.cz:3:17 Can't change 'a', it is declared with let"}));
    // a let field that is a struct can't be replaced
    CHECK(StringEq(check_let("var a = make(); a.p = P{x: 1};"), let_error(17, "change", "p", "103")));

    // the whole value can be replaced, even if there is a let field in it
    CHECK(StringEq(check_let("var a = make(); a = make(); a = A{...a, id: 2}; var c = C{a: a}; c.a = make(); c = C{a: a}; var u: U = a; u = P{x: 2}; u = make();"), {}));
}


TEST_CASE("checker generic types", "[checker]")
{
    const std::string generic =
        "struct Pair<A, B> { a: A; b: B; func swap(): Pair<B, A> { return Pair<B, A>{a: this.b, b: this.a}; }"
        " func nest(): Pair<Pair<A, B>, int> { return Pair<Pair<A, B>, int>{a: this, b: 1}; } func sum(): #auto { return this.a + this.b; }"
        " proc mut set(a: A) { this.a = a; } }"
        " enum union Maybe<T> { None {}, Some { value: T } }\n";
    const auto check_generic = [&](const std::string& body)
    {
        return check_errors(generic + "proc main() {\n" + body + "\n}");
    };

    CHECK(StringEq(check_generic("var p = Pair<int, string>{a: 1, b: \"\"}; let q: Pair<string, int> = p.swap(); p = q.swap(); p.set(3); let n: Pair<Pair<int, string>, int> = p.nest();"), {}));
    CHECK(StringEq(check_generic("let a: Maybe<int> = .Some{value: 1}; var b = Maybe<int>.None{} #as Maybe<int>; b = a; switch(a) { case None: break; case Some: let c: int = a.value; break; }"), {}));
    CHECK(StringEq(check_generic("let a: int = Pair<int, int>{a: 1, b: 2}.sum(); struct L { x: int; } let b = Maybe<L>.Some{value: L{x: 1}};"), {}));
    CHECK(StringEq(check_errors("struct A<T> { x: T; } struct B<T> #extend A<T> { y: A<T>; } alias I = B<int>; type S = I; const i = I{x: 1, y: A<int>{x: 2}}; func main() { let s = i #as S; let x: int = s.A.x + s.y.x; }"), {}));

    // different arguments are different types
    CHECK(StringEq(check_generic("let a: Maybe<int> = Maybe<string>.Some{value: \"\"};"), {"main.cz:3:21 Expected Maybe<i64> but found Maybe<string>.Some"}));

    // arguments
    CHECK(StringEq(check_generic("let a: Pair = 1; let b: Pair<int> = 1; let c: int<int> = 1; let d: X<int> = 1; let e: Pair<X, int> = 1;"),
    {
        "main.cz:3:8 'Pair' needs 2 type argument(s) but got 0",
        "main.cz:3:25 'Pair' needs 2 type argument(s) but got 1",
        "main.cz:3:47 Type arguments can only be used with generic types, not 'int'",
        "main.cz:3:68 There is no generic type named 'X'",
        "main.cz:3:92 There is no type named 'X'"
    }));

    // functions only need to work for the types they are used with
    CHECK(StringEq(check_generic("let a = Pair<int, bool>{a: 1, b: true}; let b = a.a;"), {}));
    CHECK(StringEq(check_generic("let a = Pair<int, bool>{a: 1, b: true}.sum();"),
    {
        "main.cz:1:220 '+' needs the same type on both sides, but found i64 and bool",
        "main.cz:3:9 note: in 'Pair<i64, bool>' that is used here"
    }));

    // the same error isn't repeated for each type
    CHECK(StringEq(check_errors("struct A<T> { x: Unknown; func f() { missing(); } }\nfunc main() { A<int>{x: 1}.f(); A<string>{x: 1}.f(); }"),
    {
        "main.cz:1:18 There is no type named 'Unknown'",
        "main.cz:2:15 note: in 'A<i64>' that is used here",
        "main.cz:1:38 There is no function named 'missing'",
        "main.cz:2:15 note: in 'A<i64>' that is used here"
    }));

    // names
    CHECK(StringEq(check_errors("struct A<T, T, B, int> {} struct B {} enum union C { A } struct D<T> { func f() {} func f() {} f: T; } func main() { let d = D<int>{f: 1}; }"),
    {
        "main.cz:1:13 'T' is already declared",
        "main.cz:1:10 note: declared here",
        "main.cz:1:16 'B' is already declared",
        "main.cz:1:34 note: declared here",
        "main.cz:1:19 'int' is a built in type",
        "main.cz:1:54 'A' is generic, so it can't be used as a variant",
        "main.cz:1:89 'f()' is already declared in 'D'",
        "main.cz:1:126 note: in 'D<i64>' that is used here",
        "main.cz:1:77 note: declared here",
        "main.cz:1:77 There is already a field named 'f' in 'D'",
        "main.cz:1:126 note: in 'D<i64>' that is used here",
        "main.cz:1:96 note: declared here",
        "main.cz:1:89 There is already a field named 'f' in 'D'",
        "main.cz:1:126 note: in 'D<i64>' that is used here",
        "main.cz:1:96 note: declared here"
    }));

    // types that never end
    CHECK(check_errors("struct A<T> { x: A<T>; } func main() { let a: A<int> = 1; }").empty() == false);
    CHECK(check_errors("struct A<T> { x: A<A<T>>; } func main() { let a: A<int> = 1; }").empty() == false);
    CHECK(check_errors("struct P<T, U> { x: T; } struct A<T> { x: A<P<T, T>>; } func main() { let a: A<int> = 1; }").empty() == false);
    CHECK(check_errors("struct A<T> { func f() { A<A<T>>{}.f(); } } func main() { A<int>{}.f(); }").empty() == false);
}


TEST_CASE("checker generic types in modules", "[checker]")
{
    const std::string a = "func hidden(): int { return 1; } export struct Box<T> { value: T; func get(): T { return this.value; } func one(): int { return hidden(); } func id(): Box<T> { return this; } }"
        " export func make(): Box<int> { return Box<int>{value: 1}; }";
    const std::string b = "from a import Box; export struct Foo { x: int; } export func make_foo(): Box<Foo> { return Box<Foo>{value: Foo{x: 1}}; }";
    const auto check_modules = [&](const std::string& main)
    {
        return check_files({{"main.cz", main}, {"a.cz", a}, {"b.cz", b}});
    };

    const auto ok = check_modules
    (
        "from a import Box, make; from b import Foo, make_foo; struct Mine { m: Box<Foo>; }"
        "func main(): int { var x: Box<int> = make(); x = Box<int>{value: x.one()}; let y = Mine{m: make_foo().id()}; let z = Box<Mine>{value: y}; return z.get().m.get().x + x.get(); }"
    );
    CHECK(StringEq(ok.errors, {}));
    CHECK(StringEq(ok.warnings, {}));

    // unused
    CHECK(StringEq(check_files({{"main.cz", "struct A<T> { x: T; func f() {} func g(y: T) { let z = 1; } [unused] func h() {} } struct B<T> {} func main() { A<int>{x: 1}.g(1); A<bool>{x: true}.g(true); }"}}).warnings,
    {
        "main.cz:1:26 The func 'A.f' is never used",
        "main.cz:1:40 error: The parameter 'y' is never used",
        "main.cz:1:52 error: The variable 'z' is never used",
        "main.cz:1:91 The struct 'B' is never used"
    }));

    // files that aren't imported can't change the program, and errors in them are ignored
    const auto unnamed = check_modules("from a import make; func main() { make().get(); .(1); }");
    CHECK(StringEq(unnamed.errors,
        {"main.cz:1:49 The function to call isn't decided", "main.cz:1:49 note: no function matches, it could be declared as: proc new_function(arg1: i64)"}));
}


TEST_CASE("checker state hints", "[checker]")
{
    const std::string optional =
        "struct Optional<T> { data: enum union { None {}, Value { value: T } }; #imply_var {has: bool => .data == .Value;}\n"
        "func has_value(): bool #imply_result(return == true => has == true) { return this.data == .Value; }\n"
        "func get(): T #imply_require(has == true) { return this.data.value; }\n"
        "proc mut clear() { this.data = .None{}; } }\n"
        "func some(): Optional<int> { return Optional<int>{data: .Value{value: 1}}; } proc change(mut o: Optional<int>): bool { o.clear(); return true; } func cond(): bool { return true; }\n";
    const auto check_state = [&](const std::string& body)
    {
        return check_errors(optional + "proc main() {\nvar o = some();\n" + body + "\n}");
    };
    const auto is_ok = [&](const std::string& body)
    {
        CHECK(StringEq(check_state(body), {}));
    };
    const auto is_unknown = [&](const std::string& body, int column)
    {
        const auto where = "main.cz:8:" + std::to_string(column);
        CHECK(StringEq(check_state(body),
        {
            where + " 'get' can only be called when it is known that has == true",
            "main.cz:3:15 note: required here",
            "main.cz:2:6 note: call 'has_value' first and check that it returns true"
        }));
    };

    is_unknown("o.get();", 1);
    is_ok("if(o.has_value()) { o.get(); }");
    is_unknown("if(o.has_value()) {} o.get();", 22);
    is_unknown("if(o.has_value()) {} else { o.get(); }", 29);
    is_ok("if(!o.has_value()) { return; } o.get();");
    is_ok("if(o.has_value() == false) { return; } else {} o.get();");
    is_ok("if(true != o.has_value()) return; o.get();");
    is_ok("let a = o.has_value() && o.get() == 1; let b = !(o.has_value()) || o.get() == 1;");
    is_unknown("let a = o.has_value() || o.get() == 1;", 26);
    is_unknown("if(o.has_value() || cond()) { o.get(); }", 31);
    is_ok("if(!(cond() && o.has_value())) { return; } o.get();");
    is_ok("while(o.has_value()) { o.get(); o.clear(); }");
    is_ok("while(!o.has_value()) { o = some(); } o.get();");

    // the union itself can be checked too
    is_ok("if(o.data == .Value) { let a: int = o.get() + o.data.value; o.data.value = 2; o.get(); }");
    is_ok("if(o.data != .None) { o.get(); }");
    is_ok("switch(o.data) { case None: return; case Value: o.get(); break; } o.get();");
    is_ok("o.data = .Value{value: 1}; o.get(); let p = o; p.get(); let q = Optional<int>{...p}; q.get();");
    is_ok("let p = Optional<int>{data: .Value{value: 1}}; p.get(); Optional<int>{data: .Value{value: 1}}.get();");

    // changes
    is_unknown("if(o.has_value()) { o = some(); o.get(); }", 33);
    is_unknown("if(o.has_value()) { o.clear(); o.get(); }", 32);
    is_unknown("if(o.has_value()) { change(mut o); o.get(); }", 36);
    is_unknown("if(o.has_value() && change(mut o)) { o.get(); }", 38);
    is_unknown("if(!o.has_value()) return; while(cond()) { o.get(); if(cond()) { o.clear(); } }", 44);
    is_unknown("if(!o.has_value()) return; while(cond()) { o.get(); if(cond()) { change(mut o); } }", 44);
    is_ok("if(!o.has_value()) return; while(cond()) { o.get(); var p = some(); p.clear(); }");
    is_unknown("some().get();", 1);
    is_unknown("var i = o; if(o.has_value()) { i.get(); }", 32);
    CHECK(StringEq(check_errors
    (
        "enum union U { A { x: int }, B {} } proc f(mut u: U): int { u = .B{}; return 1; } proc g(a: int, _ b: int) {}\n"
        "proc main() { var u: U = .A{x: 1}; if(u == .A) { u.x = f(mut u); } u = .A{x: 1}; if(u == .A) { g(u.x, f(mut u)); } }"
    ),
    {
        "main.cz:2:50 This could be changed to another variant by a function that is called in the same statement"
    }));

    // variables that are unions, and variants with functions
    CHECK(StringEq(check_errors("struct A { x: int; func f(): int { return this.x; } } enum union U { A, B {}, C { x: int } } func g(u: U): int { if(u == .A) return u.f() + u.x; if(u != .B) return u.x; return 0; } func main() { g(A{x: 1}); }"), {}));
    CHECK(StringEq(check_errors("enum union U { A { x: int }, B {} } func main() { var u: U = U.A{x: 1}; let a = u.x; u = .B{}; let b = u.x; }"), {"main.cz:1:106 There is no field named 'x' in U.B"}));
}


TEST_CASE("checker state hints declarations", "[checker]")
{
    // promises are checked
    const auto check_promise = [](const std::string& function)
    {
        return check_errors("enum union U { A {}, B {} } struct S { u: U; ok: bool; #imply_var {a: bool => u == .A; both: bool => a && ok;}\n" + function + "\n} func main() {}");
    };
    CHECK(StringEq(check_promise("func f(): bool #imply_result(return => a) { if(this.u == .A) return true; return false; }"), {}));
    CHECK(StringEq(check_promise("func f(): bool #imply_result(return => both) { return this.ok && this.u != .B; }"), {}));
    CHECK(StringEq(check_promise("func f(): bool #imply_result(return == false => !a) { return this.u == .A; }"), {}));
    CHECK(StringEq(check_promise("func f(): bool #imply_result(return => a) { return true; }"),
        {"main.cz:2:52 This could be true, but it isn't known that a", "main.cz:2:16 note: promised here"}));
    CHECK(StringEq(check_promise("func f(): bool #imply_result(return => a) { return this.u == .B; }"),
        {"main.cz:2:52 This could be true, but it isn't known that a", "main.cz:2:16 note: promised here"}));

    CHECK(StringEq(check_promise("func f(): int #imply_result(return => a) { return 1; }"), {"main.cz:2:15 'f' needs to have the return type bool to use #imply_result"}));
    CHECK(StringEq(check_promise("func f() #imply_require(c && u == .C && ok == .A && u && a.b) {}"),
    {
        "main.cz:2:25 There is no field or hint variable named 'c' in S",
        "main.cz:2:30 There is no variant named 'C' in U",
        "main.cz:2:41 Only unions have variants, but this is bool",
        "main.cz:2:53 Expected bool but found U",
        "main.cz:2:58 'a' is a bool, so it has no fields"
    }));
    CHECK(StringEq(check_promise("func f() #imply_require(!both) { this.a; }"),
    {
        "main.cz:2:25 'both' has more than one condition, so nothing is known when it is false",
        "main.cz:2:39 'a' can only be used in state hints, it has no value",
        "main.cz:2:34 This does nothing, only calls can be used as statements"
    }));
    CHECK(StringEq(check_errors("struct S { x: bool; #imply_var {a: bool => b; b: bool => a; x: bool => a;} } func main() {}"),
    {
        "main.cz:1:47 The condition for 'b' uses itself",
        "main.cz:1:33 The condition for 'a' uses itself",
        "main.cz:1:61 'x' is already declared",
        "main.cz:1:12 note: declared here"
    }));

    // parameters
    const auto check_parameter = [](const std::string& body)
    {
        return check_errors("enum union U { A { x: int }, B {} } struct S { u: U; #imply_var {a: bool => u == .A;} } struct E #extend S {}\n"
            "func f(u: U): int #imply_require(u == .A) { return u.x; } func g(s: S): int #imply_require(s.a) { return s.u.x; }\nfunc main() {\n" + body + "\n}");
    };
    CHECK(StringEq(check_parameter("f(U.A{x: 1}); let e = E{u: .A{x: 1}}; g(e.S); g(S{u: .A{x: 1}});"), {}));
    CHECK(StringEq(check_parameter("f(U.B{});"), {"main.cz:4:1 'f' can only be called when it is known that u == .A", "main.cz:2:19 note: required here"}));
    CHECK(StringEq(check_errors("func f() #imply_require(a) {} func main() {}"), {"main.cz:1:25 There is no parameter named 'a'"}));
}


TEST_CASE("checker variants without a union name", "[checker]")
{
    CHECK(StringEq(check_errors("enum union U { A { x: int }, B {} } func f(u: U): U { return u; } func g(): U { return .B{}; } func main() { var u: U = .A{x: 1}; u = .B{}; f(.A{x: 1}); let a = u == .A || .B == u; }"), {}));
    CHECK(StringEq(check_body("let a = .A{}; let b: int = .A{}; let c: enum union { A {} } = .B{}; let d = 1 == .A;"),
    {
        "main.cz:2:9 It isn't known what union this is, add the name before '.' or write the type",
        "main.cz:2:28 Expected i64 but found a variant",
        "main.cz:2:63 There is no variant named 'B' in enum union { A }",
        "main.cz:2:82 Only enums and unions have something named like this, but it is compared with i64"
    }));
}


TEST_CASE("checker state hints after a call", "[checker]")
{
    const std::string box =
        "struct Box { u: enum union { Empty {}, Full { x: int } }; #imply_var {full: bool => u == .Full;}\n"
        "func get(): int #imply_require(full) { return this.u.x; }\n"
        "proc mut set(x: int) #imply_after(full) { this.u = .Full{x: x}; }\n"
        "proc mut clear() #imply_after(!full) { this.u = .Empty{}; }\n"
        "proc mut take(): bool #imply_after(!full) #imply_result(return => !full) { this.clear(); return true; } }\n"
        "proc fill(mut b: Box, _ x: int): int #imply_after(b.full) { if(x == 1) { b.set(x); return 1; } while(b.u != .Full) { b.set(2); } return b.get(); }\n";
    const auto check_box = [&](const std::string& body)
    {
        return check_errors(box + "proc main() {\nvar b = Box{u: .Empty{}};\n" + body + "\n}");
    };
    const auto is_unknown = [&](const std::string& body, int column)
    {
        CHECK(StringEq(check_box(body),
            {"main.cz:9:" + std::to_string(column) + " 'get' can only be called when it is known that full", "main.cz:2:17 note: required here"}));
    };

    CHECK(StringEq(check_box("b.set(1); b.get(); let x = b.u.x;"), {}));
    CHECK(StringEq(check_box("fill(mut b, 1); b.get();"), {}));
    CHECK(StringEq(check_box("while(true) { b.set(1); b.get(); b.clear(); }"), {}));
    CHECK(StringEq(check_box("if(fill(mut b, 1) == 1 && b.get() == 1) { b.get(); }"), {}));
    is_unknown("b.set(1); b.clear(); b.get();", 22);
    is_unknown("b.set(1); b.take(); b.get();", 21);
    is_unknown("if(b.u == .Empty) { } else { b.set(1); } b.get();", 42);

    // promises are checked
    const auto check_promise = [&](const std::string& function)
    {
        return check_errors(box + function + "\nfunc main() {}");
    };
    const auto is_broken = [&](const std::string& function, int column)
    {
        CHECK(StringEq(check_promise(function),
            {"main.cz:7:" + std::to_string(column) + " 'f' could end here, but it isn't known that b.full", "main.cz:7:20 note: promised here"}));
    };
    is_broken("proc f(mut b: Box) #imply_after(b.full) { _ = b; }", 6);
    is_broken("proc f(mut b: Box) #imply_after(b.full) { b.set(1); b.clear(); }", 6);
    is_broken("proc f(mut b: Box) #imply_after(b.full) { if(b.u == .Empty) { return; } b.set(1); }", 63);
    CHECK(StringEq(check_promise("proc f(mut b: Box) #imply_after(b.full) { if(b.u == .Full) { return; } b = Box{u: .Full{x: 1}}; }"), {}));
    CHECK(StringEq(check_promise("func f(b: Box) #imply_require(b.full) #imply_after(b.full) { _ = b; }"), {}));
}


TEST_CASE("checker evaluates from left to right", "[checker]")
{
    const std::string box =
        "struct Box { u: enum union { Empty {}, Full { x: int } }; ok: bool;\n"
        "func get(): int #imply_require(u == .Full) { return this.u.x; }\n"
        "proc mut set(x: int): int #imply_after(u == .Full) { this.u = .Full{x: x}; return x; }\n"
        "proc mut clear(): int { this.u = .Empty{}; return 1; } }\n"
        "func add(a: int, _ b: int): int { return a + b; } struct Two { a: int; b: int; } struct Copy { b: Box; x: int; }\n"
        "func need(b: Box, _ x: int): int #imply_require(b.u == .Full) { return b.get() + x; } func copied(c: Copy) #imply_require(c.b.u == .Full) { _ = c; }\n"
        "func is_true(b: bool, _ x: int): bool #imply_result(return => b) { _ = x; return b; } func need_ok(b: Box) #imply_require(b.ok) { _ = b; } proc not_ok(mut b: Box): int { b.ok = false; return 1; }\n"
        "proc change(mut x: int, _ y: int) { x = y; }\n";
    const auto check_box = [&](const std::string& body)
    {
        return check_errors(box + "proc main() {\nvar b = Box{u: .Empty{}, ok: true};\n" + body + "\n}");
    };
    const auto is_ok = [&](const std::string& body)
    {
        CHECK(StringEq(check_box(body), {}));
    };
    const auto is_unknown = [&](const std::string& body, int column)
    {
        CHECK(StringEq(check_box(body),
        {
            "main.cz:11:" + std::to_string(column) + " 'get' can only be called when it is known that u == .Full",
            "main.cz:2:17 note: required here"
        }));
    };

    is_ok("add(b.set(1), b.get());");
    is_ok("b.set(1); add(b.get(), b.clear());");
    is_ok("let x = b.set(1) + b.get() + b.u.x + b.clear();");
    is_ok("let x = Two{b: b.set(1), a: b.get()};");
    is_ok("add(b.clear(), b.set(1)); b.get();");
    is_unknown("add(b.get(), b.set(1));", 5);
    is_unknown("b.set(1); add(b.clear(), b.get());", 26);
    is_unknown("b.set(1); let x = Two{b: b.clear(), a: b.get()};", 40);
    is_unknown("add(b.set(1), b.clear()); b.get();", 27);

    // arguments are from before the arguments after them
    is_ok("b.set(1); need(b, b.clear());");
    CHECK(check_box("need(b, b.set(1));").empty() == false);
    CHECK(check_box("copied(Copy{b: b, x: b.set(1)});").empty() == false);
    is_ok("if(is_true(b.ok, 1)) { need_ok(b); }");
    CHECK(check_box("if(is_true(b.ok, not_ok(mut b))) { need_ok(b); }").empty() == false);

    // but this is a reference
    is_ok("b.set(1); if(b.u == .Full) { change(mut b.u.x, b.get()); }");
    CHECK(StringEq(check_box("b.set(1); if(b.u == .Full) { change(mut b.u.x, b.clear()); }"),
        {"main.cz:11:41 This could be changed to another variant by a function that is called in the same statement"}));
}


TEST_CASE("checker argument names", "[checker]")
{
    const std::string functions =
        "func f(a: int, b: int, from c: int): int { return a + b + c; } proc g(from a: int, mut to b: int) { b = a; }\n"
        "struct S { x: int; func h(a: int, b: int): int { return this.x + a + b; } } func i(_: int, _ b: int, d _: int): int { return b; } func one(only a: int): int { return a; }\n";
    const auto check_call = [&](const std::string& body)
    {
        return check_errors(functions + "proc main() {\nvar x = 1; let s = S{x: 1};\n" + body + "\n}");
    };

    CHECK(StringEq(check_call("f(1, b: 2, from: 3); g(from: 1, to: mut x); s.h(1, b: 2); i(1, 2, d: 3); one(only: 1);"), {}));

    // there is no place to write a name
    CHECK(StringEq(check_call("1 |> one; 1 |> one(only: $);"), {}));

    CHECK(StringEq(check_call("f(1, 2, from: 3);"), {"main.cz:5:6 'f' needs a name for this argument, write 'b:' before it"}));
    CHECK(StringEq(check_call("f(a: 1, b: 2, from: 3);"), {"main.cz:5:3 This argument for 'f' has no name, remove 'a:'"}));
    CHECK(StringEq(check_call("f(1, b: 2, c: 3);"), {"main.cz:5:12 Expected 'from:' but found 'c:'"}));
    CHECK(StringEq(check_call("f(1, from: 3, b: 2);"),
    {
        "main.cz:5:6 Expected 'b:' but found 'from:'",
        "main.cz:1:6 note: the arguments need to be in the same order as here",
        "main.cz:5:15 Expected 'from:' but found 'b:'",
        "main.cz:1:6 note: the arguments need to be in the same order as here"
    }));
    CHECK(StringEq(check_call("i(1, b: 2, d: 3); s.h(a: 1, b: 2);"),
        {"main.cz:5:6 This argument for 'i' has no name, remove 'b:'", "main.cz:5:23 This argument for 'h' has no name, remove 'a:'"}));
    CHECK(StringEq(check_call("f(1, from: 3);"), {"main.cz:5:1 'f' needs 3 argument(s) but got 2"}));

    // the name in the function is what needs to be unique
    CHECK(StringEq(check_errors("func f(x a: int, x a: int): int { return a; } func main() {}"),
        {"main.cz:1:20 There is already a variable named 'a'", "main.cz:1:10 note: declared here"}));
}


TEST_CASE("checker functions with the same name", "[checker]")
{
    const std::string functions =
        "func f(a: int): int { return a; } func f(by a: int): string { _ = a; return \"\"; } func f(a: int, b: int): bool { return a == b; } func f(a: int, _ b: int): S { return S{x: a + b}; } func f() {}\n"
        "struct S { x: int; func get(): int { return this.x; } func get(or x: int): string { _ = x; return \"\"; } proc mut get(and x: int): bool { this.x = x; return true; } }\n";
    const auto check_call = [&](const std::string& body)
    {
        return check_errors(functions + "proc main() {\nvar s = S{x: 1};\n" + body + "\n}");
    };

    CHECK(StringEq(check_call("let a: int = f(1); let b: string = f(by: 1); let c: bool = f(1, b: 2); let d: S = f(1, 2); f();"), {}));
    CHECK(StringEq(check_call("let a: int = s.get(); let b: string = s.get(or: 1); let c: bool = s.get(and: 1);"), {}));

    // the one without a name is used if there is no place for it
    CHECK(StringEq(check_call("let a: int = 1 |> f;"), {}));
    CHECK(StringEq(check_errors("func f(a: int, b: int) {} func f(by a: int) {} func main() { 1 |> f; }"), {}));
    CHECK(StringEq(check_errors("func f(to a: int) {} func f(by a: int) {}\nfunc main() { 1 |> f; }"),
    {
        "main.cz:2:20 There is no function 'f(_:)'",
        "main.cz:1:6 note: there is 'f(to:)'",
        "main.cz:1:27 note: there is 'f(by:)'"
    }));

    // the types don't matter
    CHECK(StringEq(check_call("f(true);"), {"main.cz:5:3 Expected i64 but found bool"}));
    CHECK(StringEq(check_errors("func f(a: int, b: int) {} proc f(mut x: string, b y: int) {} func g() {} func g() {} func main() {}"),
    {
        "main.cz:1:32 'f(_:b:)' is already declared, functions with the same name need different argument names",
        "main.cz:1:6 note: declared here",
        "main.cz:1:79 'g()' is already declared",
        "main.cz:1:67 note: declared here"
    }));

    CHECK(StringEq(check_call("s.get(1, to: 2);"),
    {
        "main.cz:5:3 There is no function 'get(_:to:)' in S",
        "main.cz:2:25 note: there is 'get()'",
        "main.cz:2:60 note: there is 'get(or:)'",
        "main.cz:2:114 note: there is 'get(and:)'"
    }));

    // a name is still only one kind of thing
    CHECK(StringEq(check_errors("func S(a: int) {} struct S {} func main() {}"), {"main.cz:1:6 'S' is already declared", "main.cz:1:26 note: declared here"}));

    // main can also have others with the same name
    CHECK(StringEq(check_errors("func main(x: int) {} func main() { main(1); }"), {}));
    CHECK(StringEq(check_errors("func main(x: int) {}"), {"main.cz:1:6 'main' can't have parameters"}));
}


TEST_CASE("checker functions with the same name in structs", "[checker]")
{
    // extended
    const std::string extended = "struct A { x: int; func f(): int { return 1; } proc mut f(to x: int) { this.x = x; } } struct B #extend A { func f(by x: int): string { _ = x; return \"\"; } }";
    CHECK(StringEq(check_errors(extended + " proc main() { var b = B{x: 1}; let x: int = b.f(); let y: string = b.f(by: 1); b.f(to: 2); }"), {}));
    CHECK(StringEq(check_errors("struct A { func f(x: int) {} } struct B #extend A { func f() {} func f(y: string) {} } func main() {}"),
    {
        "main.cz:1:70 'f(_:)' is already declared in the extended 'A', functions with the same name need different argument names",
        "main.cz:1:17 note: declared here"
    }));

    // generic
    const std::string generic = "struct G<T> { x: T; func f(): T { return this.x; } func f(by y: T): G<T> { _ = this; return G<T>{x: y}; } func f(sum y: T): T { return this.x + y; } }";
    CHECK(StringEq(check_errors(generic + " func main() { let g = G<bool>{x: true}; let x: bool = g.f(by: false).f(); let y: int = G<int>{x: 1}.f(sum: 2); }"), {}));
    CHECK(StringEq(check_errors("struct G<T> { func f(x: T) {} func f(y: int) {} } func main() { G<int>{}.f(1); }"),
    {
        "main.cz:1:36 'f(_:)' is already declared in 'G', functions with the same name need different argument names",
        "main.cz:1:65 note: in 'G<i64>' that is used here",
        "main.cz:1:20 note: declared here"
    }));

    // only the one that is called changes the struct
    CHECK(StringEq(check_errors("struct O { u: enum union { N {}, V { x: int } }; func f(): int #imply_require(u == .V) { return this.u.x; } func f(a: int) { _ = a; } proc mut f(to b: int) { _ = b; this.u = .N{}; } }\n"
        "func yes(): bool { return true; } proc main() { var o = O{u: .V{x: 1}};\nwhile(yes()) { o.f(); o.f(1); } while(yes()) { o.f(); o.f(to: 1); } }"),
        {"main.cz:3:48 'f' can only be called when it is known that u == .V", "main.cz:1:64 note: required here"}));
}


TEST_CASE("checker functions with the same name in modules", "[checker]")
{
    const std::string a = "export func f(a: int): int { return a; } export func f(by a: int): int { return f(a); } func f(hidden a: int): int { return a; } export func g(): int { return f(hidden: 1); }";
    const std::string b = "from a export f; export func f(to a: string): string { return a; }";
    const auto check_modules = [&](const std::string& main)
    {
        return check_files({{"main.cz", main}, {"a.cz", a}, {"b.cz", b}});
    };

    // the import is for all of them, also together with others
    const auto ok = check_modules("from b import f; from a import g; func f(): int { return g(); } func main(): int { let s: string = f(to: \"\"); return f(1) + f(by: 2) + f(); }");
    CHECK(StringEq(ok.errors, {}));

    CHECK(StringEq(check_modules("from a import f; from a import g; func main(): int { return f(1) + g(); }").warnings, {}));
    CHECK(StringEq(check_modules("from a import f, g; func f(): int { return 1; } func main(): int { return f() + g(); }").warnings, {"main.cz:1:15 The import 'f' is never used"}));
    CHECK(StringEq(check_modules("from a import f, g; func f() {} func main(): int { return f(1) + g(); }").warnings, {"main.cz:1:26 The func 'f' is never used"}));

    CHECK(StringEq(check_modules("from a import f; func f(x: string) {} func main(): int { return f(hidden: 1); }").errors,
    {
        "main.cz:1:23 'f(_:)' is already declared, functions with the same name need different argument names",
        "main.cz:1:15 note: declared here",
        "main.cz:1:65 There is no function 'f(hidden:)'",
        "a.cz:1:13 note: there is 'f(_:)'",
        "a.cz:1:54 note: there is 'f(by:)'"
    }));
}


TEST_CASE("checker cpp names", "[checker]")
{
    CHECK(StringEq(check_errors("[cpp(name: \"g\")] func f(a: int) { _ = a; } [cpp(name: \"h\", code: \"\")] func f(b b: int); struct S { [cpp(name: \"s_f\")] func f() {} } func main() {}"), {}));

    CHECK(StringEq(check_errors("[cpp(name: \"int\")] func a() {} [cpp(name: \"a b\")] func b() {} [cpp(name: \"cz_a\")] func c() {} [cpp(name: \"1\")] func d() {} [cpp(name: \"x\", name: \"y\")] func e() {} [cpp(name: 1)] func f() {} [cpp(name: \"g\")] func g(); func main() {}"),
    {
        "main.cz:1:6 'int' can't be used as a name in C++",
        "main.cz:1:37 'a b' can't be used as a name in C++",
        "main.cz:1:68 'cz_a' can't be used as a name in C++",
        "main.cz:1:100 '1' can't be used as a name in C++",
        "main.cz:1:140 There is already a name for this function",
        "main.cz:1:169 'name' needs to be a string",
        "main.cz:1:213 'g' needs a body, or a cpp attribute with code"
    }));
    CHECK(StringEq(check_errors("struct G<T> { [cpp(name: \"x\")] func f() {} } func main() { G<int>{}.f(); struct L { [cpp(name: \"x\")] func f() {} } }"),
    {
        "main.cz:1:90 Functions in generic and local structs can't have a C++ name, since there could be more than one of them",
        "main.cz:1:20 Functions in generic and local structs can't have a C++ name, since there could be more than one of them",
        "main.cz:1:60 note: in 'G<i64>' that is used here"
    }));

    // names that are used by something else
    CHECK(StringEq(check_errors("const k = 1; struct S {} [cpp(name: \"k\")] func a() {} [cpp(name: \"S\")] func b() {} func c(x x: int) { _ = x; } [cpp(name: \"c__x\")] func d() {} func main() {}"),
    {
        "main.cz:1:48 'a()' and 'k' are both named 'k' in C++, use [cpp(name: \"...\")] to change it",
        "main.cz:1:1 note: declared here",
        "main.cz:1:77 'b()' and 'S' are both named 'S' in C++, use [cpp(name: \"...\")] to change it",
        "main.cz:1:21 note: declared here",
        "main.cz:1:137 'd()' and 'c(x:)' are both named 'c__x' in C++, use [cpp(name: \"...\")] to change it",
        "main.cz:1:89 note: declared here"
    }));
    const std::string similar = "func a(_b x: int) { _ = x; } ";
    CHECK(StringEq(check_errors(similar + "func a_(b x: int) { _ = x; } func main() {}"),
        {"main.cz:1:35 'a_(b:)' and 'a(_b:)' are both named 'a___b' in C++, use [cpp(name: \"...\")] to change it", "main.cz:1:6 note: declared here"}));
    CHECK(StringEq(check_errors(similar + "[cpp(name: \"other\")] func a_(b x: int) { _ = x; } func main() {}"), {}));
}


/// The memory module is the same as the real one, but without the C++ code.
static std::vector<std::string>
check_pointers(const std::string& code)
{
    const std::string memory =
        "[cpp(code: \"\")] export func new<T>(move value: T): T& #imply_after(*return == value);"
        "[cpp(code: \"\")] export func free<T>([owns_nothing] move pointer: T&?);"
        "export proc take<T>(mut pointer: T&?): T&? #imply_after(pointer == null) { let ret = move pointer; pointer = null; return move ret; }";
    const std::string start =
        "from memory import new, free, take; struct A { x: int; } struct N { v: int; next: N&?; } enum union U { P { p: int&? }, Q {} } "
        "struct W { a: int&; b: int&?; } func maybe(): A&? { return null; } "
        "func gone(move a: A&): int { free(move a); return 1; } func free2(move a: int&): int { free(move a); return 1; } func two(a: A&, b: int): int { return a.x + b; } "
        "func see([unused] a: A&?): int { return 1; } proc change(mut a: A&?) { if(a != null) { a.x = 2; } }\n";
    return check_files({{"memory.cz", memory}, {"main.cz", start + code}}).errors;
}


TEST_CASE("checker pointers", "[checker]")
{
    const std::string correct[] =
    {
        "let a: A&? = null; free(move a);",
        "let a: A&? = null; if(a != null) { free(move a); }",
        "let a = new(A{x: 1}); if(see(a) == 1) { free(move a); } else { let b = move a; free(move b); }",
        "var a = new(1); free(move a); a = new(2); free(move a);",
        "var a = new(1); while(see(null) == 2) { free(move a); a = new(2); } free(move a);",
        "var n: N&? = null; n = new(N{v: 1, next: move n}); while(n != null) { let next = take(mut n.next); free(move n); n = move next; }",
        "let n = new(N{v: 1, next: null}); free(move n);",
        "var u: U = U.P{p: new(1)}; switch(u) { case P: free(take(mut u.p)); break; case Q: break; }",
        "let u = new(U.Q{} #as U); free(move u);",
        "let a = new(A{x: 1}); if(a.x == 1) { free(move a); return; } free(move a);",
        "let p = new(new(3)); let q = move *p; free(move p); free(move q);",
        "let a = A{x: 1} |> new($); if(a.x == 1) { } free(move a);",
        "let a = 1; let b = move a; _ = b;",

        // * and *?
        "let a = maybe(); if(a != null) { let b: A& = move a; free(move b); }",
        "let a: A&? = new(A{x: 1}); if(a.x == 1) { } free(move a);",
        "let a = new(A{x: 1}); let b = move a #as A&?; free(move b);",

        // parts of a variable
        "let w = W{a: new(1), b: null}; free(move w.a);",
        "var w = W{a: new(1), b: null}; free(move w.a); w.a = new(2); free(move w.a); w = W{a: new(1), b: null}; free(move w.a);",
        "let w = new(W{a: new(1), b: new(2)}); if(see(null) == 1) { free(move w.a); } else { let a = move w.a; free(move a); } free(move w.b); free(move w);",
        "var n: N&? = new(N{v: 1, next: null}); while(n != null) { let next = move n.next; free(move n); n = move next; }",
        "let u = new(U.P{p: new(1)} #as U); switch(*u) { case P: free(move u.p); break; case Q: break; } free(move u);",

        // pipelines
        "new(1) |> free;",
        "A{x: 1} |> new |> gone |> new($) |> free;",
        "let a = new(A{x: 1}); let b = a |> see($) + $.x; move a |> free; _ = b;",
        "let b = new(A{x: 4}) |> two($, b: $.x) + gone($); _ = b;",
        "let k = W{a: new(1), b: null} |> free2(move $.a) + 1; _ = k;"
    };
    for(const auto& code: correct)
    {
        CAPTURE(code);
        CHECK(StringEq(check_pointers("proc main() { " + code + " }"), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        // everything has to be moved or freed
        {"let a = new(1);", {"main.cz:2:19 'a' could still own something at the end of its scope, move or free it first"}},
        {"let a = new(1); return;", {"main.cz:2:31 'a' could still own something at this return, move or free it first", "main.cz:2:19 note: declared here"}},
        {"let n = N{v: 1, next: new(N{v: 2, next: null})};", {"main.cz:2:19 'n.next' could still own something at the end of its scope, move or free it first"}},
        {"let a = new(1); if(see(null) == 1) { free(move a); }", {"main.cz:2:19 'a' isn't always moved, so it could still own something at the end of its scope", "main.cz:2:57 note: moved here"}},
        {"var a = new(1); a = new(2); free(move a);", {"main.cz:2:31 'a' could still own something, move or free it before it gets a new value", "main.cz:2:19 note: declared here"}},
        {"new(1);", {"main.cz:2:15 This i64& could own something that would be lost, store it in a variable first"}},
        {"_ = see(new(A{x: 1}));", {"main.cz:2:23 This A& could own something that would be lost, store it in a variable first"}},
        {"let n = new(N{v: 1, next: new(N{v: 2, next: null})}); free(move n);", {"main.cz:2:74 'free' needs a value that owns nothing, but 'next' in it could still own something"}},

        // and only once
        {"let a = new(1); let b = a; free(move b);", {"main.cz:2:39 'a' can't be copied, since i64& could own something", "main.cz:2:39 note: write move a to give it away, or use the type i64* to only look at it"}},
        {"let a = new(1); free(move a); free(move a);", {"main.cz:2:55 'a' is moved, so it can't be used until it gets a new value", "main.cz:2:36 note: moved here"}},
        {"let a = new(1); while(see(null) == 1) { free(move a); }", {"main.cz:2:60 'a' is moved in a loop, so it needs a new value before the loop continues"}},

        // parts of a variable
        {"let w = W{a: new(1), b: new(2)}; free(move w.a);", {"main.cz:2:19 'w.b' could still own something at the end of its scope, move or free it first"}},
        {"let w = W{a: new(1), b: null}; free(move w.a); let v = move w; free(move v.a);",
            {"main.cz:2:75 'w.a' is moved, so all of 'w' can't be used", "main.cz:2:51 note: moved here"}},
        {"let w = W{a: new(1), b: null}; free(move w.a); free(move w.a);",
            {"main.cz:2:72 'w.a' is moved, so it can't be used until it gets a new value", "main.cz:2:51 note: moved here"}},
        {"let w = W{a: new(1), b: null}; if(see(null) == 1) { free(move w.a); }",
            {"main.cz:2:19 'w.a' isn't always moved, so it could still own something at the end of its scope", "main.cz:2:72 note: moved here"}},
        {"let w = W{a: new(1), b: null}; while(see(null) == 1) { free(move w.a); }",
            {"main.cz:2:75 'w.a' is moved in a loop, so it needs a new value before the loop continues"}},
        {"let w = new(W{a: new(1), b: new(2)}); free(move w.a); free(move w);", {"main.cz:2:74 'free' needs a value that owns nothing, but 'b' in it could still own something"}},
        {"var w = W{a: new(1), b: null}; w.a = move w.a; free(move w.a);", {"main.cz:2:52 'w.a' is moved to itself"}},
        {"let a = new(A{x: 1}); _ = see(move a);", {"main.cz:2:45 The value is only used here and not kept, so it can't be moved"}},
        {"var a = new(1); a = move a; free(move a);", {"main.cz:2:35 'a' is moved to itself"}},
        {"_ = new(A{x: 1}) |> see;",
            {"main.cz:2:19 This A& could own something that would be lost, the right side of |> needs to take it over", "main.cz:2:35 note: this doesn't always take it over"}},
        {"let a = new(A{x: 1}); a |> free;", {"main.cz:2:42 '$' can't be copied, since A& could own something", "main.cz:2:37 note: write move before this to give it to the pipeline"}},
        {"let a = new(A{x: 1}); _ = a |> free(move $);", {"main.cz:2:51 Can't move '$', write move on the left side of |> instead"}},
        {"let a = new(A{x: 1}); let b = a |> two($, b: gone(move a)); _ = b;",
            {"main.cz:2:45 'a' is changed or moved on the right side of |>, and it can't be copied since it could own something"}},
        {"let b = new(A{x: 1}) |> gone($) + gone($); _ = b;", {"main.cz:2:54 The value is moved, so $ can't be used", "main.cz:2:44 note: moved here"}},
        {"let b = new(A{x: 1}) |> $.x == 1 && gone($) == 1; _ = b;",
            {"main.cz:2:23 This A& could own something that would be lost, the right side of |> needs to take it over", "main.cz:2:39 note: this doesn't always take it over"}},
        {"let u: U = U.P{p: null}; switch(u) { case P(x): _ = x; break; case Q: break; }",
            {"main.cz:2:59 'x' would be a copy, but U.P could own something", "main.cz:2:59 note: write only case P: and use the value in the switch"}},

        // null
        {"var a: A&? = new(A{x: 1}); change(mut a); a.x = 1; free(move a);", {"main.cz:2:57 'a' could be null, check that a != null first"}},
        {"let a: A& = null;", {"main.cz:2:27 Expected A& but found null", "main.cz:2:27 note: only A&? can be null"}},
        {"let a = maybe(); let b: A& = move a; free(move b);", {"main.cz:2:44 Expected A& but 'a' could be null, check that a != null first"}},
        {"let a: A& = maybe(); free(move a);", {"main.cz:2:27 Expected A& but this A&? could be null, store it in a variable and check it first"}},
        {"let a = new(A{x: 1}); if(a != null) { } free(move a);", {"main.cz:2:42 A& can never be null"}},
        {"var a = new(A{x: 1}); change(mut a); free(move a);",
            {"main.cz:2:48 Expected A&? but found A&", "main.cz:2:48 note: a mut argument needs to be exactly the same type, since the function can change it to anything of that type"}},
        {"let a = null;", {"main.cz:2:23 It isn't known what type this null has"}},
        {"let a: int = null;", {"main.cz:2:28 Expected i64 but found null"}},
        {"if(1 == null) { }", {"main.cz:2:20 Only pointers can be compared with null, but this is i64"}},
        {"_ = *1;", {"main.cz:2:20 Expected a pointer but found i64"}},
        {"let u = new(U.Q{} #as U); switch(u) { case P: break; case Q: break; }", {"main.cz:2:48 Expected a union, enum, bool, int or string but found U&", "main.cz:2:48 note: write *u to use what it points to"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_pointers("proc main() { " + code + " }"), errors));
    }

    CHECK(StringEq(check_pointers("proc f(a: A&?) { free(move a); } proc main() { f(null); }"), {"main.cz:2:23 Can't move 'a', the parameter isn't marked with move"}));
    CHECK(StringEq(check_pointers("proc f(mut a: A&?) { free(move a); } proc main() { var a: A&? = null; f(mut a); free(move a); }"),
        {"main.cz:2:27 'a' needs a new value before the function ends, since it belongs to the caller"}));
    CHECK(StringEq(check_pointers("func f(a: A&?): int #imply_require(a != null) { return a.x; } proc main() { _ = f(null); }"),
        {"main.cz:2:81 'f' can only be called when it is known that a != null", "main.cz:2:21 note: required here"}));
    CHECK(StringEq(check_pointers("const k: A&? = null; proc main() {}"), {"main.cz:2:7 A const can't own something, but A&? could"}));
    CHECK(StringEq(check_pointers("func f(move a: A&?): A&? #imply_after(return != null) { return move a; } proc main() { let a = f(null); free(move a); }"),
        {"main.cz:2:57 'f' could end here, but it isn't known that return != null", "main.cz:2:26 note: promised here"}));
    CHECK(StringEq(check_pointers("struct H { a: A&; proc mut m(b: int) { this.a.x = b; } } proc main() { var h = H{a: new(A{x: 1})}; h.m(gone(move h.a)); }"),
        {"main.cz:2:100 This is moved in the same statement, so it can't be changed"}));
    // the argument can't be a copy from before it was moved
    CHECK(StringEq(check_pointers("proc main() { let a = new(A{x: 1}); _ = two(a, b: gone(move a)); }"),
        {"main.cz:2:45 'a' is changed or moved later in the same expression, and it can't be copied since it could own something"}));
}


TEST_CASE("checker generic functions", "[checker]")
{
    const std::string same = "func same<T>(a: T, b: T): T { if(1 == 1) { return a; } return b; } ";
    CHECK(StringEq(check_errors(same + "proc main() { let x: i32 = same(1, b: 2); _ = x; _ = same(\"a\", b: \"b\"); }"), {}));
    CHECK(StringEq(check_errors(same + "proc main() { _ = same(1, b: \"a\"); }"), {"main.cz:1:97 Expected i64 but found string"}));
    CHECK(StringEq(check_errors("struct B<T> { v: T; } func get<T>(b: B<T>): T { return b.v; } proc main() { let x: string = get(B<string>{v: \"\"}); _ = x; }"), {}));
    CHECK(StringEq(check_errors("func f<T>(a: int): T&? { _ = a; return null; } proc main() { _ = f(1); }"),
        {"main.cz:1:66 Can't find out what 'T' is in 'f' from the arguments, or from how the result is used", "main.cz:1:8 note: declared here"}));
    CHECK(StringEq(check_errors("func f<T>(a: T): T { return a + 1; } proc main() { _ = f(1); _ = f(\"a\"); }"),
        {"main.cz:1:31 '+' needs the same type on both sides, but found string and i64", "main.cz:1:66 note: in 'f<string>' that is used here"}));
    CHECK(StringEq(check_errors("struct D<T> { v: T; } func f<T>(a: T): int { _ = a; return f(D<T>{v: a}); } proc main() { _ = f(1); }"),
        {"main.cz:1:60 There are too many types inside of each other in the types for 'f'", "main.cz:1:60 note: in 'f<D<D<D<D<D<D<D<D<D<i64>>>>>>>>>>' that is used here"}));
    CHECK(StringEq(check_errors("[cpp(name: \"g\")] func f<T>(a: T) { _ = a; } proc main() { f(1); }"),
        {"main.cz:1:6 Generic functions can't have a C++ name, since there could be more than one of them", "main.cz:1:59 note: in 'f<i64>' that is used here"}));
}


TEST_CASE("checker non-owning pointers", "[checker]")
{
    const std::string start =
        "struct H { u: U2; } enum union U2 { C { r: int }, E {} } func look([unused] q: A*): int { return 1; } func null_or([unused] q: A*?): int { return 1; } "
        "func pick(q: A&): A* { return q; } func auto_pick(w: W): #auto { return w.a; } func value<T>(q: T*): T { return *q; } proc bump(mut o: A&) { o.x += 1; } "
        "proc copy([unused] a: A, [unused] mut o: A&) {} proc borrow([unused] a: N, [unused] mut o: N&) {} proc clear(mut h: H&) { h.u = .E{}; } "
        "func radius(h: H*): int #imply_require(h.u == .C) { return h.u.r; }\n";
    const auto check = [&start](const std::string& code) { return check_pointers(start + "proc main() { " + code + " }"); };

    const std::string correct[] =
    {
        "let o = new(A{x: 1}); let q: A* = o; let r: A*? = q; _ = look(o) + look(q) + null_or(q) + null_or(r) + null_or(null) + q.x; free(move o);",
        "let o = new(A{x: 1}); _ = look(pick(o)) + value(o).x; let q = o #as A*; o |> look |> ignore; _ = q; free(move o); } func ignore([unused] a: int) {} proc g() {",
        "let w = W{a: new(1), b: null}; let q: int* = auto_pick(w); _ = *q; free(move w.a);",
        "var o = new(A{x: 1}); let q: A* = o; copy(*q, o: mut o); bump(mut o); free(move o);",
        "let h = new(H{u: .C{r: 1}}); if(h.u == .C) { _ = radius(h); } let q: H* = h; if(q.u == .C) { _ = radius(q); _ = q.u.r; } free(move h);",
        "var o: A&? = new(A{x: 1}); bump(mut o); o.x = 2; free(move o);",
        "var q: A*? = null; let o = new(A{x: 1}); q = o; _ = q.x; free(move o);",
        "let o = new(new(1)); let q: int&* = o; let i: int* = *q; _ = *i; free(move *o); free(move o);"
    };
    for(const auto& code: correct)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        // something else has to own it
        {"let q: A* = new(A{x: 1}); _ = q;", {"main.cz:3:27 This A& could own something that would be lost, store it in a variable first"}},
        {"let o = new(A{x: 1}); let q: A* = move o; _ = q;", {"main.cz:3:49 The value is only used here and not kept, so it can't be moved"}},
        {"let o = new(A{x: 1}); let q: A* = o; free(q); free(move o);", {"main.cz:3:57 Expected A&? but found A*"}},
        // read only
        {"let o = new(A{x: 1}); var q: A* = o; q.x = 2; free(move o);", {"main.cz:3:52 Can't change 'q.x', a pointer with * can only be used to look at things"}},
        {"let n = new(N{v: 1, next: null}); let q: N* = n; free(move q.next); free(move n);",
            {"main.cz:3:69 Can't move 'q.next', a pointer with * can only be used to look at things"}},
        // changes that could be to the same thing
        {"var h = new(H{u: .C{r: 1}}); let q: H* = h; if(q.u == .C) { clear(mut h); _ = q.u.r; } free(move h);",
            {"main.cz:3:97 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'U2'"}},
        {"var h = new(H{u: .C{r: 1}}); let q: H* = h; if(q.u == .C) { h.u = .E{}; _ = q.u.r; } free(move h);",
            {"main.cz:3:95 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'U2'"}},
        {"var n = new(N{v: 1, next: null}); let q: N* = n; borrow(*q, o: mut n); clear_n(move n); } [cpp(code: \"\")] proc clear_n(move n: N&); proc g() {",
            {"main.cz:3:71 'borrow' could change or free this while it is used, and it can't be copied since N could own something"}},
        // null
        {"var o = maybe(); bump(mut o); free(move o);", {"main.cz:3:41 Expected A& but found A&?", "main.cz:3:41 note: check that o != null first"}},
        {"let o = maybe(); _ = look(o); free(move o);", {"main.cz:3:41 Expected A* but 'o' could be null, check that o != null first"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("checker compare pointers", "[checker]")
{
    const std::string start =
        "func null_or(): A*? { return null; } func owner_or_null(): A&? { return null; } func look([unused] q: A*): bool { return true; } "
        "func is_same(a: A*?, b: A*): bool { return a == b; } func lose(move o: A&?): A*? { free(move o); return null; } type P = A*; func ignore([unused] b: bool) {}\n";
    const auto check = [&start](const std::string& code) { return check_pointers(start + "proc main() { " + code + " }"); };

    const std::string correct[] =
    {
        // views and owners in any order, with and without null
        "let o = new(A{x: 1}); let q: A* = o; let n = null_or(); ignore(q == q || q == o || o != q || n == o || n == q || is_same(n, b: o)); free(move o);",
        "let o = owner_or_null(); let q = null_or(); ignore(o == q || q != o); o |> $ == q |> ignore; free(move o);",
        "let o = new(A{x: 1}); let p = (o #as A*) #as P; ignore(p == p); free(move o);",
        "let a = new(1); let b = new(1); ignore(*a == *b); free(move a); free(move b);",
        // the same as something that isn't null
        "let o = new(A{x: 1}); let n = null_or(); if(n == o) { _ = look(n); } if(o != n) { free(move o); return; } _ = n.x; free(move o);",
        "let n = null_or(); let m = null_or(); if(n != null && m == n) { _ = m.x; }",
        // the same as null
        "let n = null_or(); let m = null_or(); if(n == null) { if(m != n) { _ = m.x; } }",
        "let o = owner_or_null(); let n = null_or(); if(n == null && o == n) { return; } free(move o);"
    };
    for(const auto& code: correct)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), {}));
    }

    const std::string owners = "can't be used with two owners, only one can own something so they never point to the same thing";
    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"let a = new(A{x: 1}); let b = owner_or_null(); ignore(a == b); free(move a); free(move b);", {"main.cz:3:71 '==' " + owners}},
        {"let a = new(1); let b = new(1); ignore(a != b); free(move a); free(move b);",
            {"main.cz:3:56 '!=' " + owners, "main.cz:3:56 note: add * before both to compare the values"}},
        {"let o = new(A{x: 1}); let i = new(1); ignore((o #as A*) == (i #as int*)); free(move o); free(move i);",
            {"main.cz:3:71 '==' needs the same type on both sides, but found A* and i64*"}},
        {"let q = null_or(); ignore(q < q);", {"main.cz:3:43 '<' can't be used with A*?"}},
        {"let q = null_or(); ignore(q == new(A{x: 1}));", {"main.cz:3:46 This A& could own something that would be lost, store it in a variable first"}},
        // nothing is known if they are different, or if both could be null
        {"let o = new(A{x: 1}); let n = null_or(); if(n != o) { _ = n.x; } free(move o);", {"main.cz:3:73 'n' could be null, check that n != null first"}},
        {"let n = null_or(); let m = null_or(); if(n == m) { _ = n.x; }", {"main.cz:3:70 'n' could be null, check that n != null first"}},
        // the owner is gone when the result is known
        {"let o = owner_or_null(); if(o == lose(move o)) { free(move o); }", {"main.cz:3:74 'o' is moved, so it can't be used until it gets a new value", "main.cz:3:53 note: moved here"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("checker static functions", "[checker]")
{
    const std::string start =
        "struct A { x: int; static func make(x: int): A { return A{x: x}; } func same(): int { return this.x; } static func same(a: A): int { return a.same(); } "
        "static func a_only(): int { return 1; } } struct B #extend A { static func make(x: int): B { return B{x: x}; } } alias Other = A; enum union U { E {} } "
        "struct G<T> { value: T; static func of(value: T): G<T> { return G<T>{value: value}; } }\nfunc make<T>(_: G<T>): T { return T.make(2); } ";
    const auto check = [&start](const std::string& code) { return check_errors(start + "func main() { " + code + " }"); };

    CHECK(StringEq(check("let a: A = A.make(1); let b: B = B.make(1); _ = a.same() + A.same(a) + b.same() + Other.make(1).x; 1 |> A.make($);"), {}));
    CHECK(StringEq(check("_ = G<int>.of(1).value + G<G<int>>.of(G<int>.of(1)).value.value + make(G<A>.of(A.make(1))).x;"), {}));
    CHECK(StringEq(check("struct L { static func f(): int { return 1; } } _ = L.f();"), {}));
    // variables are found before types
    CHECK(StringEq(check("let A = B.make(1); _ = A.same();"), {}));

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"A.make(1).make(2);", {"main.cz:2:72 'make' is static, write A.make() to call it"}},
        {"A.make(1) |> $.a_only();", {"main.cz:2:77 'a_only' is static, write A.a_only() to call it"}},
        {"B.a_only();", {"main.cz:2:64 'a_only' is in the extended struct, write A.a_only() to call it"}},
        {"B.same();", {"main.cz:2:64 'same' isn't static, so it has to be called on a value and not on a type", "main.cz:1:73 note: declared here"}},
        {"A.nope();", {"main.cz:2:64 There is no static function named 'nope' in A"}},
        {"U.nope();", {"main.cz:2:64 There is no static function named 'nope' in U"}},
        {"int.nope();", {"main.cz:2:66 There is no static function named 'nope' in i64"}},
        {"G<int, int>.of(1);", {"main.cz:2:62 'G' needs 1 type argument(s) but got 2"}},
        {"let a = A.make; a = A.make;", {"main.cz:2:78 Can't change 'a', it is declared with let"}},
        {"let a = A.x;", {"main.cz:2:70 'A' is a type, so it has no value"}},
        {"let a = A;", {"main.cz:2:70 'A' is a type, so it has no value"}},
        {"const a = A.make(1);", {"main.cz:2:72 A const can't call functions"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }

    CHECK(StringEq(check_errors("struct A { x: int; static func f(): int { return this.x; } static func g(): int { return f(); } } func main() {}"),
    {
        "main.cz:1:50 'this' can't be used in a static function",
        "main.cz:1:90 There is no function named 'f', write A.f() to call the one in the struct"
    }));
    CHECK(StringEq(check_errors("struct A { func f(x: int) {} static func f(y: int) {} } func main() {}"),
    {
        "main.cz:1:42 'f(_:)' is already declared in 'A', functions with the same name need different argument names", "main.cz:1:17 note: declared here"
    }));
    // a proc without mut can still be impure
    CHECK(StringEq(check_errors("struct A { static proc f() { p(); } } [cpp(code: \"\")] proc p(); func main() { A.f(); }"),
        {"main.cz:1:79 func 'main' can't call proc 'A.f', since it affects more than its arguments", "main.cz:1:24 note: 'A.f' calls 'p'"}));
    CHECK(StringEq(check_files({{"main.cz", "struct A { static func f() {} static func g() {} } func main() { A.f(); }"}}).warnings, {"main.cz:1:43 The func 'A.g' is never used"}));
}


TEST_CASE("checker static functions find the type arguments", "[checker]")
{
    const std::string start =
        "struct G<T> { value: T; static func of(value: T): G<T> { return G<T>{value: value}; } static func two(a: T, b: T): G<T> { return G.of(b); } "
        "static func none(): int { return 1; } func get(): T { return this.value; } } enum union U<T> { E {} } "
        "struct P<A, B> { a: A; b: B; static func make(a: A, b: B): P<A, B> { return P<A, B>{a: a, b: b}; } static func never(a: A): P<A, B> { return P<A, B>.never(a); } }\n";
    const auto check = [&start](const std::string& code) { return check_errors(start + "func main() { " + code + " }"); };

    const std::string correct[] =
    {
        "let g: G<int> = G.of(1); _ = g.get() + G.of(G.of(2)).value.value + (3 |> G.of($)).value;",
        "let g: G<f64> = G.two(1, b: 2.5); _ = g;",
        // from how the result is used
        "let g: G<i32> = G.of(1); let p: P<int, bool> = P.never(1); _ = g; _ = p;"
    };
    for(const auto& code: correct)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"G.none();",
        {
            "main.cz:2:15 Can't find out what 'T' is in 'none' from the arguments, or from how the result is used",
            "main.cz:1:10 note: declared here", "main.cz:2:15 note: or add the type arguments before the ."
        }},
        {"G.two(1, b: true);", {"main.cz:2:27 Expected i64 but found bool"}},
        {"G.get();", {"main.cz:2:17 'get' isn't static, so it has to be called on a value and not on a type", "main.cz:1:184 note: declared here"}},
        {"G.nope();", {"main.cz:2:17 There is no static function named 'nope' in G"}},
        {"U.nope();", {"main.cz:2:17 There is no static function named 'nope' in U"}},
        {"let a = G.of;", {"main.cz:2:25 'of' is a function, add () after it to call it"}},
        {"let a = G.value;", {"main.cz:2:23 'G' is a type, so it has no value"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}

TEST_CASE("checker arrays and dictionaries", "[checker]")
{
    const std::string start =
        "[cpp(type: \"std::vector<T>\")] struct #array Array<T> { [cpp(code: \"\")] func has(i: int): bool; [cpp(code: \"\")] func get(i: int): T; "
        "[cpp(code: \"\", pure: true)] proc mut set(i: int, value: T); } "
        "[cpp(type: \"std::map<K, V>\")] struct #dictionary Map<K, V> { [cpp(code: \"\")] func has(k: K): bool; [cpp(code: \"\")] func get(k: K): V; "
        "[cpp(code: \"\", pure: true)] proc mut set(k: K, value: V); } struct P { x: int; } struct Get { func get(i: int): int { return i; } }\n";
    const auto check = [&start](const std::string& code) { return check_errors(start + "func main() { " + code + " }"); };

    CHECK(StringEq(check("var a = Array [1, 2]; a[0] = a[1]; a[0] += 1; let b: Array<f64> = Array []; let c = Array<i32> [1]; _ = b[0] * 2.0; let d: i32 = c[0]; _ = d;"), {}));
    CHECK(StringEq(check("var a = Map {(1: \"a\")}; a[2] = a[1] + \"b\"; let b: Map<string, int> = Map {}; _ = b[\"a\"]; let c = Map<int, P> {}; _ = c[1].x;"), {}));
    CHECK(StringEq(check("let a = Array [Array [1], Array []]; _ = a[0][0]; let o = Array [P{x: 1}]; _ = o[0].x;"), {}));
    CHECK(StringEq(check_errors(start + "const a = Array [1, 2]; const m = Map {(1: 2)}; func main() { _ = a[0] + m[1]; }"), {}));

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"_ = Array [];", {"main.cz:2:19 Can't find out what 'T' is in 'Array' from the values, or from how the result is used", "main.cz:1:51 note: declared here", "main.cz:2:19 note: or add the type arguments after Array"}},
        {"_ = Map {};", {"main.cz:2:19 Can't find out what 'K' is in 'Map' from the values, or from how the result is used", "main.cz:1:248 note: declared here", "main.cz:2:19 note: or add the type arguments after Map"}},
        {"_ = Array [1, true];", {"main.cz:2:29 Expected i64 but found bool"}},
        {"_ = Map {(1: 1), (1: 2)};", {"main.cz:2:33 The key 1 already has a value"}},
        {"_ = Map {(P{x: 1}: 1)};", {"main.cz:1:244 Only numbers, strings, bools and enums can be keys, not P", "main.cz:2:19 note: in 'Map<P, i64>' that is used here"}},
        {"_ = Array {(1: 2)};", {"main.cz:2:19 Array isn't a #dictionary", "main.cz:2:19 note: write the values as Array [value, value]"}},
        {"_ = Map [1];", {"main.cz:2:19 Map isn't a #array", "main.cz:2:19 note: write the values as Map {(key: value), (key: value)}"}},
        {"_ = P [1];", {"main.cz:2:19 P isn't a #array"}},
        {"_ = Array<int> {x: 1};", {"main.cz:2:19 Array<i64> is a #array, so it has no fields", "main.cz:2:19 note: write the values as Array<i64> [value, value]"}},
        {"let a = Array [1]; a[0] = 2;", {"main.cz:2:34 Can't modify 'a', it is declared with let"}},
        {"let a = Array [1]; _ = a[true];", {"main.cz:2:40 Expected i64 but found bool"}},
        {"let a = Array [1]; _ = a[0, 1];", {"main.cz:2:38 Expected one value between [ and ] but got 2"}},
        {"var a = Array [P{x: 1}]; a[0].x = 2;", {"main.cz:2:40 Can't change this, it isn't a var"}},
        {"var a = Array [1]; a[0] = true;", {"main.cz:2:41 Expected i64 but found bool"}},
        {"_ = 1[0];", {"main.cz:2:20 i64 can't be used with [], it has no func get(_:)"}},
        {"_ = Get{}[0];", {"main.cz:2:19 To use [], Get needs to have func has(_: i64): bool"}},
        {"var a = Get{}; a[0] = 1;", {"main.cz:2:31 Get can't be used with [], it has no proc mut set(_:value:)"}},
        {"let a = Array<int&> []; _ = a;", {"main.cz:2:19 'a' could still own something at the end of its scope, move it or use for(move a each value)"}},
        {"Array [1] = 2;", {"main.cz:2:15 Can't change this, it isn't a var"}},
        {"const a = Array [1]; const b = a[0]; _ = b;", {"main.cz:2:46 A const can't call functions"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("checker declare arrays and dictionaries", "[checker]")
{
    const std::string get = "[cpp(code: \"\")] func get(i: int): int; ";
    CHECK(StringEq(check_errors("struct #array A {} func main() {}"), {"main.cz:1:15 'A' needs a C++ type to store the values in, add [cpp(type: \"...\")] before it", "main.cz:1:15 'A' needs a function named get with one argument, that returns the type of the values"}));
    CHECK(StringEq(check_errors("[cpp(type: \"x\")] struct #array A { [cpp(code: \"\")] func get(i: string): int; } func main() {}"), {"main.cz:1:61 The index in a #array needs to be a int"}));
    CHECK(StringEq(check_errors("[cpp(type: 1, name: \"a\")] struct #array A { " + get + "} func main() {}"), {"main.cz:1:6 'type' needs to be a string", "main.cz:1:15 Unknown argument 'name', cpp has type and include for a #array", "main.cz:1:41 'A' needs a C++ type to store the values in, add [cpp(type: \"...\")] before it"}));
    CHECK(StringEq(check_errors("[cpp(type: \"x\", include: \"a\")] struct #array A { " + get + "} func main() {}"), {"main.cz:1:17 The include needs to be surrounded by <> or \"\""}));
    CHECK(StringEq(check_errors("[cpp(type: \"x\")] struct A {} func main() {}"), {"main.cz:1:2 cpp can only be used on functions, and on a #array or #dictionary"}));

    // a func can only use the ones in C++ that don't affect anything else
    CHECK(StringEq(check_errors("[cpp(code: \"\", pure: true)] proc p(mut a: int); func main() { var a = 1; p(mut a); }"), {}));
    CHECK(StringEq(check_errors("[cpp(code: \"\", pure: false)] proc p(); func main() { p(); }"), {"main.cz:1:54 func 'main' can't call proc 'p', since it affects more than its arguments"}));
    CHECK(StringEq(check_errors("[cpp(code: \"\", pure: true)] func f(); [cpp(code: \"\", pure: 1)] proc p(); func main() { f(); p(); }"), {"main.cz:1:16 A func is always pure, this is for a proc that only changes its arguments", "main.cz:1:54 'pure' needs to be true or false", "main.cz:1:93 func 'main' can't call proc 'p', since it affects more than its arguments"}));
}

namespace
{
    // memory, and collections with owners in them
    const std::string owning_start =
        "[cpp(code: \"\")] func new<T>(move value: T): T&; [cpp(code: \"\")] func free<T>([owns_nothing] move pointer: T&?); "
        "[cpp(type: \"std::vector<T>\")] struct #array Array<T> { [cpp(code: \"\")] func has(i: int): bool; [cpp(code: \"\")] func get(i: int): T; [cpp(code: \"\")] func size(): int; "
        "[owns_nothing, cpp(code: \"\", pure: true)] proc mut set(i: int, move value: T); [cpp(code: \"\", pure: true)] proc mut add(move value: T); "
        "[cpp(code: \"\", pure: true)] proc mut take(i: int): T; } "
        "[cpp(type: \"std::map<K, V>\")] struct #dictionary Map<K, V> { [cpp(code: \"\")] func has(k: K): bool; [cpp(code: \"\")] func get(k: K): V; } "
        "struct P { x: int; } struct N { kids: Array<N>; more: int&?; } func look(p: P*): int { return p.x; } proc both(p: P&, mut a: Array<P&>): int { return a.size() + p.x; }\n";

    std::vector<std::string>
    check_owning(const std::string& code)
    {
        return check_errors(owning_start + "func main() { " + code + " }");
    }

    using Wrong = std::vector<std::pair<std::string, std::vector<std::string>>>;
}


TEST_CASE("checker owners in arrays and dictionaries", "[checker]")
{
    const std::string empty = " for(move a each p) free(move p);";
    CHECK(StringEq(check_owning("let x = new(P{x: 1}); var a = Array [move x, new(P{x: 2})]; a.add(new(P{x: 3})); _ = a[0].x + look(a[1]); let v: P* = a[2]; _ = v; free(a.take(0));" + empty), {}));
    CHECK(StringEq(check_owning("let a = Map {(1: new(1))}; _ = *a[1]; for(a each k, v) { _ = k + *v; } for(move a each _, v) free(move v);"), {}));
    CHECK(StringEq(check_owning("let a = Array [Array [new(1)], Array []]; _ = *a[0][0]; for(move a each b) { for(move b each p) free(move p); }"), {}));

    const Wrong wrong =
    {
        {"let n = N{kids: Array [], more: null}; for(n.kids each k) { let m: int*? = k.more; if(m != null) { _ = *m; } } for(move n.kids each k) { free(move k.more); for(move k.kids each _) {} }", {"main.cz:2:192 N could own something that would be lost, give it a name and move or free it"}},
        {"let a = Array [new(P{x: 1})];", {"main.cz:2:19 'a' could still own something at the end of its scope, move it or use for(move a each value)"}},
        {"let m = Map {(1: new(1))};", {"main.cz:2:19 'm' could still own something at the end of its scope, move it or use for(move m each key, value)"}},
        {"var a = Array [new(P{x: 1})]; a[0] = new(P{x: 2});" + empty, {"main.cz:2:45 'set' can only be used when the values own nothing, but P& could own something"}},
        {"let a = Array [new(P{x: 1})]; let b = a[0]; _ = b;" + empty, {"main.cz:2:53 'a[0]' can't be copied, since P& could own something", "main.cz:2:53 note: use the type P* to only look at it, or call a function that removes it like take"}},
        {"let a = Array [new(P{x: 1})]; let b = a; _ = b;" + empty, {"main.cz:2:53 'a' can't be copied, since Array<P&> could own something", "main.cz:2:53 note: write move a to give it away"}},
        {"let a = Array [new(P{x: 1})]; free(move a[0]);" + empty, {"main.cz:2:50 Can't move 'a[0]', it would still be in the #array or #dictionary", "main.cz:2:50 note: use the type P* to only look at it, or call a function that removes it like take"}},
        {"var a = Array [new(P{x: 1})]; _ = both(a[0], a: mut a);" + empty, {"main.cz:2:67 'a' is used by more than one argument, and one of them is mut"}},
        {"let a = Array<int&?> [null]; if(a[0] != null) { _ = *a[0]; } for(move a each p) free(move p);", {"main.cz:2:68 'a[0]' could be null, store it in a variable and check that first"}},
        {"let a = new(Array [new(1)]); free(move a);", {"main.cz:2:49 'free' needs a value that owns nothing, but this could still own something"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_owning(code), errors));
    }
}


TEST_CASE("checker for", "[checker]")
{
    CHECK(StringEq(check_owning("var n = 0; for(var i = 0; i < 3; i += 1) { n += i; } for(n = 1; n < 3;) n += 1; for(var i = 9; i > 0; i -= 1) {}"), {}));
    CHECK(StringEq(check_errors("func main(): int { for(var i = 0;; i += 1) { if(i > 3) { return i; } } }"), {}));

    const Wrong wrong =
    {
        {"for(var i = 0; i; i += 1) {}", {"main.cz:2:30 Expected bool but found i64"}},
        {"for(let i = 0; i < 2; i += 1) {}", {"main.cz:2:37 Can't change 'i', it is declared with let"}},
        {"for(var i = 0; i < 2; i += 1) {} _ = i;", {"main.cz:2:52 There is no variable named 'i'"}},
        {"let p = new(1); for(var i = 0; i < 2; i += 1) { free(move p); }", {"main.cz:2:68 'p' is moved in a loop, so it needs a new value before the loop continues"}},
        {"for(var p = new(1); *p < 2; p = new(1)) {}", {"main.cz:2:43 'p' could still own something, move or free it before it gets a new value", "main.cz:2:23 note: declared here", "main.cz:2:23 'p' could still own something at the end of its scope, move or free it first"}},
        {"let p: int&? = new(1); if(p != null) { for(var q = 1; q < 2; free(move p)) { q += *p; } }", {"main.cz:2:98 'p' could be null, check that p != null first", "main.cz:2:81 'p' is moved in a loop, so it needs a new value before the loop continues"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_owning(code), errors));
    }
}


TEST_CASE("checker for each", "[checker]")
{
    CHECK(StringEq(check_owning("var n = 0; for(Array [1, 2] each x) n += x; for(Map {(1: true)} each k, v) { if(v) { n += k; } } for(Map {(1: 2)} each _, _) n += 1; for(Array [1] each _) {}"), {}));
    CHECK(StringEq(check_files({{"main.cz", "[cpp(type: \"A<T>\")] struct #array Array<T> { [cpp(code: \"\")] func get(i: int): T; } func main() { let a = Array [1]; _ = a.get(0); for(a each x) {} }"}}).warnings, {"main.cz:1:143 error: The variable 'x' is never used"}));
    // it could be the same array, so it loops over a copy
    CHECK(StringEq(check_owning("var a = new(Array [1]); let v: Array<int>* = a; for(*v each x) a.add(x); free(move a);"), {}));

    const std::string empty = " for(move a each p) free(move p);";
    const Wrong wrong =
    {
        {"for(1 each x) { _ = x; }", {"main.cz:2:19 Expected a #array, #dictionary or struct with next, or with size and get but found i64"}},
        {"for(Array [1] each a, b) { _ = a + b; }", {"main.cz:2:34 A #array only has values, but got 2 names after each"}},
        {"for(Map {(1: 1)} each a) { _ = a; }", {"main.cz:2:37 Expected a key and a value after each but got 1 name(s), use _ for the ones that aren't needed"}},
        {"for(Array [1] each x) { x = 2; }", {"main.cz:2:39 Can't change 'x', it is only the value in the loop"}},
        {"let a = new(Array [1]); for(a each x) { _ = x; } free(move a);", {"main.cz:2:43 Expected a #array, #dictionary or struct with next, or with size and get but found Array<i64>&", "main.cz:2:43 note: write *a to use what it points to"}},
        {"var a = Array [1]; for(a each x) { a.add(x); }", {"main.cz:2:38 'a' is changed in the loop, so it can't be looped over", "main.cz:2:38 note: store a copy in a variable and loop over that"}},
        {"var a = Array [new(1)]; for(a each x) { a.add(new(*x)); }" + empty, {"main.cz:2:43 'a' is changed in the loop, so it can't be looped over", "main.cz:2:43 note: loop over the index instead, or write move a to own the values"}},
        {"let a = Array [new(1)]; for(a each p) free(move p);" + empty, {"main.cz:2:58 Can't move 'p', it is only the value in the loop"}},
        {"let a = Array [new(1)]; for(a each p) { let q = p; _ = q; }" + empty, {"main.cz:2:63 'p' can't be copied, since i64& could own something", "main.cz:2:50 note: write move before what is looped over to own the values"}},
        {"let a = Array [new(1)]; for(move a each _) {}", {"main.cz:2:55 i64& could own something that would be lost, give it a name and move or free it"}},
        {"let a = Array [new(1)]; for(move a each p) { _ = *p; }", {"main.cz:2:55 'p' could still own something at the end of its scope, move or free it first"}},
        {"let a = Array [new(1)]; for(move a each p) { free(move p); if(1 == 1) { return; } }", {"main.cz:2:87 The values that are left in the loop would be lost at this return", "main.cz:2:43 note: moved here"}},
        {"let a = Array [new(1)];" + empty + " _ = a.size();", {"main.cz:2:76 'a' is moved, so it can't be used until it gets a new value", "main.cz:2:43 note: moved here"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_owning(code), errors));
    }

    CHECK(StringEq(check_errors("struct S { [owns_nothing] static func f() {} [owns_nothing] func g() {} } func main() { S.f(); S{}.g(); }"), {"main.cz:1:13 owns_nothing can only be used on parameters, and on functions that are called on a struct"}));
}

TEST_CASE("checker break and continue", "[checker]")
{
    CHECK(StringEq(check_owning("let p = new(1); while(true) { if(*p == 1) { free(move p); break; } }"), {}));
    CHECK(StringEq(check_owning("for(Array [new(1)] each p) { if(*p == 1) { free(move p); continue; } free(move p); }"), {}));
    CHECK(StringEq(check_owning("var p: int&? = null; for(var i = 0; i < 4; i += 1) { if(p != null) { continue; } p = new(i); } if(p != null) { free(move p); }"), {}));
    // a break in a inner loop is only for that loop
    CHECK(StringEq(check_errors("func main(): int { while(true) { while(true) { break; } } }"), {}));
    CHECK(StringEq(check_errors("func main(): int { for(;;) { break; } }"), {"main.cz:1:6 'main' doesn't always return a value"}));
    CHECK(StringEq(check_errors("func main() { while(true) { f(); } } func f() { break; }"), {"main.cz:1:49 There is no loop or switch to break out of"}));
    CHECK(StringEq(check_errors("enum union U { A {} } func main() { f(.A{}); } func f(u: U) { switch(u) { case A: continue; } }"), {"main.cz:1:83 There is no loop to continue"}));
    CHECK(StringEq(check_owning("} func f(p: int*?): int { while(p == null) { if(1 == 2) { break; } } return *p;"), {"main.cz:2:92 'p' could be null, check that p != null first"}));
    CHECK(StringEq(check_owning("} func f(p: int*?): int { while(p == null) { if(1 == 2) { return 1; } } return *p;"), {}));

    const Wrong wrong =
    {
        {"continue;", {"main.cz:2:15 There is no loop to continue"}},
        {"while(true) { let p = new(1); break; }", {"main.cz:2:45 'p' could still own something at this break, move or free it first", "main.cz:2:33 note: declared here"}},
        {"while(true) { let p = new(1); if(*p == 1) { continue; } free(move p); }", {"main.cz:2:59 'p' could still own something at this continue, move or free it first", "main.cz:2:33 note: declared here"}},
        {"let p = new(1); while(true) { free(move p); continue; }", {"main.cz:2:50 'p' is moved in a loop, so it needs a new value before the loop continues"}},
        {"let p = new(1); for(var i = 0; i < 2; i += 1) { if(i == 1) { free(move p); break; } }", {"main.cz:2:19 'p' isn't always moved, so it could still own something at the end of its scope", "main.cz:2:81 note: moved here"}},
        {"for(Array [new(1)] each p) { free(move p); break; }", {"main.cz:2:58 The values that are left in the loop would be lost at this break", "main.cz:2:19 note: moved here"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_owning(code), errors));
    }
}

namespace
{
    const std::string trait_start =
        "trait Sized { func size(): int; } trait ArrayLike<T> { func size(): int; func get(i: int): T; } trait Growing<T> { proc mut add(value: T); } "
        "trait Copied { func copied(times: int): Self; static func make(): Self; } trait Any {} "
        "struct Range: ArrayLike<int> { n: int; func size(): int { return this.n; } func get(index: int): int { return index; } } "
        "struct Dolly: Copied { func copied(times: int): Dolly { _ = times; return Dolly{}; } static func make(): Dolly { return Dolly{}; } } "
        "struct Bag<T>: ArrayLike<T>, Growing<T> { v: T; func size(): int { return 1; } func get(i: int): T { _ = i; return this.v; } proc mut add(value: T) { this.v = value; } } "
        "struct Box<T: Sized> { v: T; func twice(): int { return this.v.size() * 2; } } "
        "func len<T: Sized>(t: T): int { return t.size(); } func first<L: ArrayLike<T>, T>(a: L): T { return a.get(0); }\n";

    std::vector<std::string>
    check_traits(const std::string& code)
    {
        return check_errors(trait_start + code);
    }
}


TEST_CASE("checker traits", "[checker]")
{
    CHECK(StringEq(check_traits("func main() { let r = Range{n: 1}; let x: int = first(r) + len(r) + Box<Range>{v: r}.twice(); _ = x; }"), {}));
    CHECK(StringEq(check_traits("func f<T: Copied>(t: T): T { _ = T.make(); return t.copied(2).copied(1); } func main() { let d: Dolly = f(Dolly{}); _ = d; }"), {}));
    CHECK(StringEq(check_traits("proc f<L: Growing<T> + ArrayLike<T>, T>(mut a: L): T { a.add(a.get(0)); return first(a); } proc main() { var b = Bag<string>{v: \"\"}; let s: string = f(mut b); _ = s; }"), {}));
    CHECK(StringEq(check_traits("func f<T: Any>(t: T): T { return t; } func main() { _ = f(1); _ = f(\"\"); }"), {}));
    // nothing is known about U, so it could work
    CHECK(StringEq(check_traits("func f<T: Sized, U>(t: T, u: U): int { return t.size() + u.a.b(1) + u; } func main() {}"), {}));
    // a struct can have a trait without saying it
    CHECK(StringEq(check_traits("struct A { func size(): int { return 1; } } func main() { _ = len(A{}); struct B: Sized { func size(): int { return 1; } } _ = len(B{}); }"), {}));

    const Wrong wrong =
    {
        // the call
        {"struct AStruct {} func main() { let a = AStruct{}; _ = first(a); }", {"main.cz:2:62 Can't pass 'a' to 'first', since AStruct doesn't satisfy ArrayLike<T>", "main.cz:1:61 note: there is no func 'size()'", "main.cz:1:79 note: there is no func 'get(_:)'"}},
        {"struct A { proc mut size(): int { return 1; } func get(i: int, x: int): int { return i + x; } } func main() { _ = first(A{}); }", {"main.cz:2:121 Can't pass 'A{}' to 'first', since A doesn't satisfy ArrayLike<T>", "main.cz:2:21 note: 'size()' needs to be a func", "main.cz:2:21 note: 'size()' can't be mut", "main.cz:2:52 note: 'get(_:x:)' needs to be 'get(_:)'"}},
        {"struct A { func size(): int { return 1; } func get(i: string): int { _ = i; return 1; } } func f<T: ArrayLike<int>>(t: T) { _ = t; } func main() { f(A{}); }", {"main.cz:2:150 Can't pass 'A{}' to 'f', since A doesn't satisfy ArrayLike<i64>", "main.cz:2:52 note: 'get(_:)' needs to have i64 as the type of 'i', but it is string"}},
        {"struct A { static func size(): int { return 1; } } func main() { _ = len(A{}); }", {"main.cz:2:74 Can't pass 'A{}' to 'len', since A doesn't satisfy Sized", "main.cz:2:24 note: 'size()' can't be static"}},
        {"struct A { func add(move value: int) { _ = value; } } proc f<T: Growing<int>>(t: T) { _ = t; } func main() { f(A{}); }", {"main.cz:2:112 Can't pass 'A{}' to 'f', since A doesn't satisfy Growing<i64>", "main.cz:2:26 note: 'add(_:)' can't have move before 'value'"}},
        {"func main() { _ = len(1); }", {"main.cz:2:23 Can't pass '1' to 'len', since i64 doesn't satisfy Sized", "main.cz:2:23 note: only structs have functions"}},
        {"func main() { let r = Range{n: 1}; _ = Box<Dolly>{v: Dolly{}}.twice() + len(r); }", {"main.cz:2:40 Can't use Dolly as 'T' in 'Box', since it doesn't satisfy Sized", "main.cz:1:20 note: there is no func 'size()'"}},
        {"func f<T: ArrayLike<string>>(t: T) { _ = t; } func main() { f(Range{n: 1}); }", {"main.cz:2:63 Can't pass 'Range{n: 1}' to 'f', since Range doesn't satisfy ArrayLike<string>", "main.cz:1:309 note: 'get(_:)' needs to return string, but it returns i64"}},
        // the struct
        {"struct A: Sized, Copied { func size(): string { return \"\"; } } func main() {}", {"main.cz:2:11 A doesn't satisfy Sized", "main.cz:2:32 note: 'size()' needs to return i64, but it returns string", "main.cz:2:18 A doesn't satisfy Copied", "main.cz:1:162 note: there is no func 'copied(_:)'", "main.cz:1:200 note: there is no static func 'make()'"}},
        {"struct A<T>: Sized { v: T; } func main() {}", {"main.cz:2:14 A doesn't satisfy Sized", "main.cz:1:20 note: there is no func 'size()'"}},
        {"struct A<T>: Sized { v: T; func size(): T { return this.v; } } func main() { _ = A<int>{v: 1}; _ = A<bool>{v: true}; }", {"main.cz:2:14 A<bool> doesn't satisfy Sized", "main.cz:2:100 note: in 'A<bool>' that is used here", "main.cz:2:33 note: 'size()' needs to return i64, but it returns bool"}},
        {"struct A: Nope, Dolly, ArrayLike {} func main() {}", {"main.cz:2:11 There is no trait named 'Nope'", "main.cz:2:17 'Dolly' isn't a trait", "main.cz:2:24 'ArrayLike' needs 1 type argument(s) but got 0"}},
        // the generic code, also if nothing uses it
        {"func f<T: Sized>(t: T): int { return t.n; } func main() {}", {"main.cz:2:40 There is no field named 'n' in T", "main.cz:2:40 note: only the functions in the traits of T can be used"}},
        {"func f<T: Sized>(t: T): int { return t.get(0); } func main() { _ = f(Range{n: 1}); }", {"main.cz:2:40 There is no function named 'get' in T", "main.cz:2:40 note: only the functions in the traits of T can be used"}},
        {"func f<T: Sized>(t: T): T { _ = t; return T{}; } func main() {}", {"main.cz:2:43 T could be any type with the traits, so it isn't known what fields it has"}},
        {"func f<T: Copied>(t: T): int { return len(t); } func main() {}", {"main.cz:2:43 Can't pass 't' to 'len', since T doesn't satisfy Sized", "main.cz:1:20 note: there is no func 'size()'"}},
        {"struct A<T: Sized> { v: T; func f(): int { return this.v.n; } } func main() {}", {"main.cz:2:58 There is no field named 'n' in T", "main.cz:2:58 note: only the functions in the traits of T can be used"}},
        // the trait
        {"trait A { func a(): Nope; func a(): int; } func main() {}", {"main.cz:2:32 'a()' is already declared in 'A'", "main.cz:2:16 note: declared here", "main.cz:2:21 There is no type named 'Nope'"}},
        {"func f(a: Sized) { _ = a; } func main() {}", {"main.cz:2:11 'Sized' is a trait and not a type, write <T: Sized> after the name of the function and use T instead"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_traits(code), errors));
    }

    CHECK(StringEq(check_files({{"main.cz", "trait A { func a(); } struct B: C { func c() {} func d() {} } trait C { func c(); } func main() { _ = B{}; }"}}).warnings, {"main.cz:1:7 The trait 'A' is never used", "main.cz:1:54 The func 'B.d' is never used"}));
    CHECK(StringEq(check_files({{"main.cz", "from other import A, f; struct B { func a(): int { return 1; } } func main() { _ = f(B{}); }"},
        {"other.cz", "export trait A { func a(): int; } export func f<T: A>(t: T): int { return t.a(); }"}}).warnings, {"main.cz:1:19 The import 'A' is never used"}));
}

TEST_CASE("checker for each with next", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        const std::string nullish = "export trait Nullish { func has_value(): bool; func get(): #auto; }";
        const std::string memory =
            "[cpp(code: \"\")] export func new<T>(move value: T): T& #imply_after(*return == value);"
            "[cpp(code: \"\")] export func free<T>([owns_nothing] move pointer: T&?);";
        const std::string start =
            "from nullish import Nullish; from memory import new, free; [cpp(code: \";\")] proc print(s: string); "
            "struct May<T>: Nullish { value: T; has: bool; func has_value(): bool { return this.has; } func get(): #auto #imply_require(this.has == true) { return this.value; } }\n"
            "struct Up { at: int; proc mut next(): May<int> { this.at += 1; return May<int>{value: this.at, has: this.at < 5}; } } trait Sequence<T> { proc mut next(): May<T>; }\n"
            "struct Map<S: Sequence<T>, T, R> { s: S; f: (x: T) => R; proc mut next(): May<R> { let x = this.s.next(); return May<R>{value: this.f(x.value), has: x.has}; } }\n";
        return check_files({{"std/nullish.cz", nullish}, {"memory.cz", memory}, {"main.cz", start + code}}).errors;
    };
    const std::string ok[] =
    {
        // the loop changes a copy
        "func main() { let a = Up{at: 1}; for(a each x) { let y: int = x; _ = y; } for(a each _) { break; } for(Up{at: 1} each x) { if(x == 2) { continue; } } }",
        "func sum<S: Sequence<int>>(s: S): int { var r = 0; for(s each x) { r += x; } return r; } func main() { _ = Up{at: 1} |> sum; }",
        "func map<S: Sequence<T>, T, R>(s: S, _ f: (x: T) => R): Map<S, T, R> { return Map<S, T, R>{s: s, f: f}; } func main() { for(Up{at: 1} |> map([](x) => \"a\") |> map([](x) => x + \"b\") each x) { let y: string = x; _ = y; } }",
        "struct A #extend Up { } func main() { for(A{at: 1} each x) { _ = x; } }",
        // a pointer, that the loop owns if it is a T&
        "struct A { proc mut next(): int&? { return new(1); } } func main() { for(A{} each x) { let y = *x; free(move x); if(y == 1) { break; } } }",
        "struct A { p: int*?; proc mut next(): int*? { let r = this.p; this.p = null; return r; } } func main() { let n = new(1); for(A{p: n} each x) { _ = *x; } free(move n); }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }
    const Wrong wrong =
    {
        {"struct A { proc mut next(): int { return 1; } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:4:67 Expected a #array, #dictionary or struct with next, or with size and get but found A", "main.cz:4:21 note: 'next()' needs to return a pointer that can be null or a struct with the trait Nullish, but it returns i64"}},
        {"struct A { proc mut next() { } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:4:52 Expected a #array, #dictionary or struct with next, or with size and get but found A", "main.cz:4:21 note: 'next()' needs to return a pointer that can be null or a struct with the trait Nullish, but it returns nothing"}},
        {"struct A { proc mut next(x: int): int*? { _ = x; return null; } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:4:85 Expected a #array, #dictionary or struct with next, or with size and get but found A", "main.cz:4:85 note: there is no func 'next()' in A"}},
        {"struct A { proc mut next(): May<int&> { return May<int&>{value: new(1), has: true}; } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:4:107 Expected a #array, #dictionary or struct with next, or with size and get but found A", "main.cz:4:21 note: 'next()' returns May<i64&>, that could own something that would be lost"}},
        {"struct A { proc mut next(): int&? { return new(1); } } func main() { for(A{} each x) { } for(A{} each _) { } }", {"main.cz:4:83 'x' could still own something at the end of its scope, move or free it first", "main.cz:4:103 i64& could own something that would be lost, give it a name and move or free it"}},
        {"struct A { p: int&; proc mut next(): int*? { return null; } } func main() { let a = A{p: new(1)}; for(a each x) { _ = x; } for(A{p: new(2)} each x) { _ = x; } free(move a.p); }", {"main.cz:4:103 The loop uses a copy of 'a', and it can't be copied since it could own something", "main.cz:4:128 This A could own something that would be lost, store it in a variable first"}},
        {"struct A { proc mut next(): int*? { print(\"\"); return null; } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:4:83 func 'main' can't call proc 'A.next', since it affects more than its arguments", "main.cz:4:21 note: 'A.next' calls 'print'"}},
        {"func main() { for(Up{at: 1} each a, b) { _ = a; } }", {"main.cz:4:34 Up only has values, but got 2 names after each"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("checker for each with size and get", "[checker]")
{
    CHECK(StringEq(check_traits("func f<T: ArrayLike<int>>(t: T): int { var r = 0; for(t each x) { r += x; } return r; } struct E #extend Range { } func main() { _ = f(Range{n: 1}); let e = E{n: 1}; for(e each x) { let y: int = x; _ = y; } for(Range{n: 2} each _) { break; } }"), {}));
    CHECK(StringEq(check_traits("func f<L: ArrayLike<T>, T>(a: L): T { for(a each x) { return x; } return a.get(0); } func main() { let s: string = f(Bag<string>{v: \"\"}); _ = s; }"), {}));
    // get makes a new value each time, that the loop owns
    CHECK(StringEq(check_owning("for(R{} each p) { if(*p == 1) { free(move p); break; } free(move p); } } struct R { func size(): int { return 1; } func get(i: int): int& { return new(i); }"), {}));

    const Wrong wrong =
    {
        {"func main() { for(Dolly{} each x) { _ = x; } }", {"main.cz:2:19 Expected a #array, #dictionary or struct with next, or with size and get but found Dolly", "main.cz:2:19 note: there is no func 'size()' in Dolly", "main.cz:2:19 note: there is no func 'get(_:)' in Dolly"}},
        {"func main() { for(Range{n: 1} each a, b) { _ = a + b; } }", {"main.cz:2:36 Range only has values, but got 2 names after each"}},
        {"struct A { proc size(): int { return 1; } func get(i: string) { _ = i; } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:2:94 Expected a #array, #dictionary or struct with next, or with size and get but found A", "main.cz:2:17 note: 'size()' needs to be a func", "main.cz:2:48 note: 'get(_:)' needs to have i64 as the type of 'i'", "main.cz:2:48 note: 'get(_:)' needs to return a value"}},
        {"struct A { func size(): bool { return true; } func get(at i: int): int { return i; } } func main() { for(A{} each x) { _ = x; } }", {"main.cz:2:106 Expected a #array, #dictionary or struct with next, or with size and get but found A", "main.cz:2:106 note: there is no func 'get(_:)' in A", "main.cz:2:17 note: 'size()' needs to return i64"}},
        {"func main() { var r = Range{n: 1}; for(r each x) { r.n += x; } }", {"main.cz:2:40 'r' is changed in the loop, so it can't be looped over", "main.cz:2:40 note: store a copy in a variable and loop over that"}},
        {"func f<T: Sized>(t: T) { for(t each x) { _ = x; } } func main() {}", {"main.cz:2:30 Expected a #array, #dictionary or struct with next, or with size and get but found T", "main.cz:2:30 note: there is no func 'get(_:)' in T", "main.cz:2:30 note: only the functions in the traits of T can be used"}},
        {"func main() { for(Range{n: 1} each x) { x = 1; } }", {"main.cz:2:41 Can't change 'x', it is only the value in the loop"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_traits(code), errors));
    }

    const std::string has_owner = " } struct R { o: int&; func size(): int { return 1; } func get(i: int): int { return *this.o + i; }";
    const Wrong wrong_owners =
    {
        {"let r = R{o: new(1)}; for(move r each x) { _ = x; }" + has_owner, {"main.cz:2:41 The value is only used here and not kept, so it can't be moved"}},
        {"for(R{o: new(1)} each x) { _ = x; }" + has_owner, {"main.cz:2:19 This R could own something that would be lost, store it in a variable first"}},
        {"var r = R{o: new(1)}; for(r each x) { _ = x; free(move r.o); r.o = new(2); } free(move r.o);" + has_owner, {"main.cz:2:41 'r' is changed in the loop, so it can't be looped over", "main.cz:2:41 note: loop over the index instead"}},
        {"for(R{} each p) {} for(R{} each _) {} } struct R { func size(): int { return 1; } func get(i: int): int& { return new(i); }", {"main.cz:2:28 'p' could still own something at the end of its scope, move or free it first", "main.cz:2:47 i64& could own something that would be lost, give it a name and move or free it"}}
    };
    for(const auto& [code, errors]: wrong_owners)
    {
        CAPTURE(code);
        CHECK(StringEq(check_owning(code), errors));
    }
}

TEST_CASE("checker generic typedefs", "[checker]")
{
    const auto check_typedefs = [](const std::string& body)
    {
        return check_errors
        (
            "struct Pair<A, B> { a: A; b: B; static func make(_ a: A, b: B): Pair<A, B> { return Pair<A, B>{a: a, b: b}; } } struct Bag<T> { v: T; }\n"
            "alias Twice<T> = Pair<T, T>; alias Same<A, B> = Pair<A, B>; alias List<T> = Bag<T>; type Stack<T> = Bag<T>; type Id<T> = int; alias Both<T> = struct { l: T; r: T; };\n"
            "enum union Option<T> { Some { v: T }, None {} } alias Maybe<T> = Option<T>; trait Sized { func size(): int; } alias Sizes<T: Sized> = Bag<T>;\n"
            "func same<T>(_ t: T): T { return t; } func left<T>(_ x: Twice<T>): T { return x.a; } func both<T>(_ x: Both<T>): T { return x.l; } func id<T>(_ x: Id<T>): int { return x #as int; }\n"
            + body
        );
    };
    const auto check_main = [&](const std::string& body) { return check_typedefs("func main() { " + body + " }"); };

    CHECK(StringEq(check_main("let t = Twice<int>{a: 1, b: 2}; let p: Pair<int, int> = t; let s: Twice<int> = p; let m = Same.make(1, b: \"\"); _ = left(s) + m.a; _ = both(Both<int>{l: 1, r: 2});"), {}));
    CHECK(StringEq(check_main("let a: Id<int> = 1; let b: Id<string> = 2; _ = id(a) + id(b); let c: Maybe<int> = Maybe<int>.None{}; let d: Option<int> = c; _ = d;"), {}));
    // the type after #as is only a suggestion
    CHECK(StringEq(check_main("let a: Id<int> = 1; let b: int = same(a) #as int; let c: i32 = same(1) #as i32; let d = same(Option<int>.None{}) #as Option<int>; _ = b; _ = c; _ = d;"), {}));

    const Wrong wrong =
    {
        {"let a: Id<int> = 1; let b: Id<string> = a; _ = b;", {"main.cz:5:55 Expected Id<string> but found Id<i64>", "main.cz:5:55 note: add #as Id<string> to convert it"}},
        {"let a: List = 1; let b: List<int, int> = 1; let c: Id = 1; _ = a; _ = b; _ = c;", {"main.cz:5:22 'List' needs 1 type argument(s) but got 0", "main.cz:5:39 'List' needs 1 type argument(s) but got 2", "main.cz:5:66 'Id' needs 1 type argument(s) but got 0"}},
        {"let a: Sizes<int> = 1; _ = a;", {"main.cz:5:35 Expected Bag<i64> but found i64", "main.cz:5:22 Can't use i64 as 'T' in 'Sizes', since it doesn't satisfy Sized", "main.cz:5:22 note: only structs have functions"}},
        {"let a = List; _ = a;", {"main.cz:5:23 'List' is a type, so it has no value"}},
        {"let a = Twice.make(1, b: 2); _ = a;", {"main.cz:5:23 The type arguments of 'Twice' can't be found here, write Twice<T>.make() with the types"}},
        {"_ = id(3);", {"main.cz:5:19 Can't find out what 'T' is in 'id' from the arguments, or from how the result is used", "main.cz:4:140 note: declared here"}},
        {"let a: Id<int> = 1; let b: string = same(a) #as string; _ = b;", {"main.cz:5:51 Can't use Id<i64> as string, #as needs types that are declared from the same type"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_main(code), errors));
    }

    const Wrong wrong_types =
    {
        {"alias L<T> = L<T>; func f(_ a: L<int>) { _ = a; } func main() {}", {"main.cz:5:14 'L' is declared as itself", "main.cz:5:14 note: in 'L<i64>' that is used here"}},
        {"alias L<T> = M<T>; type M<T> = L<T>; func f(_ a: L<int>) { _ = a; } func main() {}", {"main.cz:5:32 'L' is declared as itself", "main.cz:5:14 note: in 'M<i64>' that is used here"}},
        {"alias L<T> = L<Bag<T>>; func f(_ a: L<int>) { _ = a; } func main() {}", {"main.cz:5:14 There are too many types inside of each other in the arguments for 'L'", "main.cz:5:14 note: in 'L<Bag<Bag<Bag<Bag<Bag<Bag<Bag<Bag<Bag<i64>>>>>>>>>>' that is used here"}},
        {"alias L<T> = Nope<T>; alias L<T> = int; alias M<T, T> = int; func main() {}", {"main.cz:5:29 'L' is already declared", "main.cz:5:7 note: declared here", "main.cz:5:52 'T' is already declared", "main.cz:5:49 note: declared here", "main.cz:5:14 There is no generic type named 'Nope'"}},
        {"enum union U { Twice } func main() {}", {"main.cz:5:16 'Twice' is generic, so it can't be used as a variant"}}
    };
    for(const auto& [code, errors]: wrong_types)
    {
        CAPTURE(code);
        CHECK(StringEq(check_typedefs(code), errors));
    }

    CHECK(StringEq(check_files({{"main.cz", "struct Box<T> { v: T; } alias A<T> = Box<T>; [unused] type B<T> = int; func main() {}"}}).warnings, {"main.cz:1:31 The alias 'A' is never used"}));
}


TEST_CASE("checker imported generic typedefs", "[checker]")
{
    CHECK(StringEq(check_files(
    {
        {"main.cz", "from a import Seen, Id; struct Mine {} func f(_ x: Id<Mine>): int { return x #as int; } func main() { let s: Seen<Mine> = Seen<Mine>{v: Mine{}}; _ = s; _ = f(1); }"},
        {"a.cz", "struct Hidden<T> { v: T; } export alias Seen<T> = Hidden<T>; export type Id<T> = int;"}
    }).errors, {}));
}


namespace
{
    std::vector<std::string>
    check_format(const std::string& body)
    {
        return check_files({
            {"main.cz", "from io import print; from memory import new, free; from template import Template;\nstruct S { x: int; } enum union E { A {} } func twice(a: string): string { return a + a; } func s(): string { return \"\"; } proc take(t: Template) { _ = t; } proc change(mut a: int): int { a += 1; return a; }\nproc main() {\n" + body + "\n}"},
            {"std/io.cz", "[cpp(code: \"\")] export proc print(message: string);"},
            {"std/memory.cz", "[cpp(code: \"\")] export func new<T>(move value: T): T&; [cpp(code: \"\", pure: true)] export proc free<T>([owns_nothing] move value: T&);"},
            {"std/array.cz", "[cpp(type: \"std::vector<T>\")] export struct #array Array<T> { [cpp(code: \"\")] func size(): int; [cpp(code: \"\")] func get(index: int): T; func has(index: int): bool { return index < this.size(); } }"},
            {"std/template.cz", "from array import Array; export enum union TemplateValue { Int { value: i64 }, UInt { value: u64 }, F32 { value: f32 }, F64 { value: f64 }, Bool { value: bool }, String { value: string } } export struct Interpolation { value: TemplateValue; expression: string; format: string; } export struct Template { strings: Array<string>; values: Array<Interpolation>; }"}
        }).errors;
    }
}


TEST_CASE("checker format", "[checker]")
{
    CHECK(StringEq(check_format("let a = f\"{1}{2.5}{true}{\"a\"}\"; let b: string = a; let i: i32 = 3; let d: f64 = 1.5; _ = f\"{i:x}{d:.{i}f}{b:>{i}}\"; _ = f\"\";"), {}));
    CHECK(StringEq(check_format("type Name = string; let n: Name = f\"{1}\"; let m: Name = \"a\"; _ = f\"{n}{m:>5}\"; print(n #as string);"), {}));
    CHECK(StringEq(check_format("let a = 1; print(f\"{a}\" |> twice($)); _ = 1 |> f\"{$}\";"), {}));
    CHECK(StringEq(check_format("let s = S{x: 1}; _ = f\"{s}\"; _ = f\"{E.A{}}\"; _ = f\"{print(\"a\")}\"; _ = f\"{null}\"; _ = f\"{unknown}\"; _ = t\"{s}\";"), {"main.cz:4:25 S can't be formatted, only numbers, bool and string", "main.cz:4:37 E.A can't be formatted, only numbers, bool and string", "main.cz:4:53 This doesn't return a value", "main.cz:4:74 It isn't known what type this null has", "main.cz:4:89 There is no variable named 'unknown'", "main.cz:4:107 S can't be formatted, only numbers, bool and string"}));
    CHECK(StringEq(check_format("let a = \"a\"; let i = 1; let f = 1.0; let b = true; _ = f\"{a:d}{a:+}{a:05}{a:#}{a:L}{a:f}{a:c}\"; _ = f\"{i:f}{i:s}{i:?}{i:.2}{i:p}\"; _ = f\"{f:d}{f:s}{f:c}\"; _ = f\"{b:+}{b:c}{b:.1}{b:f}{b:?}\"; _ = f\"{a:{f}}{a:{a}}{a:{s()}}\";"), {"main.cz:4:61 'd' can't be used to format a string, only ints and bool", "main.cz:4:66 The sign '+' can't be used to format a string, only numbers that could be negative", "main.cz:4:71 '0' before the width can't be used to format a string, only numbers and bool", "main.cz:4:77 '#' can't be used to format a string, only numbers and bool", "main.cz:4:82 'L' can't be used to format a string, only numbers and bool", "main.cz:4:87 'f' can't be used to format a string, only f32 and f64", "main.cz:4:92 'c' can't be used to format a string, only ints", "main.cz:4:106 'f' can't be used to format a i64, only f32 and f64", "main.cz:4:111 's' can't be used to format a i64, only string and bool", "main.cz:4:116 '?' can't be used to format a i64, only string", "main.cz:4:121 A precision can't be used to format a i64, only f32, f64 and string", "main.cz:4:127 'p' is only for pointers, and they can't be formatted", "main.cz:4:141 'd' can't be used to format a f32, only ints and bool", "main.cz:4:146 's' can't be used to format a f32, only string and bool", "main.cz:4:151 'c' can't be used to format a f32, only ints", "main.cz:4:165 The sign '+' can't be used to format a bool, only numbers that could be negative", "main.cz:4:170 'c' can't be used to format a bool, only ints", "main.cz:4:175 A precision can't be used to format a bool, only f32, f64 and string", "main.cz:4:181 'f' can't be used to format a bool, only f32 and f64", "main.cz:4:186 '?' can't be used to format a bool, only string", "main.cz:4:201 A width or precision needs to be a int, but this is f32", "main.cz:4:208 A width or precision needs to be a int, but this is string", "main.cz:4:215 A width or precision needs to be a int, but this is string"}));
    CHECK(StringEq(check_format("const c = f\"{1}\"; print(c);"), {"main.cz:4:11 Formatted strings can't be used in a const"}));
    CHECK(StringEq(check_format("let t = t\"{1:any}\"; print(t); let u: string = t\"a\"; take(f\"a\"); take(t\"a\"); take(\"a\"); let v = t\"a\" + t\"b\"; _ = v;"), {"main.cz:4:27 Expected string but found Template", "main.cz:4:47 Expected string but found Template", "main.cz:4:58 Expected Template but found string", "main.cz:4:82 Expected Template but found string", "main.cz:4:101 '+' can't be used with Template"}));
    CHECK(StringEq(check_format("let p = new(5); _ = f\"{*p}\"; _ = f\"{p}\"; free(move p);"), {"main.cz:4:37 i64& can't be formatted, only numbers, bool and string", "main.cz:4:37 note: write *p to use what it points to"}));
    CHECK(StringEq(check_format("let t = t\"{1:any thing %{2}}\"; _ = t.strings; for(t.values each v) { switch(v.value) { case Int(i): _ = i.value + 1; break; case UInt(i): _ = i.value; break; case F32(i): _ = i.value; break; case F64(i): _ = i.value; break; case Bool(i): _ = i.value; break; case String(i): _ = i.value; break; } }"), {}));
    CHECK(StringEq(check_format("var a = 1; while(a < 3) { _ = f\"{a} {change(mut a)}\"; }"), {}));

    // syntax errors
    CHECK(StringEq(check_format("let a = 1; _ = f\"{}\";"), {"main.cz:4:18 Expected a value between { and }, write {{ to get a { in the string"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{:>5}\";"), {"main.cz:4:18 Expected a value between { and }, write {{ to get a { in the string"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a b}\";"), {"main.cz:4:21 Expected ':' or '}' after the value but found 'b'"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a:q}\";"), {"main.cz:4:21 Unexpected 'q' in the format, it needs to be [[fill]align][sign][#][0][width][.precision][L][type]"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a:5%}\";"), {"main.cz:4:21 Unexpected '%' in the format, it needs to be [[fill]align][sign][#][0][width][.precision][L][type]"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a:.f}\";"), {"main.cz:4:21 Expected a number or {value} after the . in the format"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a:99999999999}\";"), {"main.cz:4:21 The width is too large"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a:{}}\";"), {"main.cz:4:21 Expected a value between { and }, write {{ to get a { in the string"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a:{b:3}}\";"), {"main.cz:4:23 Expected '}' after the value in the format but found ':'"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{(a}\";"), {"main.cz:4:21 Expected ')' after expression but found '}'"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"{a\";"), {"main.cz:4:18 There is no } for this {, write {{ to get a { in the string"}));
    CHECK(StringEq(check_format("let a = 1; _ = f\"a } b\";"), {"main.cz:4:20 Write }} to get a } in the string"}));
    CHECK(StringEq(check_format("let a = 1; _ = t\"{a:anything % {a}}\";"), {}));
    CHECK(StringEq(check_format("let a = 1; _ = fuel(f: 1);"), {"main.cz:4:16 There is no function named 'fuel'"}));

    // the module needs to be the one from the standard library
    CHECK(StringEq(check_errors("func main() { _ = f\"{1}\"; _ = t\"\"; }"), {"main.cz:1:31 Unable to find module 'std/template', t-strings need it"}));
    CHECK(StringEq(check_files({{"main.cz", "func main() { _ = t\"\"; }"}, {"std/template.cz", "export struct Template { strings: string; }"}}).errors, {"main.cz:1:19 t-strings can't be used, the module 'template' isn't the one from the standard library"}));
    CHECK(StringEq(check_files({{"main.cz", "func main() { _ = t\"\"; }"}, {"std/template.cz", "struct Template { strings: string; }"}, {"template.cz", ""}}).errors, {"main.cz:1:19 t-strings can't be used, the module 'template' isn't the one from the standard library"}));
}


TEST_CASE("checker attributes after", "[checker]")
{
    // both before and after
    CHECK(StringEq(check_errors("[cpp(name: 'g')] func f(a: int): int; #attribute [cpp(code: '''\n    return a;\n''')] func h([unused] b: int): int { let c = 1; #attribute [unused] return 2; }"), {"main.cz:1:1 There is no 'main' function"}));
    CHECK(StringEq(check_errors("[cpp(code: '')] func f(); #attribute [cpp(code: '')]"), {"main.cz:1:43 There is already code for this function", "main.cz:1:1 There is no 'main' function"}));
    CHECK(StringEq(check_errors("func f(); #attribute [unused] func g() { } #attribute [cpp(code: '')]"), {"main.cz:1:6 'f' needs a body, or a cpp attribute with code", "main.cz:1:36 'g' can't have a body, since it is implemented in C++", "main.cz:1:1 There is no 'main' function"}));
    CHECK(StringEq(check_files({{"main.cz", "proc main() { } func f() { } #attribute [unused] func g() { } struct A { } #attribute [unused] const b = 1; #attribute [unused] type C = int;"}}).warnings, {"main.cz:1:55 The func 'g' is never used", "main.cz:1:134 The type 'C' is never used"}));
}


TEST_CASE("checker nullish", "[checker]")
{
    const auto check_nullish = [](const std::string& code)
    {
        return check_files
        ({
            {
                "main.cz",
                "from nullish import Nullish; from memory import new, free; func main() {}\n"
                "struct Car { fuel: int; next: Car&?; func get_fuel(): int { return this.fuel; } func maybe(): Car*? { return this.next; } func fuel_after(f: int): int { return this.fuel - f; } proc mut refuel(f: int) { this.fuel += f; } }\n"
                "struct Opt<T>: Nullish { data: enum union { None {}, Value { value: T } }; #imply_var { has: bool => .data == .Value; } func has_value(): bool #imply_result(return == true => has == true) { return this.data == .Value; } func get(): #auto #imply_require(has == true) { return this.data.value; } proc mut set(v: T) #imply_after(has == true) { this.data = .Value{value: v}; } }\n"
                "struct Loose { v: int; func has_value(): bool { return this.v > 0; } func get(): int { return this.v; } } struct Fixed: Nullish { v: int; func has_value(): bool { return this.v > 0; } func get(): int { return this.v; } } struct Ext #extend Fixed { w: int; }\n"
                + code
            },
            {"std/nullish.cz", "export trait Nullish { func has_value(): bool; func get(): #auto; }"},
            {"std/memory.cz", "export func new<T>(move value: T): T& #imply_after(*return == value); #attribute [cpp(code: 'c')] export func free<T>([owns_nothing] move pointer: T&?); #attribute [cpp(code: 'c')] export proc take<T>(mut pointer: T&?): T&? #imply_after(pointer == null); #attribute [cpp(code: 'c')]"}
        }).errors;
    };

    SECTION("pointers")
    {
        CHECK(StringEq(check_nullish("func f(c: Car*?): int { return c?.fuel ?? c?.next?.get_fuel() ?? c?.maybe()?.next?.fuel ?? 0; }"), {}));
        CHECK(StringEq(check_nullish("func f(c: Car*?, d: Car*): Car* { return c ?? d; } func g(c: Car*?): Car*? { return c?.next ?? c; } func h(c: Car*?): Car*? { return c?.next; }"), {}));
        CHECK(StringEq(check_nullish("func f(c: Car*?): Car* { return c ?? c; } func g(c: Car*?): Car& { return c?.next; }"), {"main.cz:5:33 Expected Car* but this Car*? could be null, store it in a variable and check it first", "main.cz:5:75 Expected Car& but found Car*?"}));
        CHECK(StringEq(check_nullish("func f(c: Car*, d: Car&): Car* { let x = c?.next; return d ?? c; }"), {"main.cz:5:43 Car* can never be null, so use . instead of ?.", "main.cz:5:60 Car& can never be null, so ?? does nothing"}));
        CHECK(StringEq(check_nullish("func f(c: Car*?): int { return c?.fuel; } func g(c: Car*?): bool { return c?.fuel == 1; } func h(c: Car*?): int { return c?.fuel ?? true; }"), {"main.cz:5:32 This could be missing and i64 can't be null, write (c?.fuel ?? value) with the value to use then", "main.cz:5:75 This could be missing and i64 can't be null, write (c?.fuel ?? value) with the value to use then", "main.cz:5:133 Expected i64 but found bool"}));
        CHECK(StringEq(check_nullish("func f(a: int): int { return a ?? 1; } func g(a: string): string { return a?.b ?? a; }"), {"main.cz:5:32 '??' needs a pointer that can be null or a struct with the trait Nullish, but this is i64", "main.cz:5:76 '?.' needs a pointer that can be null or a struct with the trait Nullish, but this is string"}));
        CHECK(StringEq(check_nullish("const a = 1 ?? 2; func f() { null ?? null; }"), {"main.cz:5:13 '??' needs a pointer that can be null or a struct with the trait Nullish, but this is i64", "main.cz:5:11 ?? and ?. can't be used in a const", "main.cz:5:30 It isn't known what type this null has", "main.cz:5:38 It isn't known what type this null has", "main.cz:5:30 This does nothing, only calls can be used as statements"}));
    }

    SECTION("ownership")
    {
        CHECK(StringEq(check_nullish("func f(move c: Car&?): Car& { return move c ?? new(Car{fuel: 1, next: null}); } func g(move c: Car&?): Car&? { return move c ?? null; }"), {}));
        CHECK(StringEq(check_nullish("func f(move c: Car&?): Car& { return c ?? new(Car{fuel: 1, next: null}); }"), {"main.cz:5:38 The right side of ?? gives away a pointer, but 'c' would still own the one to the left", "main.cz:5:38 note: write move c to give it away"}));
        CHECK(StringEq(check_nullish("func f(move c: Car&?, d: Car*): Car* { return move c ?? d; }"), {"main.cz:5:57 Expected Car& but found Car*"}));
        CHECK(StringEq(check_nullish("func f(move c: Car&?, move d: Car&): Car& { return move c ?? move d; }"), {"main.cz:5:45 'd' isn't always moved, so it could still own something at this return", "main.cz:5:62 note: moved here"}));
        CHECK(StringEq(check_nullish("func f(move c: Car&?): Car&? { return move c?.next; } func make(): Car&? { return null; } func g(): int { return make()?.fuel ?? 1; }"), {"main.cz:5:39 Something that could be missing can't be moved, check that first and use . instead of ?.", "main.cz:5:114 This Car&? could own something that would be lost, store it in a variable first"}));
    }

    SECTION("statements")
    {
        CHECK(StringEq(check_nullish("proc f(mut c: Car&?) { c?.refuel(1); c?.next?.refuel(2); c?.get_fuel(); (c?.maybe()); }"), {"main.cz:5:73 This does nothing, only calls can be used as statements"}));
        CHECK(StringEq(check_nullish("proc f(c: Car*?) { c?.fuel; c?.refuel(1); _ = c?.fuel; }"), {"main.cz:5:20 This does nothing, only calls can be used as statements", "main.cz:5:29 Can't modify 'c', the parameter isn't marked with mut", "main.cz:5:47 This could be missing and i64 can't be null, write (c?.fuel ?? value) with the value to use then"}));
        CHECK(StringEq(check_nullish("proc f(mut c: Car&?) { c?.fuel = 1; c?.fuel += 1; c?.fuel ??= 1; inc(mut c?.fuel); } proc inc(mut a: int) { a += 1; }"), {"main.cz:5:25 There could be nothing to change, check 'c' first and use . instead of ?.", "main.cz:5:38 There could be nothing to change, check 'c' first and use . instead of ?.", "main.cz:5:52 There could be nothing to change, check 'c' first and use . instead of ?.", "main.cz:5:75 There could be nothing to change, check 'c' first and use . instead of ?."}));
        CHECK(StringEq(check_nullish("proc f(mut c: Car&?): int { c ??= new(Car{fuel: 1, next: null}); return c.fuel; }"), {}));
        CHECK(StringEq(check_nullish("proc f(mut o: Opt<int>): int { o ??= 1; return o.get(); }"), {}));
        CHECK(StringEq(check_nullish("proc f(mut o: Opt<int>, mut a: Fixed, mut b: int, c: Car*?) { o ??= true; a ??= 1; b ??= 1; c ??= null; }"), {"main.cz:5:69 Expected i64 but found bool", "main.cz:5:77 To use '??=', Fixed needs to have a proc mut set(_:)", "main.cz:5:86 '??=' needs a pointer that can be null or a struct with the trait Nullish, but this is i64", "main.cz:5:93 Can't change 'c', the parameter isn't marked with mut"}));
    }

    SECTION("what is known")
    {
        CHECK(StringEq(check_nullish("func f(c: Car*?): int { let n = c?.next; if(n != null) { return n.fuel; } return c.fuel; }"), {"main.cz:5:82 'c' could be null, check that c != null first"}));
        CHECK(StringEq(check_nullish("func f(c: Car*?, d: Car*): int { let n = c ?? d; return n.fuel + c.fuel; }"), {"main.cz:5:66 'c' could be null, check that c != null first"}));
        CHECK(StringEq(check_nullish("func f(c: Car*?): int { return c?.next?.fuel ?? c.fuel; }"), {"main.cz:5:49 'c' could be null, check that c != null first"}));
        CHECK(StringEq(check_nullish("func f(o: Opt<int>): int { return (o ?? 1) + o.get(); }"), {"main.cz:5:46 'get' can only be called when it is known that has == true", "main.cz:3:239 note: required here", "main.cz:3:126 note: call 'has_value' first and check that it returns true"}));
        CHECK(StringEq(check_nullish("proc clear(mut c: Car*?): int { c = null; return 1; } proc f(mut c: Car*?): int { return c?.fuel_after(clear(mut c)) ?? 1; }"), {}));
        CHECK(StringEq(check_nullish("func f(c: Car*?): Car*? { var x = c; while(x != null) { x = x?.next ?? c; } return x; }"), {}));
    }

    SECTION("structs")
    {
        CHECK(StringEq(check_nullish("func f(o: Opt<int>, e: Ext, a: Fixed): int { return o ?? e ?? a ?? 1; } func g(o: Opt<Car&>): int { return o?.next?.fuel ?? o?.get_fuel() ?? 1; } func h(o: Opt<Car&>, c: Car*): Car* { return o ?? c; }"), {}));
        CHECK(StringEq(check_nullish("func f(a: Loose): int { return a ?? 1; } func g(a: Loose): int { return a?.v ?? 1; }"), {"main.cz:5:34 '??' needs a pointer that can be null or a struct with the trait Nullish, but this is Loose", "main.cz:4:8 note: add : Nullish after the name, it is in the std/nullish module", "main.cz:5:74 '?.' needs a pointer that can be null or a struct with the trait Nullish, but this is Loose", "main.cz:4:8 note: add : Nullish after the name, it is in the std/nullish module"}));
        CHECK(StringEq(check_nullish("func f(a: Fixed): int { return a ?? 'a'; } func g(a: Fixed): Fixed { return a ?? a; }"), {"main.cz:5:37 Expected i64 but found string", "main.cz:5:82 Expected i64 but found Fixed", "main.cz:5:77 Expected Fixed but found i64"}));
        CHECK(StringEq(check_nullish("func f(o: Opt<Car*?>): int { return o?.fuel ?? 1; } func g(o: Opt<Car*?>): Car*? { return o ?? null; }"), {"main.cz:5:37 get() returns a pointer that could be null too, write (o ?? null) to handle both"}));
        CHECK(StringEq(check_nullish("func make(): Opt<int> { return Opt<int>{data: .None{}}; } func f(): int { return make() ?? 1; }"), {}));
        CHECK(StringEq(check_nullish("struct A: Nullish { a: int; func has_value(): int { return 1; } proc get() { } }"), {"main.cz:5:11 A doesn't satisfy Nullish", "main.cz:5:34 note: 'has_value()' needs to return bool, but it returns i64", "main.cz:5:70 note: 'get()' needs to be a func", "main.cz:5:70 note: 'get()' needs to return something"}));
        CHECK(StringEq(check_nullish("func f<T: Nullish>(a: T): bool { _ = a ?? 1; return a.has_value(); } func g(a: Fixed): bool { return f(a); } func h(a: Loose): bool { return f(a); }"), {"main.cz:5:40 '??' needs a pointer that can be null or a struct with the trait Nullish, but this is Loose", "main.cz:5:142 note: in 'f<Loose>' that is used here", "main.cz:4:8 note: add : Nullish after the name, it is in the std/nullish module"}));
    }

    // it has to be the one from the module
    CHECK(StringEq(check_errors("trait Nullish { func has_value(): bool; func get(): int; } struct A: Nullish { a: int; func has_value(): bool { return true; } func get(): int { return this.a; } } func f(a: A): int { return a ?? 1; } func main() {}"), {"main.cz:1:194 '??' needs a pointer that can be null or a struct with the trait Nullish, but this is A", "main.cz:1:67 note: add : Nullish after the name, it is in the std/nullish module"}));
}


TEST_CASE("checker type as mut argument", "[checker]")
{
    CHECK(StringEq(check_errors("struct A { a: int; } proc f(mut a: int) { a = 1; } proc main() { f(mut A.a); f(A.a); }"), {"main.cz:1:72 'A' is a type, so it has no value", "main.cz:1:80 'f' modifies 'a', add mut before the argument", "main.cz:1:80 'A' is a type, so it has no value"}));
    CHECK(StringEq(check_errors("struct A { a: int; } proc f<T>(mut a: T) { _ = a; } proc main() { f(mut A.a); f(A.a); }"), {"main.cz:1:73 'A' is a type, so it has no value", "main.cz:1:81 'A' is a type, so it has no value"}));
}


TEST_CASE("checker traits with auto", "[checker]")
{
    const std::string trait = "func main() {} trait A { func get(): #auto; }\n";
    CHECK(StringEq(check_errors(trait + "struct B: A { b: int; func get(): int { return this.b; } } struct C: A { c: int; func get(): #auto { return this; } }"), {}));
    CHECK(StringEq(check_errors(trait + "struct B: A { b: int; proc get() { } } struct C: A { c: int; func get() { } }"), {"main.cz:2:11 B doesn't satisfy A", "main.cz:2:28 note: 'get()' needs to be a func", "main.cz:2:28 note: 'get()' needs to return something", "main.cz:2:50 C doesn't satisfy A", "main.cz:2:67 note: 'get()' needs to return something"}));
    CHECK(StringEq(check_errors(trait + "func f<T: A>(t: T): int { let x = t.get(); return x + 1; } struct B { b: string; func get(): string { return this.b; } } func g(b: B): int { return f(b); }"), {"main.cz:2:53 '+' needs the same type on both sides, but found string and i64", "main.cz:2:149 note: in 'f<B>' that is used here"}));
}


TEST_CASE("checker enums", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        return check_errors
        (
            "enum Color { Red, Green = 4, Blue } enum #bitset Bits { A, B, C, All = A | B | C, None = 0 } enum Small: i32 { Low = -2147483648, High = 2147483647 }\n"
            "enum union U { P { x: int }, Q {} } type Level = Color; alias Shade = Color; type Flags = Bits; const best = Color.Blue; proc use_color(c: Color) { _ = c; }\n" + code
        );
    };
    const std::string ok[] =
    {
        "func main() { let a = Color.Red; let b: Color = .Green; let c = a == b || .Red == a || a != .Blue || Shade.Red == a; _ = c; _ = best; }",
        "proc main() { use_color(.Red); use_color(best); }",
        "func f(): Color { return .Red; } struct S { c: Color; b: Bits; } func main() { let s = S{c: .Red, b: .A | .B}; let t: S = S{c: f(), b: 0}; _ = s.c == t.c; }",
        "func main() { var a: Bits = .A | .B; a |= .C; a &= ~Bits.A; a ^= a; let b = a & .A == .A && (a & Bits.B) != 0 && 0 == a & ~(.A | .B) && a | .A != .None; _ = b; let c = Bits.A | .B ^ .C; _ = c; }",
        "func main() { let a = Color.Red #as int; let b = Small.Low #as i32; let c = Level.Red; let d = c #as Color; let e = d #as Level; let f = 0 #as Bits; let g: Flags = .A | .B; _ = a + 1; _ = b; _ = c == .Red && e == c && f == 0 && g #as Bits == .A; }",
        "func main() { enum Local: int { A, B } let a = Local.A; let b: Local = .B; _ = a == b; }",
        "const all: Bits = .A | .B; const one: Color = .Red; func main() { let color = Color.Red; _ = color; const c = all & .A; _ = c; _ = one; }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"enum E {} func main() {}", {"main.cz:3:6 A enum needs to have at least one value"}},
        {"enum E { A, B = 1, A } func main() {}", {"main.cz:3:20 There is already a value named 'A'", "main.cz:3:10 note: declared here"}},
        {"enum E: string { A } func main() {}", {"main.cz:3:9 The values in a enum can only be a type of int, not string"}},
        {"enum E { A = B, B = 1.5, C = f(), D = !A, E = A == B, F = 1 ./ 0, G = true } func main() {}", {"main.cz:3:14 There is no value named 'B' before this in 'E'", "main.cz:3:21 Only ints and the names of values before this can be used here", "main.cz:3:30 Only ints and the names of values before this can be used here", "main.cz:3:39 Only ints and the names of values before this can be used here", "main.cz:3:49 '==' doesn't return a int", "main.cz:3:61 The result of './' isn't a int that fits in i64", "main.cz:3:71 Only ints and the names of values before this can be used here"}},
        {"enum E: i32 { A = 2147483647, B, C = 1 << 31, D = 9223372036854775808 } func main() {}", {"main.cz:3:31 2147483648 doesn't fit in i32", "main.cz:3:38 2147483648 doesn't fit in i32", "main.cz:3:51 9223372036854775808 doesn't fit in i32"}},
        {"enum E { A = 9223372036854775807, B, C = 1 << 63, D = -1 << 2 } func main() {}", {"main.cz:3:35 9223372036854775808 doesn't fit in i64", "main.cz:3:42 9223372036854775808 doesn't fit in i64", "main.cz:3:58 The result of '<<' isn't a int that fits in i64"}},
        {"enum #bitset E: u32 { A = -1, B = 1 << 31, C, D = 4, F } func main() {}", {"main.cz:3:27 -1 doesn't fit in u32", "main.cz:3:44 There is no value after the one before it that fits in u32", "main.cz:3:54 There is no value after the one before it that fits in u32"}},
        {"enum int { A } enum U { A } func main() {}", {"main.cz:3:6 'int' is a built in type", "main.cz:3:21 'U' is already declared", "main.cz:2:12 note: declared here"}},
        {"func main() { let a = .Red; let b: int = .Red; let c: Color = .Purple; let d = Color.Purple; let e: U = .P; }", {"main.cz:3:23 It isn't known what enum '.Red' is in, write the name of the enum before it", "main.cz:3:23 note: for a variant in a union, add {} after it to create a value", "main.cz:3:42 '.Red' needs to be a value in a enum, but i64 was expected", "main.cz:3:63 There is no value named 'Purple' in Color", "main.cz:3:86 There is no value named 'Purple' in Color", "main.cz:3:105 '.P' can only be compared with a union, add {} after it to create a value"}},
        {"func main() { let a = Color; let b: Color.Red = .Red; let c = Color.Red(); let d = Color.Red.x; Color.Red = .Blue; }", {"main.cz:3:23 'Color' is a type, so it has no value", "main.cz:3:37 There is no union named 'Color'", "main.cz:3:69 There is no static function named 'Red' in Color", "main.cz:3:94 There is no field named 'x' in Color", "main.cz:3:97 Can't change this, it isn't a var"}},
        {"func main() { let a = Color.Red | .Blue; let b = 1 | 2; let c = ~Color.Red; let d = ~1; let e = 1 << 2; let f = Color.Red + .Blue; let g = Color.Red < Color.Blue; }", {"main.cz:3:33 '|' can't be used with Color", "main.cz:1:6 note: write enum #bitset Color to use the values as bits", "main.cz:3:52 '|' can't be used with i64", "main.cz:3:52 note: it can only be used with a enum #bitset", "main.cz:3:65 '~' can't be used with Color", "main.cz:1:6 note: write enum #bitset Color to use the values as bits", "main.cz:3:85 '~' can't be used with i64", "main.cz:3:85 note: it can only be used with a enum #bitset", "main.cz:3:99 '<<' can't be used with i64", "main.cz:3:99 note: it can only be used for the values in a enum", "main.cz:3:123 '+' can't be used with Color", "main.cz:3:150 '<' can't be used with Color"}},
        {"func main() { let a: Color = 0; let b: Bits = 1; let c = Color.Red == 0; let d = Bits.A == Color.Red; let e: Color = Level.Red; }", {"main.cz:3:30 Expected Color but found i64", "main.cz:3:47 Expected Bits but found i64", "main.cz:3:68 '==' needs the same type on both sides, but found Color and i64", "main.cz:3:89 '==' needs the same type on both sides, but found Bits and Color", "main.cz:3:118 Expected Color but found Level", "main.cz:3:118 note: add #as Color to convert it"}},
        {"func main() { let a = 1 #as Color; let b = Color.Red #as i32; let c = Small.Low #as int; let d = Color.Red #as Bits; let e = Color.Red #as f32; }", {"main.cz:3:23 Can't use i64 as Color, #as needs types that are declared from the same type", "main.cz:3:23 note: a int could be something else than the values in the enum, use a switch to find the right one", "main.cz:3:44 Can't use Color as i32, #as needs types that are declared from the same type", "main.cz:3:44 note: the values are i64", "main.cz:3:71 Can't use Small as i64, #as needs types that are declared from the same type", "main.cz:3:71 note: the values are i32", "main.cz:3:98 Can't use Color as Bits, #as needs types that are declared from the same type", "main.cz:3:126 Can't use Color as f32, #as needs types that are declared from the same type", "main.cz:3:126 note: the values are i64"}},
        {"func main() { var a = Color.Red; a |= .Blue; a += 1; a = .Purple; var b = Bits.A; b |= 1; b |= Color.Red; let c = Bits.A; c |= .B; var i = 1; i |= 2; }", {"main.cz:3:34 '|' can't be used with Color", "main.cz:1:6 note: write enum #bitset Color to use the values as bits", "main.cz:3:46 '+' can't be used with Color", "main.cz:3:58 There is no value named 'Purple' in Color", "main.cz:3:88 Expected Bits but found i64", "main.cz:3:96 Expected Bits but found Color", "main.cz:3:123 Can't change 'c', it is declared with let", "main.cz:3:143 '|' can't be used with i64", "main.cz:3:143 note: it can only be used with a enum #bitset"}},
        {"func f<T>(t: T): T { return t; } func main() { _ = f(.Red); _ = f(Color.Red) == .Red; _ = .f(.Red); }", {"main.cz:3:54 It isn't known what enum '.Red' is in, write the name of the enum before it", "main.cz:3:54 note: for a variant in a union, add {} after it to create a value", "main.cz:3:94 It isn't known what enum '.Red' is in, write the name of the enum before it", "main.cz:3:94 note: for a variant in a union, add {} after it to create a value", "main.cz:3:91 The function for '.f' isn't decided", "main.cz:3:91 note: no function matches, it could be declared as: func f(arg1: ?): ?"}},
        {"func main() { let a = .Red == .Red; let b = .A | .B; let c = U.Q{} #as U == .Red; let d = 1 == .Red; }", {"main.cz:3:23 It isn't known what enum '.Red' is in, write the name of the enum before it", "main.cz:3:23 note: for a variant in a union, add {} after it to create a value", "main.cz:3:45 It isn't known what enum '.A' is in, write the name of the enum before it", "main.cz:3:45 note: for a variant in a union, add {} after it to create a value", "main.cz:3:77 There is no variant named 'Red' in U", "main.cz:3:96 Only enums and unions have something named like this, but it is compared with i64"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }

    CHECK(StringEq(check_files({{"main.cz", "enum A { X } enum B { X } func main() { let b = B.X; _ = b; enum C { X } }"}}).warnings, {"main.cz:1:6 The enum 'A' is never used", "main.cz:1:66 The enum 'C' is never used"}));
    CHECK(StringEq(check_files({{"main.cz", "from a import A, B; func main() { let b: B = .X; _ = b == B.Y; _ = A.X; }"}, {"a.cz", "export enum A { X } export enum B { X, Y }"}}).errors, {}));
}


TEST_CASE("checker switch values", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        return check_files
        ({
            {"std/array.cz", "[cpp(type: \"std::vector<T>\")] export struct #array Array<T> { [cpp(code: \"\")] func size(): int; [cpp(code: \"\")] func get(index: int): T; }"},
            {"main.cz",
            "from array import Array; enum Color { Red, Green, Blue } enum #bitset Bits { A, B } enum union U { P { x: int }, Q {}, R { x: int } } struct Pos { x: int; }\n"
            "const one = 1; const text = \"te\" + \"xt\"; const red = Color.Red; func even(x: int): bool { return x % 2 == 0; } proc inc(mut x: int): bool { x += 1; return true; }\n"
            "proc test(c: Color, i: int, s: string, b: bool, bits: Bits, u: U, f: float, p: Pos, o: int*?): int\n"
            "{ var v = i; _ = v; _ = c; _ = s; _ = b; _ = bits; _ = u; _ = f; _ = p; _ = o;\n" + code + "\nreturn 0; } func main() {}"}
        }).errors;
    };
    const std::string ok[] =
    {
        "switch(c) { case Red: return 1; case .Green: return 2; case Color.Blue: return 3; }",
        "switch(c) { case Red: case Green: break; default: break; } switch(c) { case red: break; default: return 1; }",
        "switch(i) { case 1 + one: return 1; case -9223372036854775808: case one: break; default: return 2; }",
        "switch(s) { case \"a\": return 1; case text: case text + \"!\": break; default: return 2; } switch(s) { default: break; }",
        "switch(b) { case true: return 1; case !true: return 2; } ",
        "switch(b) { case true: break; default: break; } switch(even(i)) { case true: case false: break; }",
        "switch(bits) { case .A | .B: case A: case 0: return 1; default: break; } switch(bits) { case A: break; case B: break; case A | B: break; default: break; }",
        "switch(i) { #case $ > 3 && even($): return 1; case 2: #case even($): #case inc(mut v): break; #case $ |> even($): break; default: return 2; }",
        "switch(f) { #case $ < 1.0: return 1; default: return 2; } switch(p) { #case $.x == 1: break; default: break; }",
        "switch(o) { #case $ == null: return 1; default: return 2; } switch(1) { #case v == 2: return 1; default: return 2; }",
        "switch(u) { #case $ == .P: return 1; case Q: return 2; case R(r): return r.x; default: break; } switch(u) { case P: case R: break; case U.Q: return 1; }",
        "switch(u) { case .P(q): return q.x; case U.R(r): return r.x; default: return 1; }",
        "switch(i) { case 1: case 2: break; default: const values = Array<int> #values; let more = Array #values; for(values each x) { if(x == 1) { break; } } return values.size() + more.size(); }",
        "switch(s) { case \"a\": break; default: switch(c) { case Red: break; default: let x: Array<Color> = Array #values; _ = x; break; } let y = Array<string> #values; _ = y; break; }",
        "while(true) { switch(i) { case 1: continue; case 2: return 1; default: break; } break; }",
        "switch(i) { case 1: while(true) { } case 2: { return 1; } case 3: if(b) { break; } else return 1; default: use() { } with (export k = 1;); _ = k; break; }",
        "let default = 1; switch(default) { case 1: _ = default; break; default: break; }",
        "let q: int*? = o; switch(q != null) { case true: return *q; case false: break; } if(q == null) { return 1; } switch(1) { case 1: return *q; default: return *q; }",
        "switch(u) { case Q: break; case P: break; default: return u.x; }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"switch(i) { case 1: v = 2; case 2: break; default: }", {"main.cz:5:18 The case needs to end with a break, return or continue", "main.cz:5:18 note: only a case without any code continues in the next one", "main.cz:5:43 The case needs to end with a break, return or continue"}},
        {"switch(i) { case 1: if(b) { break; } default: break; }", {"main.cz:5:18 The case needs to end with a break, return or continue", "main.cz:5:18 note: only a case without any code continues in the next one"}},
        {"switch(c) { case Red: break; case red: break; case Purple: break; case .Purple: break; case Bits.A: break; }", {"main.cz:5:35 There is already a case for red", "main.cz:5:52 There is no value named 'Purple' in Color", "main.cz:5:72 There is no value named 'Purple' in Color", "main.cz:5:93 Expected Color but found Bits", "main.cz:5:1 The switch has no case for 'Green'", "main.cz:5:1 The switch has no case for 'Blue'"}},
        {"switch(i) { case 1: case one: break; case 3 - 2: break; case v: break; case even(i): break; case \"\": break; case unknown: break; }", {"main.cz:5:26 There is already a case for one", "main.cz:5:43 There is already a case for 3 - 2", "main.cz:5:62 The value of a case needs to be known while compiling, use #case $ == v instead", "main.cz:5:82 Only variants in a union have something in them that can have a name", "main.cz:5:77 note: to call a function, use #case", "main.cz:5:98 Expected i64 but found string", "main.cz:5:114 There is no variable named 'unknown'", "main.cz:5:1 A switch over i64 needs a default, since there could be other values"}},
        {"switch(s) { case \"a\": case \"a\": break; case 1: break; }", {"main.cz:5:28 There is already a case for \"a\"", "main.cz:5:45 Expected string but found i64", "main.cz:5:1 A switch over string needs a default, since there could be other values"}},
        {"switch(b) { case true: break; }", {"main.cz:5:1 The switch has no case for 'false'"}},
        {"switch(b) { case false: break; case !true: break; case 1: break; }", {"main.cz:5:37 There is already a case for !true", "main.cz:5:56 Expected bool but found i64", "main.cz:5:1 The switch has no case for 'true'"}},
        {"switch(bits) { case A: break; case B: break; case A | B: break; }", {"main.cz:5:1 A switch over Bits needs a default, since there could be other values"}},
        {"switch(f) { case 1: break; default: break; }", {"main.cz:5:8 Expected a union, enum, bool, int or string but found f32", "main.cz:5:8 note: other types can only be used with #case, like in #case $ == value:"}},
        {"switch(p) { case Pos: break; }", {"main.cz:5:8 Expected a union, enum, bool, int or string but found Pos", "main.cz:5:8 note: other types can only be used with #case, like in #case $ == value:"}},
        {"switch(o) { case null: break; default: break; }", {"main.cz:5:8 Expected a union, enum, bool, int or string but found i64*?", "main.cz:5:8 note: write *o to use what it points to"}},
        {"switch(i) { #case $ > 1: break; }", {"main.cz:5:1 A switch with #case needs a default, since it isn't known if one of the conditions always is true"}},
        {"switch(i) { #case 1: break; #case $ == \"\": break; #case: break; default: break; }", {"main.cz:5:56 Expected expression but found ':'"}},
        {"switch(i) { default: break; case 1: break; }", {"main.cz:5:13 default needs to be last in the switch"}},
        {"switch(i) { case 1: default: case 2: break; }", {"main.cz:5:21 default needs to be last in the switch"}},
        {"switch(i) { #case $ == 1: default: break; default: break; }", {"main.cz:5:27 default needs to be last in the switch"}},
        {"switch(i) { case 1: case 2(x): break; case one(y): break; default: break; }", {"main.cz:5:26 Only functions can be called", "main.cz:5:28 There is no variable named 'x'", "main.cz:5:48 Only variants in a union have something in them that can have a name", "main.cz:5:44 note: to call a function, use #case"}},
        {"switch(u) { case P: case R(r): return r.x; case Q: return u.x; }", {"main.cz:5:28 The value can only have a name if there is one case before the code, since it could be any of the variants", "main.cz:5:61 There is no field named 'x' in U.Q"}},
        {"switch(u) { case P: case R: return u.x; #case $ == .Q: return 1; default: return 2; }", {"main.cz:5:38 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'U'"}},
        {"switch(u) { #case $ == .Q: return 1; case P: return u.x; default: return 2; }", {"main.cz:5:55 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'U'"}},
        {"switch(u) { case 1: break; case Color.Red: break; case X: break; case U.X: break; default: break; }", {"main.cz:5:18 Expected the name of a variant in U, use #case for a condition", "main.cz:5:33 This is a switch over U, not Color", "main.cz:5:56 There is no variant named 'X' in 'U'", "main.cz:5:71 There is no variant named 'X' in 'U'"}},
        {"let x = Array<int> #values; switch(i) { case 1: let y = Array<int> #values; break; default: break; }", {"main.cz:5:9 #values can only be used in the default case of a switch", "main.cz:5:57 #values can only be used in the default case of a switch"}},
        {"switch(i) { #case $ == 1: break; default: let x = Array<int> #values; break; }", {"main.cz:5:51 #values can't be used in a switch with #case, since there could be any number of values"}},
        {"switch(i) { default: let x = Array<string> #values; let y = Pos #values; let z = i #values; break; }", {"main.cz:5:30 The values in the switch are i64, but this is a array of string", "main.cz:5:61 Pos isn't a #array", "main.cz:5:82 Expected the name of a #array before #values"}},
        {"switch(u) { default: let x = Array #values; break; }", {"main.cz:5:30 #values can't be used for a union, since the cases only have the names of variants"}},
        {"switch(unknown) { case 1: break; case a: break; #case $ == 1: break; default: let x = Array #values; break; }", {"main.cz:5:8 There is no variable named 'unknown'", "main.cz:5:87 #values can't be used in a switch with #case, since there could be any number of values"}},
        {"switch(nope) { case 1: break; } let z = $; while(b) { switch(i) { default: break; } } continue;", {"main.cz:5:8 There is no variable named 'nope'", "main.cz:5:41 $ can only be used on the right side of |> and in a #case", "main.cz:5:87 There is no loop to continue"}},
        {"let q: int*? = o; switch(q == null) { case true: return *q; case false: break; } switch(q == null) { case false: return *q; default: return *q; }", {"main.cz:5:58 'q' could be null, check that q != null first"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }

    // a switch is only left with a break, so the end can't be reached if all of the cases return
    CHECK(StringEq(check_errors("func f(b: bool): int { switch(b) { case true: return 1; case false: return 2; } } func main() { _ = f(true); }"), {}));
    CHECK(StringEq(check_errors("func f(b: bool): int { switch(b) { case true: return 1; case false: break; } } func main() { _ = f(true); }"), {"main.cz:1:6 'f' doesn't always return a value"}));
    CHECK(StringEq(check_errors("func f(b: bool): int { while(true) { switch(b) { case true: return 1; case false: break; } } } func main() { _ = f(true); }"), {}));
    CHECK(StringEq(check_pointers("proc main() { let u = new(1); switch(u) { #case $ == null: break; default: break; } free(move u); }"), {"main.cz:2:38 A switch with #case makes a copy of the value, but i64& could own something", "main.cz:2:51 i64& can never be null"}));
    CHECK(StringEq(check_pointers("proc main() { let u = new(1); switch(1) { case 1: free(move u); break; default: break; } }"), {"main.cz:2:19 'u' isn't always moved, so it could still own something at the end of its scope", "main.cz:2:56 note: moved here"}));
    CHECK(StringEq(check_pointers("proc main() { let u = new(1); switch(1) { case 1: free(move u); break; default: free(move u); break; } switch(2) { case 1: let v = new(2); break; default: break; } }"), {"main.cz:2:140 'v' could still own something at this break, move or free it first", "main.cz:2:128 note: declared here"}));
}


TEST_CASE("checker int types", "[checker]")
{
    const std::string ok[] =
    {
        "func main() { let a: i8 = -128; let b: i16 = -32768; let c: u8 = 255; let d: u16 = 65535; let e: u32 = 4294967295; let f: u64 = 18446744073709551615; _ = a; _ = b; _ = c; _ = d; _ = e; _ = f; }",
        "func f(a: u8, b: u8): u8 { return a * b + 1 - a ./ b % 3; } func main() { var x: u8 = 1; x += 1; x -= f(x, b: 2); if(x > 5 && 3 != x) { x *= 2; } }",
        "const a: u8 = 200 + 55; const b: i8 = -100 - 28; const c = 18446744073709551615 == 1 #as Big; type Big = u64; func main() { _ = a; _ = b; _ = c; }",
        "func f(x: u16): int { switch(x) { case 65535: return 1; case 65535 - 1: return 2; default: return 0; } } func main() { _ = f(3); let a: u32 = -0; _ = a; }",
        "enum A: u8 { X, Y = 255 } enum B: i8 { X = -128, Y } enum C: u64 { X = 1 << 63, Y = 18446744073709551615 } enum #bitset D { X = 1 << 63, All = ~0 } enum #bitset E: u8 { A, B, C, D, E, F, G, H } func main() { let a = A.X #as u8; let b = D.X #as u64; let c = E.H #as u8; _ = a; _ = b; _ = c; _ = B.X #as i8; _ = C.X #as u64; }",
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check_errors(code), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        {"func main() { let a: i8 = 128; let b: i16 = -32769; let c: u8 = 256; let d: u16 = 65536; let e: u32 = 4294967296; let f: u64 = -1; let g: i8 = -129; }", {"main.cz:1:27 128 doesn't fit in i8", "main.cz:1:45 -32769 doesn't fit in i16", "main.cz:1:65 256 doesn't fit in u8", "main.cz:1:83 65536 doesn't fit in u16", "main.cz:1:103 4294967296 doesn't fit in u32", "main.cz:1:128 -1 doesn't fit in u64", "main.cz:1:144 -129 doesn't fit in i8"}},
        {"func f(a: u8, b: i8, c: u16) { let d = a + b; let e = a == c; let g: int = a; let h = -a; let i = -b; let j = a #as i8; let k = a | 1; let l: u8 = 1.5; } func main() { }", {"main.cz:1:42 '+' needs the same type on both sides, but found u8 and i8", "main.cz:1:57 '==' needs the same type on both sides, but found u8 and u16", "main.cz:1:76 Expected i64 but found u8", "main.cz:1:87 '-' can't be used with u8, it has no negative values", "main.cz:1:111 Can't use u8 as i8, #as needs types that are declared from the same type", "main.cz:1:111 note: the functions in the convert module can change the value to another type of number", "main.cz:1:131 '|' can't be used with u8", "main.cz:1:131 note: it can only be used with a enum #bitset", "main.cz:1:148 Expected u8 but found f32"}},
        {"const a: u8 = 200 + 56; const b: u32 = 1 - 2; const c = 1 ./ 0; const d: i8 = -(-128); const e = 9223372036854775807 + 1; const f: u64 = 18446744073709551615 * 2; const g = 1 % 0; func main() { }", {"main.cz:1:19 The result of '+' isn't a int that fits in u8", "main.cz:1:42 The result of '-' isn't a int that fits in u32", "main.cz:1:59 The result of './' isn't a int that fits in i64", "main.cz:1:79 The result of '-' isn't a int that fits in i8", "main.cz:1:118 The result of '+' isn't a int that fits in i64", "main.cz:1:159 The result of '*' isn't a int that fits in u64", "main.cz:1:176 The result of '%' isn't a int that fits in i64"}},
        {"enum #bitset A: i32 { X } enum #bitset B: i8 { X } enum #bitset C: int { X } enum #bitset D: f32 { X } enum E: float { X } func main() { }", {"main.cz:1:17 The values in a bitset have to be unsigned, use u32 instead of i32", "main.cz:1:43 The values in a bitset have to be unsigned, use u8 instead of i8", "main.cz:1:68 The values in a bitset have to be unsigned, use uint instead of int", "main.cz:1:94 The values in a enum can only be a type of int, not f32", "main.cz:1:112 The values in a enum can only be a type of int, not float"}},
        {"enum #bitset A: u8 { A, B, C, D, E, F, G, H, I } enum #bitset B: u8 { A = 256, B = -1, C = 1 << 8 } enum C: u8 { X = 255, Y } enum D: i8 { X = 127, Y, Z = -129 } func main() { }", {"main.cz:1:46 There is no value after the one before it that fits in u8", "main.cz:1:75 256 doesn't fit in u8", "main.cz:1:84 -1 doesn't fit in u8", "main.cz:1:92 256 doesn't fit in u8", "main.cz:1:123 256 doesn't fit in u8", "main.cz:1:149 128 doesn't fit in i8", "main.cz:1:156 -129 doesn't fit in i8"}},
        {"enum #bitset A { X } func main() { let a = A.X #as int; let b = A.X #as u32; let c = 1 #as A; }", {"main.cz:1:44 Can't use A as i64, #as needs types that are declared from the same type", "main.cz:1:44 note: the values are u64", "main.cz:1:65 Can't use A as u32, #as needs types that are declared from the same type", "main.cz:1:65 note: the values are u64", "main.cz:1:86 Can't use i64 as A, #as needs types that are declared from the same type", "main.cz:1:86 note: a int could be something else than the values in the enum, use a switch to find the right one"}},
        {"func f(x: u8): int { switch(x) { case 256: return 1; case -1: return 2; case 1: case 2 - 1: return 3; default: return 0; } } func main() { _ = f(3); }", {"main.cz:1:39 256 doesn't fit in u8", "main.cz:1:59 -1 doesn't fit in u8", "main.cz:1:86 There is already a case for 2 - 1"}},
        {"func main(): u8 { return 1; }", {"main.cz:1:6 'main' can only return i32, i64 or nothing"}},
        {"struct u8 { a: int; } type i16 = int; func main() { }", {"main.cz:1:8 'u8' is a built in type", "main.cz:1:28 'i16' is a built in type"}},
        {"struct uint { a: int; } func f(a: uint): u64 { return a; } enum #bitset A: uint { X } func main() { let a: uint = -1; let b: int = f(1); let c: uint = A.X #as uint; }", {"main.cz:1:8 'uint' is a built in type", "main.cz:1:115 -1 doesn't fit in u64", "main.cz:1:132 Expected i64 but found u64"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_errors(code), errors));
    }
}


TEST_CASE("checker switch expression", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        return check_errors
        (
            "enum Color { Red, Green } enum Other { Red } enum union Shape { Circle { r: int }, Box { w: int }, Empty {} } struct Node { v: int; } proc nothing() { }\n"
            "[cpp(pure: true, code: \"\")] proc free(move n: Node&); [cpp(code: \"\")] func new(_ v: Node): Node&;\n"
            "proc f(x: int, _ c: Color, _ s: Shape, _ b: bool): int {\n" + code + "\nreturn 1; } proc main() { _ = f(1, .Red, .Empty{}, true); }"
        );
    };
    const std::string ok[] =
    {
        "_ = s; return x switch { case 1 => case 2 => 1, #case b => 2, default => c switch { case Red => 3, case .Green => 4 } };",
        "_ = x; _ = b; _ = c; return s switch { case Circle(y) => y.r, case Box => s.w, case Empty => 0 };",
        "_ = x; _ = c; let t: Shape = b switch { case true => .Circle{r: 1}, case false => s }; let u = b switch : Shape { case true => .Empty{}, case false => .Box{w: 1} }; _ = t; _ = u;",
        // only the other cases can continue
        "_ = c; _ = b; var y = x; let z = s switch { case Circle => 1, default => return 2 }; y = z switch { case 1 => return s.r, default => 2 }; _ = y switch { case 1 => 2, default => return y };",
        "_ = c; _ = b; _ = s; let n = new(Node{v: x}); let m = x switch { case 1 => move n, default => return done(move n) }; free(move m); return 1; } proc done(move n: Node&): int { free(move n);",
        "_ = c; _ = s; _ = b; let y: u8 = x switch { case 1 => 2, default => 3 }; let z = (x switch { case 1 => 2, default => 3 }) #as i32; let w = x switch { case 1 => y, default => 3 }; _ = z; _ = w;"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), {}));
    }

    const std::pair<std::string, std::vector<std::string>> wrong[] =
    {
        // the same as for the statement
        {"_ = x switch { case 1 => 1 }; _ = c switch { case Red => 1 }; _ = x switch { default => 1, case 1 => 2 }; _ = x switch { case 1 => case 1 => 2, default => 3 };", {"main.cz:4:5 A switch over i64 needs a default, since there could be other values", "main.cz:4:35 The switch has no case for 'Green'", "main.cz:4:78 default needs to be last in the switch", "main.cz:4:137 There is already a case for 1"}},
        {"_ = s switch { case Circle(y) => case Empty => 1, default => 2 }; _ = x switch { #case $ => 1, default => 2 }; _ = s switch { case Circle(y) => 1, default => 2 };", {"main.cz:4:28 The value can only have a name if there is one case before the code, since it could be any of the variants", "main.cz:4:88 Expected bool but found i64"}},
        // the type
        {"_ = x switch { case 1 => 1, default => \"a\" }; let y: i32 = x switch { case 1 => 1, default => b }; _ = x switch : string { default => 1 }; let z: i32 = x switch : i64 { default => 1 };", {"main.cz:4:40 Expected i64 but found string", "main.cz:4:26 note: the type is from this value, write another one after the switch if it is wrong: switch : Type {", "main.cz:4:95 Expected i32 but found bool", "main.cz:4:135 Expected string but found i64", "main.cz:4:153 Expected i32 but found i64"}},
        {"_ = x switch { case 1 => .Red, default => Color.Red }; _ = x switch : Color { case 1 => .Red, default => Other.Red }; _ = x switch : Missing { default => 1 };", {"main.cz:4:26 It isn't known what enum '.Red' is in, write the name of the enum before it", "main.cz:4:26 note: for a variant in a union, add {} after it to create a value", "main.cz:4:26 note: or write the type after the switch: switch : Type {", "main.cz:4:106 Expected Color but found Other", "main.cz:4:134 There is no type named 'Missing'"}},
        {"_ = x switch { default => nothing() }; _ = x switch { }; _ = x switch { case 1 => return 1, default => return 2 }; x switch { default => 1 };", {"main.cz:4:27 This doesn't return a value", "main.cz:4:44 A switch over i64 needs a default, since there could be other values", "main.cz:4:62 This switch has no value, all of the cases return", "main.cz:4:116 This does nothing, only calls can be used as statements"}},
        {"let y = x switch { case 1 => null, default => null }; let z = x switch : Node*? { default => null }; _ = z.v;", {"main.cz:4:30 It isn't known what type this null has", "main.cz:4:47 It isn't known what type this null has", "main.cz:4:106 'z' could be null, check that z != null first"}},
        // return
        {"_ = 1 + (x switch { case 1 => return 1, default => 2 }); if(x switch { case 1 => return 1, default => true }) { } nothing(x switch { default => return 1 });", {"main.cz:4:10 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first", "main.cz:4:61 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first", "main.cz:4:115 'nothing' needs 0 argument(s) but got 1", "main.cz:4:123 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first", "main.cz:4:123 This switch has no value, all of the cases return"}},
        {"const y = x switch { case 1 => return 1, default => 2 }; let z = x switch { case 1 => return \"a\", default => 2 }; let w = x switch { case 1 => return, default => 2 };", {"main.cz:4:11 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first", "main.cz:4:11 A switch can't be used in a const", "main.cz:4:94 Expected i64 but found string", "main.cz:4:144 'f' needs to return i64"}},
        {"let y = 1 + (x switch { default => (x switch { case 1 => return 1, default => 2 }) });", {"main.cz:4:14 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first"}},
        // ownership
        {"let n = new(Node{v: x}); _ = (x switch { case 1 => n, default => move n }).v; let m = x switch { case 1 => return 1, default => 2 };", {"main.cz:4:52 'n' can't be copied, since Node& could own something", "main.cz:4:52 note: write move n to give it away, or use the type Node* to only look at it", "main.cz:4:30 This Node& could own something that would be lost, store it in a variable first"}},
        {"let n = new(Node{v: x}); let m = x switch { case 1 => move n, default => new(Node{v: 1}) }; free(move m);", {"main.cz:5:1 'n' isn't always moved, so it could still own something at this return", "main.cz:4:55 note: moved here"}},
        {"let n = new(Node{v: x}); let m = x switch { case 1 => 1, default => return 2 }; _ = m; free(move n);", {"main.cz:4:69 'n' could still own something at this return, move or free it first", "main.cz:4:5 note: declared here"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }

    const std::pair<std::string, std::vector<std::string>> more_wrong[] =
    {
        {"const a = 1 switch { case 1 => return, default => 2 }; proc main() { }", {"main.cz:1:11 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first", "main.cz:1:11 A switch can't be used in a const"}},
        {"func f(x: int): #auto { let y = x switch { case 1 => return \"a\", default => 2 }; return y; } func main() { _ = f(1); }", {"main.cz:1:89 All returns in 'f' need the same type, expected string but found i64", "main.cz:1:61 note: the type is from this return"}},
        {"[cpp(code: \"\")] proc impure(): int; func f(x: int): int { return x switch { case 1 => impure(), default => 2 }; } func main() { _ = f(1); }", {"main.cz:1:87 func 'f' can't call proc 'impure', since it affects more than its arguments"}}
    };
    for(const auto& [code, errors]: more_wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_errors(code), errors));
    }
}

TEST_CASE("checker function values", "[checker]")
{
    const std::string memory =
        "[cpp(code: \"\")] export func new<T>(move value: T): T& #imply_after(*return == value);"
        "[cpp(code: \"\")] export func free<T>([owns_nothing] move pointer: T&?);";
    const std::string array = "[cpp(type: \"std::vector<T>\")] export struct #array Array<T> { [cpp(code: \"\")] func size(): int; [cpp(code: \"\")] func has(index: int): bool; [cpp(code: \"\")] func get(index: int): T; }";
    const auto check = [&](const std::string& code)
    {
        const auto main =
            "from memory import new, free; from array import Array; struct Node { v: int; } enum union Shape { Circle { r: int }, Empty {} } type Id = int; type Handler = (id: Id) => int;\n"
            "struct Holder { f: () => int; } struct Box<T> { value: T; show: (v: T) => int; func get(): int { return this.show(this.value); } }\n"
            "func call(f: () => int): int { return f(); } proc run(f: () => void) { f(); f(); } func keep(f: () => int): Holder { return Holder{f: f}; } func inner(f: () => int): int { return keep(f).f(); }\n"
            "func map<T, R>(x: T, f: (x: T) => R): R { return f(x); } func one(x: int): int { return x; } func over(x: int, to: int): int { return x + to; } func over(x: int, by: int): int { return x + by; }\n"
            "proc change(mut x: int) { x += 1; } [cpp(code: \"f();\")] proc in_cpp(f: () => void); [cpp(code: \";\")] proc print(s: string); func same<T>(x: T): T { return x; } proc both(mut x: int, f: () => void) { x += 1; f(); }\n"
            "proc main() { " + code + " }";
        return check_files({{"memory.cz", memory}, {"array.cz", array}, {"main.cz", main}}).errors;
    };
    const std::string ok[] =
    {
        "var b = 1; let f = [b](a: int) => a + b; b = f(2); let g: (x: int) => int = f; b = g(b); let h = [b]() { return b; }; _ = h();",
        "let f = one; _ = f(1); let g: (y: int) => int = one; _ = g(1); let o: (a: int) => void = [](a) => print(\"\"); o(1);",
        "let h: Handler = [](id) => id #as int; _ = h(1 #as Id); let i: Handler = [](id: Id): int => 2; _ = i;",
        "_ = map(1, f: [](x) => x + 1) + 1; _ = map(\"a\", f: [](x) => x + \"b\") + \"c\"; _ = map(1, f: one); let s: string = map(2, f: [](x) => \"\"); _ = s;",
        "var a = 1; run([mut a]() { a += 1; }); _ = call([&a]() => a); _ = call([a]() => a); run([mut a]() { run([mut a]() { a = 2; }); });",
        "let k = keep([]() => 1); _ = k.f(); _ = keep(k.f).f(); let a = 1; _ = keep([a]() => a);",
        "let b = Box<int>{value: 1, show: [](v) => v}; _ = b.get() + b.show(2); let c = Box<string>{value: \"\", show: [](v) => 1}; _ = c.get();",
        "var n = new(Node{v: 1}); let f = [n]() => n.v; _ = f(); run([mut n]() { n.v = 2; }); free(move n);",
        "let s: Shape = .Circle{r: 1}; if(s == .Circle) { let f = [s]() => s.r; _ = f(); _ = call([&s]() => s.r); }",
        "let f = [](mut x: int) { x += 1; }; var a = 1; f(mut a); let g = change; g(mut a); let h: (mut x: int) => void = change; h(mut a);",
        "let fs = Array<(x: int) => int> [one, [](x) => x * 2]; for(fs each f) { _ = f(1); } _ = fs[1](2);",
        "1 |> [](x) { _ = x; }; let r = 1 |> [](x) => x + 1 |> one; _ = [r](x: int) => x + r; let n = [r](x: int) => [r, x](y: int) => r + x + y; _ = n(1)(2);",
        "let a = 1; let all = [=](x: int) => one(x) + a; _ = all(1); _ = call([&]() => a); let f: (x: int) => (y: int) => int = [](x) => [x](y) => x + y; _ = f(1)(2);"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }

    const Wrong wrong =
    {
        // captures
        {"let a = 1; let f = []() => a;", {"main.cz:6:42 'a' is outside of this function, write [a] before the parameters to use it", "main.cz:6:19 note: declared here"}},
        {"var a = 1; let f = [a]() { a += 1; };", {"main.cz:6:42 Can't change 'a', it isn't marked with mut where it is captured"}},
        {"let a = 1; run([mut a]() { a += 1; });", {"main.cz:6:35 Can't modify 'a', it is declared with let"}},
        {"let a = 1; let f = [&a]() => a;", {"main.cz:6:36 A function that refers to 'a' can only be used directly as a argument, since it can't be used when the variable doesn't exist any more", "main.cz:6:36 note: write only a to copy it"}},
        {"let a = 1; let f = [b]() => 1; let g = [one]() => 1;", {"main.cz:6:35 There is no variable named 'b'", "main.cz:6:55 'one' can be used everywhere, so it can't be captured"}},
        {"let a = 1; let f = [](a: int) => a;", {"main.cz:6:37 There is already a variable named 'a' outside of this function", "main.cz:6:19 note: declared here"}},
        {"let n = new(Node{v: 1}); run([m = new(Node{v: 2})]() { _ = m.v; }); free(move n);", {"main.cz:6:49 A function can't own something, but Node& could"}},
        {"let n = new(Node{v: 1}); run([mut n]() { free(move n); });", {"main.cz:6:49 Can't modify 'n', it is declared with let", "main.cz:6:61 'n' needs a new value before the function ends, since it belongs to the caller"}},
        // references that are kept
        {"let a = 1; _ = keep([&a]() => a);", {"main.cz:6:37 'keep' could keep the function, so it can't refer to 'a'", "main.cz:3:135 note: it is used for something else than calling it here"}},
        {"let a = 1; _ = inner([&a]() => a);", {"main.cz:6:38 'inner' could keep the function, so it can't refer to 'a'", "main.cz:3:135 note: it is used for something else than calling it here"}},
        {"var a = 1; in_cpp([mut a]() { a += 1; });", {"main.cz:6:38 'in_cpp' could keep the function, so it can't refer to 'a'", "main.cz:5:62 note: it isn't known what the C++ code does with it"}},
        {"let a = 1; _ = same([&a]() => a);", {"main.cz:6:37 'same<() => i64>' could keep the function, so it can't refer to 'a'", "main.cz:5:156 note: it is used for something else than calling it here"}},
        {"var a = 1; both(mut a, f: [mut a]() { a += 1; });", {"main.cz:6:46 'a' is used by more than one argument, and one of them is mut"}},
        // types
        {"let f = [](x) => x;", {"main.cz:6:26 The type of 'x' isn't known here, write it after the name"}},
        {"let f: (x: int) => int = [](x, y) => x; let g: (x: int) => int = [](x) => \"\"; let h: (x: int) => int = change;", {"main.cz:6:40 Expected a function with 1 parameter(s) but this has 2", "main.cz:6:89 Expected i64 but found string", "main.cz:6:118 Expected (a: i64) => i64 but found (mut a: i64) => void"}},
        {"let f = [](x: int) { if(x == 1) { return 1; } return \"\"; }; let g = [](x: int): int { if(x == 1) { return 1; } };", {"main.cz:6:68 All returns in '[](x)' need the same type, expected i64 but found string", "main.cz:6:56 note: the type is from this return", "main.cz:6:83 '[](x)' doesn't always return a value"}},
        {"_ = map(1, f: [](x) => x.v); _ = map(1, f: [](x, y) => 1); _ = map(nope, f: [](x) => x);", {"main.cz:6:40 There is no field named 'v' in i64", "main.cz:6:58 Expected a function with 1 parameter(s) but this has 2", "main.cz:6:82 There is no variable named 'nope'"}},
        {"let o: () => void = []() => 1; let p: () => void = []() { return 1; };", {"main.cz:6:43 This does nothing, only calls can be used as statements", "main.cz:6:80 '[]()' has no return type, so it can't return a value"}},
        // calls
        {"let a = 1; a(1); 1(2); let h = keep([]() => 1); h.g(); _ = h.f(1); let f = [](x: int) => x; _ = f(x: 1) + f() + f(\"\");", {"main.cz:6:26 'a' isn't a function", "main.cz:6:32 Only functions can be called", "main.cz:6:65 There is no function named 'g' in Holder", "main.cz:6:74 'h.f' needs 0 argument(s) but got 1", "main.cz:6:113 This argument for 'f' has no name, remove 'x:'", "main.cz:6:121 'f' needs 1 argument(s) but got 0", "main.cz:6:129 Expected i64 but found string"}},
        {"let f = change; var a = 1; f(a); f(mut 1);", {"main.cz:6:44 'f' modifies 'argument 1', add mut before the argument", "main.cz:6:54 Can't modify this, it isn't a var"}},
        {"let f = one; f; _ = f == f;", {"main.cz:6:28 This does nothing, only calls can be used as statements", "main.cz:6:37 '==' can't be used with (a: i64) => i64"}},
        // names
        {"let f = same; let g = over; let h = nope;", {"main.cz:6:23 'same' is generic, so it can't be used as a value. Write a function that calls it, like [](a) => same(a)", "main.cz:6:37 There are 2 functions named 'over' that could be used here, write a function that calls the right one", "main.cz:6:51 There is no variable named 'nope'"}},
        {"const f = [](x: int) => x; const g = one;", {"main.cz:6:25 A function can't be used in a const", "main.cz:6:52 A function can't be used in a const"}},
        // what is known
        {"var s: Shape = .Circle{r: 1}; if(s == .Circle) { run([mut s]() { s = .Empty{}; }); _ = s.r; } if(s == .Circle) { run([mut s]() { _ = s.r; }); }", {"main.cz:6:104 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'Shape'", "main.cz:6:150 Use a switch with case X(name), or check that it is == .X first, to get values from the union 'Shape'"}},
        // a loop outside
        {"while(true) { run([]() { break; }); break; }", {"main.cz:6:40 There is no loop or switch to break out of"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }

    // the same as in other functions
    CHECK(StringEq(check_files({{"main.cz", "proc main() { let f = [](x: int) { let y = 1; }; f(1); let a = 1; let g = [a]() => 1; _ = g(); }"}}).warnings, {"main.cz:1:26 error: The parameter 'x' is never used", "main.cz:1:40 error: The variable 'y' is never used", "main.cz:1:76 error: The captured variable 'a' is never used"}));
}


TEST_CASE("checker function values and purity", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        return check_errors("[cpp(code: \";\")] proc print(s: string);\n" + code + " proc main() { }");
    };
    const std::string ok[] =
    {
        // the one that creates the function is responsible for it
        "func a(f: () => void) { f(); } proc b() { a([]() => print(\"\")); }",
        "func a(f: (mut x: int) => void): int { var x = 1; f(mut x); return x; } func b(): int { return a([](mut x) { x += 1; }); }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }
    const Wrong wrong =
    {
        {"func a(): () => void { return []() => print(\"\"); }", {"main.cz:2:39 func 'a' can't call proc 'print', since it affects more than its arguments"}},
        {"func a() { let f = [](x: int) => []() => print(\"\"); f(1)(); }", {"main.cz:2:42 func 'a' can't call proc 'print', since it affects more than its arguments"}},
        {"func a() { let p = print; p(\"\"); }", {"main.cz:2:20 func 'a' can't call proc 'print', since it affects more than its arguments"}},
        {"func a() { let f = [](mut x: int) { x += 1; }; var y = 1; f(mut y); } func b() { print(\"\"); }", {"main.cz:2:82 func 'b' can't call proc 'print', since it affects more than its arguments"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}

TEST_CASE("checker assert", "[checker]")
{
    const std::string before = "struct P { x: int; } enum union U { A { v: int }, B {} } proc inc(mut x: int): int { x += 1; return x; } ";
    const auto check = [&before](const std::string& code) { return check_errors(before + code + " proc main() {}"); };

    const std::vector<std::string> ok =
    {
        "func f(a: int): int { #assert a > 1, \"too small\"; return a; }",
        // what is after it knows that it is true
        "func f(p: P*?): int { #assert p != null; return p.x; }",
        "func f(u: U): int { #assert u == .A; return u.v; }",
        "func f(p: P*?): int { #assert p == null || p.x == 1; #assert p != null && p.x == 1; return p.x; }",
        // and the message that it is false
        "proc s(x: int): string { return \"\"; } proc f(p: P*?) { #assert p == null, s(p.x); }",
        // nothing is after this
        "func f(a: int): int { if(a == 1) { return 1; } #assert false, \"no\"; }",
        "func f(u: U): int { switch(u) { case A: return u.v; case B: #assert false; } }",
        "func f(a: int): int { let b = a switch { case 1 => 2, default => 3 }; #assert b == 2; return b; }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }
    const Wrong wrong =
    {
        {"func f(a: int) { #assert a; }", {"main.cz:1:131 Expected bool but found i64"}},
        {"func f(a: int) { #assert a == 1, 2; }", {"main.cz:1:139 Expected string but found i64"}},
        {"func f(a: int): int { #assert a == 1; }", {"main.cz:1:111 'f' doesn't always return a value"}},
        // the message isn't evaluated if it is true
        {"proc s(x: int): string { return \"\"; } proc f(p: P*?) { #assert p != null, s(p.x); }", {"main.cz:1:182 'p' could be null, check that p != null first"}},
        // a loop could change it
        {"proc set(mut p: P*?): bool { p = null; return true; } proc f(q: P*?) { var p = q; #assert p != null; while(true) { _ = p.x; #assert set(mut p); } }", {"main.cz:1:225 'p' could be null, check that p != null first"}},
        {"proc f() { var a = 1; #assert (a switch { case 1 => return, default => true }); }", {"main.cz:1:137 A switch with a return can only be all of the value for a variable, assignment or return, store it in a variable first"}},
        {"#assert true;", {"main.cz:1:106 Expected a declaration but found '#assert'"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}

/// Also has the modules for pointers and printing
static CheckOutput
check_with_modules(const std::string& code)
{
    return check_files
    ({
        {"memory.cz", "[cpp(code: \"\")] export func new<T>(move value: T): T&; [cpp(code: \"\")] export func free<T>([owns_nothing] move pointer: T&?);"},
        {"io.cz", "[cpp(code: \"\")] export proc print(text: string);"},
        {"array.cz", "[cpp(type: \"std::vector<T>\")] export struct #array Array<T> { [cpp(code: \"\")] func get(i: int): T; }"},
        {"dictionary.cz", "[cpp(type: \"std::map<K, V>\")] export struct #dictionary Dictionary<K, V> { [cpp(code: \"\")] func get(key: K): V; }"},
        {"main.cz", code}
    });
}


TEST_CASE("checker interfaces", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        return check_with_modules
        (
            "from memory import new, free; interface Shape { func area(): int; proc mut grow(by: int); } struct Square { w: int; func area(): int { return this.w; } proc mut grow(by: int) { this.w += by; } }\n"
            "interface Source<T> { func at(i: int): T; } struct Ints { func at(i: int): int { return i; } } struct Owner { p: int&; func area(): int { return 1; } proc mut grow(by: int) { *this.p = by; } }\n" + code
        ).errors;
    };
    const std::string ok[] =
    {
        "proc main() { var a: Shape& = new(Square{w: 1}); a.grow(1); let b: Shape* = a; _ = b.area(); free(move a); }",
        "func area(s: Shape*): int { return s.area(); } proc main() { let a = new(Square{w: 1}); _ = area(a); let b: Square* = a; _ = area(b); free(move a); }",
        "struct A: Shape { func area(): int { return 1; } proc mut grow(by: int) { _ = by; } } proc main() { let a: Shape&? = new(A{}); let b: Shape*? = a; _ = b?.area() ?? 0; free(move a); }",
        // a view doesn't have to free anything
        "proc main() { let a = new(Owner{p: new(1)}); let b: Shape* = a; _ = b.area(); free(move a.p); free(move a); }",
        "struct A #extend Square { x: int; } proc main() { let a: Shape& = new(A{w: 1, x: 2}); free(move a); }",
        // the same as a trait
        "func f<T: Shape>(s: T*): int { return s.area(); } proc main() { let a: Shape& = new(Square{w: 1}); let b = new(Square{w: 1}); _ = f(a) + f(b); free(move a); free(move b); }",
        "func f<T>(s: Source<T>*): T { return s.at(1); } proc main() { let a = new(Ints{}); let b: Source<int>* = a; _ = f(b) + 1; free(move a); }",
        "interface A { func b(): B&; } interface B { func a(): A&; } struct C { func a(): A& { return new(C{}); } func b(): B& { return new(C{}); } } proc main() { let a: A& = new(C{}); let b = a.b(); free(move a); free(move b); }",
        // a func can create something with a proc that it can't call
        "from io import print; interface A { proc a(); } struct B { proc a() { print(\"\"); } } func f(): A& { return new(B{}); } proc main() { let a = f(); a.a(); free(move a); }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }
    const Wrong wrong =
    {
        // only behind pointers
        {"func f(s: Shape): Shape { return s; } proc main() { let a = Shape{}; }", {"main.cz:3:19 Shape is a interface, so it can only be used behind a pointer. Write Shape& to own it or Shape* to look at it", "main.cz:3:11 Shape is a interface, so it can only be used behind a pointer. Write Shape& to own it or Shape* to look at it", "main.cz:3:61 Shape is a interface, so it can only be used behind a pointer. Write Shape& to own it or Shape* to look at it"}},
        {"enum union U { Shape } struct A #extend Shape { b: Shape; } proc main() { }", {"main.cz:3:16 Shape is a interface, so it can only be used behind a pointer. Write Shape& to own it or Shape* to look at it", "main.cz:3:41 Shape is a interface, so it can only be used behind a pointer. Write Shape& to own it or Shape* to look at it", "main.cz:3:52 Shape is a interface, so it can only be used behind a pointer. Write Shape& to own it or Shape* to look at it"}},
        {"proc f(s: Shape*) { let a = *s; } proc main() { }", {"main.cz:3:29 What a Shape* points to can't be used directly, since it could be any struct. Its functions can be called without *"}},
        // what is missing
        {"proc main() { let a: Shape& = new(Ints{}); free(move a); }", {"main.cz:3:31 Can't use Ints& as Shape&, since Ints doesn't satisfy Shape", "main.cz:1:54 note: there is no func 'area()'", "main.cz:1:76 note: there is no proc 'grow(_:)'"}},
        {"struct A: Shape { func area(): string { return \"\"; } } proc main() { }", {"main.cz:3:11 A doesn't satisfy Shape", "main.cz:3:24 note: 'area()' needs to return i64, but it returns string", "main.cz:1:76 note: there is no proc 'grow(_:)'"}},
        {"proc main() { let a = new(Ints{}); let b: Source<string>* = a; free(move a); }", {"main.cz:3:61 Can't use Ints& as Source<string>*, since Ints doesn't satisfy Source<string>", "main.cz:2:64 note: 'at(_:)' needs to return string, but it returns i64"}},
        {"proc main() { let a: Shape& = new(1); free(move a); }", {"main.cz:3:31 Expected Shape& but found i64&"}},
        // ownership
        {"proc main() { let a: Shape& = new(Owner{p: new(1)}); free(move a); }", {"main.cz:3:31 Can't use Owner& as Shape&, since Owner could own something", "main.cz:3:31 note: what it owns has to be freed first, and that isn't possible with a Shape&. Use a Shape* and keep the owner"}},
        {"proc main() { let a = new(Square{w: 1}); let b: Shape& = a; free(move a); free(move b); }", {"main.cz:3:58 'a' can't be copied, since Square& could own something", "main.cz:3:58 note: write move a to give it away, or use the type Square* to only look at it"}},
        {"func f(s: Shape&): int { return s.area(); } proc main() { let a = new(Square{w: 1}); _ = f(a); free(move a); }", {"main.cz:3:92 'a' can't be copied, since Square& could own something", "main.cz:3:92 note: write move a to give it away, or use the type Square* to only look at it"}},
        {"proc f(mut s: Shape&) { s.grow(1); } proc main() { var a = new(Square{w: 1}); f(mut a); free(move a); }", {"main.cz:3:85 Expected Shape& but found Square&"}},
        {"proc main() { let a: Shape& = new(Square{w: 1}); }", {"main.cz:3:19 'a' could still own something at the end of its scope, move or free it first"}},
        {"proc main() { let a: Square&? = null; let b: Shape* = a; free(move a); }", {"main.cz:3:55 Expected Shape* but 'a' could be null, check that a != null first"}},
        // it could be any struct
        {"proc main() { let a: Shape& = new(Square{w: 1}); let b: Square& = move a; let c = b.w; free(move b); }", {"main.cz:3:67 Expected Square& but found Shape&"}},
        {"proc f(s: Shape*) { let a = s.w; switch(s) { default: break; } } proc main() { }", {"main.cz:3:31 There is no field named 'w' in Shape"}},
        // a func can't call it if one of the structs does something else
        {"from io import print; interface A { proc a(); } struct B { proc a() { print(\"\"); } } func f(a: A*) { a.a(); } proc main() { let b = new(B{}); f(b); free(move b); }", {"main.cz:3:102 func 'f' can't call proc 'A.a', since it affects more than its arguments", "main.cz:3:42 note: 'A.a' calls 'B.a'", "main.cz:3:65 note: 'B.a' calls 'print'"}},
        // the function could be kept by one of them
        {"interface A { proc run(f: () => int); } struct B { proc run(f: () => int) { let g = f; _ = g(); } } proc main() { let x = 1; let a: A& = new(B{}); a.run([&x]() => x); free(move a); }", {"main.cz:3:156 'A.run' could keep the function, so it can't refer to 'x'", "main.cz:3:85 note: it is used for something else than calling it here"}},
        // it could be freed while it is used
        {"interface A { proc eat(move a: A&); } struct B { proc eat(move a: A&) { free(move a); } } proc main() { let a: A& = new(B{}); let b: A* = a; b.eat(move a); }", {"main.cz:3:142 'eat' could change or free this while it is used, and it can't be copied since A is a interface"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
    CHECK(StringEq(check_files({{"main.cz", "interface A { func a(); func b(); } struct B { func a() { } func c() { } } func f(a: A*) { a.a(); } func main() { }"}}).warnings, {"main.cz:1:44 The struct 'B' is never used", "main.cz:1:53 The func 'B.a' is never used", "main.cz:1:66 The func 'B.c' is never used", "main.cz:1:81 The func 'f' is never used"}));
}


TEST_CASE("checker tuples", "[checker]")
{
    const std::string ok[] =
    {
        "func main() { let a = (1, \"a\"); let b: string = a.1; let (c, d) = a; _ = b == d && c == a.0; }",
        "func f(): (int, (bool, string)) { return (1, (true, \"\")); } func main() { let (_, a) = f(); let (b, _) = a; _ = b; _ = f().1.1; }",
        "func swap<A, B>(p: (A, B)): (B, A) { return (p.1, p.0); } func main() { let (a, b) = swap((1, \"\")); _ = a + \"b\"; _ = b + 1; }",
        "alias P<T> = (T, T); func first<T>(p: P<T>): T { return p.0; } func main() { let a: P<int> = (1, 2); _ = first(a) + first((3, 4)); }",
        "proc add(mut a: int) { a += 1; } func main() { var a = (1, 2); a.0 = 2; add(mut a.1); var (b, c) = a; b += c; _ = b; }",
        "func main() { let a: (i8, f64, int*?) = (1, 2, null); _ = a; let b: (int, int) = #undefined; _ = b; const c = (1, 2); _ = c.0; }",
        "from memory import new, free; func f(): (int&, int) { return (new(1), 2); } func main() { let (a, b) = f(); _ = b; free(move a); let c = f(); free(move c.0); }",
        "struct A { n: (int, A*?); } func main() { let a = A{n: (1, null)}; if(a.n.1 != null) { _ = a.n.1.n.0; } }",
        "enum union U { A { x: int }, B {} } func main() { let a: (U, int) = (.A{x: 1}, 2); _ = a; }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check_with_modules(code).errors, std::vector<std::string>{}));
    }
    const Wrong wrong =
    {
        {"func main() { let a = (1, 2); a.0 = 1; let b = a.2; let c = a.x; }", {"main.cz:1:31 Can't change 'a', it is declared with let", "main.cz:1:50 There is no field named '2' in (i64, i64)", "main.cz:1:63 There is no field named 'x' in (i64, i64)"}},
        {"func main() { let a: (int, string) = (1, 2); let b: (int, int) = (1, 2, 3); let c: (int, int) = {}; }", {"main.cz:1:42 Expected string but found i64", "main.cz:1:66 Expected (i64, i64) but found (i64, i64, i64)", "main.cz:1:97 (i64, i64) is a tuple, write the values as (value, value)"}},
        {"func main() { let (a, b, c) = (1, 2); let (d, e) = 1; _ = a; }", {"main.cz:1:19 Expected a tuple with 3 values but found (i64, i64)", "main.cz:1:19 note: use _ for the values that aren't needed", "main.cz:1:43 Expected a tuple with 2 values but found i64"}},
        {"func main() { let (a, b) = (1, 2); let (b, c) = (1, 2); }", {"main.cz:1:41 There is already a variable named 'b'", "main.cz:1:23 note: declared here"}},
        {"func f() { } func main() { let a = (1, null); let b = (f(), 1); }", {"main.cz:1:40 It isn't known what type this null has", "main.cz:1:56 This doesn't return a value"}},
        {"from memory import new, free; func main() { let a = new(1); let b = (a, 1); let c = (move a, 1); let d = c; }", {"main.cz:1:70 'a' can't be copied, since i64& could own something", "main.cz:1:70 note: write move a to give it away, or use the type i64* to only look at it", "main.cz:1:106 'c' can't be copied, since (i64&, i64) could own something", "main.cz:1:106 note: write move c to give it away"}},
        {"from memory import new; func main() { let (a, _) = (1, new(2)); _ = a; }", {"main.cz:1:43 '(a, _).1' could still own something at the end of its scope, move or free it first"}},
        {"struct A { b: (A, int); } struct B #extend (int, int) {} func main() { }", {"main.cz:1:44 Only structs can be extended, but (i64, i64) isn't a struct", "main.cz:1:8 'A' contains itself"}},
        {"struct A<T> { v: T; } func main() { let a = A<(int, string)>{v: (1, 2)}; _ = a; }", {"main.cz:1:69 Expected string but found i64"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_with_modules(code).errors, errors));
    }
}

TEST_CASE("checker tests", "[checker]")
{
    const std::string ok[] =
    {
        "#test { #check 1 == 1; #check_false 1 == 2, \"a\" + \"b\"; } func main() { }",
        "#test { let f = [](a: int) { #check a == #generate(1, 2); }; f(1); } func main() { }",
        "from io import print; #test { print(\"\"); let a: i8 = #generate(1, 2); #check a > 0; return; } func main() { }",
        "#define @both(a: Expression<int>): Body { #emit { #check #(a) == #generate(1, 2); } } #test { @both(1); } func main() { }",
        "from memory import new, free; #test { let a = #generate(new(1), new(2)); #check *a > 0; free(move a); } func main() { }",
        "struct A { x: int; } #test { let a: A = #generate({x: 1}, A{x: 2}); #check a.x > 0; let b: A*? = null; #check b == null; } func main() { }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        const auto result = check_with_modules(code);
        CHECK(StringEq(result.errors, std::vector<std::string>{}));
        CHECK(StringEq(result.warnings, std::vector<std::string>{}));
    }
    // what a test uses is used, but the variables in it also have to be
    CHECK(StringEq(check_files({{"main.cz", "func a() { } func b() { } #test { a(); let c = 1; } func main() { }"}}).warnings, {"main.cz:1:19 The func 'b' is never used", "main.cz:1:44 error: The variable 'c' is never used"}));

    const Wrong wrong =
    {
        {"func f() { #check true; #check_false false; let a = #generate(1, 2); _ = a; } func main() { f(); }", {"main.cz:1:12 #check can only be used in a #test, use #assert in other code", "main.cz:1:25 #check_false can only be used in a #test, use #assert in other code", "main.cz:1:53 #generate can only be used in a #test"}},
        {"#define @a(): Body { #emit { #check true; } } func main() { @a(); }", {"main.cz:1:30 #check can only be used in a #test, use #assert in other code", "main.cz:1:61 note: in '@a' that is used here"}},
        {"const a = #generate(1, 2); struct B { c: int = #generate(1, 2); } func main() { }", {"main.cz:1:11 #generate can only be used in a #test", "main.cz:1:48 #generate can only be used in a #test"}},
        // a function in a struct could be called by something else
        {"#test { struct A { func f() { #check true; } } A{}.f(); } func main() { }", {"main.cz:1:31 #check can only be used in a #test, use #assert in other code"}},
        {"#test { #check 1; #check_false \"\"; #check true, 1; let a = #generate(1, \"\"); let b = #generate(null, null); } func main() { }", {"main.cz:1:16 Expected bool but found i64", "main.cz:1:32 Expected bool but found string", "main.cz:1:49 Expected string but found i64", "main.cz:1:73 Expected i64 but found string", "main.cz:1:70 note: the type is from this value, specify the type of the variable if it is wrong", "main.cz:1:96 It isn't known what type this null has", "main.cz:1:102 It isn't known what type this null has"}},
        {"#test { return 1; } func main() { }", {"main.cz:1:16 A #test or #example can't return a value"}},
        // the test continues, so nothing is known after it
        {"struct A { x: int; } proc f(a: A*?) { #assert a != null; _ = a.x; } #test { let a: A*? = null; #check a != null; _ = a.x; #check_false a == null, f\"{a.x}\"; } func main() { }", {"main.cz:1:118 'a' could be null, check that a != null first", "main.cz:1:150 'a' could be null, check that a != null first"}},
        {"from memory import new, free; #test { let a = new(1); let b = #generate(move a, new(2)); free(move b); } func main() { }", {"main.cz:1:43 'a' isn't always moved, so it could still own something at the end of its scope", "main.cz:1:73 note: moved here"}},
        {"#test { cz_test_1(); .(); } func main() { }", {"main.cz:1:9 There is no function named 'cz_test_1'", "main.cz:1:22 The function to call isn't decided", "io.cz:1:29 note: could be print(<text: string>) if it is imported from 'io', declared as: proc print(text: string)"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_with_modules(code).errors, errors));
    }
}

TEST_CASE("checker sections and generated values", "[checker]")
{
    const std::string ok[] =
    {
        // exactly one of them runs, so each of them can move it
        "from memory import new, free; #test { let a = new(1); #section \"a\" { free(move a); } #section \"b\" { #section { let b = move a; free(move b); } #section { free(move a); } } } func main() { }",
        "struct A { x: int; } #test { let a: A*? = null; #section { #assert a != null; _ = a.x; } #section { return; } _ = a.x; } func main() { }",
        "from array import Array; #define @s(value: Expression<int>): Body { #emit { #section \"a\" { #check true; } #section \"b\" { let a = #generate(each Array<int> [1]); #check a == #(value); } } } #test { @s(1); } func main() { }",
        "from array import Array; #test { let a: i8 = #generate(1, each Array<i8> [2]); #check a > 0; let b = [](x: int) => x + #generate(each Array<int> [3]); #check b(1) == 4; } func main() { }",
        "from array import Array; struct A { x: int; } #test [should_fail] { let a = #generate(A{x: 1}, each Array<A> [{x: 2}]); #check a.x == 0; } func main() { }"
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        const auto result = check_with_modules(code);
        CHECK(StringEq(result.errors, std::vector<std::string>{}));
        CHECK(StringEq(result.warnings, std::vector<std::string>{}));
    }

    const Wrong wrong =
    {
        {"func f() { #section { } } func main() { f(); }", {"main.cz:1:12 A #section can only be directly in a #test or in another #section"}},
        {"#test { if(true) { #section { } } let f = []() { #section \"a\" { } }; f(); { #section { } } } func main() { }", {"main.cz:1:20 A #section can only be directly in a #test or in another #section", "main.cz:1:50 A #section can only be directly in a #test or in another #section", "main.cz:1:77 A #section can only be directly in a #test or in another #section"}},
        {"#test { #section { } let a = 1; #section { _ = a; } #section { } #section { #section { } #check true; #section { } } } func main() { }", {"main.cz:1:33 All #section in the same block have to be next to each other, since only one of them runs at a time", "main.cz:1:9 note: move it to after this, or into it", "main.cz:1:103 All #section in the same block have to be next to each other, since only one of them runs at a time", "main.cz:1:77 note: move it to after this, or into it"}},
        {"from memory import new, free; #test { let a = new(1); #section { free(move a); } #section { } } func main() { }", {"main.cz:1:43 'a' isn't always moved, so it could still own something at the end of its scope", "main.cz:1:71 note: moved here"}},
        {"from memory import new, free; #test { let a = new(1); #section { free(move a); } #section { free(move a); } free(move a); } func main() { }", {"main.cz:1:119 'a' is moved, so it can't be used until it gets a new value", "main.cz:1:71 note: moved here"}},
        {"#test { #section { let a = 1; } #section { break; } } func main() { }", {"main.cz:1:44 There is no loop or switch to break out of"}},
        {"from array import Array; func f() { let a = #generate(each Array<int> [1]); _ = a; } func main() { f(); }", {"main.cz:1:45 #generate can only be used in a #test"}},
        {"from array import Array; const a = #generate(each Array<int> [1]); func main() { }", {"main.cz:1:36 #generate can only be used in a #test"}},
        {"from array import Array; #test { let a = #generate(1, each Array<string> [\"\"]); let b: i8 = #generate(each Array<int> [1]); let c = #generate(each 3); _ = a; _ = b; _ = c; } func main() { }", {"main.cz:1:60 Expected i64 but found string", "main.cz:1:52 note: the type is from this value, specify the type of the variable if it is wrong", "main.cz:1:108 Expected i8 but found i64", "main.cz:1:148 Expected a #array, #dictionary or struct with next, or with size and get but found i64"}},
        {"from array import Array; #test { let x = 1; let a = #generate(each Array<int*> [x]); _ = a; } func main() { }", {"main.cz:1:81 Expected i64* but found i64", "main.cz:1:68 #generate with each stores the values, but i64* could have a pointer or a function in it"}},
        {"from memory import new; from array import Array; #test { let a = #generate(each Array<int&> [new(1)]); _ = a; } func main() { }", {"main.cz:1:81 #generate with each stores the values, but i64& could have a pointer or a function in it"}},
        {"from memory import new; from array import Array; #test { let a = #generate(new(1), each Array<int&> []); _ = a; let b = #generate(each Array<int*> []); _ = b; } func main() { }", {"main.cz:1:89 #generate with each stores the values, but i64& could have a pointer or a function in it", "main.cz:1:136 #generate with each stores the values, but i64* could have a pointer or a function in it"}},
        {"from dictionary import Dictionary; #test { let a = #generate(each Dictionary<int, int> {(1: 2)}); _ = a; } func main() { }", {"main.cz:1:67 #generate needs a single value, but Dictionary<i64, i64> has both keys and values"}},
        {"from array import Array; #test { let a = #generate(each b); let c = #generate(each Array<int> [d]); } func main() { }", {"main.cz:1:57 There is no variable named 'b'", "main.cz:1:96 There is no variable named 'd'"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_with_modules(code).errors, errors));
    }
}


TEST_CASE("checker number rules", "[checker]")
{
    const auto check = [](const std::string& body)
    {
        return check_errors
        (
            "type D = int #range 0...360; type W = int #mod 360; type P = int #fixed 0.01; type Q = int #fixed 0.001; type F = f32 #range 0.0...1.5; type S = u8 #range 10...; const big = 400;\n"
            "func main() { let d: D = 5; let w: W = 5; let p: P = 1.5; let f: F = 1.0; let n = 2; let s: S = 20; " + body + " }"
        );
    };
    const std::string ok[] =
    {
        "_ = (d + 400) ./ 2; _ = d + 400 > 700; _ = -(-d); _ = 360 #as D; _ = d #as int + 400; _ = s + 200;",
        "_ = w - 359; _ = -w; _ = w * w; let x: W = 359 + 1; _ = x;",
        "_ = p + 0.01; _ = p * n; _ = n * p; _ = p / n; _ = p * 1.25; _ = p * p; _ = p / p; _ = p % 1; _ = -p; _ = p > 1; _ = p == 1.5;",
        "let x: f64 = p / p; let y: f32 = p / 1; let z: P = 1 / 3; _ = x + 1.0; _ = y; _ = z; _ = 1.25 #as P; _ = 1 #as P; _ = n #as P; _ = p #as Q; let i: int = p #as int; _ = i;",
        "var x = p; x *= 2; x *= n; x *= 1.5; x /= 3; x /= n; x += 0.25; x %= 1; _ = x; var y = d; y += 400; y ./= 2; _ = y; _ = f * 2.0; _ = f\"{p:>10}{d:x}\";",
        "type L = D #range 1...big - 100; let x: L = 1; _ = x; switch(p) { #case $ > 1: break; default: break; }",
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }

    const auto wrong = [&](const std::string& body)
    {
        std::vector<std::string> ret;
        for(const auto& x: check(body)) { ret.emplace_back(x.substr(x.find(' ') + 1)); }
        return ret;
    };
    CHECK(StringEq(wrong("let x: D = 400; let y: D = -1; let z: D = 300 + 100; _ = big #as D; _ = x; _ = y; _ = z;"),
        {"400 isn't in D, which is 0 to 360", "-1 isn't in D, which is 0 to 360", "400 isn't in D, which is 0 to 360", "400 isn't in D, which is 0 to 360"}));
    CHECK(StringEq(wrong("let x: F = 1.6; let y: S = 9; _ = x; _ = y;"), {"1.6 isn't in F, which is 0.0 to 1.5", "9 isn't in S, which is 10 to 255"}));
    CHECK(StringEq(wrong("_ = w + 360; let x: W = -1; _ = x; _ = 360 #as W;"),
        {"360 isn't in W, which is 0 to 359", "-1 isn't in W, which is 0 to 359", "360 isn't in W, which is 0 to 359"}));
    CHECK(StringEq(wrong("let x: P = 1.255; let y: P = 123456789012345.67; let z: P = 922337203685477580; _ = x; _ = y; _ = z;"),
    {
        "1.255 isn't a multiple of 0.01, the smallest step in P",
        "The number has too many digits to be stored exactly in P, at most 15 is possible",
        "922337203685477580 doesn't fit in P"
    }));
    CHECK(StringEq(wrong("_ = 922337203685477580 #as P; _ = p #as S; _ = p ./ 2; _ = n / p; let x: Q = p; _ = x;"),
    {
        "922337203685477580 doesn't fit in P",
        "Can't use P as S, #as needs types that are declared from the same type", "note: the functions in the convert module can change the value to another type of number",
        "'./' can't be used with P", "note: it is only for ints, use '/' and the result is rounded",
        "'/' needs the same type on both sides, but found i64 and P",
        "Expected Q but found P", "note: add #as Q to convert it"
    }));
    CHECK(StringEq(wrong("let x: f32 = p; let y: int = p; _ = x; _ = y; _ = f\"{p:.1f}\"; switch(p) { case 1: break; default: break; }"),
    {
        "Expected f32 but found P", "note: divide it with 1 to get a float",
        "Expected i64 but found P", "note: add #as i64 to convert it, but decimals that don't fit are removed",
        "Only the width and how it is aligned can be used to format a P, since it is a #fixed",
        "Expected a union, enum, bool, int or string but found P", "note: other types can only be used with #case, like in #case $ == value:"
    }));

    const auto declare = [](const std::string& code)
    {
        std::vector<std::string> ret;
        for(const auto& x: check_errors(code + " func main() {}")) { ret.emplace_back(x.substr(x.find(' ') + 1)); }
        return ret;
    };
    CHECK(StringEq(declare("type A = f64 #range -b...b * 2; const b = 0.5; const c: A = 0.25; type G<T> = T #range 0...3; type H = int #range ...n - 1; const n = 5; struct S { a: G<int> = 2; b: G<f32>; h: H = 4; }"), {}));
    CHECK(StringEq(declare("alias A = int #range 0...3; type B = string #range 0...3; type C = int #range 3...0; type D = u8 #range 0...300;"),
    {
        "'#range' needs a new type, write type A instead of alias A", "'#range' can only be used with numbers, but this is string",
        "There are no values in this range, the smallest one is first", "300 doesn't fit in u8"
    }));
    CHECK(StringEq(declare("type A = u8 #mod 257; type B = int #mod 0; type C = int #mod 5 #range 0...3; type D = f32 #mod 5; type E = int #mod 3000000000;"),
    {
        "256 doesn't fit in u8", "0 can't be used here, #mod needs a int from 1 to 2147483647",
        "#mod can't be used together with #range or #fixed, or with a type that already has one of them", "#mod can only be used with ints, but this is f32",
        "3000000000 can't be used here, #mod needs a int from 1 to 2147483647"
    }));
    CHECK(StringEq(declare("type A = int #fixed 0.3; type B = f32 #fixed 0.1; type C = int #range 0...10; type D = C #range 5...11; type E = int #range 0.5...3; type F = int #fixed 0.1 #range 0...0.05;"),
    {
        "0.3 can't be a step, it needs to be 1 divided by a int, like 0.01 or 0.25, with at most 9 decimals",
        "#fixed needs a type of int to store the value in, without #range or #mod, but this is f32",
        "11 isn't in C, which is 0 to 10", "0.5 isn't a int, and the values are i64", "0.05 isn't a multiple of 0.1"
    }));
    CHECK(StringEq(declare("type A = int #range 0...x; const y = z; const z = y; type B = int #range 0...y; type C = int #range main()...3;"),
    {
        "There is no const named 'x' outside of the functions", "'y' is declared as itself", "Only numbers and consts can be used here", "There is no variable named 'z'"
    }));

    // the value is converted and not the number of steps
    CHECK(StringEq(declare("type P = int #fixed 0.01; type Q = int #fixed 0.5; type D = int #range 0...2; const p: P = -1.99; const x: D = 3.99 #as P #as int #as D; const y: D = p #as int #as D; const z: D = p #as D;"
        "const w: Q = (p #as Q) + 99999999999999999999.0;"), {"3 isn't in D, which is 0 to 2", "-1 isn't in D, which is 0 to 2", "-1 isn't in D, which is 0 to 2", "1e+20 doesn't fit in Q"}));

    // the limits are used, also in other modules
    CHECK(StringEq(check_files({{"a.cz", "export const n = 3; export const x: P = -2.5; export type P = int #fixed 0.25;"},
        {"main.cz", "from a import #all : m; from a import n : count; const own = 2; type A = m.P #range m.x...count; type B = int #range own...; func main() { let a: A = 3.25; let b: B = 1; _ = a; _ = b; }"}}).errors,
        {"main.cz:1:151 3.25 isn't in A, which is -2.50 to 3.00", "main.cz:1:168 1 isn't in B, which is at least 2"}));
    CHECK(StringEq(check_files({{"main.cz", "const own = 2; type B = int #range own...; func main() { let b: B = 2; _ = b; }"}}).warnings, {}));
}


TEST_CASE("checker overloads", "[checker]")
{
    const std::string functions =
        "struct P { x: int; } struct Q { x: int; y: int; } enum E { A, B } enum G { B, C } enum union U { P, R {} } trait HasSize { func size(): int; } struct Sized { func size(): int { return 1; } }"
        "func f_i32(x: i32): i32 { return x; } func f_u8(x: u8): u8 { return x; } func f_string(x: string): string { return x; } func f_f64(x: f64): f64 { return x; }"
        "func f_p(x: P): P { return x; } func f_q(x: Q): Q { return x; } func f_u(x: U): U { return x; } func f_e(x: E): E { return x; } func f_g(x: G): G { return x; }"
        "func f_any<T>(x: T): bool { return true; } func f_sized<T: HasSize>(x: T): int { return x.size(); } func f_one(x: (a: int) => int): bool { return true; } func f_two(x: (a: int, b: int) => int): string { return \"\"; }"
        "func f_to(x: int, to y: int): int { return x; } func f_by(x: int, by y: int): string { return \"\"; } proc f_mut(mut x: i32) { x = 1; }"
        "func f_view(x: P*): int { return x.x; } func f_maybe(x: Q*?): string { return \"\"; }\n";
    const auto check = [&](const std::string& code)
    {
        std::vector<std::string> ret;
        for(const auto& x: check_errors(functions + code))
        {
            const auto text = x.substr(x.find(' ') + 1);
            if(text.starts_with("note: there is") == false) { ret.emplace_back(text); }
        }
        return ret;
    };

    // the return type says which one it is
    const std::string ok[] =
    {
        "#overload func f { f_i32, f_string, f_p, f_q, f_e, f_g }; func main() { let a: i32 = f(1); let b: string = f(\"\"); let c: P = f({x: 1}); let d: Q = f({x: 1, y: 2}); let e: E = f(.A); let g: G = f(.C); let h: Q = f(d); }",
        "#overload func f { f_p, f_u, f_string }; func main() { let a: P = f(P{x: 1}); let b: U = f(a); let c: U = f(b); let d: U = f(.R{}); }",
        "#overload func f { f_u, f_string }; func main() { let a: U = f(P{x: 1}); }",
        "#overload func f { f_any, f_i32, f_sized, f_u }; func main() { let a: bool = f(1.5); let b: i32 = f(1 #as i32); let c: int = f(Sized{}); let d: bool = f(1); let e: bool = f(P{x: 1}); }",
        "#overload func f { f_one, f_two }; func main() { let a: bool = f([](x) => x); let b: string = f([](x, y) => x + y); }",
        "#overload func f { f_to, f_by }; func main() { let a: int = f(1, to: 2); let b: string = f(1, by: 2); }",
        "#overload proc f { f_i32, f_mut }; proc main() { var x: i32 = 1; f(mut x); let a: i32 = f(x); }",
        "#overload func f { f_view, f_maybe }; func main() { let a: string = f(null); } func g(x: P*?, y: Q*): int { let a: string = f(y); if(x == null) { return 0; } return f(x); }",
        "#overload func f { f_i32, f_string }; #overload func g { f, f_p, f_i32 }; func main() { let a: P = g({x: 1}); let b: i32 = 1 #as i32 |> g; let c: (x: string) => string = g; }",
        "#overload func f { f_i32 }; #overload func h { f_any, f }; func main() { let a: i32 = f(1); } func g<T>(x: T): T { return f(x); } func k(): i32 { return g(1 #as i32); }",
        "type Name = string; type Id = i32; func f_name(x: Name): int { return 1; } func f_id(x: Id): bool { return true; } #overload func f { f_name, f_id }; func main() { let a: int = f(f\"{1}\"); let b: int = f(\"\"); let c: bool = f(1); }",
        // a func can use a proc overload if the function is pure
        "#overload proc f { f_i32, f_mut }; func main() { var x: i32 = 1; f(mut x); let a: i32 = f(1); }",
    };
    for(const auto& code: ok)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), std::vector<std::string>{}));
    }

    CHECK(StringEq(check("#overload func f { f_i32, f_u8 }; func main() { let a = f(1); let b = f(\"\", 1); let c = f(true); let d = f(x: 1); let e = f; }"),
    {
        "It isn't clear which function in 'f' to call, 2 of them fit equally well", "note: write the type of a argument, like 1 #as i32, or call one of the functions directly",
        "There is no function 'f(_:_:)' in the overload", "No function in 'f' can be called with (true)", "There is no function 'f(x:)' in the overload",
        "There are 2 functions in 'f' that could be used here, write a function that calls the right one"
    }));
    CHECK(StringEq(check("func same(y: i32): int { return 1; } #overload func f { f_i32, f_mut, same, f_i32, zz, P, f }; #overload proc g { h }; #overload proc h { g }; #overload func i {}; func main() {}"),
    {
        "'f_mut' is a proc, so it can't be in a func overload", "note: use #overload proc to have both funcs and procs",
        "'same' has the same arguments as 'f_i32', so it isn't possible to know which one to call", "'f_i32' is already in 'f'", "There is no function named 'zz'", "'P' isn't a function",
        "'f' can't contain itself", "'g' can't contain itself", "A overload needs at least one function"
    }));
    CHECK(StringEq(check("#overload func f { f_i32, f_string }; const f = 1; func main() { let a: f = 1; let b = f(zz); }"),
        {"'f' is already declared", "note: declared here", "There is no type named 'f'", "'f' isn't a function", "There is no variable named 'zz'"}));
    CHECK(StringEq(check("func a(x: P, _ y: int): int { return y; } func b(x: Q, _ y: int): int { return y; } func c(x: E, _ y: int): int { return y; } proc set(mut x: int): int { x = 2; return x; }"
        "#overload func f { a, b, c, d }; func d(x: P*, _ y: int): int { return y; } struct P2 { x: int; y: int; } func e(x: P2, _ y: int): int { return y; } #overload func g { b, e };"
        "func main() { var x = 1; let a1 = f({x: set(mut x)}, x); let a2 = g({x: 1, y: set(mut x)}, x); }"),
        {"This changes a variable, so its type has to be known before the arguments after it. Write the type, or store it in a variable first"}));

    CHECK(StringEq(check("func a(x: Zz): int { return 1; } #overload func f { a, f_i32 }; func main() { let b = f(1); }"), {"There is no type named 'Zz'"}));

    // private functions can be used through a overload in another file
    const auto files = [](const std::string& main)
    {
        return check_files({{"a.cz", "func one(x: int): int { return x; } func two(x: string): int { _ = x; return 1; } export #overload func f { one, two }; #overload func g { one };"}, {"b.cz", "from a export f;"}, {"main.cz", main}});
    };
    CHECK(StringEq(files("from a import f : h; from b import #all : m; func main() { _ = h(1) + m.f(\"\"); }").errors, {}));
    CHECK(StringEq(files("from a import f : h; from b import #all : m; func main() { _ = h(1) + m.f(\"\"); }").warnings, {"a.cz:1:136 The overload 'g' is never used"}));
    CHECK(StringEq(files("from a import f; [unused] #overload func g { f }; func main() {}").warnings, {"a.cz:1:136 The overload 'g' is never used"}));
    CHECK(StringEq(files("from a import g, one; func main() { _ = g(1); }").errors,
        {"main.cz:1:15 'g' isn't exported from module 'a'", "a.cz:1:136 note: add export here", "main.cz:1:18 'one' isn't exported from module 'a'", "a.cz:1:6 note: add export here"}));
}


TEST_CASE("checker embed", "[checker]")
{
    const auto check = [](const std::string& code)
    {
        return check_files
        ({
            {"main.cz", "from array import Array; type Text = string; type Bytes = Array<u8>;\n" + code},
            {"std/array.cz", "[cpp(type: \"std::vector<T>\", include: \"<vector>\")] export struct #array Array<T> { func size(): int; #attribute [cpp(code: \"return 0;\")] func get(i: int): T; #attribute [cpp(code: \"return cz_this[0];\")] }"},
            {"sub/a.cz", "export const a = #embed \"b.txt\";"}, {"sub/b.txt", "b"},
            {"text.txt", "a\r\nb"}, {"latin.txt", "\xe5"}
        }).errors;
    };
    const std::string start = "func main() { ";
    CHECK(StringEq(check("const a = #embed \"text.txt\"; const b: Array<u8> = #embed \"latin.txt\"; struct A { a: string = #embed \"./sub/../text.txt\"; b: Bytes = #embed \"latin.txt\"; }\n"
        "func f(x: Bytes): int { return x.size(); } func main() { let c: Text = #embed \"text.txt\"; let d = a + #embed \"text.txt\"; let e: int = f(#embed \"latin.txt\"); let g: string = d; }"), {}));
    // the path is relative to the file with the code
    CHECK(StringEq(check("from sub/a import a; func main() { let b: string = a; }"), {}));

    CHECK(StringEq(check(start + "let a = #embed \"b.txt\"; let b = #embed \"\"; }"), {"main.cz:2:30 Unable to find the file \"b.txt\"", "main.cz:2:54 Unable to find the file \"\""}));
    CHECK(StringEq(check(start + "let a = #embed \"latin.txt\"; }"), {
        "main.cz:2:30 \"latin.txt\" isn't text in UTF-8, so it can't be a string",
        "main.cz:2:30 note: use a array for the bytes in it, like: let data: Array<u8> = #embed \"latin.txt\";"}));
    CHECK(StringEq(check(start + "let a: Array<i8> = #embed \"text.txt\"; let b: int = #embed \"text.txt\"; }"), {
        "main.cz:2:34 A file can be a string or a array of u8, but not Array<i8>", "main.cz:2:66 Expected i64 but found string"}));
    CHECK(StringEq(check(start + "#embed \"text.txt\"; }"), {"main.cz:2:15 This does nothing, only calls can be used as statements"}));

    // a string is the best choice, but only if it is possible
    const std::string overloads = "func text(x: string): int { return 1; } func bytes(x: Bytes): bool { return true; } func number(x: int): bool { return true; }\n#overload func both { text, bytes }; #overload func one { number, bytes };\n";
    CHECK(StringEq(check(overloads + start + "let a: int = both(#embed \"text.txt\"); let b: bool = one(#embed \"latin.txt\"); }"), {}));

    // the value is known when it is compiled
    const std::string cases = "func f(x: string): int { switch(x) { case #embed \"text.txt\": return 1; case ";
    CHECK(StringEq(check(cases + "\"a\\r\\nb\": return 2; default: return 3; } } func main() {}"), {}));
    CHECK(StringEq(check(cases + "\"a\\nb\": return 2; default: return 3; } } func main() {}"), {"main.cz:2:77 There is already a case for \"a\\nb\""}));
}
