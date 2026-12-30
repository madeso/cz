#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include "cz/test.h"

using namespace catchy;
using Errors = std::vector<std::string>;


namespace
{
    /// The declarations are on line 1 and the body, of a proc, starts on line 3. Only finds functions in the same file.
    Errors
    check_unnamed(const std::string& declarations, const std::string& body)
    {
        auto options = cz::SuggestionOptions{};
        options.not_imported = false;
        return check_files({{"main.cz", declarations + "\nproc main() {\n" + body + "\n}"}}, options).errors;
    }
}


TEST_CASE("unnamed suggests functions with the same types", "[unnamed]")
{
    CHECK(StringEq(check_unnamed("func f(a: int): int { return a; } func g(a: bool): int { return 1; } proc h(a: int) {}", "let x = 1; let y = .(x);"),
    {
        "main.cz:3:20 The function to call isn't decided",
        "main.cz:1:6 note: could be f(x), declared as: func f(a: i64): i64"
    }));

    // the result isn't used
    CHECK(StringEq(check_unnamed("proc h(a: bool) {}", ".(true);"),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:6 note: could be h(true), declared as: proc h(a: bool)"
    }));

    // the expected type limits the functions
    CHECK(StringEq(check_unnamed("func f(a: bool): int { return 1; } func g(a: bool): string { return \"\"; }", "let x: string = .(true);"),
    {
        "main.cz:3:17 The function to call isn't decided",
        "main.cz:1:41 note: could be g(true), declared as: func g(a: bool): string"
    }));
    CHECK(StringEq(check_unnamed("func f(a: bool): int { return 1; } func g(a: bool): string { return \"\"; }", "let i = 1; let x = i + .(true);"),
    {
        "main.cz:3:24 The function to call isn't decided",
        "main.cz:1:6 note: could be f(true), declared as: func f(a: bool): i64"
    }));
}


TEST_CASE("unnamed finds functions with other or more arguments", "[unnamed]")
{
    // best match is first: same order, other order, missing arguments
    CHECK(StringEq(check_unnamed
    (
        "proc a(x: int, y: bool, z: string) {} proc b(x: bool, y: int) {} proc c(x: int, y: bool) {} proc d(x: int) {}",
        ".(1, true);"
    ),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:71 note: could be c(1, y: true), declared as: proc c(x: i64, y: bool)",
        "main.cz:1:44 note: could be b(true, y: 1), declared as: proc b(x: bool, y: i64)",
        "main.cz:1:6 note: could be a(1, y: true, z: <z: string>), declared as: proc a(x: i64, y: bool, z: string)"
    }));
}


TEST_CASE("unnamed uses conversions and mut", "[unnamed]")
{
    // a literal fits many types
    CHECK(StringEq(check_unnamed("proc a(x: i32) {} proc b(x: f64) {} proc c(x: string) {}", ".(1.5);"),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:24 note: could be b(1.5), declared as: proc b(x: f64)"
    }));

    // a variant can be used as a union
    CHECK(StringEq(check_unnamed("struct S {} enum union U { S } proc a(x: U) {} proc b(x: S) {}", ".(S{});"),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:37 note: could be a(S{}), declared as: proc a(x: U)",
        "main.cz:1:53 note: could be b(S{}), declared as: proc b(x: S)"
    }));

    CHECK(StringEq(check_unnamed("proc a(x: int) {} proc b(mut x: int) {}", "var i = 1; .(mut i);"),
    {
        "main.cz:3:12 The function to call isn't decided",
        "main.cz:1:24 note: could be b(mut i), declared as: proc b(mut x: i64)"
    }));
}


TEST_CASE("unnamed calls with the same name need the same function", "[unnamed]")
{
    const std::string functions = "proc a(x: int) {} proc b(x: f64) {} proc c(x: int) {}";
    CHECK(StringEq(check_unnamed(functions, "let i = 1; let f: f64 = 1;\n.pet(2);\n.pet(f);"),
    {
        "main.cz:4:1 The function for '.pet' isn't decided",
        "main.cz:5:1 note: also used here",
        "main.cz:1:24 note: could be b(2), declared as: proc b(x: f64)"
    }));

    // without a name they are different functions
    CHECK(StringEq(check_unnamed("proc a(x: bool) {} proc b(x: string) {}", ".(true);\n.(\"\");"),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:6 note: could be a(true), declared as: proc a(x: bool)",
        "main.cz:4:1 The function to call isn't decided",
        "main.cz:1:25 note: could be b(\"\"), declared as: proc b(x: string)"
    }));
}


TEST_CASE("unnamed suggests a declaration if there is no match", "[unnamed]")
{
    const std::string structs = "struct Cat { age: int; }";
    CHECK(StringEq(check_unnamed(structs, "var cat = Cat{age: 1}; let happy: bool = .pet(cat, cat.age, 1.5, 2);"),
    {
        "main.cz:3:42 The function for '.pet' isn't decided",
        "main.cz:3:42 note: no function matches, it could be declared as: func pet(cat: Cat, _ age: i64, _ arg3: f32, _ arg4: i64): bool"
    }));
    CHECK(StringEq(check_unnamed(structs, "var cat = Cat{age: 1}; .(mut cat, cat.age, cat.age);"),
    {
        "main.cz:3:24 The function to call isn't decided",
        "main.cz:3:24 note: no function matches, it could be declared as: proc new_function(mut cat: Cat, _ age: i64, _ arg3: i64)"
    }));

    // the type is only known from the second call
    CHECK(StringEq(check_unnamed(structs, "let f: f64 = 1; let a = .pet(1);\nlet b: string = .pet(f);"),
    {
        "main.cz:3:25 The function for '.pet' isn't decided",
        "main.cz:4:17 note: also used here",
        "main.cz:3:25 note: no function matches, it could be declared as: func pet(arg1: f64): string"
    }));
    CHECK(StringEq(check_unnamed(structs, "let a = .pet(Cat{age: 1});"),
    {
        "main.cz:3:9 The function for '.pet' isn't decided",
        "main.cz:3:9 note: no function matches, it could be declared as: func pet(arg1: Cat): ?"
    }));

    CHECK(StringEq(check_unnamed(structs, ".pet(true);\n.pet(\"\");"),
    {
        "main.cz:3:1 The function for '.pet' isn't decided",
        "main.cz:4:1 note: also used here",
        "main.cz:3:1 note: no function matches, and the calls are too different to use the same function"
    }));
}


TEST_CASE("unnamed finds functions in other modules", "[unnamed]")
{
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import f;\nproc main() { f(true); .(true); }"},
        {"a.cz", "export proc f(x: bool) {}\nexport proc g(x: bool) {}\nproc h(x: bool) {}"}
    }).errors,
    {
        "main.cz:2:24 The function to call isn't decided",
        "a.cz:1:13 note: could be f(true), declared as: proc f(x: bool)",
        "a.cz:2:13 note: could be g(true) if it is imported from 'a', declared as: proc g(x: bool)"
    }));
}


TEST_CASE("unnamed calls in a func suggest what to change to call a impure proc", "[unnamed]")
{
    const auto files = Files
    {
        {"main.cz",
            "[cpp(code: \"\")] proc p();\n"
            "proc a(x: string) { p(); } proc b(x: string) {}\n"
            "func first() { .(\"\"); }\n"
            "proc second() { first(); }\n"
            "func third() { second(); }\n"
            "func other() {}\n"
            "proc main() { third(); }"
        }
    };
    // everything that leads to the call needs to change, if it is a func
    CHECK(StringEq(check_files(files).errors,
    {
        "main.cz:3:16 The function to call isn't decided",
        "main.cz:2:33 note: could be b(\"\"), declared as: proc b(x: string)",
        "main.cz:2:6 note: could be a(\"\") if 'first', 'third' are changed to procs, declared as: proc a(x: string)"
    }));

    auto options = cz::SuggestionOptions{};
    options.impure = false;
    CHECK(StringEq(check_files(files, options).errors,
    {
        "main.cz:3:16 The function to call isn't decided",
        "main.cz:2:33 note: could be b(\"\"), declared as: proc b(x: string)"
    }));

    // a proc can call it without changes, and functions in other modules can be affected
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import f; func main() { f(); }"},
        {"a.cz", "[cpp(code: \"\")] proc p(x: bool);\nexport func f() { .f(true); }\nproc g() { .g(true); }"}
    }).errors,
    {
        "a.cz:2:19 The function for '.f' isn't decided",
        "a.cz:1:22 note: could be p(true) if 'f', 'main' in 'main' are changed to procs, declared as: proc p(x: bool)",
        "a.cz:3:12 The function for '.g' isn't decided",
        "a.cz:1:22 note: could be p(true), declared as: proc p(x: bool)"
    }));
}


TEST_CASE("unnamed finds functions in files that aren't imported", "[unnamed]")
{
    const auto files = Files
    {
        {"main.cz", "from s import S; func main() { .(S{}); }"},
        {"s.cz", "export struct S {}"},
        {"other.cz", "from s import S;\nexport func f(x: S) {}\nfunc hidden(x: S) {}\nexport func main(x: S) {}"},
        {"std/x.cz", "from y import make; from s import S;\nexport func g(x: S) {}"},
        {"std/lib.cz", "[cpp(code: \"\")] export proc h(x: bool, y: string);"},

        // files with errors are ignored, and so are files that would create a cycle
        {"syntax_error.cz", "from s import S; export func a(x: S) {} let"},
        {"type_error.cz", "from s import S; export func b(x: S) { y(); }"},
        {"import_error.cz", "from type_error import b; from s import S; export func c(x: S) { b(x); }"},
        {"cycle.cz", "from main import main; from s import S; export func d(x: S) {}"},
        {"not a name.cz", "from s import S; export func e(x: S) {}"}
    };
    CHECK(StringEq(check_files(files).errors,
    {
        "main.cz:1:32 The function to call isn't decided",
        "not a name.cz:1:30 note: could be e(S{}) if it is imported from \"./not a name\", declared as: func e(x: S)",
        "other.cz:2:13 note: could be f(S{}) if it is imported from 'other', declared as: func f(x: S)"
    }));

    auto options = cz::SuggestionOptions{};
    options.not_imported = false;
    CHECK(StringEq(check_files(files, options).errors,
    {
        "main.cz:1:32 The function to call isn't decided",
        "main.cz:1:32 note: no function matches, it could be declared as: proc new_function(arg1: S)"
    }));

    // both a import and a change is needed
    CHECK(StringEq(check_errors("func main() { .(\"\"); }"),
    {
        "main.cz:1:15 The function to call isn't decided",
        "std/io.cz:1:50 note: could be print(\"\") if it is imported from 'io' and 'main' is changed to a proc, declared as: proc print(message: string)"
    }));

    // a file that already is used can also create a cycle
    CHECK(StringEq(check_files
    ({
        {"main.cz", "from a import f; export func g(x: bool) {} func main() { f(); }"},
        {"a.cz", "export func f() { .(true); }"}
    }).errors,
    {
        "a.cz:1:19 The function to call isn't decided",
        "a.cz:1:19 note: no function matches, it could be declared as: proc new_function(arg1: bool)"
    }));
}


TEST_CASE("unnamed can search in sub folders", "[unnamed]")
{
    const auto files = Files
    {
        {"main.cz", "func main() { let a: bool = .(\"\"); }"},
        {"near.cz", "export func n(x: string): bool { return true; }"},
        {"sub/one.cz", "export func f(x: string): bool { return true; } func hidden(x: string): bool { return true; }"},
        {"sub/deep/two.cz", "from three import t; export func g(x: string): bool { return t(); }"},
        {"sub/deep/three.cz", "export func t(): bool { return true; }"},
        {"std/more/four.cz", "export func h(x: string): bool { return true; }"},

        // files in different folders can have the same name, and errors are ignored
        {"sub/near.cz", "export func i(x: string): bool { return true; }"},
        {"sub/error.cz", "export func j(x: string): bool { return 1; }"}
    };
    const auto near = std::string{"near.cz:1:13 note: could be n(\"\") if it is imported from 'near', declared as: func n(x: string): bool"};

    // off by default
    CHECK(StringEq(check_files(files).errors, {"main.cz:1:29 The function to call isn't decided", near}));

    auto options = cz::SuggestionOptions{};
    options.sub_folders = true;
    CHECK(StringEq(check_files(files, options).errors,
    {
        "main.cz:1:29 The function to call isn't decided",
        near,
        "std/more/four.cz:1:13 note: could be h(\"\") if it is imported from 'more/four', declared as: func h(x: string): bool",
        "sub/deep/two.cz:1:34 note: could be g(\"\") if it is imported from 'sub/deep/two', declared as: func g(x: string): bool",
        "sub/near.cz:1:13 note: could be i(\"\") if it is imported from 'sub/near', declared as: func i(x: string): bool",
        "sub/one.cz:1:13 note: could be f(\"\") if it is imported from 'sub/one', declared as: func f(x: string): bool"
    }));

    // functions that need to be imported aren't wanted
    options.not_imported = false;
    CHECK(StringEq(check_files(files, options).errors,
    {
        "main.cz:1:29 The function to call isn't decided",
        "main.cz:1:29 note: no function matches, it could be declared as: func new_function(arg1: string): bool"
    }));
}


TEST_CASE("unnamed uses the next step in the pipeline", "[unnamed]")
{
    const std::string functions = "func a(x: int): bool { return true; } func b(x: int): string { return \"\"; } proc eat(x: string) {}\n";
    const auto check_pipeline = [&functions](const std::string& body, bool narrow)
    {
        auto options = cz::SuggestionOptions{};
        options.narrow_pipelines = narrow;
        auto errors = check_files({{"main.cz", functions + "proc main() {\n" + body + "\n}"}}, options).errors;
        REQUIRE(errors.empty() == false);
        errors.erase(errors.begin());
        return errors;
    };
    const auto suggest = [](const std::string& argument, bool with_a)
    {
        auto ret = Errors{"main.cz:1:44 note: could be b(" + argument + "), declared as: func b(x: i64): string"};
        if(with_a)
        {
            ret.insert(ret.begin(), "main.cz:1:6 note: could be a(" + argument + "), declared as: func a(x: i64): bool");
        }
        return ret;
    };

    CHECK(StringEq(check_pipeline("1 |> .($) |> eat;", true), suggest("$", false)));
    CHECK(StringEq(check_pipeline("1 |> .($) |> eat;", false), suggest("$", true)));
    CHECK(StringEq(check_pipeline("(1 |> .($)) |> ($) |> eat($);", true), suggest("$", false)));
    CHECK(StringEq(check_pipeline(".(1) |> $ + \"\" |> eat;", true), suggest("1", false)));
    CHECK(StringEq(check_pipeline(".(1) |> \"\" + $ |> eat;", true), suggest("1", false)));

    // unknown if the next step also is unnamed
    CHECK(StringEq(check_pipeline("let c = .(1) |> $;", true), suggest("1", true)));

    // all uses of the value needs to match
    CHECK(StringEq(check_pipeline(".(1) |> !$ |> .x($, $);", true).front(), "main.cz:1:6 note: could be a(1), declared as: func a(x: i64): bool"));
    CHECK(StringEq(check_pipeline(".(1) |> (!$) == ($ == \"\") |> .x($, $, $);", true).front(),
        "main.cz:3:1 note: no function matches, and the calls are too different to use the same function"));

    // this isn't a pipeline
    CHECK(StringEq(check_pipeline("let c = .(1) + \"\";", false), suggest("1", false)));
}


TEST_CASE("unnamed limits the number of suggestions", "[unnamed]")
{
    const auto errors = check_unnamed("proc a() {} proc b() {} proc c() {} proc d() {} proc e() {} proc f() {}", ".();");
    REQUIRE(errors.size() == 7);
    CHECK(errors[6] == "main.cz:3:1 note: there is 1 more function that matches");
}


TEST_CASE("unnamed calls don't cause other errors", "[unnamed]")
{
    // pipelines work, and so does using the result
    CHECK(StringEq(check_unnamed("func f(a: int): string { return \"\"; }", "let a = 1 |> .f($); let b = a + 1; if(a) {} a.b.c |> .f;"),
    {
        "main.cz:3:56 Expected '(' after the name but found ';'"
    }));
    CHECK(StringEq(check_unnamed("func f(a: int): string { return \"\"; }", "let a = 1 |> .f($); let b = a + 1; if(a) {}"),
    {
        "main.cz:3:14 The function for '.f' isn't decided",
        "main.cz:1:6 note: could be f($), declared as: func f(a: i64): string"
    }));

    // unknown variables match everything
    CHECK(StringEq(check_unnamed("proc f(a: int) {}", ".(x);"),
    {
        "main.cz:3:3 There is no variable named 'x'",
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:6 note: could be f(x), declared as: proc f(a: i64)"
    }));
    CHECK(StringEq(check_unnamed("", "const a = .();"),
    {
        "main.cz:3:11 A const can't call functions",
        "main.cz:3:11 The function to call isn't decided",
        "main.cz:3:11 note: no function matches, it could be declared as: func new_function(): ?"
    }));
}


TEST_CASE("unnamed calls and anonymous structs", "[unnamed]")
{
    const std::string f = "func f(a: int): struct { x: int; } { return {x: a}; }";
    CHECK(StringEq(check_unnamed(f, "let a = .(1).x;"),
    {
        "main.cz:3:9 The function to call isn't decided",
        "main.cz:1:6 note: could be f(1), declared as: func f(a: i64): struct { x: i64; }"
    }));

    // a new function can't use the type
    CHECK(StringEq(check_unnamed(f, "var a = f(1); a = .(a);"),
    {
        "main.cz:3:19 The function to call isn't decided",
        "main.cz:3:19 note: no function matches, it could be declared as: func new_function(a: ?): #auto"
    }));

    // the same for structs in functions
    CHECK(StringEq(check_unnamed("", "struct A {} var a = A{}; a = .(a);"),
    {
        "main.cz:3:30 The function to call isn't decided",
        "main.cz:3:30 note: no function matches, it could be declared as: func new_function(a: ?): #auto"
    }));

    CHECK(StringEq(check_unnamed("", "enum union U { A {} } var u: U = U.A{}; u = .(u, U.A{});"),
    {
        "main.cz:3:45 The function to call isn't decided",
        "main.cz:3:45 note: no function matches, it could be declared as: func new_function(u: ?, _ arg2: ?): #auto"
    }));

    // the struct in a parameter is shown
    CHECK(StringEq(check_unnamed("proc f(a: int, b: struct { x: int; }) {}", ".(1);"),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:6 note: could be f(1, b: <b: struct { x: i64; }>), declared as: proc f(a: i64, b: struct { x: i64; })"
    }));
}


TEST_CASE("unnamed finds functions in structs", "[unnamed]")
{
    const auto out = check_files({{"main.cz",
        "struct A { proc mut grow(by: string) {} func size(): bool { return true; } }\n"
        "func main() { var a = A{}; .(mut a, \"\"); let b: bool = .(a); }"}});
    CHECK(StringEq(out.errors,
    {
        "main.cz:2:28 The function to call isn't decided",
        "main.cz:1:21 note: could be a.grow(\"\"), declared in A as: proc mut grow(by: string)",
        "main.cz:2:56 The function to call isn't decided",
        "main.cz:1:46 note: could be a.size(), declared in A as: func size(): bool"
    }));
}


TEST_CASE("unnamed calls with argument names", "[unnamed]")
{
    // only functions with the same names, the order can still be wrong
    CHECK(StringEq(check_unnamed("proc a(x: int, y: int) {} proc b(from x: int, _ y: int) {} proc c(x: int, from y: int) {}", ".(1, from: 2);"),
    {
        "main.cz:3:1 The function to call isn't decided",
        "main.cz:1:65 note: could be c(1, from: 2), declared as: proc c(x: i64, from y: i64)",
        "main.cz:1:32 note: could be b(from: 2, 1), declared as: proc b(from x: i64, _ y: i64)"
    }));

    CHECK(StringEq(check_unnamed("", "let age = 1; .move(a: age, from: 1, to: 2, 3);"),
    {
        "main.cz:3:14 The function for '.move' isn't decided",
        "main.cz:3:14 note: no function matches, it could be declared as: proc move(a age: i64, from arg2: i64, to: i64, _ arg4: i64)"
    }));
}


TEST_CASE("unnamed calls with the same name", "[unnamed]")
{
    // the argument names are a part of what function it is
    CHECK(StringEq(check_unnamed("", ".f(to: 1); .f(by: true); .f(to: 2);"),
    {
        "main.cz:3:1 The function for '.f' isn't decided",
        "main.cz:3:26 note: also used here",
        "main.cz:3:1 note: no function matches, it could be declared as: proc f(to to: i64)",
        "main.cz:3:12 The function for '.f' isn't decided",
        "main.cz:3:12 note: no function matches, it could be declared as: proc f(by by: bool)"
    }));
}


TEST_CASE("unnamed finds static functions", "[unnamed]")
{
    CHECK(StringEq(check_unnamed("struct A { static func f(a: bool, b: int): A { return A{}; } }", "let a: A = .(true, 2);"),
    {
        "main.cz:3:12 The function to call isn't decided",
        "main.cz:1:24 note: could be A.f(true, b: 2), declared in A as: static func f(a: bool, b: i64): A"
    }));

    // the struct needs to be imported
    const auto other = check_files
    ({
        {"main.cz", "from other import make; func main() { let a = make(); let b = .(a, true); }"},
        {"other.cz", "export struct A { static func f(a: A, b: bool): int { return 1; } } struct B { static func f(a: A, b: bool): int { return 1; } } export func make(): A { return A{}; }"}
    });
    CHECK(StringEq(other.errors,
    {
        "main.cz:1:63 The function to call isn't decided",
        "other.cz:1:31 note: could be A.f(a, b: true) if A is imported from 'other', declared in A as: static func f(a: A, b: bool): i64"
    }));
}
