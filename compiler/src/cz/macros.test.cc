#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/ast.h"
#include "cz/test.h"

using namespace catchy;


namespace
{
    // the macros are on many lines so the errors are easy to find
    const std::string macros =
        "struct Ship { x: int; alive: bool; }\n"
        "enum union Opt { Some { v: int }, None {} }\n"
        "const three: int = 3;\n"
        "struct Box { var v: int; proc mut bump() { @twice { this.v += 1; } } }\n"
        "[unused] func fine(a: int): int { @unless(a > 1) { return 5; } return a; }\n"
        "proc pi(x: int) { print(string_from_int(x) + \" \"); }\n"
        "proc secret(x: int) { pi(x * 100); }\n"
        "func note(x: int): int { return x + 1; }\n"
        "#define @twice(#body body: Body): Body { #emit { #(body); #(body); } }\n"
        "#define @unroll(times: int, #body body: Body): Body { for(var i = 0; i < times; i += 1) { #emit(body); } }\n"
        "#define @repeat(times: Expression<int>, #body body: Body): Body {\n"
        "  #emit { let end = #(times); var done = false; var index = 0;\n"
        "    while(index < end && !done) { index += 1; while(true) { #(body, commands: { continue: { break; }, break: { done = true; break; } }); break; } } } }\n"
        "#define @squares(count: int, name: Ident): Body { #emit { var #(name) = 0; } for(var i = 1; i <= count; i += 1) { if(i % 2 == 0) { continue; } #emit { #(name) += #(i * i); } } }\n"
        "#define @swap(#many mut a: Expression, #many mut b: Expression): Body { #emit { let size = #(a); #(a) = #(b); #(b) = size; } }\n"
        "#define @unless(condition: Expression<bool>, #body body: Body): Body { #emit { if(!#(condition)) { #(body); } } }\n"
        "#define @choose(condition: Expression<bool>, #body body: { then: Body, else: Body }): Body { #emit { if(#(condition)) { #(body.then); } else { #(body.else); } } }\n"
        "#define @while(#many condition: Expression<bool>, #body body: Body): Body { #emit { while(true) { if(!#(condition)) { break; } #(body); } } }\n"
        "#define @load(name: Ident, text: string, positive: bool): Body { #emit { let size = #(text); print(size); } if(positive) { #emit { let #(name) = note(1); } } else { #emit { let #(name) = -note(#(-2)); } } }\n"
        "#define @hidden(x: Expression<int>): Body { #emit { secret(#(x)); secret(three); } }\n"
        "#define @foreach_mut(name: Ident, #many mut list: Expression, #body body: Body): Body {\n"
        "  #emit { var index = 0; while(index < #(list).size()) { let #(name) = #(list)[index];\n"
        "    #(body, commands: { remove: { let last = #(list).size() - 1; #(list)[index] = #(list)[last]; #(list).remove(last); continue; }, set(value: Expression): { #(list)[index] = #(value); }, continue: { index += 1; continue; } });\n"
        "    index += 1; } } }\n"
        "#define @leave(#many when: Expression<bool>): Body { #emit { if(#(when)) { return; } if(#(when)) { return; } } }\n"
        "#define @skip_even(value: Expression<int>): Body { #emit { if(#(value) % 2 == 0) { continue; } } }\n"
        "#define @get(object: Ident, field: Ident, out: Ident): Body { #emit { let #(out) = #(object).#(field); } }\n"
        "#define @nested(times: int, #body body: Body): Body { #emit { @unroll(#(times) + 1) { let size = 1; pi(size); #(body); } } }\n"
        "#define @both(#body body: Body): Body { #emit { var total = 1; @twice { total += 1; #(body); } pi(total); } }\n"
        "#define @format(x: Expression, n: Ident, #body b: Body): Body { #emit { let i = 5; #(b); print(f\"{#(x)} {i:{#(n)}}\"); } }\n"
        "#define @sum(n: int): Body { if(n > 0) { #emit { pi(#(n)); @sum(#(n - 1)); } } }\n";

    std::vector<std::string>
    check_macros(const std::string& code)
    {
        return check_files({
            {"main.cz", "from array import Array; from io import print; from convert import string_from_int;\n" + macros + "proc main() { " + code + " }"},
            {"std/io.cz", "[cpp(code: \"\")] export proc print(message: string);"},
            {"std/array.cz", "[cpp(type: \"std::vector\")] export struct #array Array<T> { func size(): int { return 0; } func has(index: int): bool { return index < 1; } [cpp(code: \"\")] func get(index: int): T; [cpp(code: \"\")] proc mut set(index: int, move value: T); [cpp(code: \"\")] proc mut remove(index: int); }"},
            {"std/convert.cz", "[cpp(code: \"\")] export func string_from_int(value: int): string;"}
        }).errors;
    }

    /// all of the warnings are about the macros in the code
    std::vector<std::string>
    check_unused(const std::string& code)
    {
        return check_files({{"main.cz", code}}).warnings;
    }

    struct Wrong
    {
        std::string code;
        std::vector<std::string> errors;
    };
}


TEST_CASE("macros", "[macros]")
{
    const std::vector<std::string> correct =
    {
        "@twice { pi(1); } @unroll(3) { let a = 2; pi(a); }",
        "var c = 0; @repeat(5) { c += 1; if(c == 2) { continue; } if(c == 4) { break; } pi(c); } pi(c); let end = 2; @repeat(end) { @repeat(2) { pi(end); } }",
        "@squares(5, total); pi(total); var size = 1; var b = 2; @swap(#many mut size, #many mut b); pi(size); pi(b);",
        "let a = 1; @unless(a == 2) { pi(1); } @choose(a == 1) { then: { pi(2); }, else: { pi(3); } } var i = 0; @while(#many i < 3) { i += 1; if(i == 2) { continue; } pi(i); } @while(#many i < 9) { i += 1; if(i == 6) { break; } } pi(i);",
        "@load(size, \"text \", true); pi(size); @load(other, text: \"b \" + \"c \", positive: 1 == 2); pi(other); @load(_, \"x \", !false);",
        "@hidden(4); let secret_ = 5; @hidden(x: secret_);",
        "var f = Array [Ship{x: 1, alive: true}, Ship{x: 2, alive: false}, Ship{x: 3, alive: false}, Ship{x: 4, alive: true}]; @foreach_mut(ship, #many mut f) { if(!ship.alive) { @remove; } if(ship.x == 1) { @set(Ship{x: 9, alive: true}); continue; } pi(ship.x); } for(f each s) { pi(s.x); }",
        "let b = false; @leave(#many b); pi(1); for(var i = 0; i < 5; i += 1) { @skip_even(i); pi(i); } let s = Ship{x: 8, alive: true}; @get(s, x, value); pi(value); @leave(#many value == 8); pi(77);",
        "let size = 5; @nested(1) { pi(size); } @both { let total = 7; pi(total); }  @sum(3); @unroll(three) { pi(0); }",
        "var b = Box{v: 1}; b.bump(); pi(b.v); let o: Opt = .Some{v: 4}; @twice { switch(o) { case Some(x): pi(x.v); break; case None: pi(0); break; } } if(b.v == 3) @sum(2); else @sum(1);",
        "@unroll(2) { @unroll(2) { @twice { pi(1); } } }",
        "let a = 1; let i = 2; @format(a + 1, i) { print(f\"{i}\"); }",
        "let f = 2; @unless(1 > f) { use(f) { pi(f); } } @unroll(0) { pi(0); } let r = note(1) |> note($); @hidden(r |> note($));"
    };
    for(const auto& code: correct)
    {
        CAPTURE(code);
        CHECK(StringEq(check_macros(code), {}));
    }
}


TEST_CASE("macros errors in calls", "[macros]")
{
    const std::vector<Wrong> wrong =
    {
        {"@nope;", {"main.cz:33:15 There is no macro named '@nope'"}},
        {"@twice;", {"main.cz:33:15 @twice needs a body after it", "main.cz:10:22 note: declared here"}},
        {"@twice { break; }", {"main.cz:33:24 'break' would be for a loop outside of @twice, that has no loop for it"}},
        {"while(true) { @twice { continue; } }", {"main.cz:33:38 'continue' would be for a loop outside of @twice, that has no loop for it"}},
        {"@unroll(2.0) { }", {"main.cz:33:23 The value of 'times' needs to be known while compiling, so it can only be calculated from literals and consts"}},
        {"let n = 2; @unroll(n) { }", {"main.cz:33:34 The value of 'times' needs to be known while compiling, so it can only be calculated from literals and consts"}},
        {"@unroll(\"a\") { pi(1); }", {"main.cz:33:23 Expected int for 'times' but found string"}},
        {"@unroll(1, 2) { pi(1); }", {"main.cz:33:26 There are too many arguments for @unroll", "main.cz:11:9 note: declared here"}},
        {"@unroll(times: 1, times: 2) { pi(1); }", {"main.cz:33:33 There already is a argument for 'times'", "main.cz:11:9 note: declared here"}},
        {"@unroll(tims: 1) { pi(1); }", {"main.cz:33:23 @unroll has no parameter named 'tims'", "main.cz:11:9 note: declared here", "main.cz:33:15 There is no argument for 'times' in @unroll", "main.cz:11:17 note: declared here"}},
        {"@unroll(4 / 2) { pi(1); }", {"main.cz:33:25 '/' returns a float and those can't be calculated here, use './' to divide ints"}},
        {"@unroll(1 ./ 0) { pi(1); }", {"main.cz:33:25 Division by zero"}},
        {"@unroll { pi(1); }", {"main.cz:33:15 There is no argument for 'times' in @unroll", "main.cz:11:17 note: declared here"}},
        {"@unless(1) { pi(1); }", {"main.cz:33:23 Expected bool but found i64"}},
        {"@unless(#many true) { pi(1); }", {"main.cz:33:23 'condition' isn't declared with #many, so it is never evaluated more than once", "main.cz:17:9 note: declared here"}},
        {"@while(true) { pi(1); }", {"main.cz:33:22 'condition' could be evaluated more than once, write #many before it if that is ok", "main.cz:19:9 note: declared here"}},
        {"@choose(true) { pi(1); }", {"main.cz:33:29 @choose has more than one body, write their names as {name: {}}", "main.cz:18:9 note: declared here"}},
        {"@choose(true) { then: { pi(1); } }", {"main.cz:33:15 There is no body named 'else' after @choose", "main.cz:18:72 note: declared here"}},
        {"@choose(true) { then: { pi(1); }, els: {}, else: {} }", {"main.cz:33:49 @choose has no body named 'els'", "main.cz:18:9 note: declared here"}},
        {"@twice { a: { pi(1); } }", {"main.cz:33:24 The body of @twice has no names", "main.cz:10:9 note: declared here"}},
        {"@squares(2, 3);", {"main.cz:33:27 'name' needs to be a name"}},
        {"@squares(2, x);", {}},
        {"pi(index);  @repeat(2) { pi(index); }", {"main.cz:33:18 There is no variable named 'index'", "main.cz:33:43 There is no variable named 'index'"}},
        {"@hidden(4) { pi(1); }", {"main.cz:33:26 @hidden has no body, write ; after it", "main.cz:21:9 note: declared here"}},
        {"@hidden(\"a\");", {"main.cz:33:23 Expected i64 but found string"}},
        {"@sum(100);", {"main.cz:32:60 There are too many macros inside of each other", "main.cz:32:60 note: in '@sum' that is used here", "main.cz:32:60 note: in '@sum' that is used here", "main.cz:32:60 note: in '@sum' that is used here", "main.cz:32:60 note: in '@sum' that is used here", "main.cz:32:60 note: in '@sum' that is used here"}},
        {"@unroll(1000000) { pi(1); }", {"main.cz:11:89 The macro was stopped after 100000 steps"}},
        {"@remove;", {"main.cz:33:15 There is no macro named '@remove'"}},
        {"var f = Array [1]; @foreach_mut(x, #many mut f) { pi(x); while(true) { @remove; } }", {"main.cz:24:120 @remove can't be used in another loop inside of the body, its 'continue' would be for that loop", "main.cz:33:86 note: in '@remove' that is used here", "main.cz:33:86 note: used here"}},
        {"var f = Array [1]; @foreach_mut(x, #many mut f) { pi(x); @set; @set(1, 2); @remove { } }", {"main.cz:33:72 There is no argument for 'value' in @set", "main.cz:24:137 note: declared here", "main.cz:33:86 There are too many arguments for @set", "main.cz:24:133 note: declared here", "main.cz:33:98 @remove has no body, write ; after it", "main.cz:24:25 note: declared here"}},
        {"@leave(true);", {"main.cz:33:22 'when' could be evaluated more than once, write #many before it if that is ok", "main.cz:26:9 note: declared here"}},
        {"@skip_even(2);", {"main.cz:27:84 There is no loop to continue", "main.cz:33:15 note: in '@skip_even' that is used here"}},
        {"let a = @twice { };", {"main.cz:33:23 Macros can only be used as statements, they have no value", "main.cz:33:33 Expected a declaration but found ';'"}},
        {"#emit { pi(1); }", {"main.cz:33:15 #emit can only be used in macros", "main.cz:33:32 Expected a declaration but found '}'"}},
        {"pi(#(1));", {"main.cz:33:18 #() can only be used in macros"}},
        {"@twice { pi(\"a\"); }", {"main.cz:33:27 Expected i64 but found string"}},
        {"@get(three, x, y); pi(y);", {"main.cz:28:94 There is no field named 'x' in i64", "main.cz:33:15 note: in '@get' that is used here"}},
        {"var a = 1; @squares(3, a); pi(a);", {"main.cz:33:38 There is already a variable named 'a'", "main.cz:33:19 note: declared here"}},
        {"@swap(#many mut 1, #many mut 2);", {"main.cz:33:31 Can't change this, it isn't a var", "main.cz:33:44 Can't change this, it isn't a var"}},
        {"@twice { let z = 1; } pi(z);", {"main.cz:33:40 There is no variable named 'z'"}},
        {"let this_ = 1; @hidden(9223372036854775808); @sum(9223372036854775807 + 1); pi(this_);", {"main.cz:33:85 The result doesn't fit in i64", "main.cz:33:38 9223372036854775808 doesn't fit in i64"}},
        {"@twice { return; } pi(1);", {}},
        {"var a = 1; var b = 2; @swap(#many a, #many mut b);", {"main.cz:33:49 @swap modifies 'a', add mut before the argument", "main.cz:16:9 note: declared here"}},
        {"@hidden(mut 1);", {"main.cz:33:23 @hidden doesn't modify 'x', remove mut", "main.cz:21:9 note: declared here"}},
        {"let a = 1; var b = 2; @swap(#many mut a, #many mut b);", {"main.cz:33:53 Can't change 'a', it is declared with let"}},
        {"@swap(mut #many a, #many b);", {"main.cz:33:25 #many needs to be before mut"}},
        {"@unroll(mut 1) { pi(1); }", {"main.cz:33:23 @unroll doesn't modify 'times', remove mut", "main.cz:11:9 note: declared here"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_macros(code), errors));
    }
}


TEST_CASE("macros errors in declarations", "[macros]")
{
    const std::vector<Wrong> wrong =
    {
        {"} #define @a(x: Expression<int>): Body { #emit { pi(#(x)); pi(#(x)); } } proc zz() {} proc yy() { @a(note(1));", {"main.cz:33:77 'x' could be evaluated more than once", "main.cz:33:113 note: in '@a' that is used here", "main.cz:33:28 note: write #many before 'x' if that is ok"}},
        {"} #define @a(x: Expression<int>): Body { #emit { if(true) { pi(#(x)); } else { pi(#(x)); } } } proc zz() {} proc yy() { @a(note(1));", {}},
        {"} #define @a(x: Expression<int>): Body { #emit { while(true) { pi(#(x)); } } } proc zz() {} proc yy() { @a(note(1));", {"main.cz:33:81 'x' could be evaluated more than once", "main.cz:33:119 note: in '@a' that is used here", "main.cz:33:28 note: write #many before 'x' if that is ok"}},
        {"} #define @a(x: Expression<int>): Body { for(var i = 0; i < 2; i += 1) { #emit(x); } } proc zz() {} proc yy() { @a(note(1));", {"main.cz:33:88 'x' could be evaluated more than once", "main.cz:33:127 note: in '@a' that is used here", "main.cz:33:28 note: write #many before 'x' if that is ok"}},
        {"} #define @a(n: int): Body { #emit { pi(n); pi(m); } pi(n); let q = 1; n = 2; if(n) { } while(true) { break; } break; return 1; } proc zz() {} proc yy() { @a(1);", {"main.cz:33:55 'n' only exists while compiling, write #(n) to insert it", "main.cz:33:28 note: declared here", "main.cz:33:68 This can't run while compiling, write it in #emit to generate it", "main.cz:33:86 Can't change 'n', it isn't declared with var", "main.cz:33:96 Expected bool but found int", "main.cz:33:126 There is no loop here, write it in #emit to generate it", "main.cz:33:133 A macro has no value to return, use #emit to generate code"}},
        {"} #define @a(n: Nope, m: int, #body b: Body): Body { } proc zz() {", {"main.cz:33:31 A macro can't have a 'Nope' parameter, use Expression<Nope> for a value that is known when the program runs"}},
        {"} #define @a(n: int, b: Body): Body { } proc zz() {", {"main.cz:33:36 A parameter with a body needs #body before the name"}},
        {"} #define @a(#body b: Body, n: int): Body { } proc zz() {", {"main.cz:33:28 The body needs to be the last parameter"}},
        {"} #define @a(#many b: int): Body { } proc zz() {", {"main.cz:33:28 #many can only be used for a Expression, the others aren't evaluated when the program runs"}},
        {"} #define @a(): int { } proc zz() {", {"main.cz:33:31 A macro can only generate a Body and not 'int'"}},
        {"} #define a(): Body { } proc zz() {", {"main.cz:33:25 Expected the name of a macro, like @name, but found 'a'"}},
        {"} #define @a(): Body { #emit { struct X {} } @a(); #emit { #emit { } } } proc zz() {", {"main.cz:33:46 Types can't be declared in macros", "main.cz:33:60 Expected a declaration but found '@a'"}},
        {"} #define @a(n: int, #body b: Body): Body { #emit { #(n); pi(#(b)); #(n, commands: {x: {}}); this.x = 1; let #(n) = 2; #(b, commands: {x: { pi(n); }, x: {}, break(a: int): {}, y(#body b: Body): {}}); } let i = 1; let i = 2; let _ = n + \"a\"; } proc zz() {} proc yy() { @a(1) {}", {"main.cz:33:165 There already is a command named 'x'", "main.cz:33:172 'break' can't have parameters", "main.cz:33:193 A command can't have a body"}},
        {"} #define @twice(): Body { } #define @unused_(a: int): Body { #emit { let x = 1; } } proc zz() {} proc yy() { @unused_(1);", {"main.cz:33:25 '@twice' is already declared", "main.cz:10:9 note: declared here"}},
        {"} #define @loop(): Body { while(true) { } } proc zz() {} proc yy() { @loop();", {"main.cz:33:53 The macro was stopped after 100000 steps"}},
        {"} #define @a(): Body { #emit { @a; } } proc zz() {} proc yy() { @a;", {"main.cz:33:46 There are too many macros inside of each other", "main.cz:33:46 note: in '@a' that is used here", "main.cz:33:46 note: in '@a' that is used here", "main.cz:33:46 note: in '@a' that is used here", "main.cz:33:46 note: in '@a' that is used here", "main.cz:33:46 note: in '@a' that is used here"}},
        {"} #define @a(x: Ident): Body { let y = x; #emit { pi(#(x)); pi(y); zzz(); } } proc zz() {} proc yy() { @a(q);", {"main.cz:33:78 'y' only exists while compiling, write #(y) to insert it", "main.cz:33:50 note: declared here"}},
        {"} #define @a(n: int, #body b: Body): Body { #emit { #(n); pi(#(b)); #(n, commands: {x: {}}); this.x = 1; let #(n) = 2; #(b, commands: {x: { pi(n); }, z(v: int, w: Ident): { pi(#(v)); }}); #(b.c); } let i = 1; let i = 2; let _ = n + \"a\"; let t: int = true; let u: Array<int> = 1; } proc zz() {", {"main.cz:33:69 Expected Body or Expression but found int", "main.cz:33:76 A Body has no value, so it can only be used as a statement", "main.cz:33:85 Expected Body or Expression but found int", "main.cz:33:108 'this' can't be used in a macro, it needs to be a argument", "main.cz:33:124 Expected Ident but 'n' is int", "main.cz:33:158 'n' only exists while compiling, write #(n) to insert it", "main.cz:33:28 note: declared here", "main.cz:33:207 There is nothing named 'c' in Body while compiling", "main.cz:33:228 There is already a variable named 'i'", "main.cz:33:217 note: declared here", "main.cz:33:245 Both sides of '+' need to have the same type, but they are int and string", "main.cz:33:265 Expected int but found bool", "main.cz:33:278 Variables in a macro can only be int, bool or string"}},
        {"} #define @a(t: string): Body { #emit { let v = #(t); v.nope(); foo(v); let w: Nope = v; } } proc foo() { } proc zz() { @a(\"a\"); @a(\"b\");", {"main.cz:33:71 There is no function named 'nope' in string", "main.cz:33:135 note: in '@a' that is used here", "main.cz:33:79 'foo' needs 0 argument(s) but got 1", "main.cz:33:135 note: in '@a' that is used here", "main.cz:33:94 There is no type named 'Nope'", "main.cz:33:135 note: in '@a' that is used here"}},
        {"} #define @a(x: Expression<int>): Body { #emit { if(#(x) == 1) { return; } pi(#(x)); } } proc zz() { @a(note(1));", {"main.cz:33:93 'x' could be evaluated more than once", "main.cz:33:116 note: in '@a' that is used here", "main.cz:33:28 note: write #many before 'x' if that is ok"}},
        {"} #define @a(x: Expression): Body { #emit { return; pi(#(x)); pi(#(x)); } } proc zz() { @a(1);", {}},
        {"} #define @a(x: Expression): Body { #emit { #(x) = 1; } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(v); @a(x: v);", {"main.cz:33:171 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'", "main.cz:33:181 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression<int>): Body { #emit { #(x) += 1; } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(v);", {"main.cz:33:177 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression): Body { #emit { change(mut #(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(v);", {"main.cz:33:179 Can't modify 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression): Body { #emit { #(x).bump(); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = Box{v: 1}; @a(v);", {"main.cz:33:182 Can't modify 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression): Body { #emit { #(x).v = 1; } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = Box{v: 1}; @a(v);", {"main.cz:33:59 Can't change '#(x).v', 'x' isn't marked with mut in the macro", "main.cz:33:178 note: in '@a' that is used here", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression): Body { #emit { #(x)[0] = 1; } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = Array [1]; @a(v);", {"main.cz:33:182 Can't modify 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression): Body { #emit { #(x).remove(0); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = Array [1]; @a(v);", {"main.cz:33:185 Can't modify 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Ident): Body { #emit { #(x) = 1; } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(v);", {"main.cz:33:166 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Ident): Body { #emit { var #(x) = 1; #(x) += 1; change(mut #(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { @a(v); pi(v);", {}},
        {"} #define @a(mut x: Ident): Body { #emit { #(x) += 1; change(mut #(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(mut v); pi(v);", {}},
        {"} #define @a(x: Expression): Body { #emit { @b(mut #(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(v); } #define @b(mut y: Expression): Body { #emit { #(y) = 1; }", {"main.cz:33:175 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(mut x: Expression): Body { #emit { @b(#(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(mut v); } #define @b(y: Expression): Body { #emit { #(y) = 1; }", {"main.cz:33:179 Can't change 'v', 'y' isn't marked with mut in the macro", "main.cz:33:196 note: add mut before 'y'"}},
        {"} #define @a(mut x: Expression): Body { #emit { @b(mut #(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(mut v); } #define @b(mut y: Expression): Body { #emit { #(y) = 1; }", {}},
        {"} #define @a(mut x: Ident): Body { #emit { @b(#(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(mut v); } #define @b(y: Ident): Body { #emit { #(y) = 1; }", {"main.cz:33:174 Can't change 'v', 'y' isn't marked with mut in the macro", "main.cz:33:191 note: add mut before 'y'"}},
        {"} #define @a(x: Ident): Body { #emit { @b(mut #(x)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a(v); } #define @b(mut y: Ident): Body { #emit { #(y) = 1; }", {"main.cz:33:170 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:28 note: add mut before 'x'"}},
        {"} #define @a(x: Expression): Body { #emit { let c = move #(x); _ = *c.p; } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { } proc own(move o: Own) { @a(o);", {"main.cz:33:67 Can't move 'o', 'x' isn't marked with mut in the macro", "main.cz:33:202 note: in '@a' that is used here", "main.cz:33:28 note: add mut before 'x', or remove move here and write it in the call"}},
        {"} #define @a(mut n: int): Body { #emit { pi(#(n)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { @a(1);", {"main.cz:33:28 mut can only be used for a Expression or a Ident, a macro can't change the others"}},
        {"} #define @a(mut #many n: Expression): Body { #emit { pi(#(n)); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { @a(1);", {"main.cz:33:32 #many needs to be before mut"}},
        {"} #define @a(#body mut b: Body): Body { #emit { #(b); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { @a { }", {"main.cz:33:28 mut can only be used for a Expression or a Ident, a macro can't change the others"}},
        {"} #define @a(#body b: Body): Body { #emit { var i = 0; #(b, commands: { put(x: Expression): { #(x) = i; }, add(mut x: Expression): { #(x) += i; } }); } } proc change(mut x: int) { x = 1; } struct Own { p: int&; } proc zz() {} proc yy() { var v = 0; @a { v = 2; @add(mut v); @add(v); @put(v); @put(mut v); }", {"main.cz:33:294 @add modifies 'x', add mut before the argument", "main.cz:33:122 note: declared here", "main.cz:33:312 @put doesn't modify 'x', remove mut", "main.cz:33:87 note: declared here", "main.cz:33:303 Can't change 'v', 'x' isn't marked with mut in the macro", "main.cz:33:91 note: add mut before 'x'"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check_macros(code), errors));
    }
}


TEST_CASE("macros unused", "[macros]")
{
    CHECK(StringEq(check_unused("#define @a(n: int, x: Expression, y: Ident, #body b: Body): Body { let z = 1; #emit { } } func main() { @a(1, 2, q) { } }"), {"main.cz:1:12 error: The parameter 'n' is never used", "main.cz:1:20 error: The parameter 'x' is never used", "main.cz:1:35 error: The parameter 'y' is never used", "main.cz:1:72 error: The variable 'z' is never used"}));
    CHECK(StringEq(check_unused("#define @a(): Body { } [unused] #define @b(): Body { } export #define @c(): Body { } func main() { }"), {"main.cz:1:9 The macro '@a' is never used"}));
    CHECK(StringEq(check_unused("#define @a(#body b: Body): Body { #emit { let x = 1; #(b); #(b); } } func main() { @a { let x = 1; } }"), {"main.cz:1:47 error: The variable 'x' is never used", "main.cz:1:93 error: The variable 'x' is never used"}));

    // used by the macro
    CHECK(StringEq(check_unused("const c: int = 1; func f(): int { return c; } struct S { x: int; } export #define @a(): Body { #emit { let s = S{x: f()}; _ = s; } } func main() { }"), {}));
    CHECK(StringEq(check_unused("const c: int = 1; #define @a(n: int): Body { #emit { _ = #(n); } } func main() { @a(c); }"), {}));
}


TEST_CASE("macros ignored code is used", "[macros]")
{
    CHECK(StringEq(check_unused("#define @if(is_on: bool, x: Expression, i: Ident, #body b: Body): Body { if(is_on) { #emit { _ = #(x); _ = #(i); #(b); } } } proc main() { let a = 1; let b = 2; let c = 3; var d = 4; @if(false, a, b) { _ = c; d = 1; } }"), {}));
    CHECK(StringEq(check_unused("#define @if(is_on: bool, x: Expression, i: Ident, #body b: Body): Body { if(is_on) { #emit { _ = #(x); _ = #(i); #(b); } } } proc main() { let a = 1; let b = 2; let c = 3; var d = 4; let e = 5; @if(true, a, b) { _ = c; d = 1; } }"), {"main.cz:1:177 error: The variable 'd' is assigned but never read", "main.cz:1:188 error: The variable 'e' is never used"}));
    CHECK(StringEq(check_unused("#define @if(is_on: bool, x: Expression, i: Ident, #body b: Body): Body { if(is_on) { #emit { _ = #(x); _ = #(i); #(b); } } } const k: int = 1; func f(): int { return 1; } struct A { x: int; func m(): int { return 1; } } #define @b(): Body { } proc g(p: int) { struct L { x: int; } @if(false, f(), p) { let a: A = A{x: k}; _ = a.m(); _ = L{x: 1}; @b; } } proc main() { g(1); }"), {}));
    CHECK(StringEq(check_unused("#define @if(is_on: bool, x: Expression, i: Ident, #body b: Body): Body { if(is_on) { #emit { _ = #(x); _ = #(i); #(b); } } } proc main() { let a = 1; let unused = 2; use(a) { @if(false, a, a) { } } }"), {"main.cz:1:155 error: The variable 'unused' is never used"}));
    CHECK(StringEq(check_unused("#define @if(is_on: bool, x: Expression, i: Ident, #body b: Body): Body { if(is_on) { #emit { _ = #(x); _ = #(i); #(b); } } } #define @c(x: Expression, i: Ident, #body b: Body): Body { #emit { @if(false, #(x), #(i)) { #(b); } } } proc main() { let a = 1; let b = 2; let c = 3; @c(a, b) { _ = c; } }"), {}));
    CHECK(StringEq(check_unused("#define @if(is_on: bool, x: Expression, i: Ident, #body b: Body): Body { if(is_on) { #emit { _ = #(x); _ = #(i); #(b); } } } #define @c(x: Expression, i: Ident, #body b: Body): Body { #emit { @if(true, #(x), #(i)) { #(b); } } } proc main() { let a = 1; let b = 2; let c = 3; var d = 4; @c(a, b) { _ = c; d = 1; } }"), {"main.cz:1:280 error: The variable 'd' is assigned but never read"}));
    CHECK(StringEq(check_unused("#define @a(is_on: bool): Body { #emit { let x = 1; let y = 2; var z = 3; z = 4; } if(is_on) { #emit { _ = x; z = 5; } } } proc main() { @a(false); }"), {"main.cz:1:56 error: The variable 'y' is never used", "main.cz:1:67 error: The variable 'z' is assigned but never read"}));
    CHECK(StringEq(check_unused("#define @a(#body b: Body): Body { #emit { var n = 0; while(true) { let k = 1; #(b, commands: { count: { n += k; _ = n; } }); } } } proc main() { @a { break; } }"), {}));
    CHECK(StringEq(check_unused("#define @twice(is_on: bool, #body b: { a: Body, b: Body }): Body { if(is_on) { #emit(b.a); } else { #emit(b.b); } } func main(): int { let x = 1; let y = 2; @twice(true) { a: { return x; }, b: { return y; } } }"), {}));
}


TEST_CASE("macros in other modules", "[macros]")
{
    const auto check_modules = [](const std::string& main)
    {
        const auto ret = check_files(
        {
            {"main.cz", main},
            {"b.cz", "from a export @a;"},
            {"a.cz", "struct Hidden { x: int; } const one: int = 1; func f(h: Hidden): int { return h.x; } export #define @a(name: Ident): Body { #emit { let #(name) = f(Hidden{x: one}); } } #define @private(): Body {}"}
        });
        return ret.errors;
    };
    CHECK(StringEq(check_modules("from b import @a; func f(): int { return 2; } func main() { @a(x); _ = x + f(); }"), {}));
    CHECK(StringEq(check_modules("from a import @a; func main() { @a(x); _ = x; _ = f(1); _ = one; }"), {"main.cz:1:51 There is no function named 'f'", "main.cz:1:61 There is no variable named 'one'"}));
    CHECK(StringEq(check_modules("from a import @private, @b, a; func main() { @private; @b; }"), {"main.cz:1:15 '@private' isn't exported from module 'a'", "a.cz:1:178 note: add export here", "main.cz:1:25 There is no '@b' in module 'a'", "main.cz:1:29 There is no 'a' in module 'a'"}));
    CHECK(StringEq(check_modules("from a import @a; #define @a(): Body {} func main() { @a; }"), {"main.cz:1:55 There is no argument for 'name' in @a", "a.cz:1:104 note: declared here", "main.cz:1:27 '@a' is already declared", "main.cz:1:15 note: declared here"}));
}


TEST_CASE("macros are allowed to have errors", "[macros]")
{
    const auto count = [](const std::string& code)
    {
        const auto ret = check_files({{"main.cz", code}}, {}, cz::AllowedErrors::all);
        return ret.errors.size();
    };
    CHECK(count("#define @a(: Body {} func main() { @a; }") == 1);
    CHECK(count("#define @a(): Body { #emit { let x = ; } } func main() { @a; @a; }") == 1);
    CHECK(count("func main() { @a(; let x = @b; }") == 2);
}


TEST_CASE("macros with nullish", "[macros]")
{
    const std::string code =
        "struct A { a: int; next: A*?; func f(b: int): int { return this.a + b; } }\n"
        "#define @or(a: Expression, b: Expression<int>): Body { #emit { let x = #(a) ?? #(b); _ = x; } }\n";
    CHECK(StringEq(check_errors(code + "func main() { let a: A*? = null; @or(a?.next?.f(1), a?.f(2) ?? 3); }"), {}));
    CHECK(StringEq(check_errors(code + "func main() { let a: A*? = null; var b: A*? = a; b ??= a; @or(a?.g, 1); @both(a?.a ?? 1); } #define @both(x: Expression<int>): Body { #emit { let y = #(x) + #(x); _ = y; } }"), {"main.cz:3:158 'x' could be evaluated more than once", "main.cz:3:73 note: in '@both' that is used here", "main.cz:3:107 note: write #many before 'x' if that is ok", "main.cz:3:66 There is no field named 'g' in A"}));
}


TEST_CASE("macros with switches", "[macros]")
{
    const auto check = [](const std::string& code)
    {
        return check_files({
            {"main.cz",
                "from lib import @classify, @only_one, @repeat, @pick, @leave, Shape, Color; const limit = 5;\n"
                "proc main() { let i = 2; " + code + " }"},
            {"lib.cz",
                "export enum Color { Red, Green } export enum union Shape { Point { x: int }, Empty {} } const limit = 100; func big(x: int): bool { return x > limit; }\n"
                "export #define @classify(value: Expression<int>, out: Ident): Body { #emit { const limit = 3; var #(out) = 0; switch(#(value)) { case 1: case limit: #(out) = limit; break; #case big($): #(out) = 2; break; default: break; } } }\n"
                "export #define @only_one(value: Expression<int>, #body body: Body): Body { #emit { switch(#(value)) { case 1: #(body); break; default: break; } } }\n"
                "export #define @repeat(#body body: Body): Body { #emit { var again = true; while(again) { again = false; #(body, commands: { stop: { break; }, next: { continue; } }); } } }\n"
                "export #define @pick(name: Ident, value: Expression, shape: Expression<Shape>, color: Expression<Color>): Body { #emit { switch(#(shape)) { case #(name)(found): _ = found; break; default: break; } switch(#(color)) { case Red: break; case #(value): break; } } }\n"
                "export #define @leave(): Body { #emit { break; } }"}
        }).errors;
    };

    const Wrong tests[] =
    {
        {"@classify(1, a); @classify(i, b); _ = a + b + limit;", {}},
        {"let s: Shape = .Empty{}; @pick(Point, value: Color.Green, shape: s, color: .Red #as Color); @pick(Empty, value: .Green, shape: s, color: Color.Red);", {}},
        {"@only_one(i) { switch(i) { case 1: break; default: break; } while(true) { break; } } switch(i) { case 1: @leave(); default: @leave(); }", {}},
        {"@repeat { switch(i) { case 1: @next(); case 2: continue; default: break; } if(i == 1) { @stop(); } if(i == 2) { break; } }", {}},
        {"while(true) { @only_one(i) { break; } }", {"main.cz:2:55 'break' would be for a switch in @only_one"}},
        {"while(true) { @only_one(i) { continue; } break; }", {"main.cz:2:55 'continue' would be for a loop outside of @only_one, that has no loop for it"}},
        {"@repeat { switch(i) { case 1: @stop(); default: break; } }", {"lib.cz:4:134 @stop can't be used in a switch inside of the body, its 'break' would be for the switch", "main.cz:2:56 note: in '@stop' that is used here", "main.cz:2:56 note: used here"}},
        {"switch(i) { case 1: @only_one(i) { } default: break; }", {"main.cz:2:43 The case needs to end with a break, return or continue", "main.cz:2:43 note: only a case without any code continues in the next one"}},
        {"let s: Shape = .Empty{}; @pick(Other, value: .Purple, shape: s, color: Color.Red);", {"lib.cz:5:146 There is no variant named 'Other' in 'Shape'", "main.cz:2:51 note: in '@pick' that is used here", "lib.cz:5:239 There is no value named 'Purple' in Color", "main.cz:2:51 note: in '@pick' that is used here", "lib.cz:5:198 The switch has no case for 'Green'", "main.cz:2:51 note: in '@pick' that is used here"}}
    };
    for(const auto& [code, errors]: tests)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("macros with switch expressions", "[macros]")
{
    const auto check = [](const std::string& code)
    {
        return check_errors
        (
            "enum union Shape { Circle { r: int }, Empty {} } const limit = 5; func same(x: int): int { return x; }\n"
            "#define @radius(shape: Expression<Shape>, out: Ident): Body { #emit { let #(out) = #(shape) switch { case Circle(c) => c.r, case Empty => limit }; let c = #(out); _ = c; } }\n"
            "#define @one_of(x: Expression<int>, y: Expression<int>): Body { #emit { _ = 1 switch : int { case 1 => #(x), #case #(y) == 1 => #(x) + 1, default => #(x) }; } }\n"
            "#define @more_than_once(x: Expression<int>): Body { #emit { _ = #(x) switch { case 1 => #(x), default => 1 }; } }\n"
            "#define @or_return(x: Expression<int>, out: Ident): Body { #emit { let #(out) = #(x) switch { case 1 => return, default => 2 }; } }\n"
            "#define @wrong(x: int): Body { let y = x switch { default => 1 }; #emit { _ = 1 switch { default => #(z) }; } }\n"
            "proc f(s: Shape) { " + code + " } proc main() { f(.Empty{}); }"
        );
    };
    const Wrong tests[] =
    {
        {"let c = 1; @radius(s, a); @or_return(same(c), b); _ = a + b; @one_of(1 switch { default => 2 }, 2); @more_than_once(1);", {"main.cz:6:40 This can't be calculated while compiling", "main.cz:6:103 There is no variable named 'z' in the macro", "main.cz:4:89 'x' could be evaluated more than once", "main.cz:7:120 note: in '@more_than_once' that is used here", "main.cz:4:25 note: write #many before 'x' if that is ok"}}
    };
    for(const auto& [code, errors]: tests)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}

TEST_CASE("macros with function values", "[macros]")
{
    const auto check = [](const std::string& code)
    {
        return check_errors
        (
            "proc run(f: (x: int) => void) { f(1); f(2); }\n"
            "#define @twice(value: Expression<int>, #body body: Body): Body { #emit { let f = [](x: int) => x * 2; let v = f(#(value)); run([v](k) { _ = v + k; }); #(body); } }\n"
            "#define @with(name: Ident, #body body: Body): Body { #emit { run([](#(name)) { #(body); }); } }\n"
            "#define @once(value: Expression<int>): Body { #emit { run([](x) { _ = x + #(value); }); } }\n"
            "proc main() { " + code + " }"
        );
    };
    // the names in the macro are not the same as the ones outside of it
    CHECK(StringEq(check("let f = 1; let v = 2; let k = 3; @twice(f + v + k) { _ = v; } @with(q) { _ = q; }"), {}));
    CHECK(StringEq(check("let a = 1; @with(q) { _ = a; }"),
        {"main.cz:5:41 'a' is outside of this function, write [a] before the parameters to use it", "main.cz:5:19 note: declared here"}));
    CHECK(StringEq(check("@once(1);"),
        {"main.cz:4:75 'value' could be evaluated more than once", "main.cz:5:15 note: in '@once' that is used here", "main.cz:4:15 note: write #many before 'value' if that is ok"}));
}

TEST_CASE("macros with assert", "[macros]")
{
    const auto check = [](const std::string& code)
    {
        return check_errors
        (
            "#define @equal(left: Expression<int>, right: Expression<int>): Body { #emit { let l = #(left); let r = #(right); #assert l == r, \"not equal\"; } }\n"
            "#define @positive(value: Expression<int>): Body { #emit { #assert #(value) > 0; } }\n"
            "#define @twice(value: Expression<int>): Body { #emit { #assert #(value) > 0; #assert #(value) < 9; } }\n"
            "proc main() { let l = 1; " + code + " }"
        );
    };
    CHECK(StringEq(check("@equal(l, 1); @positive(l + 1);"), {}));
    CHECK(StringEq(check("_ = l; @twice(1);"), {"main.cz:3:86 'value' could be evaluated more than once", "main.cz:4:33 note: in '@twice' that is used here", "main.cz:3:16 note: write #many before 'value' if that is ok"}));
    CHECK(StringEq(check_errors("#define @m(value: int): Body { #assert value > 1; } proc main() { @m(1); }"), {"main.cz:1:32 This can't run while compiling, write it in #emit to generate it"}));
}

TEST_CASE("macros with tuples", "[macros]")
{
    const std::string macro = "#define @split(name: Ident, value: Expression<(int, int)>): Body { #emit { let (left, #(name)) = #(value); let swapped: (int, int) = (#(name), left); _ = swapped.0; } }\n";
    CHECK(StringEq(check_errors(macro + "proc main() { let left = 1; @split(a, (left, 2)); @split(b, (3, a)); _ = a + b; }"), {}));
    CHECK(StringEq(check_errors(macro + "proc main() { @split(a, 1); }"), {"main.cz:2:25 Expected (i64, i64) but found i64"}));
}
