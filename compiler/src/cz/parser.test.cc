#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/ast.h"
#include "cz/parser.h"
#include "cz/scanner.h"
#include "cz/test.h"

using namespace catchy;


namespace
{
    struct ParseOutput
    {
        std::string ast;
        std::vector<std::string> errors;
    };

    ParseOutput
    parse(const std::string& source)
    {
        CollectErrors errors;
        auto scanned = cz::scan_tokens(std::make_shared<cz::Source>("main.cz", source), &errors);
        const auto parsed = cz::parse_module("main", std::move(scanned.tokens), &errors);
        CHECK(static_cast<std::size_t>(scanned.errors + parsed.errors) == errors.errors.size());
        return {cz::print_ast(*parsed.module), errors.errors};
    }

    /// returns the ast, or the errors
    std::string
    parse_all(const std::string& source)
    {
        const auto out = parse(source);
        std::string ret;
        for(const auto& error: out.errors)
        {
            ret += error + "\n";
        }
        return ret.empty() ? out.ast : ret;
    }

    /// returns the ast of the statements, or the errors
    std::string
    parse_body(const std::string& body)
    {
        const auto out = parse("func f() {" + body + "}");
        std::string ret;
        for(const auto& error: out.errors)
        {
            ret += error + "\n";
        }
        if(ret.empty() == false)
        {
            return ret;
        }

        const std::string start = "(module (func f (params) ({} ";
        const std::string end = ")))";
        REQUIRE(out.ast.starts_with(start));
        return out.ast.substr(start.size(), out.ast.size() - start.size() - end.size());
    }
}


TEST_CASE("parser declarations", "[parser]")
{
    const auto out = parse
    (R"cz(
        from io import print, read;
        from io export write;
        struct Point { x: int; y: int; }
        struct Nothing {}
        enum union Shape { Point, Circle { center: Point, radius: float }, Empty {}, }
        const a: i32 = 1;
        [cpp(include: "<a>", code: "b")]
        proc native(mut a: Point, b: Shape.Circle): bool;
        func f() {}
        [unused] export struct A {}
        export enum union B { A }
        export const c = 1;
        [a, b] [c] export func g([unused] mut d: int) {}
        from io import [unused] e;
    )cz");
    CHECK(StringEq(out.errors, {}));
    CHECK(StringEq(out.ast,
        "(module (import io print read) (export io write) (import io [(unused)] e) (struct Point x:int y:int) (struct Nothing) (export (struct [(unused)] A)) "
        "(union Shape Point (Circle center:Point radius:float) (Empty)) (export (union B A)) (const a:i32 1) (export (const c 1)) "
        "(proc [(cpp include:\"<a>\" code:\"b\")] native (params mut a:Point b:Shape.Circle) (returns bool)) "
        "(func f (params) ({})) (export (func [(a)] [(b)] [(c)] g (params [(unused)] mut d:int) ({}))))"));
}


TEST_CASE("parser precedence", "[parser]")
{
    CHECK(StringEq(parse_body("let a = 1 + 2 * 3 - 4;"), "(let a (- (+ 1 (* 2 3)) 4))"));
    CHECK(StringEq(parse_body("let a = (1 + 2) % 3;"), "(let a (% (group (+ 1 2)) 3))"));
    CHECK(StringEq(parse_body("let a = !b || c && d == 1 < 2;"), "(let a (|| (! (get b)) (&& (get c) (== (get d) (< 1 2)))))"));
    CHECK(StringEq(parse_body("let a = --b.c;"), "(let a (- (- (. (get b) c))))"));
}


TEST_CASE("parser pipeline", "[parser]")
{
    CHECK(StringEq(parse_body("let a = b |> c($, 1) |> $ + 2;"), "(let a (|> (|> (get b) (call (get c) $ 1)) (+ $ 2)))"));
    CHECK(StringEq(parse_body("a || b |> c;"), "(expr (|> (|| (get a) (get b)) (call (get c) $)))"));
    CHECK(StringEq(parse_body("a |> b(1 |> $.c);"), "(expr (|> (get a) (call (get b) $ (|> 1 (. $ c)))))"));
    // the value is the first argument if $ isn't used
    CHECK(StringEq(parse_body("a |> b; a |> b(); a |> b($);"), "(expr (|> (get a) (call (get b) $))) (expr (|> (get a) (call (get b) $))) (expr (|> (get a) (call (get b) $)))"));
    CHECK(StringEq(parse_body("a |> b(1, c: 2) |> d.e(3) |> d.f |> .g(4) |> h(1)(2) |> i($ + 1) |> j(k($)) |> l(f\"{$}\");"), "(expr (|> (|> (|> (|> (|> (|> (|> (|> (get a) (call (get b) $ 1 c:2)) (call (. (get d) e) $ 3)) (call (. (get d) f) $)) (.g $ 4)) (call (call (get h) 1) $ 2)) (call (get i) (+ $ 1))) (call (get j) (call (get k) $))) (call (get l) (f \"\" ({} $) \"\"))))"));
    CHECK(StringEq(parse_body("a |> b($ |> c(1)) |> d(e |> $) |> f(1) + 2 |> (g(1)) |> h([](x) => x + $) |> i([x = $]() => x);"), "(expr (|> (|> (|> (|> (|> (|> (get a) (call (get b) (|> $ (call (get c) $ 1)))) (call (get d) $ (|> (get e) $))) (+ (call (get f) 1) 2)) (group (call (get g) 1))) (call (get h) $ (lambda [] (params x) (=> (return (+ (get x) $)))))) (call (get i) (lambda [x=$] (params) (=> (return (get x)))))))"));
    CHECK(StringEq(parse_body("a |> b(1 switch { #case $ == 1 => 2, default => 3 }) |> b(1 switch { default => $ });"), "(expr (|> (|> (get a) (call (get b) $ (value (switch 1 (#case (== $ 1) (=> 2)) (default (=> 3)))))) (call (get b) (value (switch 1 (default (=> $)))))))"));
    CHECK(StringEq(parse_body("a |> ;"), "main.cz:1:16 Expected expression but found ';'\n"));
}


TEST_CASE("parser unnamed calls", "[parser]")
{
    CHECK(StringEq(parse_body(".(a, mut b);"), "(expr (. (get a) (mut (get b))))"));
    CHECK(StringEq(parse_body("let a = b |> .c($).d + .();"), "(let a (|> (get b) (+ (. (.c $) d) (.))))"));
    CHECK(StringEq(parse_body(". + 1;"), "main.cz:1:13 Expected a name or '(' after '.' but found '+'\n"));
    CHECK(StringEq(parse_body("b |> .a;"), "main.cz:1:18 Expected '(' after the name but found ';'\n"));
}


TEST_CASE("parser statements", "[parser]")
{
    CHECK(StringEq(parse_body("var a: int = 1; a += 2; a.b = 3;"), "(var a:int 1) (+= (get a) 2) (= (. (get a) b) 3)"));
    CHECK(StringEq(parse_body("if(a) return; else if(b) { return 1; }"), "(if (get a) (return) (if (get b) ({} (return 1))))"));
    CHECK(StringEq(parse_body("[unused] let a = 1; switch(b) { case C([unused] d): break; }"),
        "(let [(unused)] a 1) (switch (get b) (case (get C)([(unused)] d) (break)))"));
    CHECK(StringEq(parse_body("while(true) f(mut a, b.c);"), "(while true (expr (call (get f) (mut (get a)) (. (get b) c))))"));
    CHECK(StringEq(parse_body("let a = Point{x: 1, y: Shape.Empty{}};"), "(let a (new Point (x 1) (y (new Shape.Empty))))"));
    CHECK(StringEq
    (
        parse_body("switch(a) { case B: f(); return; case C(c): break; }"),
        "(switch (get a) (case (get B) (expr (call (get f))) (return)) (case (get C)(c) (break)))"
    ));
}


TEST_CASE("parser overloads", "[parser]")
{
    CHECK(StringEq(parse("#overload func a { b, c }; #doc { text } [unused] export #overload proc d { m.e, }; #overload func f {}; from m import #all : m;").ast,
        "(module (import m #all:m) (overload func a b c) (doc \"text\" (export (overload proc [(unused)] d m.e))) (overload func f))"));
    CHECK(StringEq(parse("#overload a { b };").errors, {"main.cz:1:11 Expected 'func' or 'proc' after #overload but found 'a'"}));
    CHECK(StringEq(parse("#overload func a { b c }; #overload proc { }; #overload func d { e } func f() {}").errors,
        {"main.cz:1:22 Expected ',' or '}' after the function but found 'c'", "main.cz:1:42 Expected a name for the overload but found '{'", "main.cz:1:69 Missing ';' after overload"}));
}


TEST_CASE("parser typedefs", "[parser]")
{
    CHECK(StringEq(parse("type A = int #range 0...10 #fixed 0.5; type B = A #range ...n - 1; type C = int #range -1...; type D = int #mod 5;").ast,
        "(module (type A int (#fixed 0.5) (#range 0 10)) (type B A (#range _ (- (get n) 1))) (type C int (#range (- 1) _)) (type D int (#mod 5)))"));
    CHECK(StringEq(parse("type A = int #range 0...3 #range 1...2; type B = int #range 3; type C = int #range ...;").errors,
        {"main.cz:1:27 There is already a #range", "main.cz:1:62 Expected '...' after the smallest value, like #range 0...10 but found ';'", "main.cz:1:87 Expected expression but found ';'"}));
    CHECK(StringEq(parse("export type A = int; [unused] alias B = U.V; func f() { type C = struct { x: A; }; alias D = C; }").ast,
        "(module (export (type A int)) (alias [(unused)] B U.V) (func f (params) (type C (struct x:A)) (alias D C) ({})))"));
    CHECK(StringEq(parse("type A int; alias = B; type C = #auto; func f() {}").errors,
    {
        "main.cz:1:8 Expected '=' after the name but found 'int'",
        "main.cz:1:19 Expected alias name but found '='",
        "main.cz:1:33 #auto can only be used for variables and return types"
    }));

    CHECK(StringEq(parse_body("let a = -b #as C * 2 + c.d #as #base #as U.V;"),
        "(let a (+ (* (as (- (get b)) C) 2) (as (as (. (get c) d) #base) U.V)))"));
    CHECK(StringEq(parse_body("a #as 1;"), "main.cz:1:17 Expected type but found '1'\n"));
}


TEST_CASE("parser extend", "[parser]")
{
    CHECK(StringEq(parse("struct A #extend B { x: int; } func f() { struct C #extend U.D {} }").ast,
        "(module (struct A (extend B) x:int) (func f (params) (struct C (extend U.D)) ({})))"));
    CHECK(StringEq(parse("struct A #extend { }").errors, {"main.cz:1:18 Expected type but found '{'"}));

    CHECK(StringEq(parse_body("let a = A{...b, x: 1}; a = {...c.d};"), "(let a (new A (... (get b)) (x 1))) (= (get a) (new _ (... (. (get c) d))))"));
    CHECK(StringEq(parse_body("let a = A{x: 1, ...b};"), "main.cz:1:27 Only the first thing in a struct can be a value to copy\n"));
    CHECK(StringEq(parse_body("let a = A{...b x: 1};"), "main.cz:1:26 Expected ',' or '}' after the value to copy but found 'x'\nmain.cz:1:31 Expected a declaration but found ';'\n"));
}


TEST_CASE("parser use sections", "[parser]")
{
    CHECK(StringEq(parse_body("use () {}"), "(use (variables) ({}))"));
    CHECK(StringEq(parse_body("use (a, [unused] mut b) { a; } with ([unused] export c: int = a + 1; export d = ...;); e;"),
        "(use (variables a [(unused)] mut b) ({} (expr (get a)))"
        " (export (let [(unused)] c:int (+ (get a) 1))) (export (let d (get d)))) (expr (get e))"));

    CHECK(StringEq(parse_body("let a = ...;"), "main.cz:1:19 Expected expression but found '...'\n"));
    CHECK(StringEq(parse_body("if(a) use (a) {}"), "main.cz:1:17 A use section needs to be directly in a block, add {} around it\n"));

    // only one error, and what is after it is still a part of the function
    const auto broken = parse("func f() { use () {} with (export a = f(; export b = S{x: 1}; ); c; } func g() {}");
    CHECK(StringEq(broken.errors, {"main.cz:1:41 Expected expression but found ';'"}));
    CHECK(StringEq(parse("func f() { use () {} with (export a").errors,
    {
        "main.cz:1:36 Expected '=', variables need a initial value but found end of file",
        "main.cz:1:36 Expected '}' after block but found end of file"
    }));
    CHECK(parse("func f() { use () {} with (let a = 1;); c; } func g() {}").ast
        == "(module (func f (params) ({} (error) (expr (get c)))) (func g (params) ({})))");
}


TEST_CASE("parser undefined", "[parser]")
{
    CHECK(StringEq(parse_body("let a: int = #undefined; a = #undefined; let b = S{x: #undefined};"),
        "(let a:int #undefined) (= (get a) #undefined) (let b (new S (x #undefined)))"));

    const std::string error = "#undefined can only be all of the value for a variable or a field";
    CHECK(StringEq(parse("func f() { f(#undefined); }").errors, {"main.cz:1:14 " + error}));
    CHECK(StringEq(parse("func f() { a += #undefined; }").errors, {"main.cz:1:17 " + error}));
    CHECK(StringEq(parse("func f() { let a: int = 1 + #undefined; }").errors, {"main.cz:1:29 " + error}));
    CHECK(StringEq(parse("func f(): int { return #undefined; }").errors, {"main.cz:1:24 " + error}));
}


TEST_CASE("parser anonymous structs", "[parser]")
{
    CHECK(StringEq(parse("func f(): struct { x: int; y: S; } { return {x: 1, y: S{}}; }").ast,
        "(module (func f (params) (returns (struct x:int y:S)) ({} (return (new _ (x 1) (y (new S)))))))"));
    CHECK(StringEq(parse("func f(): struct {};").ast, "(module (func f (params) (returns (struct))))"));
    CHECK(StringEq(parse_body("a |> {x: $};"), "(expr (|> (get a) (new _ (x $))))"));

    // a statement that starts with { is still a block
    CHECK(StringEq(parse_body("{ a; }"), "({} (expr (get a)))"));

    CHECK(StringEq(parse("func f(a: struct { x: int; }): #auto {}").ast,
        "(module (func f (params a:(struct x:int)) (returns #auto) ({})))"));
    CHECK(StringEq(parse_body("let a: struct { x: int; } = b; var c: #auto = d;"),
        "(let a:(struct x:int) (get b)) (var c:#auto (get d))"));

    CHECK(StringEq(parse("struct S { a: struct { x: struct { y: int; }; }; }").ast, "(module (struct S a:(struct x:(struct y:int))))"));
    CHECK(StringEq(parse("enum union U { V { a: struct { x: int; } } }").ast, "(module (union U (V a:(struct x:int))))"));

    // default values
    CHECK(StringEq(parse("struct S { a: int = 1 + 2; let b: int = ...; d: int; c: int = #undefined; }").ast, "(module (struct S a:int=(+ 1 2) let b:int d:int c:int=#undefined))"));
    CHECK(StringEq(parse("enum union U { V { a: int = 1, b: int = ... } }").ast, "(module (union U (V a:int=1 b:int)))"));
    CHECK(StringEq(parse("struct S { a: int = ... + 1; }").errors, {"main.cz:1:24 Missing ';' after struct field"}));

    const std::string auto_error = "#auto can only be used for variables and return types";
    CHECK(StringEq(parse("struct S { a: #auto; }").errors, {"main.cz:1:15 " + auto_error}));
    CHECK(StringEq(parse("func f(a: #auto) {}").errors, {"main.cz:1:11 " + auto_error}));
}


TEST_CASE("parser structs in functions", "[parser]")
{
    CHECK(StringEq(parse("func f() { a(); struct A { x: int; } if(b) { [unused] struct B {} } } func g() {}").ast,
        "(module (func f (params) (struct A x:int) (struct [(unused)] B) ({} (expr (call (get a))) (if (get b) ({})))) (func g (params) ({})))"));
    CHECK(StringEq(parse("func f() { enum union U { A, B { x: int } } [unused] enum union V { A } }").ast,
        "(module (func f (params) (union U A (B x:int)) (union [(unused)] V A) ({})))"));
    CHECK(StringEq(parse("func f() { struct 1 {} }").errors,
        {"main.cz:1:19 Expected struct name but found '1'"}));
    CHECK(StringEq(parse("func f() { export struct A {} }").errors,
        {"main.cz:1:12 Expected '}' after block but found 'export'", "main.cz:1:31 Expected a declaration but found '}'"}));
}


TEST_CASE("parser unknown hash keywords", "[parser]")
{
    // only one error for each, no matter where they are used
    const std::string reserved = ", names starting with # are reserved for keywords";
    CHECK(StringEq(parse("struct #a { #b: #c; } func #d(#e: int) { let #f = #g + #h(1); }").errors,
    {
        "main.cz:1:8 Unknown keyword '#a'" + reserved,
        "main.cz:1:13 Unknown keyword '#b'" + reserved,
        "main.cz:1:17 Unknown keyword '#c'" + reserved,
        "main.cz:1:28 Unknown keyword '#d'" + reserved,
        "main.cz:1:31 Unknown keyword '#e'" + reserved,
        "main.cz:1:46 Unknown keyword '#f'" + reserved,
        "main.cz:1:51 Unknown keyword '#g'" + reserved,
        "main.cz:1:56 Unknown keyword '#h'" + reserved
    }));
}


TEST_CASE("parser errors", "[parser]")
{
    CHECK(StringEq(parse_body("let a = 1 return a;"), "main.cz:1:20 Missing ';' after variable declaration\n"));
    CHECK(StringEq(parse_body("let a;"), "main.cz:1:16 Expected '=', variables need a initial value but found ';'\n"));
    CHECK(StringEq(parse_body("return +;"), "main.cz:1:18 Expected expression but found '+'\n"));
    CHECK(StringEq(parse("from a b;").errors, {"main.cz:1:8 Expected 'import' or 'export' after module name but found 'b'"}));
    CHECK(StringEq(parse_body("[unused] return;"), "main.cz:1:20 Expected a variable or type after the attributes but found 'return'\n"));
    CHECK(StringEq(parse("export from a import b;").errors, {"main.cz:1:8 Expected a declaration but found 'from'"}));
    CHECK(StringEq(parse("let a = 1;").errors, {"main.cz:1:1 Only const variables are allowed outside of functions"}));
    CHECK(StringEq(parse("func f() {").errors, {"main.cz:1:11 Expected '}' after block but found end of file"}));
}


TEST_CASE("parser reports errors after the first", "[parser]")
{
    const auto out = parse
    (
        "func a() {\n"
        "  let b = ;\n"
        "  let c = 1;\n"
        "  let d = ;\n"
        "}\n"
        "struct 1 {}\n"
        "func e( {}\n"
        "func f() {}\n"
    );
    CHECK(StringEq(out.errors,
    {
        "main.cz:2:11 Expected expression but found ';'",
        "main.cz:4:11 Expected expression but found ';'",
        "main.cz:6:8 Expected struct name but found '1'",
        "main.cz:7:9 Expected parameter name but found '{'"
    }));
}


TEST_CASE("parser never gets stuck", "[parser]")
{
    // cut a valid program everywhere, and remove each token
    const std::string source =
        "from a import b; from a export c; struct A { x: int; } enum union B { A, C { y: int } } [cpp(code: \"\")] proc p(mut a: A);"
        "[unused] export func f([unused] b: B): int { [unused] let u = 1; switch(b) { case A: return A{x: 1}.x; case C(c): if(true) { return 2; } else while(1 < 2) f(b); break; } struct L { s: struct { z: int; }; } enum union M { L, N {} } }";
    for(std::size_t index = 0; index < source.size(); index += 1)
    {
        CollectErrors errors;
        for(const auto& text: {source.substr(0, index), source.substr(index), source.substr(0, index) + " " + source.substr(index + 1)})
        {
            auto scanned = cz::scan_tokens(std::make_shared<cz::Source>("main.cz", text), &errors);
            CHECK(cz::parse_module("main", std::move(scanned.tokens), &errors).module != nullptr);
        }
    }
}


TEST_CASE("parser functions in structs", "[parser]")
{
    CHECK(StringEq(parse("struct A { x: int; func f(): int { return this.x; } [unused] proc mut g(a: int); y: int; }").ast,
        "(module (struct A x:int y:int (func f (params) (returns int) ({} (return (. (get this) x)))) (proc [(unused)] mut g (params a:int))))"));
    CHECK(StringEq(parse("proc mut f() {}").errors, {"main.cz:1:6 Only functions in a struct can have mut before the name"}));
    CHECK(StringEq(parse("enum union U { A { func f() {} } }").errors, {"main.cz:1:20 Only structs declared with struct and a name can have functions", "main.cz:1:32 Expected a declaration but found '}'"}));
    CHECK(StringEq(parse("struct A { [unused] x: int; }").errors, {"main.cz:1:21 Expected a func or proc after the attributes but found 'x'"}));

    // types belong to the function they are declared in
    CHECK(StringEq(parse("func f() { struct A {} struct B { func g() { struct C {} } } struct D {} }").ast,
        "(module (func f (params) (struct A) (struct B (func g (params) (struct C) ({}))) (struct D) ({})))"));

    // errors in a function don't affect the rest of the struct, or what is after it
    const auto broken = parse("struct A { func (x: int) { if(x) {} } func f() = {} x: int; func g() { let; } } func main() {}");
    CHECK(StringEq(broken.errors,
    {
        "main.cz:1:17 Expected function name but found '('",
        "main.cz:1:48 Expected '{' before function body but found '='",
        "main.cz:1:75 Expected variable name but found ';'"
    }));
}


TEST_CASE("parser let fields", "[parser]")
{
    CHECK(StringEq(parse("struct A { let x: int; var y: int; z: struct { let a: int; }; } enum union U { B { let b: int, var c: int } }").ast,
        "(module (struct A let x:int y:int z:(struct let a:int)) (union U (B let b:int c:int)))"));
    CHECK(StringEq(parse("struct A { let var x: int; }").errors, {"main.cz:1:16 Expected field name but found 'var'"}));
}


TEST_CASE("parser generic types", "[parser]")
{
    CHECK(StringEq(parse("struct A<T, U> #extend B<T> { x: C<T, D<U>>; y: C<T>.V; } enum union E<T> { F { t: T } }").ast,
        "(module (struct A<T, U> (extend B<T>) x:C<T, D<U>> y:C<T>.V) (union E<T> (F t:T)))"));
    CHECK(StringEq(parse_body("let a: A<int>= A<int>{x: 1}; A<B, C>.D{};"), "(let a:A<int> (new A<int> (x 1))) (expr (new A<B, C>.D))"));

    // still operators
    CHECK(StringEq(parse_body("if(a < b) { c; } a < b > c; x #as int < 3;"),
        "(if (< (get a) (get b)) ({} (expr (get c)))) (expr (> (< (get a) (get b)) (get c))) (expr (< (as (get x) int) 3))"));

    CHECK(StringEq(parse("struct A<> {}").errors, {"main.cz:1:10 Expected the name of a type parameter but found '>'"}));
    CHECK(StringEq(parse("func f() { struct A<T> {} }").errors, {"main.cz:1:21 Generic types can't be declared in functions"}));
}


TEST_CASE("parser variants without a union name", "[parser]")
{
    CHECK(StringEq(parse("struct A { x: enum union { B {}, C { y: int } }; }").ast, "(module (struct A x:(union (B) (C y:int))))"));
    CHECK(StringEq(parse_body("a = .B{x: 1}; a == .B; .B != a; .b(a);"),
        "(= (get a) (new .B (x 1))) (expr (== (get a) .B)) (expr (!= .B (get a))) (expr (.b (get a)))"));
}


TEST_CASE("parser state hints", "[parser]")
{
    CHECK(StringEq(parse
    (
        "struct A { #imply_var {has: bool => .x == .B; no: bool => !y && this.z.w != .C;}"
        "func f(): bool #imply_result(return == true => has == true) #imply_result(return != true => !has) #imply_result(return => a.b) {}"
        "func g() #imply_require(has == true) #imply_after(no); }"
    ).ast,
        "(module (struct A (imply_var has x==.B) (imply_var no y!=true&&this.z.w!=.C) "
        "(func f (params) (returns bool) (imply_result true has==true) (imply_result false has!=true) (imply_result true a.b==true) ({})) "
        "(func g (params) (imply_require has==true) (imply_after no==true))))"));
    CHECK(StringEq(parse("func f() #imply_require(a == 1) {}").errors, {"main.cz:1:30 Expected .Variant, true, false or null but found '1'"}));
    CHECK(StringEq(parse("struct A { #imply_var {a: int => b;} }").errors, {"main.cz:1:27 Only bool can be used in #imply_var"}));
}


TEST_CASE("parser argument names", "[parser]")
{
    CHECK(StringEq(parse("proc f(a: int, b: int) {} proc g(from a: int, [unused] mut _ b: int, c _: int, _: int) {} proc h(_: int, _ _: int, b b: int);").ast,
        "(module (proc f (params a:int b:int) ({})) (proc g (params from a:int [(unused)] mut _ b:int c _:int _:int) ({})) (proc h (params _:int _:int b:int)))"));
    CHECK(StringEq(parse_body("f(a: 1, from: mut b, c); .g(x: 1); 1 |> f(to: $);"),
        "(expr (call (get f) a:1 from:(mut (get b)) (get c))) (expr (.g x:1)) (expr (|> 1 (call (get f) to:$)))"));

    CHECK(StringEq(parse("func f(from: int) {}").errors, {"main.cz:1:8 Expected parameter name but found 'from'", "main.cz:1:12 Expected module name after 'from' but found ':'"}));
    CHECK(StringEq(parse("func f(a b c: int) {}").errors, {"main.cz:1:10 Expected ':' after parameter name but found 'b'"}));
}


TEST_CASE("parser pointers", "[parser]")
{
    CHECK(StringEq(parse("func f<T>(move a: T*?, move from b: List<int*?>*?, mut c: A.B**?): T*? { return move a; }").errors, {}));
    const auto parsed = parse("proc f<T>(move a: T*?) #imply_after(return != null && *return == a) { *a.b = null; let move = move a #as B*?; move(move: move, x: *move); }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast,
        "(module (proc f<T> (params move a:T*?) (imply_after return!=null&&return.*==a) "
        "({} (= (deref (. (get a) b)) null) (let move (as (move (get a)) B*?)) (expr (call (get move) move:(get move) x:(deref (get move)))))))"
    ));
    CHECK(StringEq(parse("struct S { func f<T>(a: T) {} }").errors, {"main.cz:1:19 Functions in a struct can't have type parameters, but the struct can"}));
}


TEST_CASE("parser pointer types", "[parser]")
{
    // * after #as is only a pointer if there is nothing to multiply with
    const auto parsed = parse("func f() { _ = a #as int * b; _ = a #as int * *b; _ = a #as int * -b; _ = g(a #as int*, b: a #as int**?) + (a #as B<int*, C*?>*); let a: A*=b; _ = a < b * c > d; }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast,
        "(module (func f (params) ({} (= (get _) (* (as (get a) int) (get b))) (= (get _) (* (as (get a) int) (deref (get b)))) (= (get _) (* (as (get a) int) (- (get b)))) "
        "(= (get _) (+ (call (get g) (as (get a) int*) b:(as (get a) int**?)) (group (as (get a) B<int*, C*?>*)))) "
        "(let a:A* (get b)) (= (get _) (> (< (get a) (* (get b) (get c))) (get d))))))"
    ));
    CHECK(StringEq(parse("func f(a: int?, b: int*??) {}").errors,
        {"main.cz:1:14 Only pointers can be null, write &? or *? after the type", "main.cz:1:24 There can only be one ? after each & or *"}));
}


TEST_CASE("parser owning pointers", "[parser]")
{
    const auto parsed = parse("func f(a: int&, b: B<int&&, int&?>&?, c: int&*?): int&& { _ = a #as int& && b; let d: int&= a; let e = a #as int*&; }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast,
        "(module (func f (params a:int& b:B<int&&, int&?>&? c:int&*?) (returns int&&) "
        "({} (= (get _) (&& (as (get a) int&) (get b))) (let d:int& (get a)) (let e (as (get a) int*&)))))"
    ));
}


TEST_CASE("parser static functions", "[parser]")
{
    const auto parsed = parse("struct S { static func f(static a: int) {} } func g() { S.f(static: 1); S<int, A&>.f(); let c = a < b; a < b > c; }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast,
        "(module (struct S (func static f (params static a:int) ({}))) (func g (params) ({} "
        "(expr (call (. (get S) f) static:1)) (expr (call (. (type S<int, A&>) f))) (let c (< (get a) (get b))) (expr (> (< (get a) (get b)) (get c))))))"
    ));

    CHECK(StringEq(parse("struct S { static proc mut f() {} }").errors, {"main.cz:1:24 A static function has no this, so it can't have mut before the name"}));
    CHECK(StringEq(parse("func f(): struct { static func g() {} } {}").errors, {"main.cz:1:20 Only structs declared with struct and a name can have functions", "main.cz:1:39 Expected a declaration but found '}'"}));
}


TEST_CASE("parser static is a keyword", "[parser]")
{
    CHECK(StringEq(parse("func f() { let static = 1; }").errors, {"main.cz:1:16 Expected variable name but found 'static'"}));
    CHECK(StringEq(parse("struct S { static: int; }").errors, {"main.cz:1:18 Expected func or proc after static but found ':'"}));
    CHECK(StringEq(parse("static func f() {}").errors, {"main.cz:1:1 Expected a declaration but found 'static'"}));
}

TEST_CASE("parser arrays and dictionaries", "[parser]")
{
    const auto parsed = parse("func f() { let a = Array [1, 2]; let b = Array<int> []; a[0] = b[1]; a[0][1] += 2; let d = D {(1: 2), (a: b),}; let e = D<int, A&> {(1: 2)}; }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast, "(module (func f (params) ({} (let a ([] (get Array) 1 2)) (let b ([] (type Array<int>))) (= ([] (get a) 0) ([] (get b) 1)) (+= ([] ([] (get a) 0) 1) 2) (let d (dictionary D (: 1 2) (: (get a) (get b)))) (let e (dictionary D<int, A&> (: 1 2))))))"));

    CHECK(StringEq(parse("func f() { a[1; }").errors, {"main.cz:1:15 Expected ',' or ']' after value but found ';'"}));
    CHECK(StringEq(parse("func f() { let a = D {(1, 2)}; }").errors, {"main.cz:1:25 Expected ':' after the key but found ','", "main.cz:1:30 Expected a declaration but found ';'"}));
    CHECK(StringEq(parse("func f() { let a = {(1: 2)}; }").errors, {"main.cz:1:20 Expected the name of a #dictionary before the values", "main.cz:1:28 Expected a declaration but found ';'"}));
    CHECK(StringEq(parse("func f() { let a = A.B {(1: 2)}; }").errors, {"main.cz:1:20 Expected the name of a #dictionary before the values", "main.cz:1:32 Expected a declaration but found ';'"}));
    CHECK(StringEq(parse("struct #array A { x: int; }").errors, {"main.cz:1:19 A #array can't have fields or extend a struct, only have functions"}));
    CHECK(StringEq(parse("struct #dictionary A #extend B {}").errors, {"main.cz:1:30 A #dictionary can't have fields or extend a struct, only have functions"}));
}

TEST_CASE("parser for loops", "[parser]")
{
    const auto parsed = parse("func f() { for(var a = 0; a < 1; a += 1) {} for(;;) {} for(a = 1; b; c()) d(); for(a each b) {} for(move a.b each _, each) {} for(each each a) {} }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast, "(module (func f (params) ({} (for (var a 0) (< (get a) 1) (+= (get a) 1) ({})) (for none none none ({})) (for (= (get a) 1) (get b) (expr (call (get c))) (expr (call (get d)))) (each (get a) (as b) ({})) (each (move (. (get a) b)) (as _ each) ({})) (each (get each) (as a) ({})))))"));

    const auto jumps = parse("func f() { while(a) { if(b) break; continue; } }");
    CHECK(StringEq(jumps.errors, {}));
    CHECK(StringEq(jumps.ast, "(module (func f (params) ({} (while (get a) ({} (if (get b) (break)) (continue))))))"));
    CHECK(StringEq(parse("func f() { while(a) { break } }").errors, {"main.cz:1:28 Missing ';' after break"}));
    CHECK(StringEq(parse("func f() { let continue = 1; }").errors, {"main.cz:1:16 Expected variable name but found 'continue'", "main.cz:1:24 Missing ';' after continue"}));

    CHECK(StringEq(parse("func f() { for(var a = 0; a < 1) {} }").errors, {"main.cz:1:32 Expected ';' after for condition but found ')'", "main.cz:1:37 Expected a declaration but found '}'"}));
    CHECK(StringEq(parse("func f() { for(a in b) {} }").errors, {"main.cz:1:17 Missing ';' after expression", "main.cz:1:27 Expected a declaration but found '}'"}));
    CHECK(StringEq(parse("func f() { for(a each 1) {} }").errors, {"main.cz:1:23 Expected a variable name after each but found '1'", "main.cz:1:29 Expected a declaration but found '}'"}));
    CHECK(StringEq(parse("func f() { for a {} }").errors, {"main.cz:1:16 Expected '(' after for but found 'a'", "main.cz:1:21 Expected a declaration but found '}'"}));
}

TEST_CASE("parser for traits", "[parser]")
{
    const auto parsed = parse("export trait A<T> { func get(i: int): T; static proc b(); proc mut c(mut x: Self); } struct B<T: A<int> + C, U>: A<T>, C #extend D {} func f<T: C>() {} enum union E<T: C> { X {} }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast, "(module (struct B<T: A<int> + C, U> (traits A<T> C) (extend D)) (union E<T: C> (X)) (export (trait A<T> (func get (params i:int) (returns T)) (proc static b (params)) (proc mut c (params mut x:Self)))) (func f<T: C> (params) ({})))"));

    CHECK(StringEq(parse("trait A { x: int; }").errors, {"main.cz:1:11 Expected func or proc in the trait but found 'x'"}));
    CHECK(StringEq(parse("trait A { func f() {} func g(): struct { x: int; }; func h([unused] a: int); func i(): bool #imply_after(return == true); }").errors, {"main.cz:1:16 'f' is in a trait, so it can't have a body", "main.cz:1:33 The types in a trait need to have a name", "main.cz:1:61 Attributes can't be used in a trait", "main.cz:1:93 State hints can't be used in a trait"}));
    CHECK(StringEq(parse("trait A<T: B> {}").errors, {"main.cz:1:12 The type parameters of a trait can't have traits"}));
    CHECK(StringEq(parse("struct A: B.C {}").errors, {"main.cz:1:11 Expected the name of a trait"}));
    CHECK(StringEq(parse("func f() { trait A {} }").errors, {"main.cz:1:12 Expected '}' after block but found 'trait'", "main.cz:1:23 Expected a declaration but found '}'"}));
}

TEST_CASE("parser generic typedefs", "[parser]")
{
    CHECK(StringEq(parse("type A<T> = int; alias B<K: C, V>= D<V, K>; alias E<T>=T;").ast, "(module (type A<T> int) (alias B<K: C, V> D<V, K>) (alias E<T> T))"));
    CHECK(StringEq(parse("alias A<> = int; func f() { alias B<T> = T; }").errors, {"main.cz:1:9 Expected the name of a type parameter but found '>'", "main.cz:1:37 Generic types can't be declared in functions"}));
}

TEST_CASE("parser macros", "[parser]")
{
    const auto parsed = parse("export #define @a(n: int, t: string, b: bool, i: Ident, #many mut x: Expression, y: Expression<int>, #body z: {a: Body, else: Body}): Body { for(var j = 0; j < n; j += 1) { #emit(z.else); } #emit { let #(i) = #(x).#(i); @b(#many mut #(y), c: mut 1) { f(#(i): 1); } #(z.a, commands: {break: { }, push(v: Expression): { #(v); }}); #(x) = 2; } }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast, "(module (export (macro @a (params n:int t:string b:bool i:Ident #many mut x:Expression y:Expression<int> z:(bodies a else)) ({} (for (var j 0) (< (get j) (get n)) (+= (get j) 1) ({} (#emit (insert (. (get z) else))))) (#emit (let #(i) (. (# (get x)) #(i))) (@b #many mut (# (get y)) c:mut 1 ({} (expr (call (get f) #(i):1)))) (insert (. (get z) a) (command break (params) ({})) (command push (params v:Expression) ({} (insert (get v))))) (= (# (get x)) 2))))))"));

    const auto calls = parse("func f() { @a; @a(); @a(1, n: #many 2); @a { b(); } @a(1) { x: { }, y: { b(); } } if(true) @a; }");
    CHECK(StringEq(calls.errors, {}));
}


TEST_CASE("parser format", "[parser]")
{
    const auto parsed = parse("func f() { let a = f\"\"; let b = f\"{{a}} {a + 1:>5}{g(f: 1)}\"; let c = t'{S{x: 1}.x:any {a} {b}!}' + f'{\"}\"}'; }");
    CHECK(StringEq(parsed.errors, {}));
    CHECK(StringEq(parsed.ast, "(module (import std/template) (func f (params) ({} (let a (f \"\")) (let b (f \"{a} \" ({} (+ (get a) 1) \">5\") \"\" ({} (call (get g) f:1)) \"\")) (let c (+ (t \"\" ({} (. (new S (x 1)) x) \"any {} {}!\" (get a) (get b)) \"\") (f \"\" ({} \"}\") \"\"))))))"));
}

TEST_CASE("parser attributes after", "[parser]")
{
    // the same as before
    CHECK(StringEq(parse("export func a(): int; #attribute [cpp(code: '''1''')] #attribute [unused, b] [c] func d() { } #attribute [unused] struct E { [f] func g(); #attribute [h] x: int; } #attribute [i] trait J { } #attribute [k] const l = 1; #attribute [m]").errors, {}));
    CHECK(StringEq(parse("func f() { let a = 1; #attribute [unused] [unused] var b = 2; struct C { } #attribute [unused] type D = int; #attribute [unused] enum union E { } #attribute [unused] }").errors, {}));

    CHECK(StringEq(parse("#attribute [a] func f() { }").errors, {"main.cz:1:1 #attribute has to be directly after a declaration that can have attributes"}));
    CHECK(StringEq(parse("from a import b; #attribute [unused] func f() { }").errors, {"main.cz:1:18 #attribute has to be directly after a declaration that can have attributes"}));
    CHECK(StringEq(parse("func f() { a = 1; #attribute [unused] b = ; #attribute [unused] c = ; }").errors, {"main.cz:1:19 #attribute has to be directly after a declaration that can have attributes", "main.cz:1:43 Expected expression but found ';'", "main.cz:1:69 Expected expression but found ';'"}));
    CHECK(StringEq(parse("func f(: int; #attribute [cpp(type: 1)] func g(): int { return ; } #attribute [a] func h( { }").errors, {"main.cz:1:8 Expected parameter name but found ':'", "main.cz:1:91 Expected parameter name but found '{'"}));
    CHECK(StringEq(parse("func f(); #attribute a func g(); #attribute [1] func h(); #attribute [cpp(type: a)] func i(").errors, {"main.cz:1:22 Expected '[' after #attribute but found 'a'", "main.cz:1:46 Expected attribute name but found '1'", "main.cz:1:81 Expected a string, number or bool but found 'a'", "main.cz:1:92 Expected parameter name but found end of file"}));
    CHECK(StringEq(parse("struct A { func f(: int; #attribute [a] func g(); #attribute [1, b] func h(; } #attribute [b] func i(").errors, {"main.cz:1:19 Expected parameter name but found ':'", "main.cz:1:102 Expected parameter name but found end of file"}));
    CHECK(StringEq(parse("struct A { #attribute [a] x: int; }").errors, {"main.cz:1:12 Expected field name but found '#attribute'"}));
    CHECK(StringEq(parse("struct A { x: int; #attribute [a] }").errors, {"main.cz:1:20 Expected field name but found '#attribute'"}));
    CHECK(StringEq(parse("trait A { func f(); #attribute [a] func g(); }").errors, {"main.cz:1:33 Attributes can't be used in a trait"}));
}

TEST_CASE("parser errors in structs", "[parser]")
{
    // the functions in it aren't regular functions
    CHECK(StringEq(parse("struct #array { [cpp(code: \"\")] func a(): int; proc b() { } } #attribute [a] func c( { }").errors, {"main.cz:1:15 Expected struct name but found '{'", "main.cz:1:86 Expected parameter name but found '{'"}));
    CHECK(StringEq(parse("struct A { x int; func a() { } static func b() { } } func c( { }").errors, {"main.cz:1:14 Expected ':' after field name but found 'int'", "main.cz:1:62 Expected parameter name but found '{'"}));
    CHECK(StringEq(parse("trait { func a(); } func c( { }").errors, {"main.cz:1:7 Expected trait name but found '{'", "main.cz:1:29 Expected parameter name but found '{'"}));
    CHECK(StringEq(parse("func f() { struct { func a() { } } #attribute [a] let b = ; } func c( { }").errors, {"main.cz:1:19 Expected struct name but found '{'", "main.cz:1:59 Expected expression but found ';'", "main.cz:1:71 Expected parameter name but found '{'"}));
    // no }
    CHECK(StringEq(parse("struct { func a(); func b(); export func c( { }").errors, {"main.cz:1:8 Expected struct name but found '{'", "main.cz:1:45 Expected parameter name but found '{'"}));
    CHECK(StringEq(parse("func f() { struct { func a(); } func c( { }").errors, {"main.cz:1:19 Expected struct name but found '{'", "main.cz:1:33 Expected '}' after block but found 'func'", "main.cz:1:41 Expected parameter name but found '{'"}));
    CHECK(StringEq(parse("struct A; func c( { }").errors, {"main.cz:1:9 Expected '{' or #extend after struct name but found ';'", "main.cz:1:19 Expected parameter name but found '{'"}));
}


TEST_CASE("parser nullish", "[parser]")
{
    CHECK(StringEq(parse_body("return a ?? b ?? c;"), "(return (?? (get a) (?? (get b) (get c))))"));
    CHECK(StringEq(parse_body("return a + 1 ?? b == c |> $ ?? d;"), "(return (|> (?? (+ (get a) 1) (== (get b) (get c))) (?? $ (get d))))"));
    CHECK(StringEq(parse_body("return a?.b.c(1)[2]?.d(3).e ?? 4;"), "(return (?? (?. (get a) (?. ([] (call (. (. ? b) c) 1) 2) (. (call (. ? d) 3) e))) 4))"));
    CHECK(StringEq(parse_body("a?.b(); (a?.b).c(); a.b ??= c ?? d;"), "(expr (?. (get a) (call (. ? b)))) (expr (call (. (group (?. (get a) (. ? b))) c))) (??= (. (get a) b) (?? (get c) (get d)))"));
    CHECK(StringEq(parse_body("return !a?.b ?? -c?.d;"), "(return (?? (! (?. (get a) (. ? b))) (- (?. (get c) (. ? d)))))"));
    CHECK(StringEq(parse("func f() { let a: A*?=null; let b: A&?=null; }").errors, {}));

    CHECK(StringEq(parse("func f() { return a && b ?? c; }").errors, {"main.cz:1:19 Add () around this, since it isn't clear if ?? or && is first"}));
    CHECK(StringEq(parse("func f() { return a ?? b || c; }").errors, {"main.cz:1:24 Add () around this, since it isn't clear if ?? or || is first"}));
    CHECK(StringEq(parse("func f() { return (a && b) ?? (b || c); }").errors, {}));
    CHECK(StringEq(parse("func f() { return a?.; } func g() { return a?.[1]; } func h() { return a ?? ; } func i() { a ??= ; }").errors, {"main.cz:1:22 Expected field name after '?.' but found ';'", "main.cz:1:47 Expected field name after '?.' but found '['", "main.cz:1:77 Expected expression but found ';'", "main.cz:1:98 Expected expression but found ';'"}));
}


TEST_CASE("parser enums", "[parser]")
{
    CHECK(StringEq(parse_all("enum A { X, Y = 1 << 2, } [unused] export enum #bitset B: i32 { X = 1 | 2 } func f() { enum C { X } let a = 1; }"), "(module (enum A X (Y (<< 1 2))) (export (bitset [(unused)] B:i32 (X (| 1 2)))) (func f (params) (enum C X) ({} (let a 1))))"));
    CHECK(StringEq(parse_all("enum { A }"), "main.cz:1:6 Expected 'union', '#bitset' or a name after 'enum' but found '{'\n"));
    CHECK(StringEq(parse_all("enum A<T> { A }"), "main.cz:1:7 Only a enum union can be generic\n"));
    CHECK(StringEq(parse_all("enum A { B { x: int } }"), "main.cz:1:12 Only the variants in a enum union can have fields, write 'enum union' to declare one\n"));
    CHECK(StringEq(parse_all("enum #bitset union A { B }"), "main.cz:1:14 Expected enum name but found 'union'\n"));
    CHECK(StringEq(parse_body("let a = b | c & d == e ^ ~f + 1; a |= b; a &= .X; a ^= c;"), "(let a (== (| (get b) (& (get c) (get d))) (^ (get e) (+ (~ (get f)) 1)))) (|= (get a) (get b)) (&= (get a) .X) (^= (get a) (get c))"));
    CHECK(StringEq(parse_body("let p: A&=b; let q = a #as B & c; let r = a #as B& == c; let s = (a #as B&); let t = a < b & c > d;"), "(let p:A& (get b)) (let q (& (as (get a) B) (get c))) (let r (== (as (get a) B&) (get c))) (let s (group (as (get a) B&))) (let t (> (< (get a) (& (get b) (get c))) (get d)))"));
}


TEST_CASE("parser switch", "[parser]")
{
    CHECK(StringEq(parse_body("switch(a) { case 1: case -b: c(); break; #case $ > 1: default: return; }"), "(switch (get a) (case 1 case (- (get b)) (expr (call (get c))) (break)) (#case (> $ 1) default (return)))"));
    CHECK(StringEq(parse_body("switch(a) { case .A(b): case A.B(c): case A.B: case A | B: break; }"), "(switch (get a) (case .A(b) case (. (get A) B)(c) case (. (get A) B) case (| (get A) (get B)) (break)))"));
    CHECK(StringEq(parse_body("switch(a) { default: let b = Array<int> #values; let c = Array #values; }"), "(switch (get a) (default (let b (#values (type Array<int>))) (let c (#values (get Array)))))"));
    CHECK(StringEq(parse_body("switch(a) { b; }"), "main.cz:1:23 Expected 'case', '#case', 'default' or '}' in switch but found 'b'\nmain.cz:1:27 Expected a declaration but found '}'\n"));
    CHECK(StringEq(parse_body("switch(a) { default(b): }"), "main.cz:1:23 Expected 'case', '#case', 'default' or '}' in switch but found 'default'\nmain.cz:1:36 Expected a declaration but found '}'\n"));
    CHECK(StringEq(parse_body("switch(a) { #case: break; }"), "main.cz:1:28 Expected expression but found ':'\n"));
    CHECK(StringEq(parse_body("default: break;"), "main.cz:1:11 Expected '}' after block but found 'default'\n"));
}


TEST_CASE("parser switch expression", "[parser]")
{
    CHECK(StringEq(parse_body("let a = b switch : A<int>*? { case .X => case Y(c) => 1, #case $ > 1 => return, default => return 2, };"), "(let a (value A<int>*? (switch (get b) (case .X case (get Y)(c) (=> 1)) (#case (> $ 1) (return)) (default (return 2)))))"));
    CHECK(StringEq(parse_body("let a = 1 + b.c() switch { default => 1 } * 2 == 3; return a switch { case 1 => 2 } switch { };"), "(let a (== (+ 1 (* (value (switch (call (. (get b) c)) (default (=> 1)))) 2)) 3)) (return (value (switch (value (switch (get a) (case 1 (=> 2)))))))"));
    CHECK(StringEq(parse_body("a = -b #as int switch { case \"a\" + \"b\" => c switch { case 1 => 2 }, case A.B => {x: 1} };"), "(= (get a) (value (switch (as (- (get b)) int) (case (+ \"a\" \"b\") (=> (value (switch (get c) (case 1 (=> 2)))))) (case (. (get A) B) (=> (new _ (x 1)))))))"));
    // default isn't reserved
    CHECK(StringEq(parse_body("a = default switch { case default => default, default => default };"), "(= (get a) (value (switch (get default) (case (get default) (=> (get default))) (default (=> (get default))))))"));
    CHECK(StringEq(parse_body("let a = 1 switch { case 1 => }; let b = 1 switch { default => , }; b();"), "main.cz:1:40 Expected a value or return after =>\nmain.cz:1:73 Expected a value or return after =>\n"));
    CHECK(StringEq(parse_body("let a = 1 switch { case 1 => 2 default => 3 }; let b = 1 switch { case 1: 2 }; let c = 1 switch { case 1 => 2; default => 3 };"), "main.cz:1:42 Expected ',' or '}' after the value of the case but found 'default'\nmain.cz:1:83 Expected '=>' after case but found ':'\nmain.cz:1:120 Expected ',' or '}' after the value of the case but found ';'\n"));
    CHECK(StringEq(parse_body("let a = 1 switch { 2 }; let b = 1 switch : { case 1 => 2 }; let c = 1 switch 3; let d => 1 switch { case 1 => 2 }; let e = 1 switch { case 1 => 2, , };"), "main.cz:1:30 Expected 'case', '#case', 'default' or '}' in switch but found '2'\nmain.cz:1:54 Expected type but found '{'\nmain.cz:1:88 Expected '{' before switch cases but found '3'\nmain.cz:1:97 Expected '=', variables need a initial value but found '=>'\nmain.cz:1:158 Expected 'case', '#case', 'default' or '}' in switch but found ','\n"));
    CHECK(StringEq(parse_body("let a = 1 switch { case 1 => 2"), "main.cz:1:42 Missing ';' after variable declaration\nmain.cz:1:42 Expected '}' after block but found end of file\n"));
}

TEST_CASE("parser function values", "[parser]")
{
    CHECK(StringEq(parse_body("let a = [b](a) => a + b; let c = [](x: int, mut y: string): int { return x; }; let d = []() => 1;"), "(let a (lambda [b=(get b)] (params a) (=> (return (+ (get a) (get b)))))) (let c (lambda [] (params x:int mut y:string) (returns int) ({} (return (get x))))) (let d (lambda [] (params) (=> (return 1))))"));
    CHECK(StringEq(parse_body("let a = [&b, mut c, d = 1 + 2](move x) { }; let f = [=]() => a + b; let g = [&, a](x) => a + b + x;"), "(let a (lambda [&b=(get b) mut c=(get c) d=(+ 1 2)] (params move x) ({}))) (let f (lambda [?a=(get a) ?b=(get b)] (params) (=> (return (+ (get a) (get b)))))) (let g (lambda [a=(get a) ?&b=(get b)] (params x) (=> (return (+ (+ (get a) (get b)) (get x))))))"));
    CHECK(StringEq(parse_body("let a: (a: int, mut b: string, move c: A&) => void = b; let c: () => (a: int) => int = d; let e: Array<(a: B<int>) => C<int>> = f;"), "(let a:((params a:int mut b:string move c:A&) => void) (get b)) (let c:((params) => ((params a:int) => int)) (get d)) (let e:Array<((params a:B<int>) => C<int>)> (get f))"));
    CHECK(StringEq(parse_body("a |> [b](x) => x + b |> c; a(1)(2); a.b(1).c(2); ([](x) => x)(1); a[0](1); f([](x) => x, b: [](y) { });"), "(expr (|> (|> (get a) (call (lambda [b=(get b)] (params x) (=> (return (+ (get x) (get b))))) $)) (call (get c) $))) (expr (call (call (get a) 1) 2)) (expr (call (. (call (. (get a) b) 1) c) 2)) (expr (call (group (lambda [] (params x) (=> (return (get x))))) 1)) (expr (call ([] (get a) 0) 1)) (expr (call (get f) (lambda [] (params x) (=> (return (get x)))) b:(lambda [] (params y) ({}))))"));
    CHECK(StringEq(parse_body("let a = [](x) => { return x; }; let b = 1;"), "main.cz:1:25 Remove the => before {, it is only for functions that are a single value\n"));
    CHECK(StringEq(parse_body("let a = [b (x) => 1; let b = 1;"), "main.cz:1:22 Expected ',' or ']' after what the function captures but found '('\n"));
    CHECK(StringEq(parse_body("let a = [](x: int { let c = 1; }; let b = 1;"), "main.cz:1:29 Expected ')' after parameters but found '{'\n"));
    CHECK(StringEq(parse_body("let a = [](x: int) x + 1; let b = 1;"), "main.cz:1:30 Expected '=>' and a value, or a '{' before the function body but found 'x'\n"));
    CHECK(StringEq(parse_body("let a = [&, =]() => 1; let b = [c, =]() => 1; let d = [&c = 1]() => 1;"), "main.cz:1:23 '=' or '&' for everything that is used needs to be first\nmain.cz:1:46 '=' or '&' for everything that is used needs to be first\nmain.cz:1:69 Only a copy can have a value, remove the '&' before the name\n"));
    CHECK(StringEq(parse_body("let a: (int) => int = b;"), "main.cz:1:18 The parameters need names, a function type is written like (a: int) => int\n"));
    CHECK(StringEq(parse_body("let a: (b: int) = b;"), "main.cz:1:27 Expected '=>' and what the function returns, or void but found '='\n"));
    CHECK(StringEq(parse_body("let a = f([](x) => x |> g); let b = [](x): void => c(x);"), "(let a (call (get f) (lambda [] (params x) (=> (return (|> (get x) (call (get g) $))))))) (let b (lambda [] (params x) (returns void) (=> (return (call (get c) (get x))))))"));
    CHECK(StringEq(parse_all("func a(): void { }"), "(module (func a (params) ({})))"));
    CHECK(StringEq(parse_body("let a: void = b;"), "(let a:void (get b))"));
}

TEST_CASE("parser assert", "[parser]")
{
    CHECK(StringEq(parse_body("#assert a == 1; #assert a, \"b\" + c; if(a) #assert b;"), "(assert (== (get a) 1)) (assert (get a) (+ \"b\" (get c))) (if (get a) (assert (get b)))"));
    CHECK(StringEq(parse_body("#assert; #assert a b; #assert a,; let b = 1"), "main.cz:1:18 Expected expression but found ';'\nmain.cz:1:29 Missing ';' after #assert\nmain.cz:1:43 Expected expression but found ';'\nmain.cz:1:54 Missing ';' after variable declaration\n"));
}

TEST_CASE("parser documentation", "[parser]")
{
    CHECK(StringEq(parse_all("#doc #module { About the module. } from a import b; #doc { A const. } export const c = 1; #doc { A type. } type D = int; #doc { A alias. } alias E = int;"), "(module (doc-module \"About the module.\") (import a b) (doc \"A type.\" (type D int)) (doc \"A alias.\" (alias E int)) (doc \"A const.\" (export (const c 1))))"));
    CHECK(StringEq(parse_all("#doc { A function.\n #param a the value\n #param b\n #return the result\n #see g and more } [unused] func f(a: int, b: int): int { return 1; }"), "(module (doc \"A function.\" (param a \"the value\") (param b \"\") (return \"the result\") (see g \"and more\") (func [(unused)] f (params a:int b:int) (returns int) ({} (return 1)))))"));
    CHECK(StringEq(parse_all("#doc { A struct. } struct A { #doc { A field. } a: int; #doc { A func. } func f(): int { return 1; } #doc { A static. } static func g(): int { return 1; } b: int; }"), "(module (doc \"A struct.\" (struct A (doc \"A field.\" a:int) b:int (doc \"A func.\" (func f (params) (returns int) ({} (return 1)))) (doc \"A static.\" (func static g (params) (returns int) ({} (return 1)))))))"));
    CHECK(StringEq(parse_all("#doc { A union. } enum union A { #doc { A variant. } B { #doc { A field. } c: int }, #doc { Other. } D } #doc { A enum. } enum E { #doc { A value. } F, G = 2 }"), "(module (doc \"A union.\" (union A (doc \"A variant.\" (B (doc \"A field.\" c:int))) (doc \"Other.\" D))) (doc \"A enum.\" (enum E (doc \"A value.\" F) (G 2))))"));
    CHECK(StringEq(parse_all("#doc { A trait. } trait A { #doc { A func. } func f(): int; } #doc { A macro. } #define @m(): Body { }"), "(module (doc \"A trait.\" (trait A (doc \"A func.\" (func f (params) (returns int))))) (doc \"A macro.\" (macro @m (params) ({}))))"));
    CHECK(StringEq(parse_all("#doc { A example.\n #example { f(); }\n #example with a title { from b import c; struct D { #doc { Inner. } x: int; } let d = c('}'); } } func f() {}"), "(module (doc \"A example.\" (example \"\" (expr (call (get f)))) (example \"with a title\" (import b c) (struct D (doc \"Inner.\" x:int)) (let d (call (get c) \"}\"))) (func f (params) ({}))))"));

    // the code in a example doesn't change the module
    CHECK(StringEq(parse_all("#doc { #example { let a = t''; .a(1); @b(); } } func f() {}"), "(module (doc \"\" (example \"\" (import std/template) (let a (t \"\")) (expr (.a 1)) (@b)) (func f (params) ({}))))"));

    const auto wrong = [](const std::string& code) { return parse_all(code); };
    CHECK(StringEq(wrong("#doc { a } #doc { b } func f() {}"), "main.cz:1:12 What is after this already has a #doc\n"));
    CHECK(StringEq(wrong("#doc #module { a } #doc #module { b } func f() {}"), "main.cz:1:20 The module already has a #doc\n"));
    CHECK(StringEq(wrong("func f() {} #doc { a }"), "main.cz:1:13 There is no declaration after this #doc, write #doc #module if it is about the module\n"));
    CHECK(StringEq(wrong("#doc { a } from a import b; func f() {}"), "main.cz:1:1 There is no declaration after this #doc, write #doc #module if it is about the module\n"));
    CHECK(StringEq(wrong("struct A { a: int; #doc { b } } enum B { A, #doc { b } } enum union C { #doc #module { b } A }"), "main.cz:1:20 There is nothing after this #doc\nmain.cz:1:45 There is nothing after this #doc\nmain.cz:1:73 #doc #module can't be in a type\n"));
    CHECK(StringEq(wrong("struct A { #doc { b } #imply_var {has: bool => .a == .B;} }"), "main.cz:1:12 #imply_var can't have a #doc\n"));
    CHECK(StringEq(wrong("#doc { #return a\n #return b } func f() {}"), "main.cz:2:2 There already is a #return\n"));
    CHECK(StringEq(wrong("#doc { #example { a(); } text } func f() {}"), "main.cz:1:26 There can't be text after a #example, write it before the tags\n"));
    CHECK(StringEq(wrong("#doc { #example { let a = ; from a import b; } } func f() { let a = ; }"), "main.cz:1:27 Expected expression but found ';'\nmain.cz:1:29 The imports have to be first in the example\nmain.cz:1:69 Expected expression but found ';'\n"));
    CHECK(StringEq(wrong("#doc { #example { from a export b; func b() {} } } func f() {}"), "main.cz:1:24 A example can only import\nmain.cz:1:36 The code in a example is in a function, so this can't be declared here\n"));
    // the function continues, but not if it looks like the } is missing
    CHECK(StringEq(wrong("func f() { #doc { a } let a = 1; #doc { b } }"), "main.cz:1:12 #doc can only be used outside of functions, write a comment with // instead\nmain.cz:1:34 #doc can only be used outside of functions, write a comment with // instead\n"));
    CHECK(StringEq(wrong("func f() { let a = 1; #doc { b } func g() { let b = ; }"), "main.cz:1:23 Expected '}' after block but found '#doc'\nmain.cz:1:53 Expected expression but found ';'\n"));
    CHECK(StringEq(wrong("#doc { #tag } func f() {} #doc { a } let a = 1; #doc { b } func g() { let a = ; }"), "main.cz:1:8 Unknown tag '#tag' in #doc, write \\#tag if it is a part of the text\nmain.cz:1:38 Only const variables are allowed outside of functions\nmain.cz:1:79 Expected expression but found ';'\n"));
}

TEST_CASE("parser interfaces", "[parser]")
{
    CHECK(StringEq(parse_all("export interface A<T> { func a(b: int): T; proc mut c(); } interface B {}"), "(module (export (interface A<T> (func a (params b:int) (returns T)) (proc mut c (params)))) (interface B))"));
    CHECK(StringEq(parse_all("interface A { static func a(); func b(): #auto; func c() { } [unused] func d(); func e(a: struct { b: int; }); } func f() { }"), "main.cz:1:27 'a' is in a interface, so it can't be static\nmain.cz:1:42 #auto can't be used in a interface, all structs need to return the same type\nmain.cz:1:54 'c' is in a interface, so it can't have a body\nmain.cz:1:62 Expected func or proc in the interface but found '['\n"));
    CHECK(StringEq(parse_all("interface A { b: int; } func f() { }"), "main.cz:1:15 Expected func or proc in the interface but found 'b'\n"));
}


TEST_CASE("parser tuples", "[parser]")
{
    CHECK(StringEq(parse_body("let a: (int, string)&? = (1, f(\"\"),); let b = a.0 + a.1.0.c; let c = (1);"), "(let a:(tuple int string)&? (tuple 1 (call (get f) \"\"))) (let b (+ (. (get a) 0) (. (. (. (get a) 1) 0) c))) (let c (group 1))"));
    CHECK(StringEq(parse_body("a.0.1 = 2; a.1 ./ 2 |> b;"), "(= (. (. (get a) 0) 1) 2) (expr (|> (./ (. (get a) 1) 2) (call (get b) $)))"));
    CHECK(StringEq(parse_body("let a = b<(int, (a: int) => int)>{}; let c = [](a: (int, int)): (int, int) => a; let d: ((int, int), int) = e;"), "(let a (new b<(tuple int ((params a:int) => int))>)) (let c (lambda [] (params a:(tuple int int)) (returns (tuple int int)) (=> (return (get a))))) (let d:(tuple (tuple int int) int) (get e))"));
    CHECK(StringEq(parse_body("var (a, _, b,): (int, int, int) = c; if(d) { let (e, f) = g; }"), "(let (a, _, b)\001" "14:(tuple int int int) (get c)) (var a (move (. (get (a, _, b)\001" "14) 0))) (var b (move (. (get (a, _, b)\001" "14) 2))) (if (get d) ({} (let (e, f)\001" "59 (get g)) (let e (move (. (get (e, f)\001" "59) 0))) (let f (move (. (get (e, f)\001" "59) 1)))))"));
    CHECK(StringEq(parse_body("let a = (1,); let b: (int) = 1; let c: (int, int) => int = d;"), "main.cz:1:19 A tuple needs at least two values\nmain.cz:1:32 A tuple needs at least two types\nmain.cz:1:50 The parameters need names, a function type is written like (a: int) => int\n"));
    CHECK(StringEq(parse_body("let (a) = b; let (_, _) = b; const (c, d) = b; [unused] let (e, f) = b;"), "main.cz:1:15 A tuple needs at least two names\nmain.cz:1:28 There needs to be at least one name, write _ = value; to ignore all of it\nmain.cz:1:46 A const can only have one name\nmain.cz:1:59 Attributes can't be used when there is more than one variable\n"));
}

TEST_CASE("parser tests", "[parser]")
{
    CHECK(StringEq(parse_all("#test \"a b\" { let a = #generate(1, 2 + 3,); #check a == 1; #check_false (a), \"m\"; } #test { #assert true; } func f() { }"), "(module (test \"a b\" (let a (generate 1 (+ 2 3))) (check (== (get a) 1)) (check-false (group (get a)) \"m\")) (test \"\" (assert true)) (func f (params) ({})))"));
    CHECK(StringEq(parse_all("export #test { } [unused] #test { } #doc { A. } #test { }"), "main.cz:1:8 A #test can't be exported, nothing can use it\nmain.cz:1:27 A #test can't have attributes, tags are written after the name\nmain.cz:1:37 A #test can't have a #doc, use the name to describe it\n"));
    CHECK(StringEq(parse_all("#test \"a\" { } #test \"b\" { } #test \"a\" { } #test { } #test { }"), "main.cz:1:35 There is already a test named \"a\"\n"));
    CHECK(StringEq(parse_all("#test name { } func f() { } #test \"a\" #check true; func g() { }"), "main.cz:1:7 Expected a optional name and then '{' after #test but found 'name'\nmain.cz:1:39 Expected a optional name and then '{' after #test but found '#check'\n"));
    CHECK(StringEq(parse_all("func f() { #test { } } #test { #check a"), "main.cz:1:12 Expected '}' after block but found '#test'\nmain.cz:1:22 Expected a declaration but found '}'\nmain.cz:1:40 Missing ';' after #check\nmain.cz:1:40 Expected '}' after block but found end of file\n"));
    CHECK(StringEq(parse_all("#test { let a = #generate(); let b = #generate 1; let c = #generate(1 2); #check; #check a #check_false b; }"), "main.cz:1:27 #generate needs at least one value\nmain.cz:1:48 Expected '(' after #generate but found '1'\nmain.cz:1:71 Expected ',' or ')' after the value but found '2'\nmain.cz:1:81 Expected expression but found ';'\nmain.cz:1:91 Missing ';' after #check\n"));
}

TEST_CASE("parser sections, tags and each", "[parser]")
{
    CHECK(StringEq(parse_all("#test \"a\" [slow, math] { #section \"b\" { #check true; } #section { } } #test [slow] { }"), "(module (test \"a\" (tags slow math) (section \"b\" ({} (check true))) (section \"\" ({}))) (test \"\" (tags slow)))"));
    CHECK(StringEq(parse_all("#test { let a = #generate(1, each b |> first(2), each c,); let each = 1; let d = #generate(each, each); }"), "(module (test \"\" (let a (generate 1 (each (|> (get b) (call (get first) $ 2))) (each (get c)))) (let each 1) (let d (generate (get each) (get each)))))"));
    CHECK(StringEq(parse_all("#test \"a\" [slow, slow] { } #test [] { } #test [a { } #test [\"a\"] { } func f() { }"), "main.cz:1:18 The test already has the tag slow\nmain.cz:1:35 Expected the name of a tag but found ']'\nmain.cz:1:50 Expected ',' or ']' after the tag but found '{'\nmain.cz:1:61 Expected the name of a tag but found string\n"));
    CHECK(StringEq(parse_all("#test { #section a { } } #test { #section \"a\"; #section \"b\" { #check } #check true; } #test { let a = #generate(each); let b = #generate(each , 1); let c = #generate(each a b); }"), "main.cz:1:18 Expected a optional name and then '{' after #section but found 'a'\nmain.cz:1:24 Expected a declaration but found '}'\nmain.cz:1:46 Expected a optional name and then '{' after #section but found ';'\nmain.cz:1:70 Expected expression but found '}'\nmain.cz:1:174 Expected ',' or ')' after the value but found 'b'\n"));
}


TEST_CASE("parser embed", "[parser]")
{
    CHECK(StringEq(parse_all("const a = #embed \"a/b.txt\"; const b = #embed r'../c' + \"d\";"), "(module (const a (#embed \"a/b.txt\")) (const b (+ (#embed \"../c\") \"d\")))"));
    const auto errors = [](const std::string& path) { return parse("const a = #embed" + path + ";").errors; };
    CHECK(StringEq(errors(""), {"main.cz:1:17 Expected the path to a file after #embed, like #embed \"file.txt\" but found ';'"}));
    CHECK(StringEq(errors(" f\"a\""), {"main.cz:1:18 Expected the path to a file after #embed, like #embed \"file.txt\" but found a formatted string"}));
    CHECK(StringEq(errors(" \"a\\\\b\""), {"main.cz:1:18 Use / and not \\ in the path to a file"}));
    CHECK(StringEq(errors(" \"/a\""), {"main.cz:1:18 The path to a file needs to be relative to this file, like \"./name\""}));
    CHECK(StringEq(errors(" \"c:a\""), {"main.cz:1:18 The path to a file needs to be relative to this file, like \"./name\""}));
}
