#include "cz/completion.h"

#include <algorithm>
#include <map>
#include <set>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/scanner.h"
#include "cz/source_code.h"


namespace cz { namespace {


/// Placed in the code to find out what the compiler expects there. It can't be declared, since names starting with cz_ are reserved.
const std::string marker = "cz_completion";


bool
is_word(char c)
{
    return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || ('0' <= c && c <= '9') || c == '_';
}


struct Keyword
{
    std::string_view text;
    std::string_view snippet; // empty if it is the same as the text
};

constexpr Keyword keywords_in_declarations[] =
{
    {"func", "func ${1:name}($2)\n{\n    $0\n}"}, {"proc", "proc ${1:name}($2)\n{\n    $0\n}"}, {"struct", "struct ${1:Name}\n{\n    $0\n}"},
    {"enum", "enum ${1:Name} { $0 }"}, {"enum union", "enum union ${1:Name} { $0 }"}, {"trait", "trait ${1:Name}\n{\n    $0\n}"}, {"interface", "interface ${1:Name}\n{\n    $0\n}"}, {"const", ""}, {"type", ""}, {"alias", ""},
    {"export", ""}, {"from", "from ${1:module} import $0;"}, {"#define", "#define @${1:name}($2): Body\n{\n    #emit { $0 }\n}"}, {"#doc", "#doc { $0 }"},
    {"#test", "#test \"${1:name}\"\n{\n    $0\n}"}
};

constexpr Keyword keywords_in_structs[] =
{
    {"func", "func ${1:name}($2)\n{\n    $0\n}"}, {"proc", "proc mut ${1:name}($2)\n{\n    $0\n}"}, {"static", ""}, {"let", ""}, {"var", ""}, {"#doc", "#doc { $0 }"}, {"#imply_var", ""}
};

constexpr Keyword keywords_in_statements[] =
{
    {"let", ""}, {"var", ""}, {"const", ""}, {"if", "if($1)\n{\n    $0\n}"}, {"else", ""}, {"while", "while($1)\n{\n    $0\n}"}, {"for", "for($1)\n{\n    $0\n}"},
    {"switch", "switch($1)\n{\n    case $0\n}"}, {"case", ""}, {"default", "default:"}, {"return", ""}, {"break", "break;"}, {"continue", "continue;"}, {"use", ""},
    {"struct", ""}, {"enum", ""}, {"#assert", "#assert $0;"}, {"#check", "#check $0;"}, {"#check_false", "#check_false $0;"},
    {"#section", "#section \"${1:name}\"\n{\n    $0\n}"}
};

constexpr Keyword keywords_in_values[] = {{"true", ""}, {"false", ""}, {"null", ""}, {"move", ""}, {"mut", ""}, {"switch", "switch { $0 }"}, {"#generate", "#generate($0)"}, {"#embed", "#embed \"$0\""}};

constexpr std::string_view hash_keywords[] =
{
    "#all", "#array", "#as", "#assert", "#attribute", "#auto", "#base", "#bitset", "#body", "#case", "#check", "#check_false", "#define", "#dictionary", "#doc", "#embed", "#emit", "#extend", "#fixed", "#generate",
    "#imply_after", "#imply_require", "#imply_result", "#imply_var", "#many", "#mod", "#overload", "#range", "#section", "#test", "#undefined", "#values"
};

constexpr std::string_view documentation_tags[] = {"#param", "#return", "#see", "#example", "#module"};

constexpr std::string_view builtin_types[] =
{
    "int", "uint", "float", "bool", "string", "i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64", "f32", "f64"
};


bool
is_type(NameKind kind)
{
    return kind == NameKind::structure || kind == NameKind::interface || kind == NameKind::onion || kind == NameKind::enumeration || kind == NameKind::alias;
}


/// The parts of a call that has started
struct OpenCall
{
    std::size_t name; // index of the token with the name of the function
    std::size_t argument; // index of the argument, where the first could be from a pipeline
};


/// Goes back from the token to the ( that it is after
std::optional<OpenCall>
find_open_call(const std::vector<Token>& tokens, std::size_t end)
{
    std::size_t depth = 0;
    std::size_t argument = 0;
    auto has_placeholder = false;
    for(auto index = end; index > 1; index -= 1)
    {
        const auto type = tokens[index - 1].type;
        if(is_closing(type)) { depth += 1; }
        else if(is_opening(type) && depth > 0) { depth -= 1; }
        else if(depth > 0) { continue; }
        else if(type == TokenType::COMMA) { argument += 1; }
        else if(type == TokenType::DOLLAR) { has_placeholder = true; }
        else if(type == TokenType::LEFT_PAREN)
        {
            auto name = index - 2;
            if(tokens[name].type != TokenType::IDENTIFIER && tokens[name].type != TokenType::MACRO) { return std::nullopt; }
            auto first = name;
            while(first >= 2 && tokens[first - 1].type == TokenType::DOT && tokens[first - 2].type == TokenType::IDENTIFIER) { first -= 2; }
            const auto is_piped = first > 0 && tokens[first - 1].type == TokenType::PIPE && has_placeholder == false;
            return OpenCall{name, argument + (is_piped ? 1 : 0)};
        }
        else if(is_opening(type) || type == TokenType::SEMICOLON) { return std::nullopt; }
    }
    return std::nullopt;
}


struct Completer
{
    Workspace* workspace;
    std::string file;
    std::size_t offset; // of the word
    std::string source;
    std::vector<Token> tokens = {}; // of what is before the word
    CompletionList result = {};
    std::set<std::string> added = {};
    bool is_calling = true; // otherwise only the names of functions are added

    TokenType
    find_before(std::size_t count = 1) const
    {
        return tokens.size() > count ? tokens[tokens.size() - 1 - count].type : TokenType::EOF;
    }

    void
    add(Completion x)
    {
        if(added.insert(x.label).second) { result.items.emplace_back(std::move(x)); }
    }

    void
    add_keyword(std::string_view text, std::string_view snippet = "")
    {
        const auto label = std::string{text};
        add(Completion{CompletionKind::keyword, std::nullopt, label, std::string{snippet.empty() ? text : snippet}, snippet.find('$') != std::string_view::npos, "", ""});
    }

    template<std::size_t count>
    void
    add_keywords(const Keyword (&keywords)[count])
    {
        for(const auto& x: keywords) { add_keyword(x.text, x.snippet); }
    }

    static std::string
    make_call(const std::string& name, const FunctionDeclaration& function, std::size_t first_argument = 0)
    {
        std::vector<std::string> arguments;
        for(auto index = first_argument; index < function.parameters.size(); index += 1)
        {
            const auto& x = function.parameters[index];
            const auto label = x.argument_name.empty() ? "" : x.argument_name + ": ";
            arguments.emplace_back(fmt::format("{}{}${{{}:{}}}", label, x.is_mutable ? "mut " : "", arguments.size() + 1, x.name));
        }
        return fmt::format("{}({})", name, fmt::join(arguments, ", "));
    }

    /// Something that is declared, the module is only set if it needs to be imported
    void
    add_declared(const DeclaredName& x, const Analysis* other = nullptr, const Analysis* importing = nullptr)
    {
        auto item = Completion{CompletionKind::name, x.kind, x.name, x.name, false, x.code, x.documentation};
        const auto next = source.find_first_not_of(" \t", offset + (result.replaced.end - result.replaced.start));
        const auto has_arguments = next != std::string::npos && source[next] == '(';
        if(x.function != nullptr)
        {
            const auto is_piped = find_before() == TokenType::PIPE;
            // functions with the same name have different argument names
            item.label = signature_label(x.name, *x.function);
            const auto has_no_arguments = is_piped && x.function->parameters.size() <= 1;
            if(is_calling && has_arguments == false && has_no_arguments == false)
            {
                item.text = make_call(x.name, *x.function, is_piped ? 1 : 0);
                item.is_snippet = item.text.find('$') != std::string::npos;
            }
        }
        if(importing != nullptr)
        {
            const auto module = workspace->find_import_name(*importing, other->main_file);
            item.edits.emplace_back(cz::add_import(*importing, other->main_file, module, x.name));
            item.from_module = module;
        }
        add(std::move(item));
    }

    static std::string
    signature_label(const std::string& name, const FunctionDeclaration& function)
    {
        std::vector<std::string> names;
        for(const auto& x: function.parameters) { names.emplace_back(x.argument_name.empty() || x.argument_name == x.name ? x.name : x.argument_name + " " + x.name); }
        return fmt::format("{}({})", name, fmt::join(names, ", "));
    }

    /// Everything that is declared outside of functions and types, also if it isn't imported yet
    template<typename TPredicate>
    void
    add_symbols(const Analysis& analysis, TPredicate&& is_wanted)
    {
        for(const auto& [place, x]: analysis.declared)
        {
            if(place.file == file && x.container.empty() && x.kind != NameKind::variable && (x.kind == NameKind::module || is_wanted(x))) { add_declared(x); }
        }
        std::set<std::string> imported;
        for(const auto& import: analysis.main().module->imports)
        {
            for(const auto& name: import.names) { imported.insert(name.name); }
            const auto has_module_name = import.all && import.all->name.empty() == false; // then it is only used after that name
            if(import.is_export || import.is_for_templates || has_module_name) { continue; }
            for(const auto& [name, declared]: analysis.find_imported(import))
            {
                // the ones with a new name are declared in this file
                if(name == declared->name && is_wanted(*declared)) { add_declared(*declared); }
            }
        }
        for(const auto* other: workspace->find_importable(file)) { add_exported(analysis, *other, imported, is_wanted); }
        for(const auto& [name, x]: analysis.files)
        {
            const auto* other = name != file ? workspace->find(name) : nullptr;
            if(other != nullptr) { add_exported(analysis, *other, imported, is_wanted); }
        }
    }

    template<typename TPredicate>
    void
    add_exported(const Analysis& analysis, const Analysis& other, const std::set<std::string>& imported, TPredicate&& is_wanted)
    {
        for(const auto& [place, x]: other.declared)
        {
            const auto is_new = place.file == other.main_file && x.is_exported && x.container.empty() && imported.contains(x.name) == false;
            if(is_new && is_wanted(x)) { add_declared(x, &other, &analysis); }
        }
    }

    void
    add_types(const Analysis& analysis, const std::vector<std::string>& local_types)
    {
        for(const auto& x: local_types) { add(Completion{CompletionKind::type, NameKind::type_parameter, x, x, false, "", ""}); }
        for(const auto x: builtin_types) { add(Completion{CompletionKind::type, std::nullopt, std::string{x}, std::string{x}, false, "", ""}); }
        add_symbols(analysis, [](const DeclaredName& x) { return is_type(x.kind); });
    }

    static const DeclaredName*
    find_at(const Analysis& analysis, const Offset& declaration)
    {
        return analysis.find_declared({declaration.source->filename, declaration.start});
    }

    void
    add_field(const Analysis& analysis, const FieldInfo& field, bool is_in_literal)
    {
        const auto* declared = find_at(analysis, field.offset);
        add(Completion
        {
            CompletionKind::name, NameKind::field, field.name, is_in_literal ? field.name + ": " : field.name, false,
            fmt::format("{}: {}", field.name, field.type.to_string()), declared != nullptr ? declared->documentation : ""
        });
    }

    void
    add_functions(const Analysis& analysis, const StructInfo& structure, bool is_static)
    {
        for(const auto& x: structure.functions)
        {
            const auto* declared = find_at(analysis, x.offset);
            if(x.declaration->is_static == is_static && declared != nullptr) { add_declared(*declared); }
        }
    }

    /// Everything in a value with the type, also from the structs it extends
    void
    add_members(const Analysis& analysis, const Type& type, bool is_in_literal)
    {
        const auto* structure = type.kind == TypeKind::pointer ? type.pointer->type.structure : type.structure;
        std::set<std::string> written;
        if(is_in_literal) { written = find_written_fields(); }
        while(structure != nullptr)
        {
            for(const auto& field: structure->fields)
            {
                if((is_in_literal && field.is_embedded) || written.contains(field.name)) { continue; }
                add_field(analysis, field, is_in_literal);
            }
            if(is_in_literal == false) { add_functions(analysis, *structure, false); }
            const auto* extended = structure->find_embedded();
            structure = extended != nullptr ? extended->type.structure : nullptr;
        }
    }

    /// The names before a : in the {} that the word is in
    std::set<std::string>
    find_written_fields() const
    {
        IgnoreAll ignore;
        const auto after = scan_tokens(std::make_shared<Source>(file, source), &ignore).tokens;
        auto first = tokens.size() - 1;
        for(std::size_t depth = 0; first > 0; first -= 1)
        {
            const auto type = tokens[first - 1].type;
            if(is_closing(type)) { depth += 1; }
            else if(is_opening(type) && depth == 0) { break; }
            else if(is_opening(type)) { depth -= 1; }
        }
        std::set<std::string> ret;
        std::size_t depth = 0;
        for(auto index = first; index + 1 < after.size(); index += 1)
        {
            if(is_closing(after[index].type) && depth == 0) { break; }
            if(is_opening(after[index].type)) { depth += 1; }
            if(is_closing(after[index].type)) { depth -= 1; }
            if(depth == 0 && after[index + 1].type == TokenType::COLON) { ret.insert(std::string{after[index].lexeme}); }
        }
        return ret;
    }

    struct IgnoreAll : ErrorHandler
    {
        void on_errors(const Offset&, const std::vector<std::string>&) override {}
        void on_warnings(const Offset&, const std::vector<std::string>&) override {}
        void on_notes(const Offset&, const std::vector<std::string>&) override {}
    };

    /// Values in a enum or variants in a union
    void
    add_static_members(const Analysis& analysis, const Type& any_type, const std::string& start = "")
    {
        const auto type = any_type.underlying();
        if(type.kind == TypeKind::enumeration)
        {
            for(const auto& x: type.enumeration->values)
            {
                const auto* declared = find_at(analysis, x.offset);
                add(Completion{CompletionKind::name, NameKind::enum_value, start + x.name, start + x.name, false, type.to_string(), declared != nullptr ? declared->documentation : ""});
            }
        }
        if(type.kind == TypeKind::onion)
        {
            for(const auto* x: type.onion->variants)
            {
                const auto* declared = find_at(analysis, x->offset);
                add(Completion{CompletionKind::name, NameKind::variant, start + x->name, start + x->name, false, declared != nullptr ? declared->code : "", declared != nullptr ? declared->documentation : ""});
            }
        }
        if(type.kind == TypeKind::structure && start.empty()) { add_functions(analysis, *type.structure, true); }
    }

    /// After `name.` for a module that is imported with a name
    void
    add_names_in_module(const Analysis& analysis, const std::string& module, UnknownName::Kind kind)
    {
        for(const auto& import: analysis.main().module->imports)
        {
            if(import.all.has_value() == false || import.all->name != module) { continue; }
            for(const auto& [name, declared]: analysis.find_imported(import))
            {
                const auto is_wanted = kind == UnknownName::Kind::type ? is_type(declared->kind)
                    : kind == UnknownName::Kind::trait ? declared->kind == NameKind::trait || declared->kind == NameKind::interface
                    : declared->kind != NameKind::trait;
                if(is_wanted) { add_declared(*declared); }
            }
        }
    }

    void
    add_unknown(const Analysis& analysis, const UnknownName& x)
    {
        if(const auto dot = x.name.find('.'); dot != std::string::npos)
        {
            add_names_in_module(analysis, x.name.substr(0, dot), x.kind);
            return;
        }
        switch(x.kind)
        {
        case UnknownName::Kind::type: add_types(analysis, x.local_types); break;
        case UnknownName::Kind::trait: add_symbols(analysis, [](const DeclaredName& name) { return name.kind == NameKind::trait || name.kind == NameKind::interface; }); break;
        case UnknownName::Kind::member: add_members(analysis, x.owner, x.is_field); break;
        case UnknownName::Kind::static_member: add_static_members(analysis, x.owner); break;
        case UnknownName::Kind::value:
            for(const auto& variable: x.variables)
            {
                add(Completion{CompletionKind::name, NameKind::variable, variable.name, variable.name, false, fmt::format("{}: {}", variable.name, variable.type.to_string()), ""});
            }
            add_values(analysis);
            break;
        }
    }

    void
    add_values(const Analysis& analysis)
    {
        const auto before = find_before();
        const auto is_statement = before == TokenType::LEFT_BRACE || before == TokenType::RIGHT_BRACE || before == TokenType::SEMICOLON || before == TokenType::COLON || before == TokenType::RIGHT_PAREN;
        if(is_statement) { add_keywords(keywords_in_statements); }
        add_keywords(keywords_in_values);
        add_symbols(analysis, [](const DeclaredName& name) { return name.kind != NameKind::trait; });
    }

    /// The names of arguments that could be next, like `to: `
    void
    add_argument_names(const Analysis& analysis)
    {
        const auto before = find_before();
        const auto call = before == TokenType::LEFT_PAREN || before == TokenType::COMMA ? find_open_call(tokens, tokens.size() - 1) : std::nullopt;
        if(call.has_value() == false) { return; }
        const auto name = tokens[call->name].offset.start;
        for(const auto& [place, functions]: analysis.calls)
        {
            if(place != name) { continue; }
            for(const auto* function: functions)
            {
                if(call->argument >= function->parameters.size()) { continue; }
                const auto& x = function->parameters[call->argument];
                if(x.argument_name.empty()) { continue; }
                const auto label = x.argument_name + ": ";
                add(Completion{CompletionKind::argument, std::nullopt, label, label, false, fmt::format("{}: {}", x.name, type_to_source(x.type)), ""});
            }
        }
    }

    /// The } for blocks that never end, since everything after it is a part of them and nothing is known about code that isn't complete
    static std::string
    find_missing_blocks(const std::vector<Token>& all)
    {
        std::size_t open = 0;
        for(const auto& x: all)
        {
            if(x.type == TokenType::LEFT_BRACE) { open += 1; }
            else if(x.type == TokenType::RIGHT_BRACE && open > 0) { open -= 1; }
        }
        return std::string(open, '}');
    }

    /// Is the { at the index the start of the fields in a struct, and not a block? A name before it is only found in some places.
    bool
    is_struct_literal(std::size_t index) const
    {
        const auto is_value_after = [](TokenType x)
        {
            return x == TokenType::LEFT_PAREN || x == TokenType::LEFT_BRACKET || x == TokenType::COMMA || x == TokenType::EQUAL || x == TokenType::RETURN;
        };
        if(index == 0) { return false; }
        const auto before = tokens[index - 1].type;
        if(before == TokenType::IDENTIFIER) { return index > 1 && is_value_after(tokens[index - 2].type); }
        return is_value_after(before) || before == TokenType::COLON;
    }

    /// Everything that needs to be closed for the code before the word to be a complete statement
    std::string
    find_missing_end(bool include_structs) const
    {
        std::string ret;
        std::vector<TokenType> closed;
        for(auto index = tokens.size() - 1; index > 0; index -= 1)
        {
            const auto type = tokens[index - 1].type;
            if(is_closing(type)) { closed.emplace_back(type); }
            else if(is_opening(type) == false)
            {
                if(type == TokenType::SEMICOLON && closed.empty()) { break; }
            }
            else if(closed.empty() == false) { closed.pop_back(); }
            else if(type == TokenType::LEFT_BRACE)
            {
                if(include_structs == false || is_struct_literal(index - 1) == false) { break; }
                ret += "}";
            }
            else { ret += type == TokenType::LEFT_BRACKET ? "]" : ")"; }
        }
        return ret;
    }

    /// It could be in a module, `name.marker`
    static bool
    is_marker(const UnknownName& x)
    {
        return x.name == marker || x.name.ends_with("." + std::string{marker});
    }

    /// Returns null if nothing is found
    std::unique_ptr<Analysis>
    find_with_marker()
    {
        const auto end = result.replaced.end;
        const auto missing = find_missing_end(false);
        std::vector<std::string> suffixes = {"", ";", missing + ";", ": 0", ": 0}" + missing + ";", ": 0" + find_missing_end(true) + ";", "}" + missing + ";", ": break;", " {}", ") {}", ": int;"};
        for(const auto& suffix: suffixes)
        {
            auto changed = source.substr(0, offset) + marker + suffix + source.substr(end);
            IgnoreAll ignore;
            changed += "\n" + find_missing_blocks(scan_tokens(std::make_shared<Source>(file, changed), &ignore).tokens);
            auto analysis = workspace->analyze_changed(file, {{file, changed}});
            const auto has_marker = [this](const OffsetNoSource& x) { return x.start <= offset && offset < x.end; };
            const auto is_known = std::any_of(analysis->unknown.begin(), analysis->unknown.end(), &is_marker)
                || std::any_of(analysis->expected.begin(), analysis->expected.end(), [&](const auto& x) { return has_marker(x.first); });
            if(is_known) { return analysis; }
        }
        return nullptr;
    }

    /// Is it in a string or comment? Then there is nothing to suggest.
    bool
    is_in_text(const AnalyzedFile& scanned, std::size_t where) const
    {
        const auto* token = scanned.find_token(where > 0 ? where - 1 : 0);
        std::size_t start = 0;
        if(token != nullptr)
        {
            const auto is_text = token->type == TokenType::STRING || token->type == TokenType::FORMAT_TEXT || token->type == TokenType::DOC_TEXT;
            if(where <= token->offset.end) { return is_text && where > token->offset.start && (token->type != TokenType::STRING || where < token->offset.end); }
            start = token->offset.end;
        }
        const auto gap = source.substr(start, where - start);
        const auto line = gap.rfind("//");
        const auto block = gap.rfind("/*");
        return (line != std::string::npos && gap.find('\n', line) == std::string::npos) || (block != std::string::npos && gap.find("*/", block) == std::string::npos);
    }

    /// `from module import a, |`
    bool
    add_import(const Analysis& analysis)
    {
        // what already is written of the path
        std::string folders;
        auto from = tokens.size() - 1;
        while(from >= 2 && tokens[from - 1].type == TokenType::SLASH && tokens[from - 2].type == TokenType::IDENTIFIER)
        {
            folders = std::string{tokens[from - 2].lexeme} + "/" + folders;
            from -= 2;
        }
        if(from > 0 && tokens[from - 1].type == TokenType::FROM)
        {
            std::set<std::string> modules;
            for(const auto* x: workspace->find_importable(file)) { modules.insert(workspace->find_import_name(analysis, x->main_file)); }
            for(const auto& [name, x]: analysis.files) { if(name != file) { modules.insert(workspace->find_import_name(analysis, name)); } }
            for(const auto& x: modules)
            {
                if(x.starts_with(folders) == false) { continue; }
                const auto rest = x.substr(folders.size());
                add(Completion{CompletionKind::module, std::nullopt, rest, rest, false, "", ""});
            }
            return true;
        }

        auto index = tokens.size() - 1;
        std::set<std::string> written;
        const auto is_in_list = [](TokenType x) { return x == TokenType::COLON || x == TokenType::HASH_ALL || x == TokenType::IDENTIFIER || x == TokenType::MACRO || x == TokenType::COMMA || x == TokenType::LEFT_BRACKET || x == TokenType::RIGHT_BRACKET; };
        while(index > 0 && is_in_list(tokens[index - 1].type))
        {
            index -= 1;
            written.insert(std::string{tokens[index].lexeme});
        }
        if(index < 3 || (tokens[index - 1].type != TokenType::IMPORT && tokens[index - 1].type != TokenType::EXPORT)) { return false; }
        const auto is_file = tokens[index - 2].type == TokenType::STRING;
        auto name = is_file ? std::get<std::string>(tokens[index - 2].literal) : std::string{tokens[index - 2].lexeme};
        auto start = index - 2;
        while(is_file == false && start >= 2 && tokens[start - 1].type == TokenType::SLASH)
        {
            name = std::string{tokens[start - 2].lexeme} + "/" + name;
            start -= 2;
        }
        if(start == 0 || tokens[start - 1].type != TokenType::FROM) { return false; }
        const auto module = workspace->find_module(file, name, is_file);
        const auto* other = module ? workspace->find(*module) : nullptr;
        // the new name can be anything
        if(other == nullptr || find_before() == TokenType::COLON) { return true; }
        if(written.empty()) { add_keyword("#all"); }
        for(const auto& [place, x]: other->declared)
        {
            if(place.file != other->main_file || x.is_exported == false || x.container.empty() == false || written.contains(x.name)) { continue; }
            add(Completion{CompletionKind::name, x.kind, x.name, x.name, false, x.code, x.documentation});
        }
        return true;
    }

    /// The {} that the word is directly in, or nullopt if it isn't in one
    std::optional<std::size_t>
    find_block() const
    {
        std::size_t depth = 0;
        for(auto index = tokens.size() - 1; index > 0; index -= 1)
        {
            const auto type = tokens[index - 1].type;
            if(is_closing(type)) { depth += 1; }
            else if(is_opening(type) && depth == 0) { return index - 1; }
            else if(is_opening(type)) { depth -= 1; }
        }
        return std::nullopt;
    }

    bool
    is_in_struct(std::size_t block) const
    {
        for(auto index = block; index > 0; index -= 1)
        {
            const auto type = tokens[index - 1].type;
            if(type == TokenType::STRUCT || type == TokenType::TRAIT || type == TokenType::INTERFACE) { return true; }
            if(type == TokenType::SEMICOLON || type == TokenType::RIGHT_PAREN || is_opening(type) || type == TokenType::RIGHT_BRACE) { return false; }
        }
        return false;
    }

    /// `#overload func name { a, | }`
    bool
    add_overload(const Analysis& analysis, std::size_t block)
    {
        if(block < 3 || tokens[block - 3].type != TokenType::HASH_OVERLOAD || find_before() == TokenType::DOT) { return false; }
        const auto is_func = tokens[block - 2].type == TokenType::FUNC;
        // the overload can't have itself in it
        std::set<std::string> written = {std::string{tokens[block - 1].lexeme}};
        for(auto index = block + 1; index < tokens.size(); index += 1) { written.insert(std::string{tokens[index].lexeme}); }
        is_calling = false;
        add_symbols(analysis, [&](const DeclaredName& x)
        {
            const auto is_function = x.function != nullptr && (is_func == false || x.function->kind == FunctionKind::func);
            const auto is_overload = x.kind == NameKind::overload && (is_func == false || x.code.starts_with("#overload func"));
            return (is_function || is_overload) && written.contains(x.name) == false;
        });
        return true;
    }

    void
    run()
    {
        const auto* analysis = workspace->find(file);
        if(analysis == nullptr) { return; }
        const auto start = offset > 0 ? source[offset - 1] : '\0';
        const auto has_prefix = start == '#' || start == '@';
        if(is_in_text(analysis->main(), has_prefix ? offset - 1 : offset) && start != '#') { return; }

        IgnoreAll ignore;
        tokens = scan_tokens(std::make_shared<Source>(file, source.substr(0, has_prefix ? offset - 1 : offset)), &ignore).tokens;
        if(has_prefix)
        {
            offset -= 1;
            result.replaced.start -= 1;
        }
        if(start == '#')
        {
            const auto is_documentation = is_in_text(analysis->main(), offset) || find_before() == TokenType::DOC_START;
            if(is_documentation) { for(const auto x: documentation_tags) { add_keyword(x); } }
            else { for(const auto x: hash_keywords) { add_keyword(x); } }
            return;
        }
        if(add_import(*analysis)) { return; }
        if(start == '@')
        {
            add_symbols(*analysis, [](const DeclaredName& x) { return x.kind == NameKind::macro; });
            return;
        }

        const auto before = find_before();
        const auto is_first = before == TokenType::EOF || before == TokenType::SEMICOLON || before == TokenType::RIGHT_BRACE || before == TokenType::DOC_END || before == TokenType::RIGHT_BRACKET;
        const auto block = find_block();
        if(block.has_value() == false && (is_first || before == TokenType::EXPORT))
        {
            add_keywords(keywords_in_declarations);
            return;
        }
        if(block && tokens[*block].type == TokenType::LEFT_BRACE && (is_first || before == TokenType::LEFT_BRACE) && is_in_struct(*block))
        {
            add_keywords(keywords_in_structs);
            return;
        }

        if(block && add_overload(*analysis, *block)) { return; }

        const auto found = find_with_marker();
        if(found == nullptr)
        {
            // after a dot there is nothing else that could be used
            if(before != TokenType::DOT && before != TokenType::QUESTION_DOT && before != TokenType::LET && before != TokenType::VAR && before != TokenType::CONST) { add_values(*analysis); }
            return;
        }
        add_argument_names(*found);
        for(const auto& [range, type]: found->expected)
        {
            if(range.start <= offset && offset < range.end)
            {
                const auto is_case = before == TokenType::CASE || before == TokenType::DOT;
                add_static_members(*found, type, is_case ? "" : ".");
            }
        }
        const auto is_after_dot = before == TokenType::DOT || before == TokenType::QUESTION_DOT;
        for(const auto& x: found->unknown)
        {
            const auto is_member = x.kind == UnknownName::Kind::member || x.kind == UnknownName::Kind::static_member;
            if(x.name == marker ? is_after_dot == false || is_member : is_marker(x)) { add_unknown(*found, x); }
        }
    }
};


std::string
code_block(const std::string& code)
{
    return fmt::format("```cz\n{}\n```", code);
}


Signature
make_signature(const FunctionDeclaration& function, const DeclaredName* declared)
{
    auto ret = Signature{function.name + "(", declared != nullptr ? declared->documentation : "", {}};
    for(const auto& x: function.parameters)
    {
        if(ret.parameters.empty() == false) { ret.label += ", "; }
        const auto start = ret.label.size();
        const auto name = x.argument_name.empty() || x.argument_name == x.name ? "" : x.argument_name + " ";
        ret.label += fmt::format("{}{}{}: {}", x.is_mutable ? "mut " : x.is_moved ? "move " : "", name, x.name, type_to_source(x.type));
        std::string documentation;
        if(function.documentation != nullptr)
        {
            for(const auto& tag: function.documentation->parameters)
            {
                if(tag.name == x.name) { documentation = tag.text; }
            }
        }
        ret.parameters.emplace_back(Signature::Parameter{{start, ret.label.size()}, std::move(documentation)});
    }
    ret.label += ")" + (function.return_type ? ": " + type_to_source(*function.return_type) : "");
    return ret;
}


}}


namespace cz
{


CompletionList
complete(Workspace* workspace, const std::string& file, std::size_t offset)
{
    auto source = workspace->read(file);
    if(source.has_value() == false) { return {}; }
    auto end = std::min(offset, source->size());
    auto start = end;
    while(start > 0 && is_word((*source)[start - 1])) { start -= 1; }
    // it is a number
    if(start < end && '0' <= (*source)[start] && (*source)[start] <= '9') { return {}; }
    while(end < source->size() && is_word((*source)[end])) { end += 1; }
    auto completer = Completer{workspace, file, start, std::move(*source)};
    completer.result.replaced = {start, end};
    completer.run();
    return std::move(completer.result);
}


std::optional<SignatureHelp>
find_signatures(Workspace* workspace, const std::string& file, std::size_t offset)
{
    const auto source = workspace->read(file);
    if(source.has_value() == false) { return std::nullopt; }
    Completer::IgnoreAll ignore;
    const auto tokens = scan_tokens(std::make_shared<Source>(file, source->substr(0, offset)), &ignore).tokens;
    const auto call = find_open_call(tokens, tokens.size() - 1);
    if(call.has_value() == false) { return std::nullopt; }
    const auto name = tokens[call->name].offset.start;

    const auto* current = workspace->find(file);
    auto ret = SignatureHelp{{}, 0, call->argument};
    if(tokens[call->name].type == TokenType::MACRO)
    {
        for(const auto& place: current->graph.find_declarations({file, name}))
        {
            if(const auto* declared = current->find_declared(place)) { ret.signatures.emplace_back(Signature{declared->code, declared->documentation, {}}); }
        }
        return ret.signatures.empty() ? std::nullopt : std::optional{ret};
    }

    const auto add = [&](const Analysis& analysis)
    {
        for(const auto& [place, functions]: analysis.calls)
        {
            if(place != name || ret.signatures.empty() == false) { continue; }
            for(const auto* x: functions)
            {
                ret.signatures.emplace_back(make_signature(*x, analysis.find_declared({x->offset.source->filename, x->offset.start})));
            }
        }
    };
    add(*current);
    if(ret.signatures.empty())
    {
        // the call isn't complete yet, and the arguments don't matter
        auto completer = Completer{workspace, file, offset, *source, tokens};
        const auto missing = completer.find_missing_end(false);
        const auto after_name = tokens[call->name].offset.end;
        for(const auto& suffix: {"()" + missing.substr(std::min<std::size_t>(1, missing.size())) + ";", std::string{"()"}})
        {
            auto changed = source->substr(0, after_name) + suffix + source->substr(offset);
            changed += "\n" + Completer::find_missing_blocks(scan_tokens(std::make_shared<Source>(file, changed), &ignore).tokens);
            const auto analysis = workspace->analyze_changed(file, {{file, changed}});
            add(*analysis);
        }
    }
    if(ret.signatures.empty()) { return std::nullopt; }

    for(std::size_t index = 0; index < ret.signatures.size(); index += 1)
    {
        if(ret.signatures[index].parameters.size() > call->argument)
        {
            ret.active_signature = index;
            break;
        }
    }
    return ret;
}


std::string
find_variable_type(const Analysis& analysis, std::size_t declaration)
{
    const auto found = analysis.variables.find(declaration);
    if(found == analysis.variables.end()) { return ""; }
    std::vector<std::string> names;
    for(const auto& x: found->second)
    {
        const auto name = x.to_string();
        if(std::find(names.begin(), names.end(), name) == names.end()) { names.emplace_back(name); }
    }
    return fmt::format("{}", fmt::join(names, " | "));
}


std::optional<Hover>
find_hover(const Analysis& analysis, std::size_t offset)
{
    const auto* token = analysis.main().find_name(offset);
    if(token == nullptr) { return std::nullopt; }
    const auto place = Place{analysis.main_file, token->offset.start};
    const auto range = OffsetNoSource{token->offset.start, token->offset.end};
    if(const auto module = analysis.imported_files.find(place); module != analysis.imported_files.end())
    {
        const auto& documentation = analysis.files.at(module->second).module->documentation;
        return Hover{range, code_block(fmt::format("from {}", analysis.files.at(module->second).module->name)) + (documentation != nullptr ? "\n\n" + documentation->text : "")};
    }

    if(const auto embedded = analysis.embedded_files.find(place); embedded != analysis.embedded_files.end())
    {
        const auto& content = embedded->second->content;
        if(content == nullptr) { return std::nullopt; }
        return Hover{range, code_block(fmt::format("#embed \"{}\"", embedded->second->name)) + fmt::format("\n\n{} bytes", content->size())};
    }

    constexpr std::size_t max_count = 4;
    std::vector<std::string> parts;
    for(const auto& declaration: analysis.graph.find_declarations(place))
    {
        const auto* declared = analysis.find_declared(declaration);
        if(declared == nullptr || parts.size() >= max_count) { continue; }
        auto code = declared->code;
        if(declared->kind == NameKind::variable)
        {
            const auto type = declaration.file == analysis.main_file ? find_variable_type(analysis, declaration.offset) : "";
            const auto* before = analysis.files.at(declaration.file).find_token(declaration.offset) - 1;
            const auto has_kind = declaration.offset > 0 && (before->type == TokenType::LET || before->type == TokenType::VAR || before->type == TokenType::CONST);
            code = fmt::format("{}{}{}", has_kind ? std::string{before->lexeme} + " " : "", declared->name, type.empty() ? "" : ": " + type);
        }
        else if(declared->type.has_value() == false && declared->kind == NameKind::parameter && declaration.file == analysis.main_file)
        {
            // a function without a name, where the type isn't written
            const auto type = find_variable_type(analysis, declaration.offset);
            if(type.empty() == false) { code = fmt::format("{}: {}", declared->name, type); }
        }
        const auto is_member = declared->container.empty() == false && (declared->kind == NameKind::field || declared->kind == NameKind::method || declared->kind == NameKind::variant);
        if(is_member) { code = fmt::format("// in {}\n{}", declared->container, code); }
        else if(declaration.file != analysis.main_file) { code = fmt::format("// from {}\n{}", analysis.files.at(declaration.file).module->name, code); }
        parts.emplace_back(code_block(code) + (declared->documentation.empty() ? "" : "\n\n" + declared->documentation));
    }
    if(parts.empty()) { return std::nullopt; }
    return Hover{range, fmt::format("{}", fmt::join(parts, "\n\n---\n\n"))};
}


}
