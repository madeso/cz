#include "cz/analysis.h"

#include <algorithm>
#include <set>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/documentation.h"
#include "cz/scanner.h"
#include "cz/source_code.h"


namespace cz { namespace {


struct CollectDiagnostics : ErrorHandler
{
    std::vector<Diagnostic> diagnostics;

    static PlaceRange
    to_place(const Offset& offset)
    {
        return {offset.source->filename, {offset.start, std::max(offset.start, offset.end)}};
    }

    void
    add(const Offset& where, const std::vector<std::string>& messages, bool is_error)
    {
        diagnostics.emplace_back(Diagnostic{to_place(where), is_error, fmt::format("{}", fmt::join(messages, "\n")), {}});
    }

    void
    on_errors(const Offset& where, const std::vector<std::string>& messages) override
    {
        add(where, messages, true);
    }

    void
    on_warnings(const Offset& where, const std::vector<std::string>& messages) override
    {
        add(where, messages, false);
    }

    void
    on_notes(const Offset& where, const std::vector<std::string>& messages) override
    {
        if(diagnostics.empty()) { return; }
        diagnostics.back().notes.emplace_back(Diagnostic::Note{to_place(where), fmt::format("{}", fmt::join(messages, "\n"))});
    }
};


struct IgnoreErrors : ErrorHandler
{
    void on_errors(const Offset&, const std::vector<std::string>&) override {}
    void on_warnings(const Offset&, const std::vector<std::string>&) override {}
    void on_notes(const Offset&, const std::vector<std::string>&) override {}
};


/// How to find where a declaration ends
enum class RangeKind
{
    item, // before a , or whatever is around it
    statement, // after the ;
    block // after the first {} or ;
};


/// Where a statement that starts with the token ends, returns the index of the last token
std::size_t
find_statement_end(const std::vector<Token>& tokens, std::size_t first, StatementType type)
{
    const auto is_block = type == StatementType::block_statement || type == StatementType::if_statement || type == StatementType::while_statement
        || type == StatementType::for_statement || type == StatementType::foreach_statement || type == StatementType::switch_statement || type == StatementType::use_statement
        || type == StatementType::section_statement;
    std::size_t depth = 0;
    for(auto index = first; index + 1 < tokens.size(); index += 1)
    {
        const auto current = tokens[index].type;
        const auto next = tokens[index + 1].type;
        if(depth == 0 && is_closing(current)) { return index > first ? index - 1 : first; }
        if(is_opening(current)) { depth += 1; }
        if(is_closing(current)) { depth -= 1; }
        const auto can_end = current == TokenType::SEMICOLON || (is_block && current == TokenType::RIGHT_BRACE);
        if(depth == 0 && can_end && next != TokenType::ELSE && next != TokenType::WITH) { return index; }
    }
    return first;
}


/// Everything that belongs to the declaration with a name
OffsetNoSource
find_range(const std::vector<Token>& tokens, std::size_t name, RangeKind kind)
{
    auto first = name;
    while(first > 0)
    {
        const auto type = tokens[first - 1].type;
        const auto is_end = type == TokenType::SEMICOLON || type == TokenType::RIGHT_BRACE || type == TokenType::LEFT_BRACE || type == TokenType::DOC_END
            || type == TokenType::DOC_EXAMPLE || type == TokenType::COMMA || type == TokenType::LEFT_PAREN || (kind == RangeKind::item && type == TokenType::LESS);
        if(is_end) { break; }
        first -= 1;
        if(type == TokenType::HASH_ATTRIBUTE)
        {
            // it belongs to the declaration before this
            while(first < name && tokens[first].type != TokenType::RIGHT_BRACKET) { first += 1; }
            first = std::min(first + 1, name);
            break;
        }
    }

    auto last = name;
    std::size_t depth = 0;
    for(auto index = name + 1; index + 1 < tokens.size(); index += 1)
    {
        const auto type = tokens[index].type;
        const auto next = tokens[index + 1].type;
        if(depth == 0 && (is_closing(type) || (kind == RangeKind::item && (type == TokenType::COMMA || type == TokenType::GREATER)))) { break; }
        last = index;
        if(is_opening(type)) { depth += 1; }
        if(is_closing(type)) { depth -= 1; }
        if(depth == 0 && type == TokenType::SEMICOLON) { break; }
        // the first {} could also be a type without a name, before the code
        const auto is_done = kind == RangeKind::block && depth == 0 && type == TokenType::RIGHT_BRACE && next != TokenType::LEFT_BRACE;
        if(is_done) { break; }
    }
    return {tokens[first].offset.start, tokens[last].offset.end};
}


std::string
describe_documentation(const Documentation* x)
{
    if(x == nullptr) { return ""; }
    auto ret = x->text;
    const auto add = [&ret](const std::string& text) { ret += (ret.empty() ? "" : "\n\n") + text; };
    std::vector<std::string> parameters;
    for(const auto& parameter: x->parameters) { parameters.emplace_back(fmt::format("- `{}` {}", parameter.name, parameter.text)); }
    if(parameters.empty() == false) { add(fmt::format("{}", fmt::join(parameters, "\n"))); }
    if(x->result) { add("**Returns** " + x->result->text); }
    for(const auto& example: x->examples)
    {
        add(fmt::format("**Example**{}{}\n\n```cz\n{}\n```", example.title.empty() ? "" : " ", example.title, example.source));
    }
    return ret;
}


/// Finds everything that is declared in a module, except for variables
struct DeclarationFinder
{
    Analysis* analysis;
    const Module& module;
    const AnalyzedFile& file;

    std::optional<std::size_t>
    find_token(const Offset& offset, const std::string& name) const
    {
        const auto* token = offset.source == module.source || offset.source->filename == module.source->filename ? file.find_token(offset.start) : nullptr;
        return token != nullptr && token->offset.start == offset.start && token->lexeme == name ? std::optional{static_cast<std::size_t>(token - file.tokens.data())} : std::nullopt;
    }

    /// Returns null if it isn't in the source
    DeclaredName*
    add
    (
        NameKind kind, const std::string& name, const Offset& offset, RangeKind range, const std::string& container, std::string code,
        const std::shared_ptr<const Documentation>& documentation = nullptr, bool is_exported = false
    )
    {
        const auto token = find_token(offset, name);
        if(token.has_value() == false) { return nullptr; }
        const auto place = Place{file.source->filename, offset.start};
        analysis->graph.names.insert({place, name});
        auto declared = DeclaredName{kind, name, place, find_range(file.tokens, *token, range), container, is_exported, std::move(code), describe_documentation(documentation.get())};
        return &analysis->declared.insert_or_assign(place, std::move(declared)).first->second;
    }

    void
    set_type(DeclaredName* declared, const TypeName& type) const
    {
        const auto is_written = type.kind != TypeNameKind::automatic || (type.offset.end > type.offset.start && file.source->source[type.offset.start] == '#');
        if(declared != nullptr && is_written) { declared->type = PlaceRange{file.source->filename, {type.offset.start, type.offset.end}}; }
    }

    void
    add_type_parameters(const std::vector<TypeParameter>& parameters, const std::string& container, const Documentation* documentation, const std::optional<OffsetNoSource>& range)
    {
        for(const auto& x: parameters)
        {
            std::vector<std::string> traits;
            for(const auto& trait: x.traits) { traits.emplace_back(type_to_source(trait)); }
            const auto code = traits.empty() ? x.name : fmt::format("{}: {}", x.name, fmt::join(traits, " + "));
            // it can be used everywhere in what it belongs to
            if(auto* added = add(NameKind::type_parameter, x.name, x.offset, RangeKind::item, container, code); added != nullptr)
            {
                add_parameter_text(added, x.name, documentation);
                if(range) { added->range = *range; }
            }
        }
    }

    void
    add_parameter_text(DeclaredName* declared, const std::string& name, const Documentation* documentation) const
    {
        if(documentation == nullptr) { return; }
        for(const auto& x: documentation->parameters)
        {
            if(x.name != name) { continue; }
            declared->documentation = x.text;
            add_use(x.offset, name, declared->place);
        }
    }

    void
    add_use(const Offset& offset, const std::string& name, const Place& declaration) const
    {
        const auto place = Place{offset.source->filename, offset.start};
        analysis->graph.names.insert({place, name});
        analysis->graph.names.insert({declaration, name});
        analysis->graph.declarations[place].insert(declaration);
    }

    void
    add_function(const FunctionDeclaration& x, NameKind kind, const std::string& container)
    {
        auto* declared = add(kind, x.name, x.offset, RangeKind::block, container, function_to_source(x), x.documentation, x.is_exported);
        const auto range = declared != nullptr ? std::optional{declared->range} : std::nullopt;
        if(declared != nullptr) { declared->function = &x; }
        add_type_parameters(x.type_parameters, x.name, x.documentation.get(), range);
        for(const auto& parameter: x.parameters)
        {
            const auto code = fmt::format("{}{}: {}", parameter.is_mutable ? "mut " : parameter.is_moved ? "move " : "", parameter.name, type_to_source(parameter.type));
            auto* added = add(NameKind::parameter, parameter.name, parameter.offset, RangeKind::item, x.name, code);
            if(added == nullptr) { continue; }
            set_type(added, parameter.type);
            add_parameter_text(added, parameter.name, x.documentation.get());

            // the name in calls could be written before it
            const auto token = find_token(parameter.offset, parameter.name);
            const auto has_name = parameter.argument_name.empty() == false && parameter.argument_name != parameter.name && *token > 0;
            if(has_name && file.tokens[*token - 1].lexeme == parameter.argument_name)
            {
                const auto& name = file.tokens[*token - 1].offset;
                const auto place = Place{file.source->filename, name.start};
                analysis->graph.names.insert({place, parameter.argument_name});
                analysis->declared.insert_or_assign(place, DeclaredName
                {
                    NameKind::parameter, parameter.argument_name, place, {name.start, parameter.offset.end}, x.name, false,
                    fmt::format("{} {}: {}", parameter.argument_name, parameter.name, type_to_source(parameter.type)), "the name of a argument"
                });
            }
        }
        add_types(x.structs, x.unions, x.typedefs, x.enums, x.name);
    }

    void
    add_fields(const std::vector<FieldDeclaration>& fields, const std::string& container)
    {
        for(const auto& x: fields)
        {
            // a extended struct has no name of its own
            if(x.is_embedded == false) { set_type(add(NameKind::field, x.name, x.offset, RangeKind::item, container, field_to_source(x), x.documentation), x.type); }
            add_anonymous(x.type, container);
        }
    }

    void
    add_anonymous(const TypeName& type, const std::string& container)
    {
        if(type.fields != nullptr) { add_fields(*type.fields, container); }
        if(type.onion != nullptr) { add_variants(type.onion->variants, container); }
    }

    void
    add_variants(const std::vector<VariantDeclaration>& variants, const std::string& container)
    {
        for(const auto& x: variants)
        {
            // without fields it is the name of a struct
            if(x.fields.has_value() == false) { continue; }
            add(NameKind::variant, x.name, x.offset, RangeKind::item, container, variant_to_source(x), x.documentation);
            add_fields(*x.fields, x.name);
        }
    }

    void
    add_types
    (
        const std::vector<StructDeclaration>& structs, const std::vector<UnionDeclaration>& unions, const std::vector<TypedefDeclaration>& typedefs,
        const std::vector<EnumDeclaration>& enums, const std::string& container
    )
    {
        const auto add_type = [&](NameKind kind, const auto& x, RangeKind range, std::string code)
        {
            const auto* declared = add(kind, x.name, x.offset, range, container, std::move(code), x.documentation, x.is_exported);
            add_type_parameters(x.type_parameters, x.name, x.documentation.get(), declared != nullptr ? std::optional{declared->range} : std::nullopt);
        };
        for(const auto& x: structs)
        {
            add_type(x.is_interface ? NameKind::interface : NameKind::structure, x, RangeKind::block, struct_to_source(x));
            add_fields(x.fields, x.name);
            for(const auto& function: x.functions) { add_function(function, NameKind::method, x.name); }
            for(const auto& hint: x.hint_variables) { add(NameKind::hint_variable, hint.name, hint.offset, RangeKind::item, x.name, hint.name); }
        }
        for(const auto& x: unions)
        {
            add_type(NameKind::onion, x, RangeKind::block, union_to_source(x));
            add_variants(x.variants, x.name);
        }
        for(const auto& x: typedefs) { add_type(NameKind::alias, x, RangeKind::statement, typedef_to_source(x)); }
        for(const auto& x: enums)
        {
            add_type(NameKind::enumeration, x, RangeKind::block, enum_to_source(x));
            for(const auto& value: x.values) { add(NameKind::enum_value, value.name, value.offset, RangeKind::item, x.name, fmt::format("{}.{}", x.name, value.name), value.documentation); }
        }
    }

    void
    run()
    {
        add_types(module.structs, module.unions, module.typedefs, module.enums, "");
        for(const auto& x: module.functions)
        {
            if(x.test_name) { add_types(x.structs, x.unions, x.typedefs, x.enums, ""); }
            else { add_function(x, NameKind::function, ""); }
        }
        for(const auto& x: module.overloads) { add(NameKind::overload, x.name, x.offset, RangeKind::statement, "", overload_to_source(x, module.functions), x.documentation, x.is_exported); }
        for(const auto& x: module.traits)
        {
            const auto* declared = add(NameKind::trait, x.name, x.offset, RangeKind::block, "", fmt::format("trait {}{}", x.name, type_parameters_to_source(x.type_parameters)), x.documentation, x.is_exported);
            add_type_parameters(x.type_parameters, x.name, x.documentation.get(), declared != nullptr ? std::optional{declared->range} : std::nullopt);
            for(const auto& function: x.functions) { add_function(function, NameKind::method, x.name); }
        }
        for(const auto& x: module.consts)
        {
            auto* declared = add(NameKind::constant, x.variable->name, x.variable->name_offset, RangeKind::statement, "", const_to_source(x), x.documentation, x.is_exported);
            if(x.variable->type) { set_type(declared, *x.variable->type); }
        }
        for(const auto& x: module.macros)
        {
            const auto* declared = add(NameKind::macro, x->name, x->offset, RangeKind::block, "", macro_to_source(*x), x->documentation, x->is_exported);
            if(declared == nullptr) { continue; }
            const auto range = declared->range;
            for(const auto& parameter: x->parameters)
            {
                if(auto* added = add(NameKind::parameter, parameter.name, parameter.offset, RangeKind::item, x->name, parameter.name); added != nullptr)
                {
                    add_parameter_text(added, parameter.name, x->documentation.get());
                    add_macro_parameter(parameter, range);
                }
            }
            add_macro_names(range);
        }
    }

    /// The code in a macro is only checked where it is used, and by then the parameters are replaced
    void
    add_macro_parameter(const MacroParameter& parameter, const OffsetNoSource& range) const
    {
        for(const auto& token: file.tokens)
        {
            const auto is_use = token.offset.start > parameter.offset.start && token.offset.start < range.end && token.type == TokenType::IDENTIFIER && token.lexeme == parameter.name;
            const auto is_member = is_use && (&token - 1)->type == TokenType::DOT;
            if(is_use && is_member == false) { add_use(token.offset, parameter.name, {file.source->filename, parameter.offset.start}); }
        }
    }

    /// The other names in a macro: variables in it, and what is declared in or imported to the module. The names in the code around a
    /// call are never used.
    void
    add_macro_names(const OffsetNoSource& range) const
    {
        std::map<std::string, Place> variables;
        const auto& graph = analysis->graph;
        for(const auto& token: file.tokens)
        {
            const auto place = Place{file.source->filename, token.offset.start};
            const auto is_in = token.type == TokenType::IDENTIFIER && range.start <= token.offset.start && token.offset.start < range.end;
            if(is_in == false || graph.names.contains(place)) { continue; }
            const auto name = std::string{token.lexeme};
            const auto before = (&token - 1)->type;
            if(before == TokenType::LET || before == TokenType::VAR || before == TokenType::CONST)
            {
                variables.insert_or_assign(name, place);
                analysis->graph.names.insert({place, name});
                analysis->declared.insert({place, DeclaredName{NameKind::variable, name, place, {token.offset.start, token.offset.end}, "", false, name}});
                continue;
            }
            if(before == TokenType::DOT || (&token + 1)->type == TokenType::COLON) { continue; }
            if(const auto variable = variables.find(name); variable != variables.end()) { add_use(token.offset, name, variable->second); }
            else if(const auto global = find_global(name)) { add_use(token.offset, name, *global); }
        }
    }

    std::optional<Place>
    find_global(const std::string& name) const
    {
        for(const auto& import: module.imports)
        {
            for(const auto& x: import.names)
            {
                if(x.local_name == name && import.all.has_value() == false) { return Place{x.local_offset.source->filename, x.local_offset.start}; }
            }
        }
        for(const auto& [place, x]: analysis->declared)
        {
            const auto is_global = x.container.empty() && x.name == name && x.kind != NameKind::variable;
            if(is_global && place.file == file.source->filename) { return place; }
        }
        return std::nullopt;
    }
};


/// Saves what the checker finds out in the analysis
struct Listener : CheckListener
{
    Analysis* analysis;

    explicit Listener(Analysis* a) : analysis(a) {}

    const AnalyzedFile*
    find_file(const Offset& offset) const
    {
        const auto found = analysis->files.find(offset.source->filename);
        return found != analysis->files.end() ? &found->second : nullptr;
    }

    bool
    is_main(const Offset& offset) const
    {
        return offset.source->filename == analysis->main_file;
    }

    /// The code could be from a macro, and then the name might not be what is written there
    std::optional<Place>
    find_name(const std::string& name, const Offset& where, bool is_member) const
    {
        const auto* file = find_file(where);
        if(file == nullptr) { return std::nullopt; }
        auto token = std::lower_bound(file->tokens.begin(), file->tokens.end(), where.start, [](const Token& x, std::size_t start) { return x.offset.start < start; });
        for(; token != file->tokens.end() && token->offset.start < std::max(where.end, where.start + 1); ++token)
        {
            const auto is_after_dot = token != file->tokens.begin() && (token - 1)->type == TokenType::DOT;
            if(token->lexeme == name && (is_member == false || is_after_dot)) { return Place{file->source->filename, token->offset.start}; }
        }
        // the offset of a member could be only the name
        return is_member ? find_name(name, where, false) : std::nullopt;
    }

    /// The offset of a parameter is always the name in the function, but it could be the name in the call that is used
    std::optional<Place>
    find_declaration(const std::string& name, const Offset& declaration) const
    {
        const auto* file = find_file(declaration);
        const auto* token = file != nullptr ? file->find_token(declaration.start) : nullptr;
        if(token == nullptr || token->offset.start != declaration.start) { return std::nullopt; }
        if(token->lexeme != name && token != file->tokens.data()) { token -= 1; }
        return token->lexeme == name ? std::optional{Place{file->source->filename, token->offset.start}} : std::nullopt;
    }

    void
    on_name(const std::string& name, const Offset& where, const Offset& declaration, bool is_member) override
    {
        const auto from = find_name(name, where, is_member);
        const auto to = find_declaration(name, declaration);
        if(from.has_value() == false || to.has_value() == false || *from == *to || name == this_name) { return; }
        analysis->graph.names.insert({*from, name});
        analysis->graph.names.insert({*to, name});
        analysis->graph.declarations[*from].insert(*to);
    }

    void
    on_type_parameter(const std::string& name, const Offset& where) override
    {
        const auto from = find_name(name, where, false);
        if(from.has_value() == false) { return; }
        const DeclaredName* closest = nullptr;
        for(const auto& [place, x]: analysis->declared)
        {
            const auto is_around = x.kind == NameKind::type_parameter && x.name == name && place.file == from->file && x.range.start <= from->offset && from->offset < x.range.end;
            if(is_around && place != *from && (closest == nullptr || x.range.start > closest->range.start)) { closest = &x; }
        }
        if(closest == nullptr) { return; }
        analysis->graph.names.insert({*from, name});
        analysis->graph.declarations[*from].insert(closest->place);
    }

    void
    on_implements(const Offset& function, const Offset& function_in_trait) override
    {
        const auto from = Place{function.source->filename, function.start};
        const auto to = Place{function_in_trait.source->filename, function_in_trait.start};
        if(from != to && analysis->declared.contains(from) && analysis->declared.contains(to)) { analysis->graph.implements[from].insert(to); }
    }

    void
    on_value(const Offset& where, const Type& type) override
    {
        if(is_main(where) && type.is_error() == false) { analysis->values.emplace_back(ValueType{{where.start, where.end}, type}); }
    }

    void
    on_variable(const std::string& name, const Offset& where, const Type& type) override
    {
        const auto declaration = find_declaration(name, where);
        if(declaration.has_value() == false || name == this_name) { return; }
        analysis->graph.names.insert({*declaration, name});
        if(is_main(where) && type.is_error() == false)
        {
            auto& types = analysis->variables[declaration->offset];
            if(std::find(types.begin(), types.end(), type) == types.end()) { types.emplace_back(type); }
        }
        if(analysis->declared.contains(*declaration)) { return; }
        analysis->declared.insert({*declaration, DeclaredName{NameKind::variable, name, *declaration, {declaration->offset, declaration->offset + name.size()}, "", false, name}});
    }

    void
    on_statements(const std::vector<std::shared_ptr<Statement>>& statements) override
    {
        std::optional<std::size_t> block;
        for(const auto& statement: statements)
        {
            const auto type = statement->get_type();
            const auto* file = find_file(statement->offset);
            const auto* token = file != nullptr ? file->find_token(statement->offset.start) : nullptr;
            // the value of a function or case isn't really a statement
            const auto is_value = token != nullptr && (type == StatementType::casevalue_statement || (type == StatementType::return_statement && token->type != TokenType::RETURN));
            if(is_main(statement->offset) == false || token == nullptr || statement->offset.macro != nullptr || is_value || type == StatementType::error_statement) { continue; }

            const auto& tokens = file->tokens;
            auto first = static_cast<std::size_t>(token - tokens.data());
            if(type == StatementType::var_statement)
            {
                const auto is_start = [&](std::size_t index) { const auto x = tokens[index].type; return x == TokenType::LET || x == TokenType::VAR || x == TokenType::CONST; };
                if(is_start(first) == false && first > 0 && is_start(first - 1)) { first -= 1; }
                if(first > 0 && tokens[first - 1].type == TokenType::RIGHT_BRACKET)
                {
                    while(first > 0 && tokens[first].type != TokenType::LEFT_BRACKET) { first -= 1; }
                }
            }
            const auto start = tokens[first].offset.start;
            const auto end = tokens[find_statement_end(tokens, first, type)].offset.end;
            if(block.has_value() == false) { block = start; }
            analysis->statements.insert({start, StatementRange{{start, end}, type, *block}});
        }
    }

    void
    on_expected(const Offset& where, const Type& type) override
    {
        if(is_main(where) && type.is_error() == false) { analysis->expected.push_back({{where.start, where.end}, type}); }
    }

    void
    on_call(const Offset& name, const std::vector<const FunctionDeclaration*>& functions) override
    {
        if(is_main(name)) { analysis->calls.push_back({name.start, functions}); }
    }

    void
    on_unknown(const UnknownName& name) override
    {
        if(is_main(name.offset)) { analysis->unknown.emplace_back(name); }
    }
};


/// Macros, documentation and imports aren't handled by the checker
struct OtherNames
{
    Analysis* analysis;
    const Program& program;
    const Module& module;
    const AnalyzedFile& file;

    /// The place of the name of something that is declared outside of functions
    std::optional<Place>
    find_place(const Module& in, const std::string& name, const std::string& member) const
    {
        for(const auto& [place, x]: analysis->declared)
        {
            const auto is_same = member.empty() ? x.name == name && x.container.empty() && x.kind != NameKind::variable : x.name == member && x.container == name && x.kind != NameKind::type_parameter;
            if(is_same && place.file == in.source->filename) { return place; }
        }
        return std::nullopt;
    }

    void
    add(const std::string& name, std::size_t offset, const Place& declaration) const
    {
        const auto place = Place{file.source->filename, offset};
        if(place == declaration) { return; }
        analysis->graph.names.insert({place, name});
        analysis->graph.declarations[place].insert(declaration);
    }

    void
    run() const
    {
        for(const auto& token: file.tokens)
        {
            if(token.type != TokenType::MACRO) { continue; }
            const auto name = std::string{token.lexeme};
            const auto index = static_cast<std::size_t>(&token - file.tokens.data());
            const auto is_in_module = index >= 2 && file.tokens[index - 1].type == TokenType::DOT;
            const auto found = find_documented(program, module, "", is_in_module ? fmt::format("{}.{}", file.tokens[index - 2].lexeme, name) : name);
            const auto place = found ? find_place(*found->module, found->name, "") : std::nullopt;
            if(place && found->name == name) { add(name, token.offset.start, *place); }
        }
        for_each_documentation(module, [&](const std::string& type_name, const Documentation& documentation)
        {
            for(const auto& see: documentation.see)
            {
                const auto found = is_link(see.name) ? std::nullopt : find_documented(program, module, type_name, see.name);
                if(found.has_value() == false) { continue; }
                const auto [declared, member] = split_documented(module, see.name);
                const auto dot = member.empty() ? std::string::npos : declared.size();
                if(dot != std::string::npos || found->member.empty())
                {
                    // the name of the module could be before it, and it could be called something else here
                    const auto place = find_place(*found->module, found->name, "");
                    if(place && declared.ends_with(found->name)) { add(found->name, see.offset.start + declared.size() - found->name.size(), *place); }
                }
                if(found->member.empty() == false)
                {
                    const auto place = find_place(*found->module, found->name, found->member);
                    if(place) { add(found->member, see.offset.start + (dot == std::string::npos ? 0 : dot + 1), *place); }
                }
            }
        });
        add_embedded(module);
        for(const auto& import: module.imports)
        {
            add_import(import);
            if(import.all) { add_module_name(*import.all, 0, file.source->source.size(), false); }
        }
    }

    /// `#all : name`, and all places where it is used
    void
    add_module_name(const ImportedAll& all, std::size_t start, std::size_t end, bool is_example) const
    {
        if(all.name.empty()) { return; }
        const auto declaration = Place{file.source->filename, all.name_offset.start};
        analysis->graph.names.insert({declaration, all.name});
        analysis->declared.insert({declaration, DeclaredName{NameKind::module, all.name, declaration, {all.name_offset.start, all.name_offset.end}, "", false, "import #all : " + all.name}});
        auto in_example = false;
        for(std::size_t index = 1; index + 1 < file.tokens.size(); index += 1)
        {
            const auto& token = file.tokens[index];
            if(token.type == TokenType::DOC_EXAMPLE) { in_example = true; }
            if(token.type == TokenType::DOC_EXAMPLE_END) { in_example = false; }
            const auto before = file.tokens[index - 1].type;
            const auto is_use = token.type == TokenType::IDENTIFIER && token.lexeme == all.name && file.tokens[index + 1].type == TokenType::DOT && before != TokenType::DOT && before != TokenType::QUESTION_DOT;
            if(is_use && in_example == is_example && start <= token.offset.start && token.offset.start < end) { add(all.name, token.offset.start, declaration); }
        }
    }

    std::size_t
    find_example_end(std::size_t start) const
    {
        const auto end = std::find_if(file.tokens.begin(), file.tokens.end(), [start](const Token& x) { return x.type == TokenType::DOC_EXAMPLE_END && x.offset.start >= start; });
        return end != file.tokens.end() ? end->offset.start : start;
    }

    void
    add_embedded(const Module& with_files) const
    {
        for(const auto& x: with_files.embedded) { analysis->embedded_files.insert_or_assign(Place{file.source->filename, x->offset.start}, x); }
    }

    /// The names that are imported in examples, where the same name could be imported in several of them
    void
    add_imports_in_examples() const
    {
        add_embedded(*program.modules.back());
        for_each_documentation(module, [this](const std::string&, const Documentation& documentation)
        {
            for(const auto& example: documentation.examples)
            {
                for(auto import: example.imports)
                {
                    // only the copy in the made up module knows what it is
                    const auto& found = program.modules.back()->imports;
                    const auto same = std::find_if(found.begin(), found.end(), [&import](const ImportDeclaration& x) { return x.written_name == import.module_name && x.is_file == import.is_file && x.all.has_value() == import.all.has_value(); });
                    if(same == found.end()) { continue; }
                    import.module_name = same->module_name;
                    import.is_failed = same->is_failed;
                    add_import(import);
                    if(import.all) { add_module_name(*import.all, example.offset.start, find_example_end(example.offset.start), true); }
                }
            }
        });
    }

    void
    add_import(const ImportDeclaration& import) const
    {
        const auto found = std::find_if(program.modules.begin(), program.modules.end(), [&import](const auto& x) { return x->name == import.module_name; });
        if(import.is_for_templates || import.is_failed || found == program.modules.end()) { return; }
        for(const auto& token: file.tokens)
        {
            const auto is_part = token.offset.start >= import.module_offset.start && token.offset.end <= import.module_offset.end;
            if(is_part && (token.type == TokenType::IDENTIFIER || token.type == TokenType::STRING)) { analysis->imported_files.insert({Place{file.source->filename, token.offset.start}, (*found)->source->filename}); }
        }
        if(import.all) { return; }
        for(const auto& x: import.names)
        {
            const auto declared = find_documented(program, **found, "", x.name);
            const auto place = declared ? find_place(*declared->module, declared->name, "") : std::nullopt;
            if(place && declared->name == x.name) { add(x.name, x.offset.start, *place); }
            if(place && x.local_name != x.name)
            {
                // a new name for the same thing
                auto renamed = analysis->declared.at(*place);
                renamed.name = x.local_name;
                renamed.place = {file.source->filename, x.local_offset.start};
                renamed.range = {x.offset.start, x.local_offset.end};
                renamed.is_exported = import.is_export;
                analysis->graph.names.insert({renamed.place, x.local_name});
                const auto new_place = renamed.place;
                analysis->declared.insert({new_place, std::move(renamed)});
            }
        }
    }
};


bool
has_examples(const Module& module)
{
    auto ret = false;
    for_each_documentation(module, [&ret](const std::string&, const Documentation& x) { ret = ret || x.examples.empty() == false; });
    return ret;
}


/// Is it in a #example?
bool
is_in_example(const AnalyzedFile& file, std::size_t offset)
{
    auto ret = false;
    for(const auto& token: file.tokens)
    {
        if(token.offset.start > offset) { break; }
        if(token.type == TokenType::DOC_EXAMPLE) { ret = true; }
        if(token.type == TokenType::DOC_EXAMPLE_END) { ret = false; }
    }
    return ret;
}


}}


namespace cz
{


void
NameGraph::add(const NameGraph& other)
{
    names.insert(other.names.begin(), other.names.end());
    for(const auto& [from, to]: other.declarations) { declarations[from].insert(to.begin(), to.end()); }
    for(const auto& [from, to]: other.implements) { implements[from].insert(to.begin(), to.end()); }
}


std::set<Place>
NameGraph::find_declarations(const Place& place) const
{
    std::set<Place> ret;
    std::set<Place> handled;
    std::vector<Place> left = {place};
    while(left.empty() == false)
    {
        const auto next = left.back();
        left.pop_back();
        if(names.contains(next) == false || handled.insert(next).second == false) { continue; }
        const auto found = declarations.find(next);
        if(found == declarations.end()) { ret.insert(next); }
        else { left.insert(left.end(), found->second.begin(), found->second.end()); }
    }
    return ret;
}


std::set<Place>
NameGraph::find_uses(const std::set<Place>& declared) const
{
    std::set<Place> ret;
    for(const auto& [from, to]: declarations)
    {
        const auto found = find_declarations(from);
        if(std::any_of(found.begin(), found.end(), [&declared](const Place& x) { return declared.contains(x); })) { ret.insert(from); }
    }
    return ret;
}


std::set<Place>
NameGraph::find_same(const Place& place) const
{
    std::map<Place, std::vector<Place>> connected;
    for(const auto* edges: {&declarations, &implements})
    {
        for(const auto& [from, all]: *edges)
        {
            for(const auto& to: all)
            {
                connected[from].emplace_back(to);
                connected[to].emplace_back(from);
            }
        }
    }

    std::set<Place> ret;
    std::vector<Place> left = {place};
    while(left.empty() == false)
    {
        const auto next = left.back();
        left.pop_back();
        if(names.contains(next) == false || ret.insert(next).second == false) { continue; }
        if(const auto found = connected.find(next); found != connected.end()) { left.insert(left.end(), found->second.begin(), found->second.end()); }
    }
    return ret;
}


const Token*
AnalyzedFile::find_token(std::size_t offset) const
{
    const auto after = std::upper_bound(tokens.begin(), tokens.end(), offset, [](std::size_t start, const Token& x) { return start < x.offset.start; });
    return after != tokens.begin() ? &*(after - 1) : nullptr;
}


const Token*
AnalyzedFile::find_name(std::size_t offset) const
{
    // the file in a import or a #embed is a name too
    const auto is_file = [this](const Token& x) { return x.type == TokenType::STRING && &x != tokens.data() && ((&x - 1)->type == TokenType::FROM || (&x - 1)->type == TokenType::HASH_EMBED); };
    const auto is_word = [&](const Token& x) { return x.offset.start <= offset && offset <= x.offset.end && (x.type == TokenType::MACRO || is_name(std::string{x.lexeme}) || is_file(x)); };
    const auto* token = find_token(offset);
    if(token == nullptr) { return nullptr; }
    if(is_word(*token)) { return token; }
    return token != tokens.data() && is_word(*(token - 1)) ? token - 1 : nullptr;
}


const DeclaredName*
Analysis::find_declared(const Place& place) const
{
    const auto found = declared.find(place);
    return found != declared.end() ? &found->second : nullptr;
}


std::vector<std::pair<std::string, const DeclaredName*>>
Analysis::find_imported(const ImportDeclaration& import) const
{
    std::vector<std::pair<std::string, const DeclaredName*>> ret;
    const auto& modules = program().modules;
    const auto module = std::find_if(modules.begin(), modules.end(), [&import](const auto& x) { return x->name == import.module_name; });
    if(import.is_failed || module == modules.end()) { return ret; }
    for(const auto& name: import.names)
    {
        const auto found = find_documented(program(), **module, "", name.name);
        if(found.has_value() == false) { continue; }
        for(const auto& [place, x]: declared)
        {
            // functions can have the same name
            const auto is_same = x.name == found->name && x.container.empty() && x.kind != NameKind::variable && place.file == found->module->source->filename;
            if(is_same) { ret.emplace_back(import.all ? name.name : name.local_name, &x); }
        }
    }
    return ret;
}


std::string
normalize_path(const std::filesystem::path& path)
{
    auto ret = path.lexically_normal().generic_string();
    // editors use a lower case c:
    if(ret.size() >= 2 && ret[1] == ':' && 'a' <= ret[0] && ret[0] <= 'z') { ret[0] = static_cast<char>(ret[0] - 'a' + 'A'); }
    return ret;
}


bool
is_opening(TokenType type)
{
    return type == TokenType::LEFT_PAREN || type == TokenType::LEFT_BRACE || type == TokenType::LEFT_BRACKET || type == TokenType::HASH_PAREN;
}


bool
is_closing(TokenType type)
{
    return type == TokenType::RIGHT_PAREN || type == TokenType::RIGHT_BRACE || type == TokenType::RIGHT_BRACKET;
}


bool
is_name(const std::string& name)
{
    const auto is_letter = [](char c) { return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || c == '_'; };
    return name.empty() == false && is_letter(name[0]) && std::all_of(name.begin(), name.end(), [&](char c) { return is_letter(c) || ('0' <= c && c <= '9'); });
}


std::unique_ptr<Analysis>
analyze(const std::string& file, std::string source, const std::filesystem::path& std_dir, const FileReader& read_file, const ImportSearch& search)
{
    auto ret = std::make_unique<Analysis>();
    ret->main_file = normalize_path(file);

    const auto run = [&](ProgramKind kind)
    {
        CollectDiagnostics errors;
        auto loaded = load_program(ret->main_file, source, std_dir, read_file, &errors, kind, search);
        ret->runs.emplace_back(std::make_unique<Analysis::Run>(Analysis::Run{std::move(loaded.program), {}}));
        const auto& program = ret->runs.back()->program;

        std::vector<const Module*> modules;
        for(const auto& module: program.modules)
        {
            // the made up module with the examples uses the same source
            const auto is_made_up = kind == ProgramKind::examples && module == program.modules.back();
            if(is_made_up || ret->files.contains(module->source->filename)) { continue; }
            IgnoreErrors ignore_errors;
            auto scanned = scan_tokens(module->source, &ignore_errors);
            ret->files.insert({module->source->filename, AnalyzedFile{module->source, std::move(scanned.tokens), module.get()}});
            modules.emplace_back(module.get());
        }
        for(const auto* module: modules) { DeclarationFinder{ret.get(), *module, ret->files.at(module->source->filename)}.run(); }
        // before the macros are expanded
        for(const auto* module: modules) { OtherNames{ret.get(), program, *module, ret->files.at(module->source->filename)}.run(); }

        if(kind == ProgramKind::examples) { OtherNames{ret.get(), program, *ret->main().module, ret->main()}.add_imports_in_examples(); }

        auto listener = Listener{ret.get()};
        ret->runs.back()->checked = check_program(program, &errors, {}, &listener);
        for(auto& x: errors.diagnostics)
        {
            const auto is_in = kind == ProgramKind::main || (x.where.file == ret->main_file && is_in_example(ret->main(), x.where.range.start));
            const auto is_known = std::any_of(ret->diagnostics.begin(), ret->diagnostics.end(), [&x](const Diagnostic& other)
            {
                return other.message == x.message && other.where.file == x.where.file && other.where.range.start == x.where.range.start;
            });
            if(is_in && is_known == false) { ret->diagnostics.emplace_back(std::move(x)); }
        }
    };
    run(ProgramKind::main);
    if(has_examples(*ret->main().module)) { run(ProgramKind::examples); }
    return ret;
}


}
