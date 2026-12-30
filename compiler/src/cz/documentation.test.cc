#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include <sstream>

#include "cz/markdown.h"
#include "cz/modules.h"
#include "cz/test.h"

using namespace catchy;


namespace
{
    struct Wrong
    {
        std::string code;
        std::vector<std::string> errors;
    };

    CheckOutput
    check_examples(const std::string& code)
    {
        return check_files
        (
            {{"main.cz", code}, {"b.cz", "from a import A; export func from_a(a: A): int { return a.x; } export func g(): int { return 2; }"}, {"a.cz", "export struct A { x: int; }"}},
            {}, cz::AllowedErrors::none, cz::ProgramKind::examples
        );
    }
}


TEST_CASE("documentation names", "[documentation]")
{
    const std::string ok =
        "#doc #module { Text. #param no\n #see f\n #see https://example.com and more } from a import A; from b import g;\n"
        "#doc { #param a one\n #param b two\n #param T three\n #return four\n #see S.x\n #see S.get\n #see E.V\n #see U.W\n #see I.next\n #see A\n #see A.x\n #see @m\n #see g }\n"
        "export func f<T>(a: T, to b: int, _: int): int { _ = a; return b; }\n"
        "#doc { #param T one } export struct S<T> { #doc { Text. } x: T; #doc { #see x\n #see get\n #see f } func get(): int { return 1; } }\n"
        "#doc { #param T one } export enum union U<T> { #doc { Text. } W { x: T } }\n"
        "#doc { #see V } export enum E { #doc { Text. } V }\n"
        "#doc { #param T one } export trait I<T> { #doc { #param x one\n #return two } func next(x: int): T; }\n"
        "#doc { #param a one\n #param b two } export #define @m(a: int, #body b: Body): Body { #emit { let x = #(a); #(b); } }\n"
        "#doc { #see f } export const c = 1; #doc { #see E } export alias D = int; proc main() {}";
    const auto files = [](const std::string& code) -> Files { return {{"main.cz", code}, {"a.cz", "export struct A { x: int; }"}, {"b.cz", "export func g() {}"}}; };
    CHECK(StringEq(check_files(files(ok)).errors, {}));
    // a import that only is used in the documentation is used
    CHECK(StringEq(check_files(files(ok)).warnings, {}));

    const auto check = [](const std::string& code)
    {
        const auto checked = check_files({{"main.cz", code + " func main() {}"}});
        auto all = checked.errors;
        for(const auto& x: checked.warnings)
        {
            if(x.find("is never used") == std::string::npos) { all.emplace_back("warning: " + x); }
        }
        return all;
    };
    const std::vector<Wrong> wrong =
    {
        {"#doc { #param c one\n #param to two\n #param a one\n #param a two } func f(a: int, to b: int) {}", {"main.cz:1:15 'f' has no parameter named 'c'", "main.cz:2:9 Write #param b instead, that is the name in the function", "main.cz:4:9 'a' is already documented"}},
        {"#doc { #param a one } func f(a: int, b: int, _: int) {}", {"warning: main.cz:1:38 The parameter 'b' isn't documented, but others in 'f' are"}},
        {"#doc { #return one } func f() {} #doc { #return one } struct S { x: int; } #doc { #param x } const c = 1;", {"main.cz:1:41 #return can only be used for functions", "main.cz:1:90 'c' has no parameter named 'x'", "main.cz:1:8 'f' doesn't return anything"}},
        {"#doc { #see no\n #see S.no\n #see no.x\n #see S.x.y\n #see T } struct S<T> { x: T; }", {"main.cz:1:13 There is no 'no' to see, it needs to be declared in this module or imported", "main.cz:2:7 There is no 'S.no' to see, it needs to be declared in this module or imported", "main.cz:3:7 There is no 'no.x' to see, it needs to be declared in this module or imported", "main.cz:4:7 There is no 'S.x.y' to see, it needs to be declared in this module or imported", "main.cz:5:7 There is no 'T' to see, it needs to be declared in this module or imported"}},
        {"struct S { #doc { #see S } a: int; #doc { #param T } func f() {} } enum union U { #doc { #param a } A { #doc { #return a } b: int } } enum E { #doc { #example {} } V }", {"main.cz:1:24 Tags can't be used here, write them for the type instead", "main.cz:1:50 'f' has no parameter named 'T'", "main.cz:1:97 Tags can't be used here, write them for the type instead", "main.cz:1:112 Tags can't be used here, write them for the type instead", "main.cz:1:151 Tags can't be used here, write them for the type instead"}},
        {"#doc #module { #param a } #doc { #param b } #define @m(a: int, #body c: Body): Body { }", {"main.cz:1:23 'main' has no parameter named 'a'", "main.cz:1:41 '@m' has no parameter named 'b'"}},
        // what is wrong is only reported once
        {"#doc { #param\n #see\n #param b } func f(a: int, b: int) {}", {"main.cz:1:8 Expected the name of a parameter after #param", "main.cz:2:2 Expected a name or a link after #see"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("documentation examples", "[documentation]")
{
    // the examples aren't a part of the normal program
    CHECK(StringEq(check_files({{"main.cz", "#doc { #example { let a: int = true; } } export func f() {} proc main() {}"}}).errors, {}));

    const auto program = check_examples("from a import A; #doc { #example { #assert f(1) == 2; let c = 1; #assert c == 1; }\n #example two { from b import g, from_a; from a import A; struct L { a: A; }"
        " let l = L{a: A{x: 3}}; #assert f(g()) == from_a(l.a); } }\n"
        "export func f(x: int): int { return x + private; } const private = 1; #doc { #example { from b import g; #assert g() == S{x: 2}.x; } } export struct S { x: int; } export func h(a: A): int { return a.x; }");
    CHECK(StringEq(program.errors, {}));
    CHECK(StringEq(program.warnings, {}));
    REQUIRE(program.program.modules.size() == 4);
    CHECK(StringEq(program.program.modules.back()->name, "main_examples"));
    CHECK(program.program.modules.back()->functions.size() == 3);
    CHECK(program.program.modules.back()->functions[0].test_name == "example in main");
    CHECK(program.program.modules.back()->functions[2].test_name == "example in main: two");

    // no examples, so this is the regular program
    CHECK(check_examples("func main() {}").program.modules.back()->name == "main");

    const auto check = [](const std::string& code)
    {
        const auto checked = check_examples(code);
        auto all = checked.errors;
        all.insert(all.end(), checked.warnings.begin(), checked.warnings.end());
        return all;
    };
    const std::vector<Wrong> wrong =
    {
        {"#doc {\n #example {\n let a: int = true;\n _ = a; }\n } export func f() {}", {"main.cz:3:15 Expected i64 but found bool"}},
        {"#doc { #example { let a = 1; } } export func f() {}", {"main.cz:1:23 error: The variable 'a' is never used"}},
        // only what is exported can be used
        {"#doc { #example { g(); } } export func f() { g(); } func g() {}", {"main.cz:1:19 There is no function named 'g'"}},
        {"#doc { #example { return 1; } } export func f() {}", {"main.cz:1:26 A #test or #example can't return a value"}},
        {"#doc { #example { from c import h; h(); } } export func f() {}", {"main.cz:1:24 Unable to find module 'c'"}},
        {"#doc { #example { let a = ; } } export func f() {}", {"main.cz:1:27 Expected expression but found ';'"}}
    };
    for(const auto& [code, errors]: wrong)
    {
        CAPTURE(code);
        CHECK(StringEq(check(code), errors));
    }
}


TEST_CASE("documentation as markdown", "[documentation]")
{
    const std::string code = R"(#doc #module { The module. More text. #see f }
from b import B;
#doc
{
    Adds `a` and b. This is the {{< second >}} sentence.

    A paragraph.
    #param T  the type
    #param a  the first |
              value

              more
    #param b  the second
    #return the sum
    #see S.get and more
    #see B
    #see https://example.com
    #example with a title
    {
        // comment
        #assert f(1, to: f"{2}{{<") == 1;
    }
}
export func f<T>(a: T, mut to b: string): int
#imply_after(a.x == true)
{ return 1; }
export func f(a: int, _ callback: (x: int, mut y: B&?) => void, d_with_a_long_name: struct { x: int; let y: int; }, E: int, move c: Array<B*>) { }
#doc { A struct. } export struct S<T: I<int> + J>: I<T>, J #extend B { #doc { A field. } x: int; let y: enum union { C {}, D { z: int }, B }; #doc { Get it.
#see x } func get(): T { return this.x; } proc mut set(x: T) {} static func make(): S<T>; }
#doc { A union. } export enum union U { #doc { First. } A { #doc { A number. } x: int }, B {} }
#doc { A enum. } export enum #bitset E: u8 { #doc { First. } A = 1 << 2, B }
#doc { A trait. } export trait I<T> { #doc { Next. } proc mut next(): T; }
export trait J {}
#doc { A const. } export const c: int = 1 + 2;
export type D<T> = S<T>.x; export alias F = () => int;
#doc { A macro. #param no
 #param a the value } export #define @m(#many mut a: Expression<int>, i: Ident, #body b: Body): Body { }
func private() {})";
    CollectErrors errors;
    const auto read_file = [](const std::filesystem::path&) -> std::optional<std::string> { return "export struct B { x: int; }"; };
    const auto loaded = cz::load_program("main.cz", code, "std", read_file, &errors);
    CHECK(StringEq(errors.errors, {}));
    const auto& modules = loaded.program.modules;
    const auto generate = [&](cz::MarkdownFormat format)
    {
        std::vector<std::string> ret;
        for(const auto& x: cz::generate_markdown({{&loaded.program, modules[0].get()}, {&loaded.program, modules[1].get()}}, "It's all", format))
        {
            ret.emplace_back("---- " + x.name);
            std::istringstream stream{x.content};
            for(std::string line; std::getline(stream, line);) { ret.emplace_back(line); }
        }
        return ret;
    };
    CHECK(StringEq(generate(cz::MarkdownFormat::plain), {"---- b.md", "# b", "", "| Types | |", "|---|---|", "| [`B`](#b-1) |  |", "", "## Types", "", "### B", "", "```c", "struct B", "{", "    x: int;", "}", "```", "---- main.md", "# main", "", "The module. More text. #see f", "", "| Types | |", "|---|---|", "| [`S`](#s) | A struct. |", "| [`U`](#u) | A union. |", "| [`E`](#e) | A enum. |", "| [`D`](#d) |  |", "| [`F`](#f) |  |", "", "| Traits | |", "|---|---|", "| [`I`](#i) | A trait. |", "| [`J`](#j) |  |", "", "| Functions | |", "|---|---|", "| [`f(_:to:)`](#f_to) | Adds `a` and b. |", "| [`f(_:_:d_with_a_long_name:E:c:)`](#f__d_with_a_long_nameec) |  |", "", "| Consts | |", "|---|---|", "| [`c`](#c) | A const. |", "", "| Macros | |", "|---|---|", "| [`@m`](#m) | A macro. |", "", "## Types", "", "### S", "", "```c", "struct S<T: I<int> + J>: I<T>, J #extend B", "{", "    x: int;", "    let y: enum union { C {}, D { z: int }, B };", "}", "```", "", "A struct.", "", "| Fields | |", "|---|---|", "| `x: int` | A field. |", "", "#### S.get", "", "```c", "func get(): T", "```", "", "Get it.", "", "**See also**", "", "- [`x`](#s)", "", "#### S.set", "", "```c", "proc mut set(x: T)", "```", "", "#### S.make", "", "```c", "static func make(): S<T>", "```", "", "### U", "", "```c", "enum union U", "{", "    A { x: int },", "    B {}", "}", "```", "", "A union.", "", "| Variants | |", "|---|---|", "| `A { x: int }` | First. |", "| `A.x: int` | A number. |", "", "### E", "", "```c", "enum #bitset E: u8", "{", "    A = 1 << 2,", "    B", "}", "```", "", "A enum.", "", "| Values | |", "|---|---|", "| `A` | First. |", "", "### D", "", "```c", "type D<T> = S<T>.x;", "```", "", "### F", "", "```c", "alias F = () => int;", "```", "", "## Traits", "", "### I", "", "```c", "trait I<T>", "```", "", "A trait.", "", "#### I.next", "", "```c", "proc mut next(): T", "```", "", "Next.", "", "### J", "", "```c", "trait J", "```", "", "## Functions", "", "### f(_:to:)", "", "```c", "func f<T>(a: T, mut to b: string): int", "    #imply_after(a.x == true)", "```", "", "Adds `a` and b. This is the {{< second >}} sentence.", "", "A paragraph.", "", "| Parameter | |", "|---|---|", "| `T` | the type |", "| `a` | the first \\| value<br><br>more |", "| `to:` (`b`) | the second |", "", "**Returns** the sum", "", "**See also**", "", "- [`S.get`](#sget) and more", "- [`B`](b.md#b-1)", "- <https://example.com>", "", "**Example:** with a title", "", "```c", "// comment", "#assert f(1, to: f\"{2}{{<\") == 1;", "```", "", "### f(_:_:d_with_a_long_name:E:c:)", "", "```c", "func f(", "    a: int,", "    _ callback: (x: int, mut y: B&?) => void,", "    d_with_a_long_name: struct { x: int; let y: int; },", "    E: int,", "    move c: Array<B*>", ")", "```", "", "## Consts", "", "### c", "", "```c", "const c: int = 1 + 2;", "```", "", "A const.", "", "## Macros", "", "### @m", "", "```c", "#define @m(#many mut a: Expression<int>, i: Ident, #body b: Body): Body", "```", "", "A macro. #param no", "", "| Parameter | |", "|---|---|", "| `a` | the value |", "---- readme.md", "# It's all", "", "| Module | |", "|---|---|", "| [b](b.md) |  |", "| [main](main.md) | The module. |"}));
    CHECK(StringEq(generate(cz::MarkdownFormat::hugo), {"---- b.md", "---", "title: 'b'", "summary: \" \"", "---", "", "{{< api-list title=\"Types\" >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">struct</span> <a class=\"nf\" href=\"#b-1\">B</a>{{< /api-code >}}", "{{< /api-entry >}}", "{{< /api-list >}}", "", "## Types in detail", "", "{{< api-item id=\"b-1\" name=\"B\" >}}", "{{< api-code >}}<span class=\"k\">struct</span> <span class=\"nf\">B</span>", "&#123;", "    x: int;", "}{{< /api-code >}}", "{{< /api-item >}}", "---- main.md", "---", "title: 'main'", "summary: 'The module.'", "---", "", "The module. More text. #see f", "", "{{< api-list title=\"Types\" >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">struct</span> <a class=\"nf\" href=\"#s\">S</a>&lt;T: <a href=\"#i\">I</a>&lt;int&gt; + <a href=\"#j\">J</a>&gt;: <a href=\"#i\">I</a>&lt;T&gt;, <a href=\"#j\">J</a> <span class=\"k\">#extend</span> <a href=\"{{< relref \"b.md\" >}}#b-1\">B</a>{{< /api-code >}}", "{{< api-text >}}", "A struct.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">enum</span> <span class=\"k\">union</span> <a class=\"nf\" href=\"#u\">U</a>{{< /api-code >}}", "{{< api-text >}}", "A union.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">enum</span> <span class=\"k\">#bitset</span> <a class=\"nf\" href=\"#e\">E</a>: u8{{< /api-code >}}", "{{< api-text >}}", "A enum.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">type</span> <a class=\"nf\" href=\"#d\">D</a>&lt;T&gt; = <a href=\"#s\">S</a>&lt;T&gt;.x;{{< /api-code >}}", "{{< /api-entry >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">alias</span> <a class=\"nf\" href=\"#f\">F</a> = () =&gt; int;{{< /api-code >}}", "{{< /api-entry >}}", "{{< /api-list >}}", "{{< api-list title=\"Traits\" >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">trait</span> <a class=\"nf\" href=\"#i\">I</a>&lt;T&gt;{{< /api-code >}}", "{{< api-text >}}", "A trait.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">trait</span> <a class=\"nf\" href=\"#j\">J</a>{{< /api-code >}}", "{{< /api-entry >}}", "{{< /api-list >}}", "{{< api-list title=\"Functions\" >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">func</span> <a class=\"nf\" href=\"#f_to\">f</a>&lt;T&gt;(a: T, <span class=\"k\">mut</span> to b: string): int{{< /api-code >}}", "{{< api-text >}}", "Adds `a` and b.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">func</span> <a class=\"nf\" href=\"#f__d_with_a_long_nameec\">f</a>(...){{< /api-code >}}", "{{< /api-entry >}}", "{{< /api-list >}}", "{{< api-list title=\"Consts\" >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">const</span> <a class=\"nf\" href=\"#c\">c</a>: int = <span class=\"m\">1</span> + <span class=\"m\">2</span>;{{< /api-code >}}", "{{< api-text >}}", "A const.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< /api-list >}}", "{{< api-list title=\"Macros\" >}}", "{{< api-entry >}}", "{{< api-code >}}<span class=\"k\">#define</span> <a class=\"nf\" href=\"#m\">@m</a>(<span class=\"k\">#many</span> <span class=\"k\">mut</span> a: Expression&lt;int&gt;, i: Ident, <span class=\"k\">#body</span> b: Body): Body{{< /api-code >}}", "{{< api-text >}}", "A macro.", "{{< /api-text >}}", "{{< /api-entry >}}", "{{< /api-list >}}", "", "## Types in detail", "", "{{< api-item id=\"s\" name=\"S\" >}}", "{{< api-code >}}<span class=\"k\">struct</span> <span class=\"nf\">S</span>&lt;T: <a href=\"#i\">I</a>&lt;int&gt; + <a href=\"#j\">J</a>&gt;: <a href=\"#i\">I</a>&lt;T&gt;, <a href=\"#j\">J</a> <span class=\"k\">#extend</span> <a href=\"{{< relref \"b.md\" >}}#b-1\">B</a>", "&#123;", "    x: int;", "    <span class=\"k\">let</span> y: <span class=\"k\">enum</span> <span class=\"k\">union</span> &#123; C &#123;}, D &#123; z: int }, <a href=\"{{< relref \"b.md\" >}}#b-1\">B</a> };", "}{{< /api-code >}}", "{{< api-text >}}", "A struct.", "{{< /api-text >}}", "{{< api-section >}}{{< api-title >}}Fields{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<code>x: int</code>{{< /api-name >}}", "{{< api-text >}}", "A field.", "{{< /api-text >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< api-item id=\"sget\" name=\"S.get\" >}}", "{{< api-code >}}<span class=\"k\">func</span> <span class=\"nf\">get</span>(): T{{< /api-code >}}", "{{< api-text >}}", "Get it.", "{{< /api-text >}}", "{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<a href=\"#s\"><code>x</code></a>{{< /api-name >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< /api-item >}}", "{{< api-item id=\"sset\" name=\"S.set\" >}}", "{{< api-code >}}<span class=\"k\">proc</span> <span class=\"k\">mut</span> <span class=\"nf\">set</span>(x: T){{< /api-code >}}", "{{< /api-item >}}", "{{< api-item id=\"smake\" name=\"S.make\" >}}", "{{< api-code >}}<span class=\"k\">static</span> <span class=\"k\">func</span> <span class=\"nf\">make</span>(): <a href=\"#s\">S</a>&lt;T&gt;{{< /api-code >}}", "{{< /api-item >}}", "{{< /api-item >}}", "{{< api-item id=\"u\" name=\"U\" >}}", "{{< api-code >}}<span class=\"k\">enum</span> <span class=\"k\">union</span> <span class=\"nf\">U</span>", "&#123;", "    A &#123; x: int },", "    B &#123;}", "}{{< /api-code >}}", "{{< api-text >}}", "A union.", "{{< /api-text >}}", "{{< api-section >}}{{< api-title >}}Variants{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<code>A &#123; x: int }</code>{{< /api-name >}}", "{{< api-text >}}", "First.", "{{< /api-text >}}", "{{< /api-row >}}", "{{< api-row >}}{{< api-name >}}<code>A.x: int</code>{{< /api-name >}}", "{{< api-text >}}", "A number.", "{{< /api-text >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< /api-item >}}", "{{< api-item id=\"e\" name=\"E\" >}}", "{{< api-code >}}<span class=\"k\">enum</span> <span class=\"k\">#bitset</span> <span class=\"nf\">E</span>: u8", "&#123;", "    A = <span class=\"m\">1</span> &lt;&lt; <span class=\"m\">2</span>,", "    B", "}{{< /api-code >}}", "{{< api-text >}}", "A enum.", "{{< /api-text >}}", "{{< api-section >}}{{< api-title >}}Values{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<code>A</code>{{< /api-name >}}", "{{< api-text >}}", "First.", "{{< /api-text >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< /api-item >}}", "{{< api-item id=\"d\" name=\"D\" >}}", "{{< api-code >}}<span class=\"k\">type</span> <span class=\"nf\">D</span>&lt;T&gt; = <a href=\"#s\">S</a>&lt;T&gt;.x;{{< /api-code >}}", "{{< /api-item >}}", "{{< api-item id=\"f\" name=\"F\" >}}", "{{< api-code >}}<span class=\"k\">alias</span> <span class=\"nf\">F</span> = () =&gt; int;{{< /api-code >}}", "{{< /api-item >}}", "", "## Traits in detail", "", "{{< api-item id=\"i\" name=\"I\" >}}", "{{< api-code >}}<span class=\"k\">trait</span> <span class=\"nf\">I</span>&lt;T&gt;{{< /api-code >}}", "{{< api-text >}}", "A trait.", "{{< /api-text >}}", "{{< api-item id=\"inext\" name=\"I.next\" >}}", "{{< api-code >}}<span class=\"k\">proc</span> <span class=\"k\">mut</span> <span class=\"nf\">next</span>(): T{{< /api-code >}}", "{{< api-text >}}", "Next.", "{{< /api-text >}}", "{{< /api-item >}}", "{{< /api-item >}}", "{{< api-item id=\"j\" name=\"J\" >}}", "{{< api-code >}}<span class=\"k\">trait</span> <span class=\"nf\">J</span>{{< /api-code >}}", "{{< /api-item >}}", "", "## Functions in detail", "", "{{< api-item id=\"f_to\" name=\"f(_:to:)\" >}}", "{{< api-code >}}<span class=\"k\">func</span> <span class=\"nf\">f</span>&lt;T&gt;(a: T, <span class=\"k\">mut</span> to b: string): int", "    <span class=\"k\">#imply_after</span>(a.x == <span class=\"k\">true</span>){{< /api-code >}}", "{{< api-text >}}", "Adds `a` and b. This is the {&#123;< second >}} sentence.", "", "A paragraph.", "{{< /api-text >}}", "{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<code>T</code>{{< /api-name >}}", "{{< api-text >}}", "the type", "{{< /api-text >}}", "{{< /api-row >}}", "{{< api-row >}}{{< api-name >}}<code>a</code>{{< /api-name >}}", "{{< api-text >}}", "the first |", "value", "", "more", "{{< /api-text >}}", "{{< /api-row >}}", "{{< api-row >}}{{< api-name >}}<code>to:</code> (<code>b</code>){{< /api-name >}}", "{{< api-text >}}", "the second", "{{< /api-text >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< api-section >}}{{< api-title >}}Returns{{< /api-title >}}", "{{< api-text >}}", "the sum", "{{< /api-text >}}", "{{< /api-section >}}", "{{< api-section >}}{{< api-title >}}See also{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<a href=\"#sget\"><code>S.get</code></a>{{< /api-name >}}", "{{< api-text >}}", "and more", "{{< /api-text >}}", "{{< /api-row >}}", "{{< api-row >}}{{< api-name >}}<a href=\"{{< relref \"b.md\" >}}#b-1\"><code>B</code></a>{{< /api-name >}}", "{{< /api-row >}}", "{{< api-row >}}{{< api-name >}}<a href=\"https://example.com\">https://example.com</a>{{< /api-name >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< api-section >}}{{< api-title >}}Example: with a title{{< /api-title >}}", "{{< api-code >}}<span class=\"c1\">// comment", "</span><span class=\"k\">#assert</span> <a href=\"#f_to\">f</a>(<span class=\"m\">1</span>, to: <span class=\"s\">f&#34;</span><span class=\"s\"></span>&#123;<span class=\"m\">2</span>}<span class=\"s\">&#123;&#123;&lt;</span><span class=\"s\">&#34;</span>) == <span class=\"m\">1</span>;{{< /api-code >}}", "{{< /api-section >}}", "{{< /api-item >}}", "{{< api-item id=\"f__d_with_a_long_nameec\" name=\"f(_:_:d_with_a_long_name:E:c:)\" >}}", "{{< api-code >}}<span class=\"k\">func</span> <span class=\"nf\">f</span>(", "    a: int,", "    _ callback: (x: int, <span class=\"k\">mut</span> y: <a href=\"{{< relref \"b.md\" >}}#b-1\">B</a>&amp;?) =&gt; void,", "    d_with_a_long_name: <span class=\"k\">struct</span> &#123; x: int; <span class=\"k\">let</span> y: int; },", "    E: int,", "    move c: Array&lt;<a href=\"{{< relref \"b.md\" >}}#b-1\">B</a>*&gt;", "){{< /api-code >}}", "{{< /api-item >}}", "", "## Consts in detail", "", "{{< api-item id=\"c\" name=\"c\" >}}", "{{< api-code >}}<span class=\"k\">const</span> <span class=\"nf\">c</span>: int = <span class=\"m\">1</span> + <span class=\"m\">2</span>;{{< /api-code >}}", "{{< api-text >}}", "A const.", "{{< /api-text >}}", "{{< /api-item >}}", "", "## Macros in detail", "", "{{< api-item id=\"m\" name=\"@m\" >}}", "{{< api-code >}}<span class=\"k\">#define</span> <span class=\"nf\">@m</span>(<span class=\"k\">#many</span> <span class=\"k\">mut</span> a: Expression&lt;int&gt;, i: Ident, <span class=\"k\">#body</span> b: Body): Body{{< /api-code >}}", "{{< api-text >}}", "A macro. #param no", "{{< /api-text >}}", "{{< api-section >}}{{< api-title >}}Parameters{{< /api-title >}}", "{{< api-row >}}{{< api-name >}}<code>a</code>{{< /api-name >}}", "{{< api-text >}}", "the value", "{{< /api-text >}}", "{{< /api-row >}}", "{{< /api-section >}}", "{{< /api-item >}}", "---- _index.md", "---", "title: 'It''s all'", "summary: \" \"", "---", ""}));
}


TEST_CASE("documentation with imports that have other names", "[documentation]")
{
    const auto out = check_files
    ({
        {"a.cz", "export struct S { x: int; } export func f() {} export func g() {}"},
        {"main.cz", "from a import #all : m; from a import f : h;\n#doc { A. #see m.S\n #see m.S.x\n #see h\n #see m.f\n #example { from a import #all : b; b.f(); } #example { from a import #all : b; b.g(); } } func main() { }"}
    }, {}, cz::AllowedErrors::none, cz::ProgramKind::tests);
    CHECK(StringEq(out.errors, {}));
}
