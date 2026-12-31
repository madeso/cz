#include "cz/language_server.h"

#include <algorithm>
#include <functional>
#include <stdexcept>

#include <fmt/format.h>

#include "cz/completion.h"
#include "cz/refactor.h"


namespace cz { namespace {


constexpr int invalid_request = -32600;
constexpr int method_not_found = -32601;
constexpr int internal_error = -32603;
constexpr int request_failed = -32803;


/// A request that can't be done, the message is shown to the user
struct RequestError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};


std::size_t
count_bytes(char c)
{
    const auto x = static_cast<unsigned char>(c);
    return x >= 0xf0 ? 4 : x >= 0xe0 ? 3 : x >= 0xc0 ? 2 : 1;
}


std::string_view
find_line(std::string_view source, std::size_t start)
{
    const auto end = source.find('\n', start);
    auto ret = source.substr(start, end == std::string_view::npos ? end : end - start);
    if(ret.ends_with('\r')) { ret.remove_suffix(1); }
    return ret;
}


bool
is_same_letter(char a, char b)
{
    const auto lower = [](char c) { return 'A' <= c && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return lower(a) == lower(b);
}


/// Are the letters in the query in the name, in the same order?
bool
is_match(const std::string& name, const std::string& query)
{
    std::size_t found = 0;
    for(const auto c: name)
    {
        if(found < query.size() && is_same_letter(c, query[found])) { found += 1; }
    }
    return found == query.size();
}


int
find_symbol_kind(NameKind kind)
{
    switch(kind)
    {
    case NameKind::structure: return 23;
    case NameKind::onion: return 10;
    case NameKind::enumeration: return 10;
    case NameKind::alias: return 5;
    case NameKind::interface: return 11;
    case NameKind::trait: return 11;
    case NameKind::constant: return 14;
    case NameKind::function: case NameKind::overload: return 12;
    case NameKind::method: return 6;
    case NameKind::macro: return 12;
    case NameKind::field: return 8;
    case NameKind::variant: return 22;
    case NameKind::enum_value: return 22;
    case NameKind::hint_variable: return 7;
    case NameKind::type_parameter: return 26;
    case NameKind::module: return 3;
    case NameKind::parameter: case NameKind::variable: break;
    }
    return 13;
}


int
find_completion_kind(const Completion& x)
{
    switch(x.kind)
    {
    case CompletionKind::keyword: return x.is_snippet ? 15 : 14;
    case CompletionKind::module: return 9;
    case CompletionKind::argument: return 5;
    case CompletionKind::type: return x.name_kind ? 25 : 14;
    case CompletionKind::name: break;
    }
    switch(*x.name_kind)
    {
    case NameKind::structure: return 22;
    case NameKind::onion: return 13;
    case NameKind::enumeration: return 13;
    case NameKind::alias: return 7;
    case NameKind::interface: return 8;
    case NameKind::trait: return 8;
    case NameKind::constant: return 21;
    case NameKind::function: case NameKind::overload: return 3;
    case NameKind::method: return 2;
    case NameKind::macro: return 3;
    case NameKind::field: return 5;
    case NameKind::variant: return 20;
    case NameKind::enum_value: return 20;
    case NameKind::hint_variable: return 10;
    case NameKind::type_parameter: return 25;
    case NameKind::module: return 9;
    case NameKind::parameter: case NameKind::variable: break;
    }
    return 6;
}


// the order is the same as in find_token_type
constexpr const char* token_types[] = {"struct", "enum", "type", "interface", "variable", "function", "method", "macro", "property", "enumMember", "parameter", "typeParameter", "namespace"};
constexpr std::size_t namespace_token = 12;
constexpr const char* token_modifiers[] = {"declaration", "readonly", "static", "defaultLibrary"};


std::size_t
find_token_type(NameKind kind)
{
    switch(kind)
    {
    case NameKind::structure: return 0;
    case NameKind::onion: return 1;
    case NameKind::enumeration: return 1;
    case NameKind::alias: return 2;
    case NameKind::interface: return 3;
    case NameKind::trait: return 3;
    case NameKind::constant: return 4;
    case NameKind::function: case NameKind::overload: return 5;
    case NameKind::method: return 6;
    case NameKind::macro: return 7;
    case NameKind::field: return 8;
    case NameKind::hint_variable: return 8;
    case NameKind::variant: return 9;
    case NameKind::enum_value: return 9;
    case NameKind::parameter: return 10;
    case NameKind::type_parameter: return 11;
    case NameKind::module: return namespace_token;
    case NameKind::variable: break;
    }
    return 4;
}


const char*
find_action_kind(ActionKind kind)
{
    switch(kind)
    {
    case ActionKind::quick_fix: return "quickfix";
    case ActionKind::extract: return "refactor.extract";
    case ActionKind::inline_value: return "refactor.inline";
    case ActionKind::rewrite: return "refactor.rewrite";
    case ActionKind::organize_imports: break;
    }
    return "source.organizeImports";
}


Json
make_position(const Position& x)
{
    return Json::object({{"line", x.line}, {"character", x.character}});
}


Json
make_markdown(const std::string& text)
{
    return Json::object({{"kind", "markdown"}, {"value", text}});
}


Position
read_position(const Json& x)
{
    return {x["line"].as_size(), x["character"].as_size()};
}


OffsetNoSource
read_range(std::string_view source, const Json& x)
{
    const auto start = offset_from_position(source, read_position(x["start"]));
    return {start, std::max(start, offset_from_position(source, read_position(x["end"])))};
}


Json
make_error(const Json& id, int code, const std::string& message)
{
    return Json::object({{"jsonrpc", "2.0"}, {"id", id}, {"error", Json::object({{"code", code}, {"message", message}})}});
}


/// Where the type is declared, or nullopt for the ones that the compiler knows about
std::optional<Place>
find_type_place(const Type& type)
{
    const auto make = [](const Offset& x) { return std::optional{Place{x.source->filename, x.start}}; };
    if(type.strong != nullptr) { return make(type.strong->offset); }
    switch(type.kind)
    {
    case TypeKind::structure: return make(type.structure->offset);
    case TypeKind::onion: return make(type.onion->offset);
    case TypeKind::enumeration: return make(type.enumeration->offset);
    case TypeKind::pointer: return find_type_place(type.pointer->type);
    default: return std::nullopt;
    }
}


}}


namespace cz
{


Position
position_from_offset(std::string_view source, std::size_t offset)
{
    offset = std::min(offset, source.size());
    const auto before = source.substr(0, offset);
    const auto last = before.rfind('\n');
    auto ret = Position{static_cast<std::size_t>(std::count(before.begin(), before.end(), '\n')), 0};
    for(auto at = last == std::string_view::npos ? 0 : last + 1; at < offset;)
    {
        const auto size = count_bytes(source[at]);
        ret.character += size == 4 ? 2 : 1;
        at += size;
    }
    return ret;
}


std::size_t
offset_from_position(std::string_view source, const Position& position)
{
    std::size_t start = 0;
    for(std::size_t line = 0; line < position.line; line += 1)
    {
        const auto end = source.find('\n', start);
        if(end == std::string_view::npos) { return source.size(); }
        start = end + 1;
    }
    const auto line = find_line(source, start);
    std::size_t at = 0;
    for(std::size_t character = 0; at < line.size() && character < position.character;)
    {
        const auto size = count_bytes(line[at]);
        character += size == 4 ? 2 : 1;
        at += size;
    }
    return start + std::min(at, line.size());
}


std::optional<std::filesystem::path>
path_from_uri(std::string_view uri)
{
    constexpr std::string_view start = "file://";
    if(uri.starts_with(start) == false) { return std::nullopt; }
    uri.remove_prefix(start.size());

    std::string path;
    for(std::size_t at = 0; at < uri.size(); at += 1)
    {
        const auto digit = [&](std::size_t index) -> int
        {
            const auto c = index < uri.size() ? uri[index] : '\0';
            return '0' <= c && c <= '9' ? c - '0' : 'a' <= c && c <= 'f' ? c - 'a' + 10 : 'A' <= c && c <= 'F' ? c - 'A' + 10 : -1;
        };
        if(uri[at] == '%' && digit(at + 1) >= 0 && digit(at + 2) >= 0)
        {
            path += static_cast<char>(digit(at + 1) * 16 + digit(at + 2));
            at += 2;
        }
        else { path += uri[at]; }
    }
    // a drive, or another computer
    if(path.size() > 2 && path[0] == '/' && path[2] == ':')
    {
        path.erase(0, 1);
        // the same as in normalize_path
        if('a' <= path[0] && path[0] <= 'z') { path[0] = static_cast<char>(path[0] - 'a' + 'A'); }
    }
    else if(path.empty() == false && path[0] != '/') { path = "//" + path; }
    return std::filesystem::path{std::u8string{path.begin(), path.end()}}.lexically_normal();
}


std::optional<std::string>
file_from_uri(std::string_view uri)
{
    const auto path = path_from_uri(uri);
    return path ? std::optional{normalize_path(*path)} : std::nullopt;
}


std::string
uri_from_file(std::string_view file)
{
    std::string ret = file.starts_with("//") ? "file:" : file.starts_with('/') ? "file://" : "file:///";
    for(std::size_t at = 0; at < file.size(); at += 1)
    {
        const auto c = file[at];
        const auto is_drive = at == 0 && file.size() > 1 && file[1] == ':';
        const auto is_plain = ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || ('0' <= c && c <= '9') || std::string_view{"/-_.~"}.find(c) != std::string_view::npos;
        // the same as in vscode
        if(is_drive && 'A' <= c && c <= 'Z') { ret += static_cast<char>(c - 'A' + 'a'); }
        else if(is_plain) { ret += c; }
        else { ret += fmt::format("%{:02X}", static_cast<unsigned char>(c)); }
    }
    return ret;
}


LanguageServer::LanguageServer(std::filesystem::path std_dir, FileReader read_file, FileLister list_files)
{
    workspace.std_dir = std::move(std_dir);
    workspace.read_saved = std::move(read_file);
    workspace.list_files = std::move(list_files);
}


std::vector<Json>
LanguageServer::handle(const Json& message)
{
    const auto method = message["method"].as_string();
    const auto& id = message["id"];
    if(method.empty()) { return {}; } // a answer to something we asked
    if(id.is_null())
    {
        handle_notification(method, message["params"]);
        return {};
    }
    if(is_shut_down) { return {make_error(id, invalid_request, "The server is shut down")}; }
    try
    {
        auto answer = find_answer(method, message["params"]);
        if(answer.has_value() == false) { return {make_error(id, method_not_found, fmt::format("There is no method named {}", method))}; }
        return {Json::object({{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(*answer)}})};
    }
    catch(const RequestError& x) { return {make_error(id, request_failed, x.what())}; }
    catch(const std::exception& x) { return {make_error(id, internal_error, x.what())}; }
}


void
LanguageServer::handle_notification(const std::string& method, const Json& parameters)
{
    if(method == "exit")
    {
        exit_code = is_shut_down ? 0 : 1;
        return;
    }
    if(method == "workspace/didChangeWatchedFiles")
    {
        // any file could be in a #embed, but only some of them change everything else
        for(const auto& x: parameters["changes"].items())
        {
            const auto file = path_from_uri(x["uri"].as_string());
            if(file.has_value() == false) { continue; }
            if(file->extension() == ".cz" || file->filename() == "CMakeLists.txt")
            {
                workspace.forget_saved();
                return;
            }
            workspace.forget_embedded(*file);
        }
        return;
    }
    if(method == "workspace/didChangeWorkspaceFolders")
    {
        for(const auto& x: parameters["event"]["removed"].items())
        {
            if(const auto folder = file_from_uri(x["uri"].as_string())) { std::erase(workspace.folders, *folder); }
        }
        for(const auto& x: parameters["event"]["added"].items())
        {
            if(const auto folder = file_from_uri(x["uri"].as_string())) { workspace.folders.emplace_back(*folder); }
        }
        workspace.forget_saved();
        return;
    }

    const auto& document = parameters["textDocument"];
    const auto uri = document["uri"].as_string();
    const auto file = file_from_uri(uri);
    if(file.has_value() == false) { return; }
    if(method == "textDocument/didOpen")
    {
        uris.insert_or_assign(*file, uri);
        workspace.set_open(*file, document["text"].as_string());
    }
    else if(method == "textDocument/didChange")
    {
        auto source = workspace.read(*file).value_or("");
        for(const auto& x: parameters["contentChanges"].items())
        {
            if(x["range"].is_null()) { source = x["text"].as_string(); }
            else
            {
                const auto range = read_range(source, x["range"]);
                source.replace(range.start, range.end - range.start, x["text"].as_string());
            }
        }
        workspace.set_open(*file, std::move(source));
    }
    else if(method == "textDocument/didClose") { workspace.set_closed(*file); }
}


std::optional<Json>
LanguageServer::find_answer(const std::string& method, const Json& parameters)
{
    if(method == "initialize") { return initialize(parameters); }
    if(method == "shutdown")
    {
        is_shut_down = true;
        return Json{};
    }
    if(method == "workspace/symbol") { return find_workspace_symbols(parameters["query"].as_string()); }
    if(method.starts_with("textDocument/") == false) { return std::nullopt; }

    const auto file = file_from_uri(parameters["textDocument"]["uri"].as_string());
    const auto source = file ? workspace.read(*file) : std::nullopt;
    if(source.has_value() == false) { throw RequestError{"There is no such file"}; }
    const auto offset = offset_from_position(*source, read_position(parameters["position"]));
    const auto name = std::string_view{method}.substr(std::string_view{"textDocument/"}.size());

    if(name == "completion") { return complete(*file, offset); }
    if(name == "signatureHelp") { return find_signature_help(*file, offset); }
    if(name == "references") { return find_references(*file, offset, parameters["context"]["includeDeclaration"].as_bool()); }
    if(name == "implementation") { return find_implementations(*file, offset); }
    if(name == "codeAction") { return find_code_actions(*file, read_range(*source, parameters["range"]), parameters["context"]["only"]); }

    const auto* analysis = workspace.find(*file);
    const auto* token = analysis->main().find_name(offset);
    if(name == "hover")
    {
        const auto hover = find_hover(*analysis, offset);
        return hover ? Json::object({{"contents", make_markdown(hover->text)}, {"range", make_range(*source, hover->range)}}) : Json{};
    }
    if(name == "definition" || name == "declaration")
    {
        if(token == nullptr) { return Json{}; }
        const auto place = Place{*file, token->offset.start};
        const auto module = analysis->imported_files.find(place);
        if(module != analysis->imported_files.end()) { return make_location(analysis, {module->second, 0}); }
        if(const auto embedded = analysis->embedded_files.find(place); embedded != analysis->embedded_files.end())
        {
            if(embedded->second->content == nullptr) { return Json{}; }
            const auto start = Json::object({{"line", 0}, {"character", 0}});
            const auto path = embedded->second->path.generic_u8string();
            return Json::object({{"uri", uri_from_file(std::string{path.begin(), path.end()})}, {"range", Json::object({{"start", start}, {"end", start}})}});
        }
        return make_locations(analysis, analysis->graph.find_declarations(place));
    }
    if(name == "typeDefinition") { return find_type_definition(*analysis, offset); }
    if(name == "documentHighlight") { return find_highlights(*analysis, offset); }
    if(name == "prepareRename")
    {
        const auto same = token != nullptr ? analysis->graph.find_same({*file, token->offset.start}) : std::set<Place>{};
        if(same.empty()) { throw RequestError{"This can't be renamed"}; }
        for(const auto& x: same)
        {
            if(workspace.is_standard(x.file)) { throw RequestError{fmt::format("'{}' is in the standard library, so it can't be changed", token->lexeme)}; }
        }
        const auto skipped = token->lexeme.starts_with('@') ? std::size_t{1} : std::size_t{0};
        return Json::object({{"range", make_range(*source, {token->offset.start + skipped, token->offset.end})}, {"placeholder", std::string{token->lexeme.substr(skipped)}}});
    }
    if(name == "rename")
    {
        const auto edits = workspace.rename(*file, offset, parameters["newName"].as_string());
        if(const auto* error = std::get_if<std::string>(&edits)) { throw RequestError{*error}; }
        return make_workspace_edit(std::get<std::vector<TextEdit>>(edits));
    }
    if(name == "documentSymbol") { return find_document_symbols(*analysis); }
    if(name == "foldingRange") { return find_folding(*analysis); }
    if(name == "selectionRange")
    {
        auto ret = Json::array();
        for(const auto& x: parameters["positions"].items()) { ret.add(find_selection(*analysis, offset_from_position(*source, read_position(x)))); }
        return ret;
    }
    if(name == "semanticTokens/full") { return find_semantic_tokens(*analysis); }
    if(name == "inlayHint") { return find_inlay_hints(*analysis, read_range(*source, parameters["range"])); }
    return std::nullopt;
}


Json
LanguageServer::initialize(const Json& parameters)
{
    for(const auto& x: parameters["workspaceFolders"].items())
    {
        if(const auto folder = file_from_uri(x["uri"].as_string())) { workspace.folders.emplace_back(*folder); }
    }
    if(parameters["workspaceFolders"].is_null())
    {
        if(const auto folder = file_from_uri(parameters["rootUri"].as_string())) { workspace.folders.emplace_back(*folder); }
    }
    has_rename_command = parameters["initializationOptions"]["hasRenameCommand"].as_bool();

    auto types = Json::array();
    for(const auto* x: token_types) { types.add(x); }
    auto modifiers = Json::array();
    for(const auto* x: token_modifiers) { modifiers.add(x); }

    return Json::object
    ({
        {"capabilities", Json::object
        ({
            {"textDocumentSync", Json::object({{"openClose", true}, {"change", 2}})},
            {"completionProvider", Json::object({{"triggerCharacters", Json::array({".", "#", "@"})}})},
            {"signatureHelpProvider", Json::object({{"triggerCharacters", Json::array({"(", ","})}})},
            {"hoverProvider", true},
            {"declarationProvider", true},
            {"definitionProvider", true},
            {"typeDefinitionProvider", true},
            {"implementationProvider", true},
            {"referencesProvider", true},
            {"documentHighlightProvider", true},
            {"documentSymbolProvider", true},
            {"workspaceSymbolProvider", true},
            {"foldingRangeProvider", true},
            {"selectionRangeProvider", true},
            {"inlayHintProvider", true},
            {"renameProvider", Json::object({{"prepareProvider", true}})},
            {"codeActionProvider", Json::object({{"codeActionKinds", Json::array({"quickfix", "refactor.extract", "refactor.inline", "refactor.rewrite", "source.organizeImports"})}})},
            {"semanticTokensProvider", Json::object
            ({
                {"legend", Json::object({{"tokenTypes", std::move(types)}, {"tokenModifiers", std::move(modifiers)}})},
                {"full", true}
            })},
            {"workspace", Json::object({{"workspaceFolders", Json::object({{"supported", true}, {"changeNotifications", true}})}})}
        })},
        {"serverInfo", Json::object({{"name", "cz_language_server"}})}
    });
}


std::string
LanguageServer::find_uri(const std::string& file) const
{
    const auto found = uris.find(file);
    return found != uris.end() ? found->second : uri_from_file(file);
}


std::string
LanguageServer::find_source(const Analysis* analysis, const std::string& file) const
{
    if(analysis != nullptr)
    {
        const auto found = analysis->files.find(file);
        if(found != analysis->files.end()) { return found->second.source->source; }
    }
    return workspace.read(file).value_or("");
}


Json
LanguageServer::make_range(std::string_view source, const OffsetNoSource& range) const
{
    return Json::object({{"start", make_position(position_from_offset(source, range.start))}, {"end", make_position(position_from_offset(source, range.end))}});
}


Json
LanguageServer::make_location(const Analysis* analysis, const Place& place) const
{
    const auto source = find_source(analysis, place.file);
    auto end = place.offset;
    if(end < source.size() && source[end] == '@') { end += 1; }
    while(end < source.size() && (is_name(std::string{source[end]}) || ('0' <= source[end] && source[end] <= '9'))) { end += 1; }
    return Json::object({{"uri", find_uri(place.file)}, {"range", make_range(source, {place.offset, end})}});
}


Json
LanguageServer::make_locations(const Analysis* analysis, const std::set<Place>& places) const
{
    auto ret = Json::array();
    for(const auto& x: places) { ret.add(make_location(analysis, x)); }
    return ret;
}


Json
LanguageServer::make_workspace_edit(const std::vector<TextEdit>& edits) const
{
    std::map<std::string, Json> changes;
    for(const auto& x: edits)
    {
        const auto source = workspace.read(x.where.file).value_or("");
        changes[find_uri(x.where.file)].add(Json::object({{"range", make_range(source, x.where.range)}, {"newText", x.text}}));
    }
    auto ret = Json::object({});
    for(auto& [uri, x]: changes) { ret.set(uri, std::move(x)); }
    return Json::object({{"changes", std::move(ret)}});
}


Json
LanguageServer::make_diagnostic(const Analysis& analysis, const Diagnostic& x) const
{
    const auto source = find_source(&analysis, x.where.file);
    auto ret = Json::object
    ({
        {"range", make_range(source, x.where.range)},
        {"severity", x.is_error ? 1 : 2},
        {"source", "cz"},
        {"message", x.message}
    });
    if(x.message.ends_with("is never used")) { ret.set("tags", Json::array({1})); }
    if(x.notes.empty() == false)
    {
        auto notes = Json::array();
        for(const auto& note: x.notes)
        {
            notes.add(Json::object
            ({
                {"location", Json::object({{"uri", find_uri(note.where.file)}, {"range", make_range(find_source(&analysis, note.where.file), note.where.range)}})},
                {"message", note.message}
            }));
        }
        ret.set("relatedInformation", std::move(notes));
    }
    return ret;
}


std::vector<Json>
LanguageServer::find_diagnostics()
{
    std::vector<Json> ret;
    std::vector<std::string> closed;
    for(const auto& [file, uri]: uris)
    {
        auto diagnostics = Json::array();
        const auto is_open = workspace.is_open(file);
        if(is_open)
        {
            const auto* analysis = workspace.find(file);
            for(const auto& x: analysis->diagnostics)
            {
                if(x.where.file == file) { diagnostics.add(make_diagnostic(*analysis, x)); }
            }
        }
        else { closed.emplace_back(file); }

        auto text = diagnostics.to_string();
        const auto last = published.find(file);
        if(last != published.end() && last->second == text) { continue; }
        published.insert_or_assign(file, std::move(text));
        ret.emplace_back(Json::object
        ({
            {"jsonrpc", "2.0"},
            {"method", "textDocument/publishDiagnostics"},
            {"params", Json::object({{"uri", uri}, {"diagnostics", std::move(diagnostics)}})}
        }));
    }
    for(const auto& file: closed)
    {
        uris.erase(file);
        published.erase(file);
    }
    return ret;
}


Json
LanguageServer::complete(const std::string& file, std::size_t offset)
{
    const auto source = workspace.read(file).value_or("");
    const auto list = cz::complete(&workspace, file, offset);
    auto items = Json::array();
    for(const auto& x: list.items)
    {
        // what is closest first
        const auto is_near = x.kind == CompletionKind::name && x.name_kind != NameKind::function && x.name_kind != NameKind::overload && x.name_kind != NameKind::macro && x.from_module.empty();
        const auto order = x.kind == CompletionKind::argument ? "0" : is_near ? "1" : x.from_module.empty() == false ? "4" : x.kind == CompletionKind::keyword ? "3" : "2";
        auto item = Json::object
        ({
            {"label", x.label},
            {"kind", find_completion_kind(x)},
            {"sortText", order + x.label},
            {"filterText", x.label.substr(0, x.label.find('('))},
            {"insertTextFormat", x.is_snippet ? 2 : 1},
            {"textEdit", Json::object({{"range", make_range(source, {list.replaced.start, std::max(offset, list.replaced.start)})}, {"newText", x.text}})}
        });
        if(x.detail.empty() == false) { item.set("detail", x.detail); }
        if(x.documentation.empty() == false) { item.set("documentation", make_markdown(x.documentation)); }
        if(x.from_module.empty() == false) { item.set("labelDetails", Json::object({{"description", "from " + x.from_module}})); }
        if(x.edits.empty() == false)
        {
            auto edits = Json::array();
            for(const auto& edit: x.edits) { edits.add(Json::object({{"range", make_range(source, edit.where.range)}, {"newText", edit.text}})); }
            item.set("additionalTextEdits", std::move(edits));
        }
        items.add(std::move(item));
    }
    return Json::object({{"isIncomplete", false}, {"items", std::move(items)}});
}


Json
LanguageServer::find_signature_help(const std::string& file, std::size_t offset)
{
    const auto help = find_signatures(&workspace, file, offset);
    if(help.has_value() == false) { return Json{}; }
    auto signatures = Json::array();
    for(const auto& x: help->signatures)
    {
        auto parameters = Json::array();
        for(const auto& parameter: x.parameters)
        {
            const auto start = position_from_offset(x.label, parameter.range.start).character;
            const auto end = position_from_offset(x.label, parameter.range.end).character;
            auto item = Json::object({{"label", Json::array({start, end})}});
            if(parameter.documentation.empty() == false) { item.set("documentation", make_markdown(parameter.documentation)); }
            parameters.add(std::move(item));
        }
        auto signature = Json::object({{"label", x.label}, {"parameters", std::move(parameters)}});
        if(x.documentation.empty() == false) { signature.set("documentation", make_markdown(x.documentation)); }
        signatures.add(std::move(signature));
    }
    return Json::object({{"signatures", std::move(signatures)}, {"activeSignature", help->active_signature}, {"activeParameter", help->active_parameter}});
}


Json
LanguageServer::find_references(const std::string& file, std::size_t offset, bool include_declaration)
{
    const auto* analysis = workspace.find(file);
    const auto* token = analysis->main().find_name(offset);
    if(token == nullptr) { return Json::array(); }
    const auto graph = workspace.find_graph();
    const auto declared = graph.find_declarations({file, token->offset.start});
    auto places = graph.find_uses(declared);
    if(include_declaration) { places.insert(declared.begin(), declared.end()); }
    return make_locations(nullptr, places);
}


Json
LanguageServer::find_highlights(const Analysis& analysis, std::size_t offset) const
{
    const auto& file = analysis.main_file;
    const auto* token = analysis.main().find_name(offset);
    if(token == nullptr) { return Json::array(); }
    const auto declared = analysis.graph.find_declarations({file, token->offset.start});
    auto places = analysis.graph.find_uses(declared);
    places.insert(declared.begin(), declared.end());
    auto ret = Json::array();
    for(const auto& x: places)
    {
        if(x.file == file) { ret.add(Json::object({{"range", make_range(analysis.main().source->source, {x.offset, x.offset + token->lexeme.size()})}, {"kind", 1}})); }
    }
    return ret;
}


Json
LanguageServer::find_implementations(const std::string& file, std::size_t offset)
{
    const auto* analysis = workspace.find(file);
    const auto* token = analysis->main().find_name(offset);
    if(token == nullptr) { return Json::array(); }
    const auto all = workspace.find_all();
    const auto graph = workspace.find_graph();
    const auto declared = graph.find_declarations({file, token->offset.start});
    std::set<Place> ret;
    for(const auto& [function, in_traits]: graph.implements)
    {
        for(const auto& x: in_traits)
        {
            if(declared.contains(x)) { ret.insert(function); }
        }
    }
    // a trait is followed by the types with its functions
    std::set<Place> in_trait;
    for(const auto* x: all)
    {
        for(const auto& place: declared)
        {
            const auto* trait = x->find_declared(place);
            if(trait == nullptr || (trait->kind != NameKind::trait && trait->kind != NameKind::interface)) { continue; }
            for(const auto& [other, name]: x->declared)
            {
                if(name.kind == NameKind::method && name.container == trait->name && other.file == place.file) { in_trait.insert(other); }
            }
        }
    }
    for(const auto* x: all)
    {
        for(const auto& [function, functions]: x->graph.implements)
        {
            const auto is_from_trait = std::any_of(functions.begin(), functions.end(), [&in_trait](const Place& other) { return in_trait.contains(other); });
            const auto* method = is_from_trait ? x->find_declared(function) : nullptr;
            if(method == nullptr) { continue; }
            for(const auto& [place, name]: x->declared)
            {
                if(name.kind == NameKind::structure && name.name == method->container && place.file == function.file) { ret.insert(place); }
            }
        }
    }
    return make_locations(nullptr, ret.empty() ? declared : ret);
}


Json
LanguageServer::find_type_definition(const Analysis& analysis, std::size_t offset) const
{
    const auto* token = analysis.main().find_name(offset);
    if(token == nullptr) { return Json{}; }
    std::set<Place> ret;
    const auto add = [&ret](const Type& type)
    {
        if(const auto place = find_type_place(type)) { ret.insert(*place); }
    };
    for(const auto& declaration: analysis.graph.find_declarations({analysis.main_file, token->offset.start}))
    {
        const auto variable = analysis.variables.find(declaration.offset);
        if(declaration.file == analysis.main_file && variable != analysis.variables.end())
        {
            for(const auto& x: variable->second) { add(x); }
        }
    }
    for(const auto& x: analysis.values)
    {
        if(x.range.end == token->offset.end && ret.empty()) { add(x.type); }
    }
    return make_locations(&analysis, ret);
}


Json
LanguageServer::find_document_symbols(const Analysis& analysis) const
{
    struct Symbol
    {
        const DeclaredName* name;
        std::vector<Symbol> children = {};
    };
    std::vector<const DeclaredName*> names;
    for(const auto& [place, x]: analysis.declared)
    {
        const auto is_shown = x.kind != NameKind::variable && x.kind != NameKind::parameter && x.kind != NameKind::type_parameter;
        if(place.file == analysis.main_file && is_shown) { names.emplace_back(&x); }
    }
    std::stable_sort(names.begin(), names.end(), [](const DeclaredName* lhs, const DeclaredName* rhs)
    {
        return lhs->range.start != rhs->range.start ? lhs->range.start < rhs->range.start : lhs->range.end > rhs->range.end;
    });
    std::vector<Symbol> symbols;
    for(const auto* x: names)
    {
        auto* children = &symbols;
        while(children->empty() == false && x->range.end <= children->back().name->range.end) { children = &children->back().children; }
        children->emplace_back(Symbol{x});
    }

    const auto& source = analysis.main().source->source;
    const std::function<Json(const std::vector<Symbol>&)> make = [&](const std::vector<Symbol>& all)
    {
        auto ret = Json::array();
        for(const auto& x: all)
        {
            // the name has to be in the range
            const auto start = std::min(x.name->range.start, x.name->place.offset);
            const auto name_end = x.name->place.offset + x.name->name.size();
            ret.add(Json::object
            ({
                {"name", x.name->name},
                {"kind", find_symbol_kind(x.name->kind)},
                {"range", make_range(source, {start, std::max(x.name->range.end, name_end)})},
                {"selectionRange", make_range(source, {x.name->place.offset, name_end})},
                {"children", make(x.children)}
            }));
        }
        return ret;
    };
    return make(symbols);
}


Json
LanguageServer::find_workspace_symbols(const std::string& query)
{
    constexpr std::size_t max_count = 500;
    auto ret = Json::array();
    for(const auto* analysis: workspace.find_all())
    {
        for(const auto& [place, x]: analysis->declared)
        {
            const auto is_shown = x.kind != NameKind::variable && x.kind != NameKind::parameter && x.kind != NameKind::type_parameter;
            if(place.file != analysis->main_file || is_shown == false || is_match(x.name, query) == false || ret.items().size() >= max_count) { continue; }
            auto symbol = Json::object({{"name", x.name}, {"kind", find_symbol_kind(x.kind)}, {"location", make_location(analysis, place)}});
            symbol.set("containerName", x.container.empty() ? analysis->main().module->name : x.container);
            ret.add(std::move(symbol));
        }
    }
    return ret;
}


Json
LanguageServer::find_folding(const Analysis& analysis) const
{
    const auto& source = analysis.main().source->source;
    const auto find_line_number = [&source](std::size_t offset) { return position_from_offset(source, offset).line; };
    auto ret = Json::array();
    const auto add = [&](std::size_t start, std::size_t end, const char* kind)
    {
        if(end <= start) { return; }
        auto range = Json::object({{"startLine", start}, {"endLine", end}});
        if(kind != nullptr) { range.set("kind", kind); }
        ret.add(std::move(range));
    };

    std::vector<const Token*> open;
    std::optional<std::size_t> first_import;
    std::size_t last_import = 0;
    for(const auto& x: analysis.main().tokens)
    {
        if(x.type == TokenType::DOC_START || is_opening(x.type)) { open.emplace_back(&x); }
        else if((x.type == TokenType::DOC_END || is_closing(x.type)) && open.empty() == false)
        {
            const auto start = find_line_number(open.back()->offset.start);
            const auto end = find_line_number(x.offset.start);
            // the last line is still shown, it has the }
            if(end > start) { add(start, end - 1, x.type == TokenType::DOC_END ? "comment" : nullptr); }
            open.pop_back();
        }
        else if(x.type == TokenType::STRING) { add(find_line_number(x.offset.start), find_line_number(x.offset.end), nullptr); }
        else if(x.type == TokenType::FROM && open.empty())
        {
            if(first_import.has_value() == false) { first_import = find_line_number(x.offset.start); }
            last_import = find_line_number(x.offset.start);
        }
    }
    if(first_import) { add(*first_import, last_import, "imports"); }
    return ret;
}


Json
LanguageServer::find_selection(const Analysis& analysis, std::size_t offset) const
{
    std::vector<OffsetNoSource> ranges;
    const auto add = [&](const OffsetNoSource& x)
    {
        if(x.start <= offset && offset <= x.end) { ranges.emplace_back(x); }
    };
    const auto& main = analysis.main();
    if(const auto* token = main.find_token(offset)) { add({token->offset.start, token->offset.end}); }
    for(const auto& x: analysis.values) { add(x.range); }
    for(const auto& [start, x]: analysis.statements) { add(x.range); }
    for(const auto& [place, x]: analysis.declared)
    {
        if(place.file == analysis.main_file && x.kind != NameKind::type_parameter && x.kind != NameKind::variable) { add(x.range); }
    }
    std::vector<const Token*> open;
    for(const auto& x: main.tokens)
    {
        if(is_opening(x.type)) { open.emplace_back(&x); }
        else if(is_closing(x.type) && open.empty() == false)
        {
            add({open.back()->offset.end, x.offset.start});
            add({open.back()->offset.start, x.offset.end});
            open.pop_back();
        }
    }
    add({0, main.source->source.size()});

    // each has to be in the next one
    std::stable_sort(ranges.begin(), ranges.end(), [](const OffsetNoSource& lhs, const OffsetNoSource& rhs) { return lhs.end - lhs.start > rhs.end - rhs.start; });
    Json ret;
    std::optional<OffsetNoSource> last;
    for(const auto& x: ranges)
    {
        const auto is_inside = last.has_value() == false || (last->start <= x.start && x.end <= last->end && (last->start != x.start || last->end != x.end));
        if(is_inside == false) { continue; }
        auto next = Json::object({{"range", make_range(main.source->source, x)}});
        if(last) { next.set("parent", std::move(ret)); }
        ret = std::move(next);
        last = x;
    }
    return ret;
}


Json
LanguageServer::find_semantic_tokens(const Analysis& analysis) const
{
    const auto& main = analysis.main();
    auto data = Json::array();
    auto last = Position{0, 0};
    std::size_t last_line_start = 0;
    std::size_t line = 0;
    std::size_t scanned = 0;
    for(const auto& token: main.tokens)
    {
        if(token.type != TokenType::IDENTIFIER && token.type != TokenType::MACRO) { continue; }
        const auto place = Place{analysis.main_file, token.offset.start};
        auto type = namespace_token;
        std::size_t modifiers = 0;
        if(analysis.imported_files.contains(place) == false)
        {
            const auto declarations = analysis.graph.find_declarations(place);
            const auto* declared = declarations.empty() ? nullptr : analysis.find_declared(*declarations.begin());
            if(declared == nullptr) { continue; }
            type = find_token_type(declared->kind);
            const auto declaration = declared->place;
            const auto* file = &analysis.files.at(declaration.file);
            const auto* before = file->find_token(declaration.offset);
            const auto is_let = before != nullptr && before != file->tokens.data() && (before - 1)->type == TokenType::LET;
            modifiers |= declaration == place ? 1u : 0u;
            modifiers |= declared->kind == NameKind::constant || (declared->kind == NameKind::variable && is_let) ? 2u : 0u;
            modifiers |= declared->function != nullptr && declared->function->is_static ? 4u : 0u;
            modifiers |= workspace.is_standard(declaration.file) ? 8u : 0u;
        }

        const auto& source = main.source->source;
        for(; scanned < token.offset.start; scanned += 1)
        {
            if(source[scanned] != '\n') { continue; }
            line += 1;
            last_line_start = scanned + 1;
        }
        const auto character = position_from_offset(std::string_view{source}.substr(last_line_start), token.offset.start - last_line_start).character;
        data.add(line - last.line);
        data.add(line == last.line ? character - last.character : character);
        data.add(token.lexeme.size());
        data.add(type);
        data.add(modifiers);
        last = {line, character};
    }
    return Json::object({{"data", std::move(data)}});
}


Json
LanguageServer::find_inlay_hints(const Analysis& analysis, const OffsetNoSource& range) const
{
    constexpr std::size_t max_size = 40;
    const auto& main = analysis.main();
    auto ret = Json::array();
    for(const auto& [offset, types]: analysis.variables)
    {
        const auto* declared = analysis.find_declared({analysis.main_file, offset});
        const auto* token = main.find_token(offset);
        const auto is_name = declared != nullptr && token != nullptr && token->offset.start == offset && token->lexeme == declared->name;
        if(is_name == false || offset < range.start || offset >= range.end || (token + 1)->type == TokenType::COLON) { continue; }
        const auto type = find_variable_type(analysis, offset);
        if(type.empty() || type.size() > max_size || type.find(" | ") != std::string::npos) { continue; }
        ret.add(Json::object({{"position", make_position(position_from_offset(main.source->source, token->offset.end))}, {"label", ": " + type}, {"kind", 1}}));
    }
    return ret;
}


Json
LanguageServer::find_code_actions(const std::string& file, const OffsetNoSource& range, const Json& only)
{
    const auto* analysis = workspace.find(file);
    auto ret = Json::array();
    for(const auto& x: find_actions(&workspace, file, range))
    {
        const auto kind = std::string{find_action_kind(x.kind)};
        const auto is_wanted = only.items().empty() || std::any_of(only.items().begin(), only.items().end(), [&kind](const Json& other)
        {
            return other.as_string().empty() || kind == other.as_string() || kind.starts_with(other.as_string() + ".");
        });
        if(is_wanted == false) { continue; }
        auto action = Json::object({{"title", x.title}, {"kind", kind}, {"edit", make_workspace_edit(x.edits)}});
        if(x.fixes) { action.set("diagnostics", Json::array({make_diagnostic(*analysis, analysis->diagnostics[*x.fixes])})); }
        if(x.rename_at && has_rename_command)
        {
            const auto after = apply_edits(file, workspace.read(file).value_or(""), x.edits);
            action.set("command", Json::object
            ({
                {"title", "Rename"}, {"command", "cz.renameAt"},
                {"arguments", Json::array({find_uri(file), make_position(position_from_offset(after, *x.rename_at))})}
            }));
        }
        ret.add(std::move(action));
    }
    return ret;
}


}
