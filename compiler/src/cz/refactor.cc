#include "cz/refactor.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/completion.h"


namespace cz { namespace {


/// The variable in a message like "Can't modify 'name', it is declared with let"
std::optional<std::string>
find_immutable(const std::string& message)
{
    const auto end = message.find("', ");
    const auto start = message.find('\'', std::string_view{"Can't"}.size());
    const auto is_found = message.starts_with("Can't ") && end != std::string::npos && start < end;
    return is_found ? std::optional{message.substr(start + 1, end - start - 1)} : std::nullopt;
}


/// The text between two parts of a message, or nullopt if it doesn't have them
std::optional<std::string>
find_between(const std::string& text, const std::string& before, const std::string& after)
{
    const auto found = text.find(before);
    if(found == std::string::npos) { return std::nullopt; }
    const auto start = found + before.size();
    const auto end = after.empty() ? text.size() : text.find(after, start);
    return end != std::string::npos ? std::optional{text.substr(start, end - start)} : std::nullopt;
}


bool
is_inside(const OffsetNoSource& x, const OffsetNoSource& outside)
{
    return outside.start <= x.start && x.end <= outside.end;
}


struct ActionFinder
{
    Workspace* workspace;
    const Analysis& analysis;
    OffsetNoSource selected;

    const std::string& file = analysis.main_file;
    const std::string& source = analysis.main().source->source;
    const std::vector<Token>& tokens = analysis.main().tokens;
    std::vector<Action> result = {};

    TextEdit
    replace(const OffsetNoSource& range, std::string text) const
    {
        return TextEdit{{file, range}, std::move(text)};
    }

    TextEdit
    insert(std::size_t offset, std::string text) const
    {
        return replace({offset, offset}, std::move(text));
    }

    std::string
    find_text(const OffsetNoSource& range) const
    {
        return source.substr(range.start, range.end - range.start);
    }

    std::string
    find_indent(std::size_t offset) const
    {
        const auto line = offset > 0 ? source.rfind('\n', offset - 1) : std::string::npos;
        const auto start = line == std::string::npos ? 0 : line + 1;
        const auto end = source.find_first_not_of(" \t", start);
        return source.substr(start, std::min(end, source.size()) - start);
    }

    /// The index of the first token that starts at or after the offset
    std::size_t
    find_index(std::size_t offset) const
    {
        const auto found = std::lower_bound(tokens.begin(), tokens.end(), offset, [](const Token& x, std::size_t value) { return x.offset.start < value; });
        return std::min(static_cast<std::size_t>(found - tokens.begin()), tokens.size() - 1);
    }

    /// The index of the token that closes the one at the index, or nullopt if it is missing
    std::optional<std::size_t>
    find_closing(std::size_t index) const
    {
        std::size_t depth = 0;
        for(; index < tokens.size(); index += 1)
        {
            if(is_opening(tokens[index].type)) { depth += 1; }
            else if(is_closing(tokens[index].type))
            {
                if(depth <= 1) { return depth == 1 ? std::optional{index} : std::nullopt; }
                depth -= 1;
            }
        }
        return std::nullopt;
    }

    std::string
    find_free_name(const std::string& name) const
    {
        const auto is_used = [this](const std::string& x) { return std::any_of(tokens.begin(), tokens.end(), [&x](const Token& token) { return token.lexeme == x; }); };
        auto ret = name;
        for(int index = 2; is_used(ret); index += 1) { ret = fmt::format("{}{}", name, index); }
        return ret;
    }

    /// What is wrong after the edits that wasn't before, or empty. Something that isn't used is fine, the edit is only a start.
    std::string
    find_new_error(const std::vector<TextEdit>& edits) const
    {
        std::multiset<std::string> known;
        for(const auto& x: analysis.diagnostics) { known.insert(x.message); }
        const auto after = workspace->analyze_changed(file, {{file, apply_edits(file, source, edits)}});
        for(const auto& x: after->diagnostics)
        {
            const auto found = known.find(x.message);
            if(found != known.end()) { known.erase(found); }
            else if(x.is_error && x.message.ends_with("is never used") == false) { return x.message; }
        }
        return "";
    }

    /// Where a name that is inserted ends up. It is the first one in the edits, that need to be sorted.
    std::size_t
    find_after_edits(const std::vector<TextEdit>& edits, const std::string& name) const
    {
        const auto changed = apply_edits(file, source, edits);
        const auto is_letter = [&](std::size_t at) { return at < changed.size() && (is_name(std::string{changed[at]}) || ('0' <= changed[at] && changed[at] <= '9')); };
        for(auto at = changed.find(name); at != std::string::npos; at = changed.find(name, at + 1))
        {
            if((at == 0 || is_letter(at - 1) == false) && is_letter(at + name.size()) == false) { return at; }
        }
        return 0;
    }

    /// The function, type or something else at the top level that the offset is in
    const DeclaredName*
    find_global(std::size_t offset) const
    {
        for(const auto& [place, x]: analysis.declared)
        {
            const auto is_around = place.file == file && x.container.empty() && x.kind != NameKind::variable && x.range.start <= offset && offset <= x.range.end;
            if(is_around) { return &x; }
        }
        return nullptr;
    }

    // --------------------------------------------------------------------------------------------
    // errors and warnings

    void
    add_fix(std::size_t diagnostic, std::string title, std::vector<TextEdit> edits)
    {
        result.emplace_back(Action{ActionKind::quick_fix, std::move(title), std::move(edits), diagnostic});
    }

    void
    find_imports(std::size_t index, const Diagnostic& x)
    {
        const auto unknown = std::find_if(analysis.unknown.begin(), analysis.unknown.end(), [&x](const UnknownName& name)
        {
            const auto is_global = name.kind == UnknownName::Kind::value || name.kind == UnknownName::Kind::type || name.kind == UnknownName::Kind::trait;
            return is_global && name.offset.start == x.where.range.start;
        });
        const auto is_macro = x.message.find("macro") != std::string::npos && find_text(x.where.range).starts_with('@');
        if(unknown == analysis.unknown.end() && is_macro == false) { return; }
        const auto name = is_macro ? std::string{tokens[find_index(x.where.range.start)].lexeme} : unknown->name;

        auto others = workspace->find_importable(file);
        for(const auto& [other_file, other]: analysis.files)
        {
            if(const auto* found = other_file != file ? workspace->find(other_file) : nullptr) { others.emplace_back(found); }
        }
        for(const auto* other: others)
        {
            const auto is_found = std::any_of(other->declared.begin(), other->declared.end(), [&](const auto& declared)
            {
                return declared.first.file == other->main_file && declared.second.name == name && declared.second.is_exported && declared.second.container.empty();
            });
            if(is_found)
            {
                const auto module = workspace->find_import_name(analysis, other->main_file);
                add_fix(index, fmt::format("Import '{}' from {}", name, module), {add_import(analysis, other->main_file, module, name)});
            }
        }
    }

    void
    find_missing_export(std::size_t index, const std::string& name, const std::string& module)
    {
        for(const auto& [place, x]: analysis.declared)
        {
            const auto& other = analysis.files.at(place.file);
            if(x.name != name || other.module->name != module || x.container.empty() == false || workspace->is_standard(place.file)) { continue; }
            auto start = static_cast<std::size_t>(other.find_token(x.range.start) - other.tokens.data());
            while(other.tokens[start].type == TokenType::LEFT_BRACKET)
            {
                while(start + 1 < other.tokens.size() && other.tokens[start].type != TokenType::RIGHT_BRACKET) { start += 1; }
                start += 1;
            }
            const auto at = other.tokens[start].offset.start;
            add_fix(index, fmt::format("Export '{}' from {}", name, module), {TextEdit{{place.file, {at, at}}, "export "}});
            return;
        }
    }

    /// All names in the import, and which of them to keep
    void
    remove_import(std::size_t index, std::size_t offset)
    {
        auto name = find_index(offset);
        auto first = name;
        // the offset is the new name in `name : new_name`
        if(first >= 2 && tokens[first - 1].type == TokenType::COLON) { first -= 2; }
        if(first > 0 && tokens[first - 1].type == TokenType::RIGHT_BRACKET)
        {
            while(first > 0 && tokens[first].type != TokenType::LEFT_BRACKET) { first -= 1; }
        }
        if(first == 0 || name + 1 >= tokens.size()) { return; }
        const auto has_before = tokens[first - 1].type == TokenType::COMMA;
        const auto has_after = tokens[name + 1].type == TokenType::COMMA;
        auto range = OffsetNoSource{tokens[first].offset.start, tokens[name].offset.end};
        if(has_after && name + 2 < tokens.size()) { range.end = tokens[name + 2].offset.start; }
        else if(has_before) { range.start = tokens[first - 1].offset.start; }
        else
        {
            while(first > 0 && tokens[first].type != TokenType::FROM) { first -= 1; }
            range = {tokens[first].offset.start, tokens[name + 1].offset.end};
            if(range.end < source.size() && source[range.end] == '\n') { range.end += 1; }
        }
        add_fix(index, fmt::format("Remove the import of '{}'", tokens[name].lexeme), {replace(range, "")});
    }

    void
    mark_unused(std::size_t index, std::size_t offset)
    {
        const auto name = std::string{tokens[find_index(offset)].lexeme};
        auto at = offset;
        if(const auto* declared = analysis.find_declared({file, offset}); declared != nullptr && declared->container.empty() && declared->kind != NameKind::variable && declared->kind != NameKind::parameter)
        {
            at = declared->range.start;
        }
        else
        {
            const auto before = find_index(offset);
            const auto type = before > 0 ? tokens[before - 1].type : TokenType::EOF;
            const auto& diagnostic = analysis.diagnostics[index];
            if(type == TokenType::COLON && before > 1 && diagnostic.message.starts_with("The import '")) { at = tokens[before - 2].offset.start; }
            if(type == TokenType::LET || type == TokenType::VAR || type == TokenType::CONST) { at = tokens[before - 1].offset.start; }
            // after the start of the list or the parameter before it
            else if(declared != nullptr && declared->kind == NameKind::parameter)
            {
                auto first = before;
                while(first > 0 && tokens[first - 1].type != TokenType::COMMA && tokens[first - 1].type != TokenType::LEFT_PAREN) { first -= 1; }
                at = tokens[first].offset.start;
            }
        }
        add_fix(index, fmt::format("Mark '{}' with [unused]", name), {insert(at, "[unused] ")});
    }

    void
    make_mutable(std::size_t index, const Diagnostic& x, const std::string& name)
    {
        const auto* token = analysis.main().find_name(x.where.range.start);
        if(token == nullptr || token->lexeme != name) { return; }
        for(const auto& place: analysis.graph.find_declarations({file, token->offset.start}))
        {
            const auto declared = find_index(place.offset);
            if(place.file != file || declared == 0) { continue; }
            if(x.message.ends_with("it is declared with let") && tokens[declared - 1].type == TokenType::LET)
            {
                const auto& before = tokens[declared - 1].offset;
                add_fix(index, fmt::format("Declare '{}' with var", name), {replace({before.start, before.end}, "var")});
            }
        }
    }

    void
    add_cases(std::size_t index, const Diagnostic& x)
    {
        const auto statement = analysis.statements.find(x.where.range.start);
        if(statement == analysis.statements.end() || statement->second.type != StatementType::switch_statement) { return; }
        const auto value = find_closing(find_index(x.where.range.start) + 1);
        const auto end = value ? find_closing(*value + 1) : std::nullopt;
        if(end.has_value() == false) { return; }
        const auto indent = find_indent(x.where.range.start);
        std::string text;
        std::vector<std::string> names;
        for(const auto& other: analysis.diagnostics)
        {
            const auto name = other.where.file == file && other.where.range.start == x.where.range.start ? find_between(other.message, "The switch has no case for '", "'") : std::nullopt;
            if(name && std::find(names.begin(), names.end(), *name) == names.end())
            {
                names.emplace_back(*name);
                text += fmt::format("case {}:\n{}    break;\n{}", *name, indent, indent);
            }
        }
        if(names.empty())
        {
            names.emplace_back("default");
            text = fmt::format("default:\n{}    break;\n{}", indent, indent);
        }
        const auto at = tokens[*end].offset.start;
        const auto line = source.find_last_not_of(" \t", at - 1);
        const auto is_own_line = line != std::string::npos && source[line] == '\n';
        add_fix(index, names.size() == 1 ? fmt::format("Add {}", names[0] == "default" ? names[0] : "case " + names[0]) : "Add the missing cases", {insert(at, (is_own_line ? "" : "\n" + indent) + text)});
    }

    static std::string
    find_default_value(const Type& type)
    {
        if(type.is_int()) { return "0"; }
        if(type.is_float() || type.is_fixed()) { return "0.0"; }
        const auto underlying = type.underlying();
        if(underlying.kind == TypeKind::boolean) { return "false"; }
        if(underlying.kind == TypeKind::string) { return "\"\""; }
        if(underlying.kind == TypeKind::pointer && type.is_nullable()) { return "null"; }
        return ".()"; // not decided yet, and then the compiler has suggestions
    }

    static const FieldInfo*
    find_field(const StructInfo& structure, const std::string& name)
    {
        for(const auto& x: structure.fields)
        {
            const auto* found = x.is_embedded && x.type.structure != nullptr ? find_field(*x.type.structure, name) : x.name == name ? &x : nullptr;
            if(found != nullptr) { return found; }
        }
        return nullptr;
    }

    void
    add_fields(std::size_t index, const Diagnostic& x)
    {
        auto start = find_index(x.where.range.start);
        while(start < tokens.size() && tokens[start].type != TokenType::LEFT_BRACE)
        {
            if(tokens[start].type == TokenType::SEMICOLON) { return; }
            start += 1;
        }
        const auto end = find_closing(start);
        const auto value = std::find_if(analysis.values.begin(), analysis.values.end(), [&](const ValueType& other)
        {
            return end && other.range.start == x.where.range.start && other.range.end == tokens[*end].offset.end && other.type.structure != nullptr;
        });
        if(end.has_value() == false || value == analysis.values.end()) { return; }

        std::vector<std::string> fields;
        for(const auto& other: analysis.diagnostics)
        {
            const auto is_same = other.where.file == file && other.where.range.start == x.where.range.start;
            const auto name = is_same ? find_between(other.message, "The field '", "' needs a value") : std::nullopt;
            const auto* field = name ? find_field(*value->type.structure, *name) : nullptr;
            if(field == nullptr) { continue; }
            const auto text = fmt::format("{}: {}", *name, find_default_value(field->type));
            if(std::find(fields.begin(), fields.end(), text) == fields.end()) { fields.emplace_back(text); }
        }
        if(fields.empty()) { return; }
        const auto& last = tokens[*end - 1];
        const auto separator = last.type == TokenType::LEFT_BRACE ? "" : last.type == TokenType::COMMA ? " " : ", ";
        add_fix(index, "Add the missing fields", {insert(last.offset.end, fmt::format("{}{}", separator, fmt::join(fields, ", ")))});
    }

    /// Everything from the dot to the last ) in `.name(a, b)`
    std::optional<OffsetNoSource>
    find_unnamed_call(const OffsetNoSource& range) const
    {
        auto index = find_index(range.start);
        if(tokens[index].type != TokenType::DOT && index > 0) { index -= 1; }
        if(tokens[index].type != TokenType::DOT) { return std::nullopt; }
        const auto start = tokens[index].offset.start;
        while(index < tokens.size() && tokens[index].type != TokenType::LEFT_PAREN) { index += 1; }
        const auto end = find_closing(index);
        return end ? std::optional{OffsetNoSource{start, tokens[*end].offset.end}} : std::nullopt;
    }

    void
    decide_function(std::size_t index, const Diagnostic& x)
    {
        const auto range = find_unnamed_call(x.where.range);
        if(range.has_value() == false) { return; }
        for(const auto& note: x.notes)
        {
            const auto call = find_between(note.message, "could be ", ", declared ");
            // it could need something more, like a import
            if(call && call->find('<') == std::string::npos && call->ends_with(')') && call->find("...") == std::string::npos)
            {
                auto edits = std::vector{replace(*range, *call)};
                if(find_new_error(edits).empty()) { add_fix(index, fmt::format("Use {}", *call), std::move(edits)); }
            }
            const auto declaration = find_between(note.message, "it could be declared as: ", "");
            const auto* global = declaration ? find_global(range->start) : nullptr;
            if(global != nullptr)
            {
                auto edits = std::vector<TextEdit>{};
                const auto after = tokens[find_index(range->start) + 1];
                if(after.type != TokenType::IDENTIFIER) { edits.emplace_back(replace({range->start, range->start + 1}, "new_function")); }
                else { edits.emplace_back(replace({range->start, range->start + 1}, "")); }
                edits.emplace_back(insert(global->range.end, fmt::format("\n\n{}\n{{\n    #assert false, \"not implemented\";\n}}", *declaration)));
                add_fix(index, "Declare the function", std::move(edits));
            }
        }
    }

    void
    find_fixes()
    {
        for(std::size_t index = 0; index < analysis.diagnostics.size(); index += 1)
        {
            const auto& x = analysis.diagnostics[index];
            const auto is_selected = x.where.file == file && x.where.range.start <= selected.end && selected.start <= x.where.range.end;
            if(is_selected == false) { continue; }
            const auto start = x.where.range.start;
            const auto& message = x.message;

            find_imports(index, x);
            if(const auto module = find_between(message, "' isn't exported from module '", "'")) { find_missing_export(index, std::string{tokens[find_index(start)].lexeme}, *module); }
            if(message.starts_with("The import '")) { remove_import(index, start); }
            if(message.ends_with("is never used") || message.ends_with("is assigned but never read")) { mark_unused(index, start); }
            if(message.ends_with("add mut before the argument")) { add_fix(index, "Add mut before the argument", {insert(start, "mut ")}); }
            if(const auto name = find_between(message, "' needs a name for this argument, write '", "'")) { add_fix(index, fmt::format("Add '{}' before the argument", *name), {insert(start, *name + " ")}); }
            if(const auto name = find_immutable(message)) { make_mutable(index, x, *name); }
            const auto is_first = std::none_of(analysis.diagnostics.begin(), analysis.diagnostics.begin() + static_cast<std::ptrdiff_t>(index), [&x](const Diagnostic& other)
            {
                return other.where.file == x.where.file && other.where.range.start == x.where.range.start;
            });
            if(is_first && (message.starts_with("The switch has no case for '") || (message.starts_with("A switch ") && message.find("needs a default") != std::string::npos))) { add_cases(index, x); }
            if(is_first && message.starts_with("The field '") && message.ends_with("' needs a value")) { add_fields(index, x); }
            if(message == "The function to call isn't decided" || message.starts_with("The function for '.")) { decide_function(index, x); }
        }
    }

    // --------------------------------------------------------------------------------------------
    // refactoring

    /// The smallest statement that everything in the range is in
    const StatementRange*
    find_statement(const OffsetNoSource& range) const
    {
        const StatementRange* ret = nullptr;
        for(const auto& [start, x]: analysis.statements)
        {
            if(is_inside(range, x.range) && (ret == nullptr || is_inside(x.range, ret->range))) { ret = &x; }
        }
        return ret;
    }

    const ValueType*
    find_selected_value() const
    {
        for(const auto& x: analysis.values)
        {
            if(x.range.start == selected.start && x.range.end == selected.end && x.type.is_error() == false && x.type.kind != TypeKind::nothing) { return &x; }
        }
        return nullptr;
    }

    void
    extract_variable()
    {
        const auto* value = find_selected_value();
        const auto* statement = value != nullptr ? find_statement(selected) : nullptr;
        // a loop evaluates it more than once
        if(statement == nullptr || statement->type == StatementType::while_statement || statement->type == StatementType::for_statement) { return; }

        const auto name = find_free_name("value");
        const auto text = find_text(selected);
        // a struct without a name doesn't say what it is
        const auto type = text.starts_with('{') ? fmt::format(": {}", value->type.to_string()) : std::string{};
        const auto is_all = statement->type == StatementType::expression_statement && statement->range.start == selected.start && find_index(statement->range.end) == find_index(selected.end) + 1;
        auto edits = std::vector<TextEdit>{};
        if(is_all) { edits.emplace_back(insert(selected.start, fmt::format("let {}{} = ", name, type))); }
        else
        {
            edits.emplace_back(insert(statement->range.start, fmt::format("let {}{} = {};\n{}", name, type, text, find_indent(statement->range.start))));
            edits.emplace_back(replace(selected, name));
        }
        if(find_new_error(edits).empty() == false) { return; }
        const auto at = find_after_edits(edits, name);
        result.emplace_back(Action{ActionKind::extract, "Extract to a variable", std::move(edits), std::nullopt, at});
    }

    struct Variable
    {
        std::string name;
        Place declaration;
        bool is_mutable = false;
    };

    /// Variables from outside of the range that are used in it
    std::vector<Variable>
    find_outside_variables(const OffsetNoSource& range, const OffsetNoSource& function) const
    {
        std::vector<Variable> ret;
        for(auto place = analysis.graph.names.lower_bound({file, range.start}); place != analysis.graph.names.end() && place->first.file == file && place->first.offset < range.end; ++place)
        {
            for(const auto& declaration: analysis.graph.find_declarations(place->first))
            {
                const auto* declared = analysis.find_declared(declaration);
                const auto is_variable = declared != nullptr && (declared->kind == NameKind::variable || declared->kind == NameKind::parameter);
                const auto is_outside = declaration.file == file && function.start <= declaration.offset && declaration.offset < function.end
                    && (declaration.offset < range.start || declaration.offset >= range.end);
                const auto is_known = std::any_of(ret.begin(), ret.end(), [&](const Variable& x) { return x.declaration == declaration; });
                if(is_variable && is_outside && is_known == false) { ret.emplace_back(Variable{declared->name, declaration}); }
            }
        }
        return ret;
    }

    void
    extract_function()
    {
        const auto* global = find_global(selected.start);
        if(global == nullptr || selected.start >= selected.end || is_inside(selected, global->range) == false) { return; }
        const auto first = find_index(selected.start);
        const auto last = find_index(selected.end);
        for(auto index = first; index < last; index += 1)
        {
            if(tokens[index].type == TokenType::RETURN || tokens[index].lexeme == "this" || tokens[index].type == TokenType::DOLLAR) { return; }
        }

        const auto* value = find_selected_value();
        const DeclaredName* returned = nullptr;
        if(value == nullptr)
        {
            // everything selected has to be complete statements in the same block
            const auto start = analysis.statements.find(selected.start);
            if(start == analysis.statements.end()) { return; }
            auto end = start->second.range.end;
            for(const auto& [at, x]: analysis.statements)
            {
                if(x.block == start->second.block && at >= selected.start && at < selected.end) { end = std::max(end, x.range.end); }
            }
            if(end != selected.end) { return; }

            for(const auto& [at, x]: analysis.statements)
            {
                if(x.type != StatementType::var_statement || x.block != start->second.block || at < selected.start || at >= selected.end) { continue; }
                for(auto place = analysis.declared.lower_bound({file, at}); place != analysis.declared.end() && place->first.file == file && place->first.offset < x.range.end; ++place)
                {
                    const auto uses = analysis.graph.find_uses({place->first});
                    const auto is_used = std::any_of(uses.begin(), uses.end(), [&](const Place& use) { return use.file == file && use.offset >= selected.end; });
                    if(is_used == false) { continue; }
                    // there is only room for one value
                    if(returned != nullptr) { return; }
                    returned = &place->second;
                }
            }
        }

        const auto type = value != nullptr ? value->type.to_string() : returned != nullptr ? find_variable_type(analysis, returned->place.offset) : "";
        if((value != nullptr || returned != nullptr) && (type.empty() || type.find(" | ") != std::string::npos)) { return; }

        auto variables = find_outside_variables(selected, global->range);
        std::vector<std::string> types;
        for(const auto& x: variables)
        {
            types.emplace_back(find_variable_type(analysis, x.declaration.offset));
            if(types.back().empty() || types.back().find(" | ") != std::string::npos) { return; }
        }

        const auto name = find_free_name("new_function");
        auto kind = std::string{"func"};
        // what is changed and if it is a func isn't known, but the errors tell if it is wrong
        for(std::size_t attempt = 0; attempt < variables.size() + 2; attempt += 1)
        {
            std::vector<std::string> parameters;
            std::vector<std::string> arguments;
            for(std::size_t index = 0; index < variables.size(); index += 1)
            {
                const auto& x = variables[index];
                const auto* mut = x.is_mutable ? "mut " : "";
                parameters.emplace_back(fmt::format("{}{}: {}", mut, x.name, types[index]));
                arguments.emplace_back(fmt::format("{}{}{}", index == 0 ? "" : x.name + ": ", mut, x.name));
            }
            const auto indent = find_indent(selected.start);
            auto body = find_text(selected);
            // the same code but in a function
            for(auto at = body.find('\n'); at != std::string::npos; at = body.find('\n', at + 1))
            {
                if(indent.empty() == false && body.compare(at + 1, indent.size(), indent) == 0) { body.replace(at + 1, indent.size(), "    "); }
            }
            auto call = fmt::format("{}({})", name, fmt::join(arguments, ", "));
            if(value != nullptr) { body = fmt::format("return {};", body); }
            else if(returned != nullptr)
            {
                body += fmt::format("\n    return {};", returned->name);
                call = fmt::format("{} {} = {};", tokens[find_index(returned->place.offset) - 1].lexeme, returned->name, call);
            }
            else { call += ";"; }
            const auto declaration = fmt::format("\n\n{} {}({}){}\n{{\n    {}\n}}", kind, name, fmt::join(parameters, ", "), type.empty() ? "" : ": " + type, body);
            auto edits = std::vector{replace(selected, call), insert(global->range.end, declaration)};

            const auto error = find_new_error(edits);
            if(error.empty())
            {
                const auto at = find_after_edits(edits, name);
                result.emplace_back(Action{ActionKind::extract, "Extract to a function", std::move(edits), std::nullopt, at});
                return;
            }
            const auto changed = error.ends_with("isn't marked with move") ? std::nullopt : find_immutable(error);
            const auto variable = std::find_if(variables.begin(), variables.end(), [&changed](const Variable& x) { return changed && x.name == *changed && x.is_mutable == false; });
            if(variable != variables.end())
            {
                variable->is_mutable = true;
                kind = "proc";
            }
            else if(kind == "func") { kind = "proc"; }
            else { return; }
        }
    }

    void
    inline_variable()
    {
        const auto* token = analysis.main().find_name(selected.start);
        if(token == nullptr) { return; }
        const auto declarations = analysis.graph.find_declarations({file, token->offset.start});
        if(declarations.size() != 1 || declarations.begin()->file != file) { return; }
        const auto place = *declarations.begin();
        const auto name = find_index(place.offset);
        const auto* declared = analysis.find_declared(place);
        const auto* statement = find_statement({place.offset, place.offset + 1});
        const auto is_let = declared != nullptr && declared->kind == NameKind::variable && name > 0 && tokens[name - 1].type == TokenType::LET && tokens[name + 1].type == TokenType::EQUAL;
        if(is_let == false || statement == nullptr || statement->type != StatementType::var_statement || tokens[find_index(statement->range.start)].type != TokenType::LET) { return; }

        const auto first = name + 2;
        const auto last = find_index(statement->range.end) - 1; // the ;
        if(tokens[last].type != TokenType::SEMICOLON || first >= last) { return; }
        const auto value = OffsetNoSource{tokens[first].offset.start, tokens[last - 1].offset.end};
        const auto uses = analysis.graph.find_uses({place});
        if(uses.empty()) { return; }

        auto is_changing = false; // it matters when it is evaluated
        for(auto index = first; index < last; index += 1)
        {
            const auto type = tokens[index].type;
            is_changing = is_changing || type == TokenType::LEFT_PAREN || type == TokenType::PIPE || type == TokenType::DOT || type == TokenType::LEFT_BRACKET || type == TokenType::STAR
                || tokens[index].lexeme == "move" || type == TokenType::LEFT_BRACE;
        }
        for(const auto& x: find_outside_variables(value, {0, source.size()}))
        {
            const auto at = find_index(x.declaration.offset);
            const auto type = analysis.find_declared(x.declaration)->kind;
            is_changing = is_changing || (type == NameKind::variable ? tokens[at - 1].type != TokenType::LET : tokens[at - 1].type == TokenType::MUT);
        }
        if(is_changing)
        {
            const auto next = analysis.statements.find(tokens[last + 1].offset.start);
            const auto is_next = uses.size() == 1 && next != analysis.statements.end() && uses.begin()->offset < next->second.range.end;
            const auto is_simple = is_next && (next->second.type == StatementType::var_statement || next->second.type == StatementType::return_statement
                || next->second.type == StatementType::expression_statement || next->second.type == StatementType::assign_statement);
            if(is_simple == false) { return; }
            // and nothing else can happen before it
            for(auto index = last + 1; index < find_index(uses.begin()->offset); index += 1)
            {
                const auto type = tokens[index].type;
                if(type == TokenType::RIGHT_PAREN || type == TokenType::AND || type == TokenType::OR || type == TokenType::QUESTION_QUESTION || type == TokenType::ARROW || type == TokenType::LEFT_BRACE) { return; }
            }
        }

        const auto text = find_text(value);
        const auto is_whole = last - first == 1 || (tokens[first].type == TokenType::IDENTIFIER && find_closing(first + 1) == last - 1);
        auto end = statement->range.end;
        // the rest of the line too
        const auto next = source.find_first_not_of(" \t", end);
        const auto before = source.find_last_not_of(" \t", statement->range.start - 1);
        auto start = statement->range.start;
        if(next != std::string::npos && source[next] == '\n' && before != std::string::npos && source[before] == '\n')
        {
            end = next + 1;
            start = before + 1;
        }
        auto edits = std::vector{replace({start, end}, "")};
        for(const auto& x: uses)
        {
            if(x.file != file) { return; }
            edits.emplace_back(replace({x.offset, x.offset + declared->name.size()}, is_whole ? text : "(" + text + ")"));
        }
        if(find_new_error(edits).empty()) { result.emplace_back(Action{ActionKind::inline_value, fmt::format("Inline '{}'", declared->name), std::move(edits)}); }
    }

    void
    add_type()
    {
        const auto* token = analysis.main().find_name(selected.start);
        const auto* declared = token != nullptr ? analysis.find_declared({file, token->offset.start}) : nullptr;
        if(declared == nullptr || declared->kind != NameKind::variable) { return; }
        const auto name = find_index(token->offset.start);
        const auto before = name > 0 ? tokens[name - 1].type : TokenType::EOF;
        const auto is_variable = before == TokenType::LET || before == TokenType::VAR || before == TokenType::CONST;
        const auto type = find_variable_type(analysis, token->offset.start);
        if(is_variable == false || tokens[name + 1].type != TokenType::EQUAL || type.empty() || type.find(" | ") != std::string::npos) { return; }
        auto edits = std::vector{insert(token->offset.end, ": " + type)};
        if(find_new_error(edits).empty()) { result.emplace_back(Action{ActionKind::rewrite, "Write the type", std::move(edits)}); }
    }

    void
    add_documentation()
    {
        const auto* token = analysis.main().find_name(selected.start);
        const auto* declared = token != nullptr ? analysis.find_declared({file, token->offset.start}) : nullptr;
        if(declared == nullptr || declared->documentation.empty() == false) { return; }
        const auto* function = declared->function;
        const auto is_type = declared->kind == NameKind::structure || declared->kind == NameKind::interface || declared->kind == NameKind::onion || declared->kind == NameKind::enumeration || declared->kind == NameKind::trait;
        if(function == nullptr && is_type == false) { return; }
        const auto statement = analysis.statements.find(declared->range.start);
        if(statement != analysis.statements.end()) { return; }

        const auto indent = find_indent(declared->range.start);
        auto text = fmt::format("#doc\n{}{{\n{}    TODO\n", indent, indent);
        if(function != nullptr)
        {
            if(function->parameters.empty() == false || function->return_type) { text += "\n"; }
            for(const auto& x: function->parameters)
            {
                if(x.name != "_") { text += fmt::format("{}    #param {} TODO\n", indent, x.name); }
            }
            if(function->return_type) { text += fmt::format("{}    #return TODO\n", indent); }
        }
        text += fmt::format("{}}}\n{}", indent, indent);
        auto edits = std::vector{insert(declared->range.start, std::move(text))};
        if(find_new_error(edits).empty()) { result.emplace_back(Action{ActionKind::rewrite, "Add documentation", std::move(edits)}); }
    }

    void
    organize_imports()
    {
        struct Import
        {
            std::string module;
            std::map<std::string, std::string> names; // with the attributes
        };
        std::map<std::tuple<bool, std::string, std::string>, Import> imports; // the last is for the ones with #all, that can't be joined
        std::size_t index = 0;
        while(index < tokens.size() && tokens[index].type != TokenType::FROM)
        {
            if(tokens[index].type != TokenType::DOC_START && index == 0) { return; }
            index += 1;
        }
        if(index >= tokens.size() || (index > 0 && tokens[index - 1].type != TokenType::DOC_END)) { return; }
        const auto start = tokens[index].offset.start;
        auto end = start;
        while(index + 3 < tokens.size() && tokens[index].type == TokenType::FROM)
        {
            // a comment would be lost
            if(source.find_first_not_of(" \t\r\n", end) < tokens[index].offset.start) { return; }
            const auto first_in_path = index + 1;
            index = first_in_path + 1;
            while(index + 2 < tokens.size() && tokens[index].type == TokenType::SLASH) { index += 2; }
            const auto module = find_text({tokens[first_in_path].offset.start, tokens[index - 1].offset.end});
            const auto end_of_import = std::find_if(tokens.begin() + static_cast<std::ptrdiff_t>(index), tokens.end(), [](const Token& x) { return x.type == TokenType::SEMICOLON; });
            const auto is_all = std::any_of(tokens.begin() + static_cast<std::ptrdiff_t>(index), end_of_import, [](const Token& x) { return x.type == TokenType::HASH_ALL; });
            const auto all = is_all && end_of_import != tokens.end() ? find_text({tokens[index].offset.start, end_of_import->offset.start}) : "";
            auto& import = imports[{tokens[index].type == TokenType::EXPORT, module, all}];
            import.module = module;
            index += 1;
            while(index + 1 < tokens.size() && tokens[index - 1].type != TokenType::SEMICOLON)
            {
                const auto first = index;
                while(index + 1 < tokens.size() && tokens[index].type != TokenType::COMMA && tokens[index].type != TokenType::SEMICOLON)
                {
                    if(is_opening(tokens[index].type)) { index = find_closing(index).value_or(index); }
                    index += 1;
                }
                if(index == first) { return; }
                const auto& name = tokens[index - 1];
                const auto text = find_text({tokens[first].offset.start, name.offset.end});
                if(text.find("//") != std::string::npos || text.find("/*") != std::string::npos) { return; }
                const auto is_unused = std::any_of(analysis.diagnostics.begin(), analysis.diagnostics.end(), [&](const Diagnostic& x)
                {
                    return x.where.file == file && x.where.range.start == name.offset.start && x.message.starts_with("The import '");
                });
                if(is_unused == false) { import.names.insert({std::string{name.lexeme}, text}); }
                index += 1;
            }
            end = tokens[index - 1].offset.end;
        }
        std::vector<std::string> lines;
        for(const auto& [key, x]: imports)
        {
            std::vector<std::string> names;
            for(const auto& [name, text]: x.names) { names.emplace_back(text); }
            if(names.empty() == false) { lines.emplace_back(fmt::format("from {} {} {};", x.module, std::get<0>(key) ? "export" : "import", fmt::join(names, ", "))); }
        }
        const auto text = fmt::format("{}", fmt::join(lines, "\n"));
        if(find_text({start, end}) == text) { return; }
        auto edits = std::vector{replace({start, end}, text)};
        if(find_new_error(edits).empty()) { result.emplace_back(Action{ActionKind::organize_imports, "Organize imports", std::move(edits)}); }
    }
};


}}


namespace cz
{


std::vector<Action>
find_actions(Workspace* workspace, const std::string& file, const OffsetNoSource& selected)
{
    const auto* analysis = workspace->find(file);
    if(analysis == nullptr) { return {}; }
    const auto& source = analysis->main().source->source;
    auto range = OffsetNoSource{std::min(selected.start, source.size()), std::min(selected.end, source.size())};
    // spaces around the code are easy to select by mistake
    while(range.start < range.end && std::string_view{" \t\r\n"}.find(source[range.start]) != std::string_view::npos) { range.start += 1; }
    while(range.start < range.end && std::string_view{" \t\r\n"}.find(source[range.end - 1]) != std::string_view::npos) { range.end -= 1; }

    auto finder = ActionFinder{workspace, *analysis, range};
    finder.find_fixes();
    if(range.start < range.end)
    {
        finder.extract_variable();
        finder.extract_function();
    }
    finder.inline_variable();
    finder.add_type();
    finder.add_documentation();
    finder.organize_imports();
    return std::move(finder.result);
}


}
