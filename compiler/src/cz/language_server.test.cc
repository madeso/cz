#include "catch2/catch_test_macros.hpp"
#include "catchy/stringeq.h"

#include <algorithm>

#include <fmt/format.h>

#include "cz/completion.h"
#include "cz/file.h"
#include "cz/language_server.h"
#include "cz/refactor.h"


using namespace cz;
using catchy::StringEq;


namespace
{


using Files = std::map<std::string, std::string>;

const std::string folder = "C:/test/";


/// Files that only are in memory, the standard library is the real one. A | in a file is where the cursor is and is removed, and with two of them the
/// code between them is selected.
struct TestWorkspace
{
    Workspace workspace;
    std::string file;
    std::vector<std::size_t> cursors;

    explicit TestWorkspace(Files files)
    {
        for(auto& [name, source]: files)
        {
            for(auto at = source.find('|'); at != std::string::npos; at = source.find('|', at))
            {
                // these are operators
                const auto is_operator = at + 1 < source.size() && (source[at + 1] == '>' || source[at + 1] == '|');
                if(is_operator) { at += 2; continue; }
                source.erase(at, 1);
                file = folder + name;
                cursors.emplace_back(at);
            }
        }
        if(cursors.empty()) { cursors.emplace_back(0); }
        const auto shared = std::make_shared<Files>(std::move(files));
        workspace.std_dir = CZ_STD_DIR;
        workspace.folders = {folder};
        workspace.read_saved = [shared](const std::filesystem::path& path) -> std::optional<std::string>
        {
            const auto name = path.generic_string();
            if(name.starts_with(folder) == false) { return read_file(path); }
            const auto found = shared->find(name.substr(folder.size()));
            return found != shared->end() ? std::optional{found->second} : std::nullopt;
        };
        workspace.list_files = [shared](const std::filesystem::path& path, bool include_sub_folders)
        {
            if((path.generic_string() + "/").starts_with(folder) == false) { return list_cz_files(path, include_sub_folders); }
            std::vector<std::filesystem::path> ret;
            for(const auto& [name, source]: *shared)
            {
                const auto file_path = std::filesystem::path{folder + name};
                const auto is_included = include_sub_folders ? file_path.generic_string().starts_with(path.generic_string()) : normalize_path(file_path.parent_path()) + "/" == normalize_path(path) + (path.generic_string().ends_with('/') ? "" : "/");
                if(is_included && file_path.extension() == ".cz") { ret.emplace_back(file_path); }
            }
            return ret;
        };
    }

    /// `file:line:column text` for the names, without the folder
    std::string
    describe(const Place& place) const
    {
        const auto position = position_from_offset(workspace.read(place.file).value_or(""), place.offset);
        const auto name = std::filesystem::path{place.file}.filename().string();
        return fmt::format("{}:{}:{}", name, position.line + 1, position.character + 1);
    }

    std::vector<std::string>
    describe(const std::set<Place>& places) const
    {
        std::vector<std::string> ret;
        for(const auto& x: places) { ret.emplace_back(describe(x)); }
        return ret;
    }

    std::vector<std::string>
    apply(const std::vector<TextEdit>& edits) const
    {
        std::map<std::string, std::string> changed;
        for(const auto& x: edits) { changed[x.where.file] = apply_edits(x.where.file, *workspace.read(x.where.file), edits); }
        std::vector<std::string> ret;
        for(const auto& [name, source]: changed) { ret.emplace_back(changed.size() == 1 ? source : name.substr(folder.size()) + ": " + source); }
        return ret;
    }
};


/// Everything that isn't a keyword, a built in type or from the standard library
std::vector<std::string>
complete(const std::string& source, const Files& others = {})
{
    auto files = others;
    files.insert({"main.cz", source});
    auto test = TestWorkspace{files};
    std::vector<std::string> ret;
    for(const auto& x: complete(&test.workspace, test.file, test.cursors[0]).items)
    {
        const auto is_standard = x.from_module.empty() == false && x.from_module.starts_with('"') == false && files.contains(x.from_module + ".cz") == false;
        const auto is_builtin = x.kind == CompletionKind::keyword || (x.kind == CompletionKind::type && x.name_kind.has_value() == false);
        if(is_standard || is_builtin) { continue; }
        ret.emplace_back(x.text + (x.from_module.empty() ? "" : " from " + x.from_module));
    }
    std::sort(ret.begin(), ret.end());
    return ret;
}


bool
has_completion(const std::string& source, const std::string& label)
{
    auto test = TestWorkspace{{{"main.cz", source}}};
    const auto items = complete(&test.workspace, test.file, test.cursors[0]).items;
    return std::any_of(items.begin(), items.end(), [&label](const Completion& x) { return x.label == label; });
}


std::vector<std::string>
rename(const Files& files, const std::string& name)
{
    auto test = TestWorkspace{files};
    const auto result = test.workspace.rename(test.file, test.cursors[0], name);
    if(const auto* error = std::get_if<std::string>(&result)) { return {"error: " + *error}; }
    return test.apply(std::get<std::vector<TextEdit>>(result));
}


std::vector<std::string>
find_titles(const std::string& source, const Files& others = {})
{
    auto files = others;
    files.insert({"main.cz", source});
    auto test = TestWorkspace{files};
    std::vector<std::string> ret;
    for(const auto& x: find_actions(&test.workspace, test.file, {test.cursors.front(), test.cursors.back()})) { ret.emplace_back(x.title); }
    return ret;
}


/// The files that are changed by a action
std::vector<std::string>
run_action(const std::string& source, const std::string& title, const Files& others = {})
{
    auto files = others;
    files.insert({"main.cz", source});
    auto test = TestWorkspace{files};
    for(const auto& x: find_actions(&test.workspace, test.file, {test.cursors.front(), test.cursors.back()}))
    {
        if(x.title == title) { return test.apply(x.edits); }
    }
    return {"there is no such action"};
}


std::vector<std::string>
hover(const std::string& source)
{
    auto test = TestWorkspace{{{"main.cz", source}}};
    const auto found = find_hover(*test.workspace.find(test.file), test.cursors[0]);
    return {found ? found->text : "nothing"};
}


std::vector<std::string>
signature(const std::string& source)
{
    auto test = TestWorkspace{{{"main.cz", source}}};
    const auto found = find_signatures(&test.workspace, test.file, test.cursors[0]);
    if(found.has_value() == false) { return {"nothing"}; }
    std::vector<std::string> ret;
    for(std::size_t index = 0; index < found->signatures.size(); index += 1)
    {
        const auto& x = found->signatures[index];
        auto parameter = std::string{"-"};
        if(found->active_parameter < x.parameters.size())
        {
            const auto& range = x.parameters[found->active_parameter].range;
            parameter = x.label.substr(range.start, range.end - range.start);
        }
        ret.emplace_back(fmt::format("{}{} [{}]", index == found->active_signature ? "> " : "", x.label, parameter));
    }
    return ret;
}


/// Sends messages in the same way as a editor
struct TestEditor
{
    LanguageServer server;
    std::size_t next_id = 1;

    explicit TestEditor(const Files& files, bool has_rename_command = false)
        : server(CZ_STD_DIR, TestWorkspace{files}.workspace.read_saved, TestWorkspace{files}.workspace.list_files)
    {
        ask("initialize", Json::object
        ({
            {"workspaceFolders", Json::array({Json::object({{"uri", "file:///c%3A/test"}})})},
            {"initializationOptions", Json::object({{"hasRenameCommand", has_rename_command}})}
        }));
    }

    void
    tell(const std::string& method, Json parameters)
    {
        CHECK(server.handle(Json::object({{"jsonrpc", "2.0"}, {"method", method}, {"params", std::move(parameters)}})).empty());
    }

    Json
    ask(const std::string& method, Json parameters)
    {
        const auto answers = server.handle(Json::object({{"jsonrpc", "2.0"}, {"id", next_id}, {"method", method}, {"params", std::move(parameters)}}));
        REQUIRE(answers.size() == 1);
        CHECK(answers[0]["id"].as_size() == next_id);
        next_id += 1;
        return answers[0]["error"].is_null() ? answers[0]["result"] : answers[0]["error"]["message"];
    }

    void
    open(const std::string& source)
    {
        tell("textDocument/didOpen", Json::object({{"textDocument", Json::object({{"uri", "file:///c%3A/test/main.cz"}, {"text", source}})}}));
    }

    std::string
    ask_at(const std::string& method, std::size_t line, std::size_t character)
    {
        return ask("textDocument/" + method, Json::object
        ({
            {"textDocument", Json::object({{"uri", "file:///c%3A/test/main.cz"}})},
            {"position", Json::object({{"line", line}, {"character", character}})}
        })).to_string();
    }
};


const std::string shapes = "export struct Point { x: int; y: int; }\nexport func area(p: Point): int { return p.x * p.y; }\nfunc hidden(): int { return 1; }\n";


}


TEST_CASE("language server positions", "[language_server]")
{
    // the characters are one, two, three and four bytes, and the last one is two characters in utf-16
    const std::string source = "a\xc3\xa5\xe2\x82\xac\xf0\x9f\x98\x80z\r\nb";
    const auto check_position = [&source](std::size_t offset, const Position& position)
    {
        CHECK(position_from_offset(source, offset) == position);
        CHECK(offset_from_position(source, position) == offset);
    };
    check_position(0, {0, 0});
    check_position(1, {0, 1});
    check_position(3, {0, 2});
    check_position(6, {0, 3});
    check_position(10, {0, 5});
    check_position(11, {0, 6});
    check_position(13, {1, 0});
    check_position(14, {1, 1});
    CHECK(offset_from_position(source, {0, 100}) == 11);
    CHECK(offset_from_position(source, {5, 0}) == 14);
}


TEST_CASE("language server uris", "[language_server]")
{
    CHECK(file_from_uri("file:///c%3A/my%20folder/a.cz") == "C:/my folder/a.cz");
    CHECK(uri_from_file("C:/my folder/a.cz") == "file:///c%3A/my%20folder/a.cz");
    CHECK(uri_from_file("/home/a.cz") == "file:///home/a.cz");
    CHECK(uri_from_file("//server/a.cz") == "file://server/a.cz");
    CHECK(file_from_uri("untitled:Untitled-1") == std::nullopt);
}


TEST_CASE("language server completes names", "[language_server]")
{
    const std::string start = "struct Cat { name: string; age: int; func is_old(): bool { return this.age > 10; } static func make(): Cat { return Cat{name: \"\", age: 1}; } }\n";
    CHECK(StringEq(complete(start + "func main() { let cat = Cat.make(); let x = |; }"), {"Cat", "cat", "main()"}));
    CHECK(StringEq(complete(start + "func main() { let cat = Cat.make(); let x = cat.|; }"), {"age", "is_old()", "name"}));
    CHECK(StringEq(complete(start + "func main() { let cat = Cat.make(); cat.|\n}"), {"age", "is_old()", "name"}));
    CHECK(StringEq(complete(start + "func main() { let cat = Cat.make(); if(cat.| }"), {"age", "is_old()", "name"}));
    CHECK(StringEq(complete(start + "func main() { let x = Cat.|; }"), {"make()"}));
    CHECK(StringEq(complete(start + "func main() { let x = Cat{name: \"\", |}; }"), {"age: "}));
    CHECK(StringEq(complete(start + "func main() { let x = Cat{|"), {"age: ", "name: "}));
    CHECK(StringEq(complete(start + "func f(cat: Cat): int { return cat.age; } func main() { f({name: \"\", |}); }"), {"age: "}));
    CHECK(StringEq(complete(start + "func f(cat: Cat): int { return cat.age; } func main() { f({|"), {"age: ", "name: "}));
    CHECK(StringEq(complete(start + "func f(cat: Cat): int { return cat.age; } func main() { let x = 1 + f(Cat{age: 1, |\n    let y = 2;\n}"), {"name: "}));
    CHECK(StringEq(complete(start + "struct Home { cat: Cat; } func f(home: Home): int { return home.cat.age; } func main() { f({cat: {|"), {"age: ", "name: "}));
    CHECK(StringEq(complete(start + "func test(a: |) {}"), {"Cat"}));
    CHECK(StringEq(complete(start + "func test<T>(a: T): | {}"), {"Cat", "T"}));
    CHECK(StringEq(complete("func test(a: int, to b: int): int { return a + b; } func main() { let x = test(1, |); }"), {"main()", "test(${1:a}, to: ${2:b})", "to: "}));
}


TEST_CASE("language server completes enums and unions", "[language_server]")
{
    const std::string start = "enum Color { Red, Green } enum union Shape { Dot {}, Box { size: int } }\n";
    CHECK(StringEq(complete(start + "func f(c: Color): bool { return c == .|; }"), {"Green", "Red"}));
    CHECK(StringEq(complete(start + "func f(c: Color): int { switch(c) { case |: return 1; } }"), {"Green", "Red"}));
    CHECK(StringEq(complete(start + "func f(s: Shape): int { switch(s) { case |: return 1; } }"), {"Box", "Dot"}));
    CHECK(StringEq(complete(start + "func f(): Color { return Color.|; }"), {"Green", "Red"}));
    CHECK(StringEq(complete(start + "func f(s: Shape): int { switch(s) { case Box: return s.|; case Dot: return 1; } }"), {"size"}));
}


TEST_CASE("language server completes in generic code", "[language_server]")
{
    const std::string start = "trait Named { func name(): string; }\n";
    CHECK(StringEq(complete(start + "func f<T: Named>(value: T): string { return value.|; }"), {"name()"}));
    CHECK(StringEq(complete(start + "func f<T: | >(value: T) {}"), {"Named"}));
    CHECK(StringEq(complete("from array import Array; from sequence import sequence, map; func main() { let a = Array [1] |> sequence |> map(with: [](x) => x + |); }"), {"Array", "main()", "map(${1:source}, ${2:change})", "sequence(${1:values})", "x"}));
}


TEST_CASE("language server completes imports", "[language_server]")
{
    CHECK(StringEq(complete("from shapes import |;", {{"shapes.cz", shapes}}), {"Point", "area"}));
    CHECK(StringEq(complete("from shapes import area, |", {{"shapes.cz", shapes}}), {"Point"}));
    CHECK(StringEq(complete("func main() { let x = are|; }", {{"shapes.cz", shapes}}), {"Point from shapes", "area(${1:p}) from shapes", "main()"}));
    CHECK(has_completion("from | import a;", "array"));

    // in folders
    const Files folders = {{"a/shapes.cz", shapes}, {"b-c/colors.cz", "export const red = 1;"}};
    CHECK(StringEq(complete("from a/shapes import area, |", folders), {"Point"}));
    CHECK(StringEq(complete("from \"./b-c/colors.cz\" import |", folders), {"red"}));
    CHECK(StringEq(complete("from \"./b-c/colors\" import |", folders), {"red"}));
    CHECK(StringEq(complete("func main() { let x = re|; }", folders), {"Point from a/shapes", "area(${1:p}) from a/shapes", "main()", "red from \"./b-c/colors\""}));
    CHECK(StringEq(complete("from a/| import area;", folders), {"shapes"}));
}


TEST_CASE("language server completes keywords", "[language_server]")
{
    CHECK(has_completion("|", "func"));
    CHECK(has_completion("func a() {} |", "struct"));
    CHECK(has_completion("struct A { | }", "static"));
    CHECK(has_completion("func main() { | }", "while"));
    CHECK(has_completion("func main() { let x = |; }", "while") == false);
    CHECK(has_completion("func main() { #| }", "#assert"));
    CHECK(has_completion("#doc { A. #| } func main() {}", "#param"));
    CHECK(has_completion("func main() { let x: | = 1; }", "i32"));
}


TEST_CASE("language server completes nothing in text", "[language_server]")
{
    CHECK(StringEq(complete("func main() { let x = \"a|\"; }"), {}));
    CHECK(StringEq(complete("func main() { // a|\n }"), {}));
    CHECK(StringEq(complete("func main() { /* a| */ }"), {}));
    CHECK(StringEq(complete("#doc { a| } func main() { }"), {}));
    CHECK(StringEq(complete("func main() { let x = 12|; }"), {}));
    CHECK(StringEq(complete("func main() { let x| = 1; }"), {}));
}


TEST_CASE("language server signatures", "[language_server]")
{
    const std::string start = "#doc { Adds. #param a the first } func add(a: int, to b: int): int { return a + b; } func add(a: int, times b: int): int { return a * b; }\n";
    CHECK(StringEq(signature(start + "func main() { let x = add(|"), {"> add(a: int, to b: int): int [a: int]", "add(a: int, times b: int): int [a: int]"}));
    CHECK(StringEq(signature(start + "func main() { let x = add(1, |); }"), {"> add(a: int, to b: int): int [to b: int]", "add(a: int, times b: int): int [times b: int]"}));
    CHECK(StringEq(signature(start + "func main() { let x = add(add(1, to: 2), |); }"), {"> add(a: int, to b: int): int [to b: int]", "add(a: int, times b: int): int [times b: int]"}));
    CHECK(StringEq(signature(start + "func main() { let x = 1 |> add(|); }"), {"> add(a: int, to b: int): int [to b: int]", "add(a: int, times b: int): int [times b: int]"}));
    CHECK(StringEq(signature(start + "func main() { let x = add(1, to: 2)|; }"), {"nothing"}));
    CHECK(StringEq(signature("struct A { proc mut set(x: int) {} } func main() { var a = A{}; a.set(|"), {"> set(x: int) [x: int]"}));
}


TEST_CASE("language server hover", "[language_server]")
{
    const std::string start = "#doc { Adds one. } func add(a: int): int { return a + 1; }\n";
    CHECK(StringEq(hover(start + "func main() { let x = a|dd(1); }"), {"```cz\nfunc add(a: int): int\n```\n\nAdds one."}));
    CHECK(StringEq(hover(start + "func main() { let x| = add(1); }"), {"```cz\nlet x: i64\n```"}));
    CHECK(StringEq(hover("struct A { let size: int; } func f(a: A): int { return a.si|ze; }"), {"```cz\n// in A\nlet size: int\n```"}));
    CHECK(StringEq(hover("func main() { let x = 1|; }"), {"nothing"}));
}


TEST_CASE("language server finds declarations and uses", "[language_server]")
{
    const auto find = [](const Files& files)
    {
        auto test = TestWorkspace{files};
        const auto graph = test.workspace.find_graph();
        const auto* token = test.workspace.find(test.file)->main().find_name(test.cursors[0]);
        const auto declared = graph.find_declarations({test.file, token->offset.start});
        auto ret = test.describe(declared);
        for(const auto& x: test.describe(graph.find_uses(declared))) { ret.emplace_back("used " + x); }
        return ret;
    };
    const Files files = {{"shapes.cz", shapes}, {"other.cz", "from shapes import area, Point; export func f(): int { return area(Point{x: 1, y: 2}); }"}};
    auto with_main = files;
    with_main.insert({"main.cz", "from shapes import area, Point;\nfunc main() { let p = Point{x: 1, y: 2}; let a = ar|ea(p); }"});
    CHECK(StringEq(find(with_main), {"shapes.cz:2:13", "used main.cz:1:20", "used main.cz:2:50", "used other.cz:1:20", "used other.cz:1:63"}));
    with_main.insert_or_assign("main.cz", "from shapes import Point;\nfunc main() { let p = Point{x: 1, y: 2}; let a = p.x|; }");
    CHECK(StringEq(find(with_main), {"shapes.cz:1:23", "used main.cz:2:29", "used main.cz:2:52", "used other.cz:1:74", "used shapes.cz:2:44"}));
}


TEST_CASE("language server rename", "[language_server]")
{
    const Files files = {{"shapes.cz", shapes}, {"main.cz", "from shapes import area, Point;\nfunc main() { let p = Point{x: 1, y: 2}; let a = ar|ea(p); }"}};
    CHECK(StringEq(rename(files, "find_area"), {"main.cz: from shapes import find_area, Point;\nfunc main() { let p = Point{x: 1, y: 2}; let a = find_area(p); }", "shapes.cz: export struct Point { x: int; y: int; }\nexport func find_area(p: Point): int { return p.x * p.y; }\nfunc hidden(): int { return 1; }\n"}));
    CHECK(StringEq(rename(files, "Point"), {"error: 'Point' can't be used here: 'Point' is already declared"}));
    CHECK(StringEq(rename(files, "if"), {"error: 'if' can't be used as a name"}));
    CHECK(StringEq(rename(files, "a b"), {"error: 'a b' can't be used as a name"}));

    CHECK(StringEq(rename({{"main.cz", "const a| = 1; struct S { x: int = a; } func main() { _ = S{}; }"}}, "b"), {"const b = 1; struct S { x: int = b; } func main() { _ = S{}; }"}));

    // a parameter is a argument name too
    CHECK(StringEq(rename({{"main.cz", "func f(a: int, b: int): int { return a + b; } func main() { let x = f(1, b|: 2); }"}}, "c"), {"func f(a: int, c: int): int { return a + c; } func main() { let x = f(1, c: 2); }"}));
    CHECK(StringEq(rename({{"main.cz", "func f(a: int, to b: int): int { return a + b|; } func main() { let x = f(1, to: 2); }"}}, "c"), {"func f(a: int, to c: int): int { return a + c; } func main() { let x = f(1, to: 2); }"}));
    CHECK(StringEq(rename({{"main.cz", "func main() { let a| = 1; let b = 2; let c = a + b; }"}}, "b"), {"error: 'b' can't be used here: There is already a variable named 'b'"}));
    CHECK(StringEq(rename({{"main.cz", "from array import Array; func main() { let a = Array [1]; let b = a.si|ze(); }"}}, "count"), {"error: 'size' is in the standard library, so it can't be changed"}));
    CHECK(StringEq(rename({{"main.cz", "trait Named { func name(): string; } struct A: Named { func na|me(): string { return \"\"; } } func f<T: Named>(x: T): string { return x.name(); }"}}, "title"), {"trait Named { func title(): string; } struct A: Named { func title(): string { return \"\"; } } func f<T: Named>(x: T): string { return x.title(); }"}));
    CHECK(StringEq(rename({{"main.cz", "func main() { let a| = 1; let b = f\"{a} a\"; let f = [a](x: int) => a + x; }"}}, "c"), {"func main() { let c = 1; let b = f\"{c} a\"; let f = [c](x: int) => c + x; }"}));
    CHECK(StringEq(rename({{"main.cz", "#define @twice(value: Expression<int>): Body { #emit { let a = #(value); } } func main() { @tw|ice(1); }"}}, "@two"), {"#define @two(value: Expression<int>): Body { #emit { let a = #(value); } } func main() { @two(1); }"}));
}


TEST_CASE("language server quick fixes", "[language_server]")
{
    CHECK(StringEq(run_action("func main() { let x = are|a(1); }", "Import 'area' from shapes", {{"shapes.cz", shapes}}), {"from shapes import area;\n\nfunc main() { let x = area(1); }"}));
    CHECK(StringEq(run_action("from shapes import Point;\n\nfunc f(p: Point): int { return are|a(p); }", "Import 'area' from shapes", {{"shapes.cz", shapes}}), {"from shapes import Point, area;\n\nfunc f(p: Point): int { return area(p); }"}));
    CHECK(StringEq(run_action("#doc #module { A. }\nproc main() { print|(\"\"); }", "Import 'print' from io"), {"#doc #module { A. }\n\nfrom io import print;\nproc main() { print(\"\"); }"}));
    CHECK(StringEq(run_action("from shapes import hidde|n; func main() { let x = hidden(); }", "Export 'hidden' from shapes", {{"shapes.cz", shapes}}), {"export struct Point { x: int; y: int; }\nexport func area(p: Point): int { return p.x * p.y; }\nexport func hidden(): int { return 1; }\n"}));
    CHECK(StringEq(run_action("from shapes import are|a, Point;\nfunc f(p: Point) {}", "Remove the import of 'area'", {{"shapes.cz", shapes}}), {"from shapes import Point;\nfunc f(p: Point) {}"}));
    CHECK(StringEq(run_action("from shapes import Point, are|a;\nfunc f(p: Point) {}", "Remove the import of 'area'", {{"shapes.cz", shapes}}), {"from shapes import Point;\nfunc f(p: Point) {}"}));
    CHECK(StringEq(run_action("from shapes import are|a;\nfunc main() {}", "Remove the import of 'area'", {{"shapes.cz", shapes}}), {"func main() {}"}));
    CHECK(StringEq(run_action("func main() { let x| = 1; }", "Mark 'x' with [unused]"), {"func main() { [unused] let x = 1; }"}));
    CHECK(StringEq(run_action("export func f(a: int, to b|: int): int { return a; }", "Mark 'b' with [unused]"), {"export func f(a: int, [unused] to b: int): int { return a; }"}));
    CHECK(StringEq(run_action("func f|() {} func main() {}", "Mark 'f' with [unused]"), {"[unused] func f() {} func main() {}"}));
    CHECK(StringEq(run_action("func main() { let x = 1; x| = 2; }", "Declare 'x' with var"), {"func main() { var x = 1; x = 2; }"}));
    CHECK(StringEq(run_action("proc f(mut a: int) { a = 1; } func main() { var x = 1; f(x|); }", "Add mut before the argument"), {"proc f(mut a: int) { a = 1; } func main() { var x = 1; f(mut x); }"}));
    CHECK(StringEq(run_action("func f(a: int, to b: int): int { return a + b; } func main() { let x = f(1, 2|); }", "Add 'to:' before the argument"), {"func f(a: int, to b: int): int { return a + b; } func main() { let x = f(1, to: 2); }"}));
    CHECK(StringEq(run_action("enum E { A, B, C }\nfunc f(e: E)\n{\n    sw|itch(e)\n    {\n    case A:\n        break;\n    }\n}", "Add the missing cases"), {"enum E { A, B, C }\nfunc f(e: E)\n{\n    switch(e)\n    {\n    case A:\n        break;\n    case B:\n        break;\n    case C:\n        break;\n    }\n}"}));
    CHECK(StringEq(run_action("struct A { x: int; s: string; b: bool = ...; c: int = 3; } func main() { let a = A|{x: 1}; }", "Add the missing fields"), {"struct A { x: int; s: string; b: bool = ...; c: int = 3; } func main() { let a = A{x: 1, s: \"\", b: false}; }"}));
    CHECK(StringEq(run_action("func twice(a: int): int { return a * 2; } func main() { let x: int = .|(1); }", "Use twice(1)"), {"func twice(a: int): int { return a * 2; } func main() { let x: int = twice(1); }"}));
    CHECK(StringEq(run_action("func main() { let x: int = .twi|ce(true); }", "Declare the function"), {"func main() { let x: int = twice(true); }\n\nfunc twice(arg1: bool): i64\n{\n    #assert false, \"not implemented\";\n}"}));
}


TEST_CASE("language server extracts variables", "[language_server]")
{
    CHECK(StringEq(run_action("func f(a: int): int\n{\n    return a * |(a + 1)|;\n}", "Extract to a variable"), {"func f(a: int): int\n{\n    let value = (a + 1);\n    return a * value;\n}"}));
    CHECK(StringEq(run_action("func g(): int { return 1; } func f() { |g()|; }", "Extract to a variable"), {"func g(): int { return 1; } func f() { let value = g(); }"}));
    // the type is needed when the struct has no name
    CHECK(StringEq(run_action("struct S { x: int; } func f(s: S): int { return s.x; } func g() { f(|{x: 1}|); }", "Extract to a variable"), {"struct S { x: int; } func f(s: S): int { return s.x; } func g() { let value: S = {x: 1};\nf(value); }"}));
    // it is evaluated more than once
    CHECK(StringEq(find_titles("func f() { var a = 1; while(|a < 10|) { a += 1; } }"), {"Extract to a function"}));
    // this isn't a value
    CHECK(StringEq(find_titles("func f(a: int): int { return a |* a|; }"), {}));
}


TEST_CASE("language server extracts functions", "[language_server]")
{
    CHECK(StringEq(run_action("func f(a: int): int\n{\n    return a * |(a + 1)|;\n}", "Extract to a function"), {"func f(a: int): int\n{\n    return a * new_function(a);\n}\n\nfunc new_function(a: i64): i64\n{\n    return (a + 1);\n}"}));
    CHECK(StringEq(run_action("func f(a: int): int\n{\n    var sum = a;\n    let more = 2;\n    |sum += more;\n    sum += 1;|\n    return sum;\n}", "Extract to a function"), {"func f(a: int): int\n{\n    var sum = a;\n    let more = 2;\n    new_function(mut sum, more: more);\n    return sum;\n}\n\nproc new_function(mut sum: i64, more: i64)\n{\n    sum += more;\n    sum += 1;\n}"}));
    CHECK(StringEq(run_action("func f(a: int): int\n{\n    |let x = a + 1;\n    let y = x * 2;|\n    return y;\n}", "Extract to a function"), {"func f(a: int): int\n{\n    let y = new_function(a);\n    return y;\n}\n\nfunc new_function(a: i64): i64\n{\n    let x = a + 1;\n    let y = x * 2;\n    return y;\n}"}));
    CHECK(StringEq(run_action("from io import print;\nproc main()\n{\n    let name = \"a\";\n    |print(name);|\n}", "Extract to a function"), {"from io import print;\nproc main()\n{\n    let name = \"a\";\n    new_function(name);\n}\n\nproc new_function(name: string)\n{\n    print(name);\n}"}));
    // it leaves the function, or needs to return two things
    CHECK(StringEq(find_titles("func f(a: int): int { |if(a > 1) return 1;| return 2; }"), {}));
    CHECK(StringEq(find_titles("func f(a: int): int { |let x = a; let y = a;| return x + y; }"), {}));
    CHECK(StringEq(find_titles("func f() { while(true) { |break;| } }"), {}));
}


TEST_CASE("language server inlines variables", "[language_server]")
{
    CHECK(StringEq(run_action("func f(a: int): int\n{\n    let x| = a + 1;\n    return x * x;\n}", "Inline 'x'"), {"func f(a: int): int\n{\n    return (a + 1) * (a + 1);\n}"}));
    CHECK(StringEq(run_action("func g(): int { return 1; } func f(): int { let x = g(); return x| * 2; }", "Inline 'x'"), {"func g(): int { return 1; } func f(): int {  return g() * 2; }"}));
    // it could be something else later
    CHECK(StringEq(find_titles("func f(): int { var a = 1; let x| = a; a = 2; return x + a; }"), {"Write the type"}));
    CHECK(StringEq(find_titles("func g(): int { return 1; } func f(): int { let x| = g(); return x * x; }"), {"Write the type"}));
    CHECK(StringEq(find_titles("func f(): int { var x| = 1; x = 2; return x; }"), {"Write the type"}));
}


TEST_CASE("language server rewrites", "[language_server]")
{
    CHECK(StringEq(run_action("func main() { let x| = 1.5; }", "Write the type"), {"func main() { let x: f32 = 1.5; }"}));
    CHECK(StringEq(run_action("struct A\n{\n    func f|(a: int, to b: int): int { return a + b; }\n}", "Add documentation"), {"struct A\n{\n    #doc\n    {\n        TODO\n\n        #param a TODO\n        #param b TODO\n        #return TODO\n    }\n    func f(a: int, to b: int): int { return a + b; }\n}"}));
    CHECK(StringEq(run_action
    (
        "#doc #module { A. }\nfrom shapes import area, Point;\nfrom io import print;\nfrom shapes export area;\n\nproc main() { |print(f\"{Point{x: 1, y: 2}.x}\"); }",
        "Organize imports", {{"shapes.cz", shapes}}
    ), {"#doc #module { A. }\nfrom io import print;\nfrom shapes import Point;\nfrom shapes export area;\n\nproc main() { print(f\"{Point{x: 1, y: 2}.x}\"); }"}));
}


TEST_CASE("language server messages", "[language_server]")
{
    auto editor = TestEditor{{{"shapes.cz", shapes}}};
    editor.open("from shapes import area, Point;\nfunc main()\n{\n    let p = Point{x: 1, y: 2};\n    let size = area(p);\n}\n");
    CHECK(StringEq(editor.ask_at("definition", 4, 16), R"([{"uri":"file:///c%3A/test/shapes.cz","range":{"start":{"line":1,"character":12},"end":{"line":1,"character":16}}}])"));
    CHECK(StringEq(editor.ask_at("definition", 0, 7), R"({"uri":"file:///c%3A/test/shapes.cz","range":{"start":{"line":0,"character":0},"end":{"line":0,"character":6}}})"));
    CHECK(StringEq(editor.ask_at("typeDefinition", 4, 20), R"([{"uri":"file:///c%3A/test/shapes.cz","range":{"start":{"line":0,"character":14},"end":{"line":0,"character":19}}}])"));
    CHECK(StringEq(editor.ask_at("documentHighlight", 3, 8), R"([{"range":{"start":{"line":3,"character":8},"end":{"line":3,"character":9}},"kind":1},{"range":{"start":{"line":4,"character":20},"end":{"line":4,"character":21}},"kind":1}])"));
    CHECK(StringEq(editor.ask_at("prepareRename", 4, 16), R"({"range":{"start":{"line":4,"character":15},"end":{"line":4,"character":19}},"placeholder":"area"})"));
    CHECK(StringEq(editor.ask_at("prepareRename", 2, 0), R"("This can't be renamed")"));
    CHECK(StringEq(editor.ask_at("documentSymbol", 0, 0), R"([{"name":"main","kind":12,"range":{"start":{"line":1,"character":0},"end":{"line":5,"character":1}},"selectionRange":{"start":{"line":1,"character":5},"end":{"line":1,"character":9}},"children":[]}])"));
    CHECK(StringEq(editor.ask_at("foldingRange", 0, 0), R"([{"startLine":2,"endLine":4}])"));
    CHECK(StringEq(editor.ask_at("semanticTokens/full", 0, 0), R"({"data":[0,5,6,12,0,0,14,4,5,0,0,6,5,0,0,1,5,4,5,1,2,8,1,4,3,0,4,5,0,0,0,6,1,8,0,0,6,1,8,0,1,8,4,4,3,0,7,4,5,0,0,5,1,4,2]})"));
    CHECK(StringEq(editor.ask_at("unknown", 0, 0), "\"There is no method named textDocument/unknown\""));
    CHECK(StringEq(editor.ask("textDocument/inlayHint", Json::object
    ({
        {"textDocument", Json::object({{"uri", "file:///c%3A/test/main.cz"}})},
        {"range", *parse_json(R"({"start":{"line":0,"character":0},"end":{"line":9,"character":0}})")}
    })).to_string(), R"([{"position":{"line":3,"character":9},"label":": Point","kind":1},{"position":{"line":4,"character":12},"label":": i64","kind":1}])"));
    CHECK(StringEq(editor.ask("workspace/symbol", Json::object({{"query", "pnt"}})).to_string(), R"([{"name":"Point","kind":23,"location":{"uri":"file:///c%3A/test/shapes.cz","range":{"start":{"line":0,"character":14},"end":{"line":0,"character":19}}},"containerName":"shapes"}])"));
}


TEST_CASE("language server diagnostics", "[language_server]")
{
    auto editor = TestEditor{{{"shapes.cz", shapes}}};
    const auto find = [&editor]
    {
        std::string ret;
        for(const auto& x: editor.server.find_diagnostics()) { ret += x["params"].to_string(); }
        return ret;
    };
    const auto change = [&editor](const std::string& changes)
    {
        editor.tell("textDocument/didChange", Json::object({{"textDocument", Json::object({{"uri", "file:///c%3A/test/main.cz"}})}, {"contentChanges", *parse_json(changes)}}));
    };
    editor.open("func main() { let x = 1; }");
    CHECK(StringEq(find(), R"({"uri":"file:///c%3A/test/main.cz","diagnostics":[{"range":{"start":{"line":0,"character":18},"end":{"line":0,"character":19}},"severity":1,"source":"cz","message":"The variable 'x' is never used","tags":[1]}]})"));
    // nothing has changed
    CHECK(StringEq(find(), ""));
    change(R"([{"range":{"start":{"line":0,"character":18},"end":{"line":0,"character":19}},"text":"y"},{"range":{"start":{"line":0,"character":22},"end":{"line":0,"character":23}},"text":"z"}])");
    CHECK(StringEq(find(), R"({"uri":"file:///c%3A/test/main.cz","diagnostics":[{"range":{"start":{"line":0,"character":22},"end":{"line":0,"character":23}},"severity":1,"source":"cz","message":"There is no variable named 'z'"}]})"));
    change(R"([{"text":"func main() {}"}])");
    CHECK(StringEq(find(), R"({"uri":"file:///c%3A/test/main.cz","diagnostics":[]})"));

    editor.tell("textDocument/didClose", Json::object({{"textDocument", Json::object({{"uri", "file:///c%3A/test/main.cz"}})}}));
    CHECK(StringEq(find(), ""));
    CHECK(editor.server.exit_code.has_value() == false);
    CHECK(editor.ask("shutdown", {}).is_null());
    editor.tell("exit", {});
    CHECK(editor.server.exit_code == 0);
}


TEST_CASE("language server names the new code", "[language_server]")
{
    auto editor = TestEditor{{}, true};
    editor.open("func f(a: int): int { return a * 2; }");
    const auto answer = editor.ask("textDocument/codeAction", *parse_json
    (
        R"({"textDocument":{"uri":"file:///c%3A/test/main.cz"},"range":{"start":{"line":0,"character":29},"end":{"line":0,"character":34}},"context":{"only":["refactor.extract"]}})"
    ));
    REQUIRE(answer.items().size() == 2);
    CHECK(answer.items()[0]["command"].to_string() == R"({"title":"Rename","command":"cz.renameAt","arguments":["file:///c%3A/test/main.cz",{"line":0,"character":26}]})");
}

TEST_CASE("language server interfaces and tuples", "[language_server]")
{
    const std::string start = "interface Shape { func area(): int; } struct Dot { x: int; func area(): int { return this.x; } }\n";
    CHECK(StringEq(complete(start + "func f(s: Shape*): int { return s.|; }"), {"area()"}));
    CHECK(StringEq(complete(start + "func f(s: S|) {}"), {"Dot", "Shape"}));
    CHECK(StringEq(complete(start + "struct A: | {}"), {"Shape"}));
    CHECK(StringEq(complete("func main() { let a = (1, \"\"); let b = a.|; }"), {"0", "1"}));
    CHECK(StringEq(complete("func main() { let (first, second) = (1, \"\"); let b = |; }"), {"first", "main()", "second"}));
    CHECK(StringEq(hover(start + "func f(s: Sha|pe*) {}"), {"```cz\ninterface Shape\n{\n    func area(): int;\n}\n```"}));
    CHECK(StringEq(hover("func main() { let (a, b|) = (1, (2, \"\")); }"), {"```cz\nb: (i64, string)\n```"}));
    CHECK(has_completion("|", "interface"));

    // only what has the function because of the interface
    const Files files = {{"main.cz", start + "proc g(move a: Dot&) { let s: Shape* = a; let b = s.ar|ea(); } struct Other { func area(): int { return 1; } }"}};
    CHECK(StringEq(rename(files, "size"), {"interface Shape { func size(): int; } struct Dot { x: int; func size(): int { return this.x; } }\nproc g(move a: Dot&) { let s: Shape* = a; let b = s.size(); } struct Other { func area(): int { return 1; } }"}));
    CHECK(StringEq(rename({{"main.cz", "func main() { let (a|, b) = (1, 2); let c = a + b; let (d, e) = (a, c); }"}}, "x"), {"func main() { let (x, b) = (1, 2); let c = x + b; let (d, e) = (x, c); }"}));
}

TEST_CASE("language server tests", "[language_server]")
{
    CHECK(has_completion("|", "#test"));
    CHECK(has_completion("#test { | }", "#check_false"));
    CHECK(has_completion("#test { | }", "#section"));
    CHECK(StringEq(rename({{"main.cz", "#test { let a| = 1; #section \"b\" { let c = #generate(a, 2); #check a == c; } }"}}, "b"), {"#test { let b = 1; #section \"b\" { let c = #generate(b, 2); #check b == c; } }"}));
    CHECK(StringEq(rename({{"main.cz", "func f(): int { return 1; } #test { let a| = #generate(1, f()); #check a == f(); }"}}, "b"), {"func f(): int { return 1; } #test { let b = #generate(1, f()); #check b == f(); }"}));
    CHECK(StringEq(rename({{"main.cz", "func f(): int { return 1; } #test { let a = #generate(1, f|()); #check a == f(); }"}}, "g"), {"func g(): int { return 1; } #test { let a = #generate(1, g()); #check a == g(); }"}));
}


TEST_CASE("language server projects in several folders", "[language_server]")
{
    const Files files =
    {
        {"one/main.cz", "from a/inner import inside; from shapes import area; func main() { let x = inside() + area(1); }"},
        {"one/a/inner.cz", "from \"../b/outer.cz\" import outside; export func inside(): int { return outside(); }"},
        {"one/b/outer.cz", "export func outside(): int { return 1; }"},
        {"two/CMakeLists.txt", ""},
        {"two/shapes.cz", "export func area(x: int): int { return x; }"},
        {"two/b/outer.cz", "export func outside(): string { return \"\"; }"}
    };
    const auto diagnostics = [&](const std::string& name)
    {
        TestWorkspace test{files};
        const auto* analysis = test.workspace.find(folder + name);
        REQUIRE(analysis != nullptr);
        std::vector<std::string> ret;
        for(const auto& x: analysis->diagnostics) { if(x.message.find("never used") == std::string::npos) { ret.emplace_back(x.message); } }
        return ret;
    };
    // relative files, and libraries from other projects
    CHECK(StringEq(diagnostics("one/main.cz"), {}));
    CHECK(StringEq(diagnostics("one/a/inner.cz"), {}));

    CHECK(StringEq(run_action("func main() { let x = outsid|e(); }", "Import 'outside' from b/outer", {{"b/outer.cz", files.at("one/b/outer.cz")}}), {"from b/outer import outside;\n\nfunc main() { let x = outside(); }"}));
    CHECK(StringEq(run_action("from \"./b/outer.cz\" import a; func main() { let x = outsid|e() + a(); }", "Import 'outside' from b/outer", {{"b/outer.cz", files.at("one/b/outer.cz") + " export func a(): int { return 1; }"}}),
        {"from \"./b/outer.cz\" import a, outside; func main() { let x = outside() + a(); }"}));

    TestWorkspace test{files};
    const auto find_importable = [&test](const std::string& name)
    {
        std::vector<std::string> ret;
        for(const auto* x: test.workspace.find_importable(folder + name))
        {
            if(x->main_file.starts_with(folder)) { ret.emplace_back(x->main_file.substr(folder.size())); }
        }
        return ret;
    };
    // it is imported by the others in the same project
    CHECK(StringEq(find_importable("one/b/outer.cz"), {}));
    CHECK(StringEq(find_importable("two/b/outer.cz"), {"two/shapes.cz"}));
    CHECK(StringEq(find_importable("two/shapes.cz"), {"two/b/outer.cz"}));

    CHECK(test.workspace.find_project(folder + "one/a/inner.cz") == std::filesystem::path{folder + "one"});
    CHECK(test.workspace.find_project(folder + "two/b/outer.cz") == std::filesystem::path{folder + "two"});
    CHECK(test.workspace.find_module(folder + "one/a/inner.cz", "../b/outer.cz", true) == folder + "one/b/outer.cz");
    CHECK(test.workspace.find_module(folder + "one/a/inner.cz", "../b/outer", true) == folder + "one/b/outer.cz");
    CHECK(test.workspace.find_module(folder + "two/shapes.cz", "b/outer", false) == folder + "two/b/outer.cz");
    CHECK(test.workspace.find_module(folder + "one/a/inner.cz", "b/outer", false) == folder + "two/b/outer.cz");
    CHECK(test.workspace.find_module(folder + "two/shapes.cz", "outer", false) == std::nullopt);

    // what the folder is could be in the CMakeLists.txt
    TestWorkspace cmake{{{"CMakeLists.txt", "# cz_add_library(no lib/a)\ncz_add_executable(app src LIBRARIES l)\ncz_add_library(l \"lib/\" DOC_DIR x)\ncz_add_executable(${name} ${folder})"},
        {"src/a/main.cz", "from b/c import f; func main() { f(); }"}, {"src/x.cz", ""}, {"lib/a/x.cz", ""}, {"lib/b/c.cz", "export func f() {}"}, {"other/y.cz", ""}}};
    CHECK(cmake.workspace.find_project(folder + "src/a/main.cz") == std::filesystem::path{folder + "src"});
    CHECK(cmake.workspace.find_project(folder + "lib/a/x.cz") == std::filesystem::path{folder + "lib"});
    CHECK(cmake.workspace.find_module(folder + "src/a/main.cz", "l/b/c", false) == folder + "lib/b/c.cz");
    CHECK(cmake.workspace.find_module(folder + "src/a/main.cz", "std/io", false) == normalize_path(cmake.workspace.std_dir / "io.cz"));
    CHECK(cmake.workspace.find_project(folder + "other/y.cz") == std::filesystem::path{folder.substr(0, folder.size() - 1)});
    CHECK(cmake.workspace.find(folder + "src/a/main.cz")->diagnostics.empty());

    // the errors say what it could be
    auto wrong = files;
    wrong["one/main.cz"] = "from outer import outside; func main() { outside(); }";
    TestWorkspace with_error{wrong};
    const auto& found = with_error.workspace.find(folder + "one/main.cz")->diagnostics;
    REQUIRE(found.empty() == false);
    CHECK(StringEq(found[0].message, "Unable to find module 'outer', it could be b/outer"));
}


TEST_CASE("language server imports with other names", "[language_server]")
{
    const Files files = {{"shapes.cz", shapes}, {"b.cz", "from shapes export area : new_area;"}};

    // completion
    CHECK(StringEq(complete("from shapes import #all : s; func main() { let x = s.|; }", files), {"Point", "area(${1:p})"}));
    CHECK(StringEq(complete("from shapes import #all : s; func f(x: s.|) {}", files), {"Point"}));
    CHECK(StringEq(complete("from shapes import #all : s; func main() { let x = |; }", {{"shapes.cz", shapes}}), {"main()", "s"}));
    CHECK(StringEq(complete("from shapes import #all; func main() { let x = |; }", {{"shapes.cz", shapes}}), {"Point", "area(${1:p})", "main()"}));
    CHECK(StringEq(complete("from shapes import area : size; func main() { let x = si|; }", {{"shapes.cz", shapes}}), {"Point from shapes", "main()", "size(${1:p})"}));
    CHECK(has_completion("from io import |;", "#all"));
    CHECK(StringEq(complete("from shapes import area : |;", files), {}));

    // rename
    CHECK(StringEq(rename({{"main.cz", "from shapes import #all : s|; func f(p: s.Point): int { let x = s.area(p); return x; }"}, {"shapes.cz", shapes}}, "geo"), {"from shapes import #all : geo; func f(p: geo.Point): int { let x = geo.area(p); return x; }"}));
    CHECK(StringEq(rename({{"main.cz", "from shapes import area : size, Point; func f(p: Point): int { return si|ze(p) + size(p); }"}, {"shapes.cz", shapes}}, "big"), {"from shapes import area : big, Point; func f(p: Point): int { return big(p) + big(p); }"}));
    const Files uses = {{"main.cz", "from a import #all : m; from a import f : g; from a import #all; func main() { _ = m.f() + g() + f|(); }"}, {"a.cz", "export func f(): int { return 1; }"}};
    CHECK(StringEq(rename(uses, "h"), {"a.cz: export func h(): int { return 1; }", "main.cz: from a import #all : m; from a import h : g; from a import #all; func main() { _ = m.h() + g() + h(); }"}));

    // fixes
    CHECK(StringEq(run_action("from shapes import area : si|ze; func main() {}", "Remove the import of 'size'", files), {" func main() {}"}));
    CHECK(StringEq(run_action("from shapes import #all : s|; func main() {}", "Remove the import of 's'", files), {" func main() {}"}));
    CHECK(StringEq(run_action("from shapes import #a|ll; func main() {}", "Remove the import of '#all'", files), {" func main() {}"}));
    CHECK(StringEq(run_action("from shapes import area : si|ze; func main() {}", "Mark 'size' with [unused]", files), {"from shapes import [unused] area : size; func main() {}"}));
    CHECK(StringEq(run_action("from shapes import #all : s; func main() { let x = s.area(s.Point{x: 1, y: 2}); let y = ar|ea; }", "Import 'area' from shapes", files), {"from shapes import #all : s;\nfrom shapes import area; func main() { let x = s.area(s.Point{x: 1, y: 2}); let y = area; }"}));
    // a file with the same name as one in the standard library
    CHECK(StringEq(run_action("func main() { let x = Arr|ay [1]; }", "Import 'Array' from std/array", {{"array.cz", ""}}), {"from std/array import Array;\n\nfunc main() { let x = Array [1]; }"}));
}


TEST_CASE("language server number rules", "[language_server]")
{
    CHECK(StringEq(hover("const n = 3; type A = int #fixed 0.25 #range -1...n; func f(a: A|) {}"), {"```cz\ntype A = int #fixed 0.25 #range -1...n;\n```"}));
    CHECK(StringEq(rename({{"main.cz", "const n| = 3; type A = int #range 0...n; type B<T> = T #range 0...n - 1; func f(a: A, b: B<int>) {}"}}, "count"),
        {"const count = 3; type A = int #range 0...count; type B<T> = T #range 0...count - 1; func f(a: A, b: B<int>) {}"}));
    CHECK(has_completion("type A = int #r|;", "#range"));
}


TEST_CASE("language server overloads", "[language_server]")
{
    const std::string start = "func one(x: int): int { return x; } func two(x: string, to y: int): int { return y; } #doc { Text } #overload func f { one, two }; ";
    CHECK(StringEq(hover(start + "func main() { _ = f|(1); }"), {"```cz\n#overload func f\n{\n    one, // func one(x: int): int\n    two, // func two(x: string, to y: int): int\n};\n```\n\nText"}));
    CHECK(StringEq(signature(start + "func main() { let x = f(|"), {"> one(x: int): int [x: int]", "two(x: string, to y: int): int [x: string]"}));
    CHECK(StringEq(rename({{"main.cz", "func one|(x: int): int { return x; } #overload func f { one }; func main() { _ = f(one(1)); }"}}, "uno"),
        {"func uno(x: int): int { return x; } #overload func f { uno }; func main() { _ = f(uno(1)); }"}));
    CHECK(StringEq(rename({{"main.cz", "from a import f; func main() { _ = f|(1); }"}, {"a.cz", "func one(x: int): int { return x; } export #overload func f { one };"}}, "g"),
        {"a.cz: func one(x: int): int { return x; } export #overload func g { one };", "main.cz: from a import g; func main() { _ = g(1); }"}));
    CHECK(has_completion(start + "func main() { _ = |; }", "f"));
    const std::string functions = "func one(x: int): int { return x; } proc two() {} struct A { func three() {} } #overload func old { one }; ";
    CHECK(StringEq(complete(functions + "#overload func f { | };"), {"old", "one"}));
    CHECK(StringEq(complete(functions + "#overload proc f { one, | };"), {"old", "two"}));
}


TEST_CASE("language server embedded files", "[language_server]")
{
    auto files = Files{{"main.cz", "const a = #embed \"data/a.txt\";\n#doc { #example { let b = #embed \"b.txt\"; _ = b; } }\nexport func f() {}\nfunc main() { _ = a; }"}, {"data/a.txt", "one\r\n"}, {"b.txt", "b"}};
    auto editor = TestEditor{files};
    editor.open(files["main.cz"]);
    CHECK(StringEq(editor.ask_at("definition", 0, 20), R"({"uri":"file:///c%3A/test/data/a.txt","range":{"start":{"line":0,"character":0},"end":{"line":0,"character":0}}})"));
    CHECK(StringEq(editor.ask_at("definition", 1, 35), R"({"uri":"file:///c%3A/test/b.txt","range":{"start":{"line":0,"character":0},"end":{"line":0,"character":0}}})"));

    const auto shared = std::make_shared<Files>();
    auto test = TestWorkspace{{{"main.cz", files["main.cz"]}}};
    test.workspace.read_saved = [shared, old = test.workspace.read_saved](const std::filesystem::path& path)
    {
        const auto found = shared->find(path.filename().string());
        return found != shared->end() ? std::optional{found->second} : old(path);
    };
    const auto errors = [&test]
    {
        std::vector<std::string> ret;
        for(const auto& x: test.workspace.find(folder + "main.cz")->diagnostics) { ret.emplace_back(x.message); }
        return ret;
    };
    const auto missing_b = std::string{"Unable to find the file \"b.txt\""};
    CHECK(StringEq(errors(), {"Unable to find the file \"data/a.txt\"", missing_b}));
    (*shared)["a.txt"] = "one";
    test.workspace.forget_embedded("C:/test/a.txt"); // another file
    CHECK(errors().size() == 2);
    test.workspace.forget_embedded("C:/test/data/a.txt");
    CHECK(StringEq(errors(), {missing_b}));
    const auto hover = find_hover(*test.workspace.find(folder + "main.cz"), 20);
    REQUIRE(hover.has_value());
    CHECK(StringEq(hover->text, "```cz\n#embed \"data/a.txt\"\n```\n\n3 bytes"));
}
