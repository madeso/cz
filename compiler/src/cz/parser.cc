#include "cz/parser.h"

#include <algorithm>
#include <cassert>
#include <deque>
#include <initializer_list>

#include <set>
#include <utility>

#include <fmt/format.h>

#include "cz/ast.h"
#include "cz/errorhandler.h"
#include "cz/scanner.h"
#include "cz/format.h"
#include "cz/printhandler.h"


namespace cz { namespace {


struct ParseError{};


Offset
offset_start_end(const Offset& start, const Offset& end)
{
    assert(start.source == end.source);
    return {start.source, start.start, end.end};
}


std::string
token_to_string(const Token& token)
{
    switch(token.type)
    {
    case TokenType::EOF: return "end of file";
    case TokenType::STRING: return "string";
    case TokenType::DOC_START: return "'#doc'";
    case TokenType::FORMAT_START: case TokenType::FORMAT_TEXT: case TokenType::FORMAT_END: return "a formatted string";
    default: return fmt::format("'{}'", token.lexeme);
    }
}


/// What kind of code are we parsing?
enum class MacroLevel
{
    none, // regular code
    compile, // the code in a macro, that runs while compiling
    emit // the code that a macro generates
};


struct Parser
{
    std::vector<Token> tokens;
    ErrorHandler* error_handler;
    std::size_t current = 0;
    int error_count = 0;
    std::vector<ReportedError> scan_errors; // that aren't a part of something we have parsed yet
    std::string last_error;

    struct ParsedName
    {
        std::string name;
        Offset offset;
    };
    bool is_lambda_result = false; // then a => after the type is the start of the body
    std::vector<std::shared_ptr<Statement>> following_statements; // that belong after the statement that was parsed
    std::vector<ParsedName> used_variables; // everything that could be a variable, for functions that capture all they use
    std::size_t placeholder_count = 0; // how many $ there are on the right side of the current |>
    std::optional<std::size_t> pipeline_step; // the first token of what is after the last |>

    u64 next_statement_uid = 0;
    u64 next_expression_uid = 0;


    // --------------------------------------------------------------------------------------------
    // constructor

    explicit Parser(std::vector<Token> t, ErrorHandler* eh, std::vector<ReportedError> scan)
        : tokens(std::move(t))
        , error_handler(eh)
        , scan_errors(std::move(scan))
    {
        assert(tokens.empty() == false && tokens.back().type == TokenType::EOF);
        join_module_names();
    }

    std::deque<std::string> joined_names; // for the tokens

    /// After `from a import #all : b;` the names in it are written as `b.name`. That is a single name for everything after this, so nothing else
    /// has to know about it. The code in examples has its own imports.
    void
    join_module_names()
    {
        std::set<std::string_view> modules;
        const auto skip_example = [this](std::size_t* index)
        {
            while(tokens[*index].type == TokenType::DOC_EXAMPLE && *index + 1 < tokens.size())
            {
                *index = find_documentation_end(*index, TokenType::DOC_EXAMPLE, TokenType::DOC_EXAMPLE_END) + 1;
            }
        };
        for(std::size_t index = 0; index + 2 < tokens.size(); index += 1)
        {
            skip_example(&index);
            const auto is_name = index + 2 < tokens.size() && tokens[index].type == TokenType::HASH_ALL && tokens[index + 1].type == TokenType::COLON && tokens[index + 2].type == TokenType::IDENTIFIER;
            if(is_name) { modules.insert(tokens[index + 2].lexeme); }
        }
        if(modules.empty()) { return; }

        std::vector<Token> joined;
        for(std::size_t index = 0; index < tokens.size(); index += 1)
        {
            const auto first = index;
            skip_example(&index);
            joined.insert(joined.end(), tokens.begin() + static_cast<std::ptrdiff_t>(first), tokens.begin() + static_cast<std::ptrdiff_t>(index));
            auto token = tokens[index];
            const auto is_after_dot = joined.empty() == false && (joined.back().type == TokenType::DOT || joined.back().type == TokenType::QUESTION_DOT);
            const auto is_module = token.type == TokenType::IDENTIFIER && is_after_dot == false && modules.contains(token.lexeme) && tokens[index + 1].type == TokenType::DOT;
            if(is_module && (tokens[index + 2].type == TokenType::IDENTIFIER || tokens[index + 2].type == TokenType::MACRO))
            {
                const auto& name = tokens[index + 2];
                joined_names.emplace_back(fmt::format("{}.{}", token.lexeme, name.lexeme));
                token.type = name.type;
                token.lexeme = joined_names.back();
                token.offset.end = name.offset.end;
                index += 2;
            }
            joined.emplace_back(std::move(token));
        }
        tokens = std::move(joined);
    }

    // --------------------------------------------------------------------------------------------
    // util functions

    StatementId new_stmt() { return {next_statement_uid++}; }
    ExpressionId new_expr() { return {next_expression_uid++}; }


    // --------------------------------------------------------------------------------------------
    // declarations

    std::shared_ptr<Module>
    parse_module(const std::string& name)
    {
        auto module = std::make_shared<Module>();
        module->name = name;
        module->source = tokens.back().offset.source;

        while(is_at_end() == false)
        {
            const auto start = current;
            const auto generic_count = count_generic(*module);
            try
            {
                parse_declaration(module.get());
                if(count_generic(*module) != generic_count) { add_used_in_generic(module.get(), start); }
            }
            catch(const ParseError&)
            {
                synchronize_to_declaration();
            }
        }

        if(template_offset && name != template_module_name)
        {
            // t-strings need the types in it, but nothing in it can be used without importing it
            module->imports.emplace_back(ImportDeclaration{false, std::string{template_module_name}, *template_offset, {}, false, true});
        }
        module->embedded = std::move(embedded_files);
        module->has_unnamed_calls = has_unnamed_calls;
        module->next_statement_uid = next_statement_uid;
        module->next_expression_uid = next_expression_uid;
        return module;
    }

    static std::ptrdiff_t
    count_generic(const Module& module)
    {
        const auto count = [](const auto& declarations) { return std::count_if(declarations.begin(), declarations.end(), [](const auto& x) { return x.type_parameters.empty() == false; }); };
        return count(module.functions) + count(module.structs) + count(module.unions) + count(module.typedefs);
    }

    /// The first name is the one that is declared
    void
    add_used_in_generic(Module* module, std::size_t start) const
    {
        std::optional<std::string> declared;
        for(auto index = start; index < current; index += 1)
        {
            const auto& token = tokens[index];
            const auto is_declaring = index > start && token.type == TokenType::IDENTIFIER && declared.has_value() == false && is_before_name(tokens[index - 1].type);
            if(is_declaring) { declared = token.lexeme; }
            else if(token.type == TokenType::IDENTIFIER && token.lexeme != declared) { module->used_in_generic.emplace(token.lexeme); }
        }
    }

    static bool
    is_before_name(TokenType type)
    {
        return type == TokenType::FUNC || type == TokenType::PROC || type == TokenType::STRUCT || type == TokenType::UNION || type == TokenType::TYPE
            || type == TokenType::ALIAS || type == TokenType::HASH_ARRAY || type == TokenType::HASH_DICTIONARY || type == TokenType::INTERFACE;
    }

    void
    parse_declaration(Module* module)
    {
        // errors between declarations don't affect anything
        std::erase_if(scan_errors, [this](const ReportedError& x) { return x.where.start < peek().offset.start; });

        if(match({TokenType::FROM}))
        {
            module->imports.emplace_back(parse_import());
            take_scan_error();
            return;
        }

        if(parse_declaration_documentation(module) == false)
        {
            return;
        }

        auto attributes = parse_attributes();
        const auto is_exported = match({TokenType::EXPORT});

        if(check(TokenType::HASH_ATTRIBUTE))
        {
            throw error(peek().offset, wrong_attribute_message);
        }
        else if(match({TokenType::STRUCT}))
        {
            const auto start = current;
            try
            {
                add_if_ok(&module->structs, parse_struct(std::move(attributes), is_exported));
            }
            catch(const ParseError&)
            {
                if(skip_struct(start) == false) { throw; }
            }
        }
        else if(match({TokenType::ENUM}))
        {
            if(check(TokenType::UNION)) { add_if_ok(&module->unions, parse_union(std::move(attributes), is_exported)); }
            else { add_if_ok(&module->enums, parse_enum(std::move(attributes), is_exported)); }
        }
        else if(match({TokenType::TYPE, TokenType::ALIAS}))
        {
            add_if_ok(&module->typedefs, parse_typedef(std::move(attributes), is_exported));
        }
        else if(match({TokenType::TRAIT}))
        {
            const auto start = current;
            try
            {
                add_if_ok(&module->traits, parse_trait(std::move(attributes), is_exported));
            }
            catch(const ParseError&)
            {
                if(skip_struct(start) == false) { throw; }
            }
        }
        else if(match({TokenType::INTERFACE}))
        {
            const auto start = current;
            try
            {
                add_if_ok(&module->structs, parse_interface(std::move(attributes), is_exported));
            }
            catch(const ParseError&)
            {
                if(skip_struct(start) == false) { throw; }
            }
        }
        else if(match({TokenType::HASH_DEFINE}))
        {
            auto documentation = take_documentation();
            auto macro = parse_macro(std::move(attributes), is_exported);
            macro->documentation = std::move(documentation);
            parse_attributes_after(&macro->attributes, &macro->error);
            module->macros.emplace_back(std::move(macro));
        }
        else if(match({TokenType::CONST}))
        {
            auto documentation = take_documentation();
            add_if_ok(&module->consts, ConstDeclaration
            {
                is_exported, parse_var_declaration(std::move(attributes), VariableKind::const_variable), std::move(documentation)
            });
        }
        else if(match({TokenType::FUNC, TokenType::PROC}))
        {
            auto function = parse_function(std::move(attributes), is_exported);
            parse_attributes_after(&function.attributes, &function.syntax_error);
            module->functions.emplace_back(std::move(function));
        }
        else if(match({TokenType::HASH_OVERLOAD}))
        {
            add_if_ok(&module->overloads, parse_overload(std::move(attributes), is_exported));
        }
        else if(match({TokenType::HASH_TEST}))
        {
            const auto start = previous_offset();
            if(is_exported) { error(start, "A #test can't be exported, nothing can use it"); }
            if(attributes.empty() == false) { error(start, "A #test can't have attributes, tags are written after the name"); }
            if(const auto documentation = take_documentation()) { error(documentation->offset, "A #test can't have a #doc, use the name to describe it"); }
            module->functions.emplace_back(parse_test());
        }
        else if(check(TokenType::LET) || check(TokenType::VAR))
        {
            throw error(peek().offset, "Only const variables are allowed outside of functions");
        }
        else
        {
            throw error(peek().offset, fmt::format("Expected a declaration but found {}", token_to_string(peek())));
        }
    }

    /// We don't know what it should have been if there is a error in it
    template<typename T>
    void
    add_if_ok(std::vector<T>* declarations, T declaration)
    {
        std::optional<std::string> error;
        parse_attributes_after(get_attributes(&declaration), &error);
        if(take_scan_error().has_value() == false && error.has_value() == false)
        {
            declarations->emplace_back(std::move(declaration));
        }
    }

    template<typename T>
    static std::vector<Attribute>*
    get_attributes(T* declaration)
    {
        return &declaration->attributes;
    }

    static std::vector<Attribute>*
    get_attributes(ConstDeclaration* declaration)
    {
        return &declaration->variable->attributes;
    }

    /// Returns the first scan error in what is parsed so far, and forgets all of them.
    std::optional<std::string>
    take_scan_error()
    {
        const auto end = previous().offset.end;
        std::optional<std::string> ret;
        std::erase_if(scan_errors, [&](const ReportedError& x)
        {
            if(x.where.start >= end)
            {
                return false;
            }
            if(ret.has_value() == false)
            {
                ret = describe_error(x.where, x.message);
            }
            return true;
        });
        return ret;
    }

    /// Either `folder/name` or `"../folder/name"`
    ImportDeclaration
    parse_module_path()
    {
        if(match({TokenType::STRING}))
        {
            const auto& file = previous();
            auto path = std::get<std::string>(file.literal);
            const auto old_count = error_count;
            if(const auto message = find_path_error(path)) { error(file.offset, *message); }
            return ImportDeclaration{false, std::move(path), file.offset, {}, error_count > old_count, false, true};
        }

        const auto& first = consume(TokenType::IDENTIFIER, "Expected module name after 'from'");
        auto path = std::string{first.lexeme};
        auto offset = first.offset;
        while(match({TokenType::SLASH}))
        {
            const auto& next = consume(TokenType::IDENTIFIER, "Expected a name after '/'");
            path += "/" + std::string{next.lexeme};
            offset.end = next.offset.end;
        }
        return ImportDeclaration{false, std::move(path), offset, {}};
    }

    ImportDeclaration
    parse_import()
    {
        auto ret = parse_module_path();

        if(match({TokenType::EXPORT}))
        {
            ret.is_export = true;
        }
        else
        {
            consume(TokenType::IMPORT, "Expected 'import' or 'export' after module name");
        }

        do
        {
            auto attributes = parse_attributes();
            if(match({TokenType::HASH_ALL}))
            {
                const auto offset = previous_offset();
                ret.all = ImportedAll{std::move(attributes), offset, "", offset};
                if(match({TokenType::COLON}))
                {
                    const auto& name = consume(TokenType::IDENTIFIER, "Expected a name for the module after ':'");
                    ret.all->name = name.lexeme;
                    ret.all->name_offset = name.offset;
                    if(ret.is_export) { error(name.offset, "A module can't be exported with a name, only the names in it"); }
                }
                if(ret.names.empty() == false || check(TokenType::COMMA)) { throw error(offset, "#all has to be the only thing in the import, write another import for the names"); }
                break;
            }
            const auto& name = match({TokenType::MACRO}) ? previous() : consume(TokenType::IDENTIFIER, fmt::format("Expected name to {}", ret.is_export ? "export" : "import"));
            auto imported = ImportedName{std::move(attributes), std::string{name.lexeme}, name.offset, std::string{name.lexeme}, name.offset};
            if(match({TokenType::COLON}))
            {
                const auto& local = consume(name.type, name.type == TokenType::MACRO ? "Expected a new name for the macro, like @name," : "Expected the new name after ':'");
                imported.local_name = local.lexeme;
                imported.local_offset = local.offset;
            }
            ret.names.emplace_back(std::move(imported));
        } while(match({TokenType::COMMA}));
        consume_semicolon(ret.is_export ? "export" : "import");

        return ret;
    }

    StructDeclaration
    parse_struct(std::vector<Attribute> attributes, bool is_exported)
    {
        const auto kind =
            match({TokenType::HASH_ARRAY}) ? StructKind::array :
            match({TokenType::HASH_DICTIONARY}) ? StructKind::dictionary :
            StructKind::regular;
        const auto& name = consume(TokenType::IDENTIFIER, "Expected struct name");
        auto ret = StructDeclaration{std::move(attributes), is_exported, std::string{name.lexeme}, name.offset, {}};
        ret.kind = kind;
        ret.documentation = take_documentation();

        ret.type_parameters = parse_type_parameters();
        if(match({TokenType::COLON}))
        {
            do
            {
                ret.traits.emplace_back(parse_trait_name());
            } while(match({TokenType::COMMA}));
        }

        std::optional<FieldDeclaration> embedded;
        if(match({TokenType::HASH_EXTEND}))
        {
            auto type = parse_named_type();
            // without the module, `module.name`
            const auto field_name = type.name.substr(type.name.rfind('.') + 1);
            embedded = FieldDeclaration{field_name, type.offset, type, true};
        }

        consume(TokenType::LEFT_BRACE, embedded ? "Expected '{' after the extended struct" : "Expected '{' or #extend after struct name");
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(parse_member_documentation() == false) { break; }
            if(match({TokenType::HASH_IMPLY_VAR}))
            {
                if(next_documentation) { error(next_documentation->offset, "#imply_var can't have a #doc"); }
                parse_hint_variables(&ret.hint_variables);
                continue;
            }
            auto function_attributes = parse_attributes();
            const auto is_static = match({TokenType::STATIC});
            if(match({TokenType::FUNC, TokenType::PROC}))
            {
                if(auto function = parse_struct_function(std::move(function_attributes), is_static))
                {
                    ret.functions.emplace_back(std::move(*function));
                }
                continue;
            }
            if(is_static)
            {
                throw error(peek().offset, fmt::format("Expected func or proc after static but found {}", token_to_string(peek())));
            }
            if(function_attributes.empty() == false)
            {
                throw error(peek().offset, fmt::format("Expected a func or proc after the attributes but found {}", token_to_string(peek())));
            }
            ret.fields.emplace_back(parse_field());
            consume_semicolon("struct field");
        }
        consume(TokenType::RIGHT_BRACE, "Expected '}' after struct fields");
        if(embedded)
        {
            ret.fields.insert(ret.fields.begin(), std::move(*embedded));
        }
        if(kind != StructKind::regular && ret.fields.empty() == false)
        {
            error(ret.fields[0].offset, fmt::format("{} can't have fields or extend a struct, only have functions", kind == StructKind::array ? "A #array" : "A #dictionary"));
            ret.fields.clear();
        }

        return ret;
    }

    TypeName
    parse_trait_name()
    {
        auto ret = parse_named_type();
        if(ret.scope.empty() == false)
        {
            throw error(ret.offset, "Expected the name of a trait");
        }
        return ret;
    }

    TraitDeclaration
    parse_trait(std::vector<Attribute> attributes, bool is_exported)
    {
        const auto& name = consume(TokenType::IDENTIFIER, "Expected trait name");
        auto ret = TraitDeclaration{std::move(attributes), is_exported, std::string{name.lexeme}, name.offset, {}, parse_type_parameters()};
        ret.documentation = take_documentation();
        for(auto& parameter: ret.type_parameters)
        {
            if(parameter.traits.empty() == false)
            {
                error(parameter.traits[0].offset, "The type parameters of a trait can't have traits");
                parameter.traits.clear();
            }
        }

        consume(TokenType::LEFT_BRACE, "Expected '{' after trait name");
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(parse_member_documentation() == false) { break; }
            if(auto function = parse_trait_function("a trait"))
            {
                ret.functions.emplace_back(std::move(*function));
            }
        }
        consume(TokenType::RIGHT_BRACE, "Expected '}' after trait functions");
        return ret;
    }

    /// `interface Name<T> { func size(): int; }`
    StructDeclaration
    parse_interface(std::vector<Attribute> attributes, bool is_exported)
    {
        const auto& name = consume(TokenType::IDENTIFIER, "Expected interface name");
        auto ret = StructDeclaration{std::move(attributes), is_exported, std::string{name.lexeme}, name.offset, {}};
        ret.is_interface = true;
        ret.documentation = take_documentation();
        ret.type_parameters = parse_type_parameters();
        consume(TokenType::LEFT_BRACE, "Expected '{' after interface name");
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(parse_member_documentation() == false) { break; }
            auto function = parse_trait_function("a interface");
            if(function.has_value() == false) { continue; }
            if(function->is_static)
            {
                error(function->offset, fmt::format("'{}' is in a interface, so it can't be static", function->name));
            }
            else if(function->return_type && function->return_type->kind == TypeNameKind::automatic)
            {
                error(function->return_type->offset, "#auto can't be used in a interface, all structs need to return the same type");
            }
            else
            {
                ret.functions.emplace_back(std::move(*function));
            }
        }
        consume(TokenType::RIGHT_BRACE, "Expected '}' after interface functions");
        return ret;
    }

    /// Returns nullopt if it can't be used
    std::optional<FunctionDeclaration>
    parse_trait_function(std::string_view container)
    {
        const auto is_static = match({TokenType::STATIC});
        if(match({TokenType::FUNC, TokenType::PROC}) == false)
        {
            throw error(peek().offset, fmt::format("Expected func or proc in the {} but found {}", container.substr(2), token_to_string(peek())));
        }
        auto ret = parse_struct_function({}, is_static);
        return ret && check_trait_function(*ret, container) ? std::move(ret) : std::nullopt;
    }

    /// returns false if the function can't be used
    bool
    check_trait_function(const FunctionDeclaration& x, std::string_view container)
    {
        if(x.syntax_error)
        {
            return false;
        }
        auto is_ok = true;
        const auto report = [&](const Offset& offset, const std::string& message)
        {
            error(offset, message);
            is_ok = false;
        };
        if(x.body)
        {
            report(x.offset, fmt::format("'{}' is in {}, so it can't have a body", x.name, container));
        }
        if(x.attributes.empty() == false)
        {
            report(x.attributes[0].offset, fmt::format("Attributes can't be used in {}", container));
        }
        if(x.hints.empty() == false)
        {
            report(x.hints[0].offset, fmt::format("State hints can't be used in {}", container));
        }
        const auto check_type = [&report, container](const TypeName& type)
        {
            if(type.kind != TypeNameKind::named && type.kind != TypeNameKind::tuple && type.kind != TypeNameKind::function)
            {
                report(type.offset, fmt::format("The types in {} need to have a name", container));
            }
        };
        for(const auto& parameter: x.parameters)
        {
            check_type(parameter.type);
            if(parameter.attributes.empty() == false)
            {
                report(parameter.attributes[0].offset, fmt::format("Attributes can't be used in {}", container));
            }
        }
        if(x.return_type)
        {
            // #auto only means that something is returned
            if(x.return_type->kind != TypeNameKind::automatic) { check_type(*x.return_type); }
        }
        return is_ok;
    }

    /// Returns nullopt if there is a error before the body. The rest of the struct can still be used.
    std::optional<FunctionDeclaration>
    parse_struct_function(std::vector<Attribute> attributes, bool is_static)
    {
        // the function would otherwise take the errors in the fields before it
        const auto before = previous().offset.start;
        std::vector<ReportedError> field_errors;
        std::erase_if(scan_errors, [&](const ReportedError& x)
        {
            const auto is_before = x.where.start < before;
            if(is_before)
            {
                field_errors.emplace_back(x);
            }
            return is_before;
        });

        const auto start = current;
        std::optional<FunctionDeclaration> ret;
        try
        {
            if(is_static && check(TokenType::MUT))
            {
                error(peek().offset, "A static function has no this, so it can't have mut before the name");
                advance();
            }
            ret = parse_function(std::move(attributes), false, true);
            ret->is_static = is_static;
            parse_attributes_after(&ret->attributes, &ret->syntax_error);
        }
        catch(const ParseError&)
        {
            const auto end = find_function_end(start);
            if(end.has_value() == false)
            {
                throw;
            }
            current = *end;
            skip_attributes_after();
            take_scan_error();
        }
        scan_errors.insert(scan_errors.begin(), field_errors.begin(), field_errors.end());
        return ret;
    }

    /// Continue after a struct or trait with a error, or the functions in it would look like regular functions.
    /// Returns false if the end is missing, then it is only moved past those functions.
    bool
    skip_struct(std::size_t start)
    {
        // a missing ) is no reason to skip more
        std::size_t braces = 0;
        for(auto index = start; index < tokens.size(); index += 1)
        {
            const auto type = tokens[index].type;
            if(type == TokenType::LEFT_BRACE) { braces += 1; }
            if(type == TokenType::RIGHT_BRACE)
            {
                if(braces == 0) { break; }
                braces -= 1;
            }
            if(braces == 0 && (type == TokenType::RIGHT_BRACE || type == TokenType::SEMICOLON))
            {
                current = index + 1;
                skip_attributes_after();
                return true;
            }
        }
        while(is_at_declaration_or_end() == false || check(TokenType::FUNC) || check(TokenType::PROC))
        {
            advance();
        }
        return false;
    }

    /// Find the first token after the body, or after the ; if there is no body. Returns nullopt if a brace is missing.
    std::optional<std::size_t>
    find_function_end(std::size_t start) const
    {
        std::size_t braces = 0;
        std::size_t parens = 0;
        for(auto index = start; index < tokens.size(); index += 1)
        {
            const auto type = tokens[index].type;
            if(type == TokenType::LEFT_PAREN) { parens += 1; }
            if(type == TokenType::RIGHT_PAREN && parens > 0) { parens -= 1; }
            if(type == TokenType::LEFT_BRACE) { braces += 1; }
            if(type == TokenType::RIGHT_BRACE)
            {
                if(braces == 0)
                {
                    return std::nullopt;
                }
                braces -= 1;
            }
            if(braces == 0 && parens == 0 && (type == TokenType::RIGHT_BRACE || type == TokenType::SEMICOLON))
            {
                return index + 1;
            }
        }
        return std::nullopt;
    }

    std::vector<FieldDeclaration>
    parse_struct_fields()
    {
        std::vector<FieldDeclaration> fields;
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(parse_member_documentation() == false) { break; }
            fields.emplace_back(parse_field());
            consume_semicolon("struct field");
        }
        consume(TokenType::RIGHT_BRACE, "Expected '}' after struct fields");
        return fields;
    }

    FieldDeclaration
    parse_field()
    {
        if(check(TokenType::FUNC) || check(TokenType::PROC) || check(TokenType::STATIC))
        {
            throw error(peek().offset, "Only structs declared with struct and a name can have functions");
        }
        auto documentation = take_documentation();
        const auto is_let = match({TokenType::LET});
        if(is_let == false)
        {
            // the same as writing nothing
            match({TokenType::VAR});
        }
        const auto& name = consume(TokenType::IDENTIFIER, "Expected field name");
        consume(TokenType::COLON, "Expected ':' after field name");
        auto ret = FieldDeclaration{std::string{name.lexeme}, name.offset, parse_type(TypeUse::field), false, is_let};
        ret.documentation = std::move(documentation);
        if(match({TokenType::EQUAL}))
        {
            if(match({TokenType::HASH_UNDEFINED})) { ret.default_kind = DefaultKind::undefined; }
            else if(match({TokenType::ELLIPSIS})) {} // the same as not specifying it
            else
            {
                ret.default_kind = DefaultKind::value;
                ret.default_value = parse_expression();
            }
        }
        return ret;
    }

    UnionDeclaration
    parse_union(std::vector<Attribute> attributes, bool is_exported)
    {
        consume(TokenType::UNION, "Expected 'union' after 'enum'");
        const auto& name = consume(TokenType::IDENTIFIER, "Expected union name");
        auto ret = UnionDeclaration{std::move(attributes), is_exported, std::string{name.lexeme}, name.offset, {}};
        ret.documentation = take_documentation();
        ret.type_parameters = parse_type_parameters();

        consume(TokenType::LEFT_BRACE, "Expected '{' after union name");
        ret.variants = parse_variants();
        return ret;
    }

    /// After the enum, the values are checked and calculated by the checker
    EnumDeclaration
    parse_enum(std::vector<Attribute> attributes, bool is_exported)
    {
        const auto is_bitset = match({TokenType::HASH_BITSET});
        const auto& name = consume(TokenType::IDENTIFIER, is_bitset ? "Expected enum name" : "Expected 'union', '#bitset' or a name after 'enum'");
        auto ret = EnumDeclaration{std::move(attributes), is_exported, is_bitset, std::string{name.lexeme}, name.offset, std::nullopt, {}};
        ret.documentation = take_documentation();
        if(check(TokenType::LESS))
        {
            throw error(peek().offset, "Only a enum union can be generic");
        }
        if(match({TokenType::COLON}))
        {
            const auto& size = consume(TokenType::IDENTIFIER, "Expected the type of the values");
            ret.size = TypeName{"", std::string{size.lexeme}, size.offset};
        }

        consume(TokenType::LEFT_BRACE, "Expected '{' after enum name");
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(parse_member_documentation() == false) { break; }
            auto documentation = take_documentation();
            const auto& value = consume(TokenType::IDENTIFIER, "Expected the name of a value");
            if(check(TokenType::LEFT_BRACE))
            {
                throw error(peek().offset, "Only the variants in a enum union can have fields, write 'enum union' to declare one");
            }
            ret.values.emplace_back(EnumValueDeclaration{std::string{value.lexeme}, value.offset, match({TokenType::EQUAL}) ? parse_expression() : nullptr, std::move(documentation)});
            if(match({TokenType::COMMA}) == false)
            {
                break;
            }
        }
        consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after enum value");
        return ret;
    }

    std::vector<VariantDeclaration>
    parse_variants()
    {
        std::vector<VariantDeclaration> variants;
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(parse_member_documentation() == false) { break; }
            variants.emplace_back(parse_variant());
            if(match({TokenType::COMMA}) == false)
            {
                break;
            }
        }
        consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after union variant");
        return variants;
    }

    /// The part after the name in `struct Name<T, U>`, empty if it isn't generic.
    std::vector<TypeParameter>
    parse_type_parameters()
    {
        std::vector<TypeParameter> ret;
        if(match({TokenType::LESS}))
        {
            do
            {
                const auto& name = consume(TokenType::IDENTIFIER, "Expected the name of a type parameter");
                ret.emplace_back(TypeParameter{std::string{name.lexeme}, name.offset});
                if(match({TokenType::COLON}))
                {
                    do
                    {
                        ret.back().traits.emplace_back(parse_trait_name());
                    } while(match({TokenType::PLUS}));
                }
            } while(match({TokenType::COMMA}));
            consume_type_end("Expected ',' or '>' after type parameter");
        }
        return ret;
    }


    // --------------------------------------------------------------------------------------------
    // documentation

    std::shared_ptr<const Documentation>
    take_documentation()
    {
        return std::exchange(next_documentation, nullptr);
    }

    /// Everything before a declaration. Returns false if there is no declaration after it.
    bool
    parse_declaration_documentation(Module* module)
    {
        next_documentation = nullptr;
        while(check(TokenType::DOC_START))
        {
            auto documentation = parse_documentation();
            auto& stored = documentation->is_module ? module->documentation : next_documentation;
            if(stored != nullptr)
            {
                error(documentation->offset, documentation->is_module ? "The module already has a #doc" : "What is after this already has a #doc");
                continue;
            }
            stored = std::move(documentation);
        }
        if(next_documentation != nullptr && (is_at_end() || check(TokenType::FROM)))
        {
            error(next_documentation->offset, "There is no declaration after this #doc, write #doc #module if it is about the module");
        }
        return is_at_end() == false && check(TokenType::FROM) == false;
    }

    /// Before something in a type. Returns false if there is nothing after it.
    bool
    parse_member_documentation()
    {
        next_documentation = nullptr;
        while(check(TokenType::DOC_START))
        {
            auto documentation = parse_documentation();
            if(documentation->is_module) { error(documentation->offset, "#doc #module can't be in a type"); }
            else if(next_documentation != nullptr) { error(documentation->offset, "What is after this already has a #doc"); }
            else { next_documentation = std::move(documentation); }
        }
        if(check(TokenType::RIGHT_BRACE) == false)
        {
            return true;
        }
        if(next_documentation != nullptr) { error(next_documentation->offset, "There is nothing after this #doc"); }
        return false;
    }

    /// The matching end for the start at the index, the scanner always adds one
    std::size_t
    find_documentation_end(std::size_t start, TokenType start_type = TokenType::DOC_START, TokenType end_type = TokenType::DOC_END) const
    {
        // the code in a example could also have documentation
        std::size_t depth = 0;
        for(auto index = start; index < tokens.size(); index += 1)
        {
            if(tokens[index].type == start_type) { depth += 1; }
            if(tokens[index].type == end_type)
            {
                depth -= 1;
                if(depth == 0) { return index; }
            }
        }
        assert(false && "the scanner should have added the end");
        return tokens.size() - 1;
    }

    std::shared_ptr<Documentation>
    parse_documentation()
    {
        const auto end = find_documentation_end(current);
        const auto& start = advance();
        auto ret = std::make_shared<Documentation>(Documentation{start.offset, std::get<bool>(start.literal)});
        const auto old_errors = error_count;

        auto* text = &ret->text;
        while(current < end)
        {
            const auto& token = advance();
            const auto* literal = std::get_if<std::string>(&token.literal);
            switch(token.type)
            {
            case TokenType::DOC_TEXT:
                if(literal->empty()) { break; }
                if(text == nullptr)
                {
                    const auto first = token.lexeme.find_first_not_of(" \t\r\n");
                    error(Offset{token.offset.source, token.offset.start + first, token.offset.end}, "There can't be text after a #example, write it before the tags");
                    break;
                }
                // only a unknown tag has text before and after it
                *text += (text->empty() ? "" : "\n") + *literal;
                break;
            case TokenType::DOC_PARAM:
                ret->parameters.emplace_back(DocumentationTag{*literal, token.offset, ""});
                text = &ret->parameters.back().text;
                break;
            case TokenType::DOC_SEE:
                ret->see.emplace_back(DocumentationTag{*literal, token.offset, ""});
                text = &ret->see.back().text;
                break;
            case TokenType::DOC_RETURN:
                if(ret->result) { error(token.offset, "There already is a #return"); }
                ret->result = DocumentationTag{"", token.offset, ""};
                text = &ret->result->text;
                break;
            case TokenType::DOC_EXAMPLE:
                ret->examples.emplace_back(parse_example());
                text = nullptr;
                break;
            default:
                assert(false && "unknown token in documentation");
                break;
            }
        }
        advance();

        // what is after it can still be used
        const auto has_scan_error = std::erase_if(scan_errors, [&](const ReportedError& x)
        {
            return x.where.start >= start.offset.start && x.where.start < previous().offset.end;
        }) > 0;
        ret->has_error = has_scan_error || error_count != old_errors;
        return ret;
    }

    /// The code is parsed on its own, so nothing in it can change how the rest is parsed.
    DocumentationExample
    parse_example()
    {
        const auto start = previous();
        const auto end = find_documentation_end(current - 1, TokenType::DOC_EXAMPLE, TokenType::DOC_EXAMPLE_END);
        const auto& end_offset = tokens[end].offset;

        auto inner = std::vector<Token>(tokens.begin() + static_cast<std::ptrdiff_t>(current), tokens.begin() + static_cast<std::ptrdiff_t>(end));
        std::set<std::string> names;
        for(const auto& token: inner)
        {
            if(token.type == TokenType::IDENTIFIER || token.type == TokenType::MACRO) { names.emplace(token.lexeme); }
        }
        inner.emplace_back(Token{TokenType::RIGHT_BRACE, tokens[end].lexeme, {}, end_offset});
        inner.emplace_back(Token{TokenType::EOF, tokens[end].lexeme, {}, end_offset});
        std::vector<ReportedError> errors;
        for(const auto& x: scan_errors)
        {
            if(x.where.start >= start.offset.start && x.where.start < end_offset.end) { errors.emplace_back(x); }
        }

        auto parser = Parser{std::move(inner), error_handler, std::move(errors)};
        parser.next_statement_uid = next_statement_uid;
        parser.next_expression_uid = next_expression_uid;
        auto ret = parser.parse_code_in_example(start.offset, std::get<std::string>(start.literal));
        next_statement_uid = parser.next_statement_uid;
        next_expression_uid = parser.next_expression_uid;
        error_count += parser.error_count;

        ret.source = remove_indentation(std::string_view{end_offset.source->source}.substr(start.offset.end, end_offset.start - start.offset.end));
        ret.names = std::move(names);
        current = end + 1;
        return ret;
    }

    DocumentationExample
    parse_code_in_example(const Offset& offset, const std::string& title)
    {
        auto ret = DocumentationExample{offset, title, "", {}, nullptr, {}};
        auto function = std::make_shared<FunctionDeclaration>(FunctionDeclaration
        {
            {}, false, FunctionKind::proc, "example", offset, {}, std::nullopt, std::nullopt, {}, {}, {}, {}, false, std::nullopt
        });
        function->body.emplace();
        try
        {
            while(match({TokenType::FROM}))
            {
                ret.imports.emplace_back(parse_import());
                if(ret.imports.back().is_export) { error(ret.imports.back().module_offset, "A example can only import"); }
            }
            function->body = parse_statements();
            if(check(TokenType::FROM)) { throw error(peek().offset, "The imports have to be first in the example"); }
            if(check(TokenType::RIGHT_BRACE) == false)
            {
                throw error(peek().offset, "The code in a example is in a function, so this can't be declared here");
            }
        }
        catch(const ParseError&)
        {
            function->syntax_error = last_error;
        }
        function->structs = std::move(local_structs);
        function->unions = std::move(local_unions);
        function->typedefs = std::move(local_typedefs);
        function->enums = std::move(local_enums);
        function->has_macro_calls = macro_calls > 0;
        if(template_offset)
        {
            ret.imports.emplace_back(ImportDeclaration{false, std::string{template_module_name}, *template_offset, {}, false, true});
        }
        ret.embedded = std::move(embedded_files);
        ret.has_unnamed_calls = has_unnamed_calls;
        ret.function = std::move(function);
        return ret;
    }


    // --------------------------------------------------------------------------------------------
    // state hints

    /// `{name: bool => condition; ...}`
    void
    parse_hint_variables(std::vector<HintVariable>* variables)
    {
        consume(TokenType::LEFT_BRACE, "Expected '{' after #imply_var");
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            const auto& name = consume(TokenType::IDENTIFIER, "Expected the name of the hint variable");
            consume(TokenType::COLON, "Expected ':' after the name");
            const auto& type = consume(TokenType::IDENTIFIER, "Expected type");
            if(type.lexeme != "bool")
            {
                error(type.offset, "Only bool can be used in #imply_var");
            }
            consume(TokenType::ARROW, "Expected '=>' after the type");
            variables->emplace_back(HintVariable{std::string{name.lexeme}, name.offset, parse_hint_condition()});
            consume_semicolon("hint variable");
        }
        consume(TokenType::RIGHT_BRACE, "Expected '}' after hint variables");
    }

    /// The hints between the return type and the body
    std::vector<FunctionHint>
    parse_function_hints()
    {
        std::vector<FunctionHint> ret;
        while(match({TokenType::HASH_IMPLY_AFTER, TokenType::HASH_IMPLY_REQUIRE, TokenType::HASH_IMPLY_RESULT}))
        {
            const auto start = previous_offset();
            const auto kind =
                previous().type == TokenType::HASH_IMPLY_AFTER ? HintKind::after :
                previous().type == TokenType::HASH_IMPLY_RESULT ? HintKind::result :
                HintKind::require;
            consume(TokenType::LEFT_PAREN, fmt::format("Expected '(' after {}", tokentype_to_string(previous().type)));

            auto result = true;
            if(kind == HintKind::result)
            {
                consume(TokenType::RETURN, "Expected 'return'");
                if(match({TokenType::EQUAL_EQUAL, TokenType::BANG_EQUAL}))
                {
                    const auto is_equal = previous().type == TokenType::EQUAL_EQUAL;
                    if(match({TokenType::TRUE, TokenType::FALSE}) == false)
                    {
                        throw error(peek().offset, fmt::format("Expected true or false but found {}", token_to_string(peek())));
                    }
                    result = (previous().type == TokenType::TRUE) == is_equal;
                }
                consume(TokenType::ARROW, "Expected '=>' after what is returned");
            }

            auto condition = parse_hint_condition();
            consume(TokenType::RIGHT_PAREN, "Expected ')' after the condition");
            ret.emplace_back(FunctionHint{kind, result, std::move(condition), offset_start_end(start, previous_offset())});
        }
        return ret;
    }

    HintCondition
    parse_hint_condition()
    {
        const auto start = peek().offset;
        std::vector<HintComparison> comparisons;
        do
        {
            comparisons.emplace_back(parse_hint_comparison());
        } while(match({TokenType::AND}));
        return HintCondition{std::move(comparisons), offset_start_end(start, previous_offset())};
    }

    HintComparison
    parse_hint_comparison()
    {
        const auto start = peek().offset;
        auto ret = HintComparison{{}, match({TokenType::BANG}) == false, true, start};

        // `.name` is the same as `this.name`
        if(match({TokenType::STAR}))
        {
            // `*return == parameter`, for functions like new
            const auto star = previous_offset();
            consume(TokenType::RETURN, "Expected 'return' after '*'");
            ret.path = {HintName{"return", previous_offset()}, HintName{"*", star}};
            consume(TokenType::EQUAL_EQUAL, "Expected '=='");
            const auto& parameter = consume(TokenType::IDENTIFIER, "Expected the name of a parameter");
            ret.value = HintName{std::string{parameter.lexeme}, parameter.offset};
            ret.offset = offset_start_end(start, previous_offset());
            return ret;
        }

        const auto is_returned = match({TokenType::RETURN});
        if(is_returned)
        {
            ret.path.emplace_back(HintName{"return", previous_offset()});
        }
        else
        {
            match({TokenType::DOT});
        }
        while(is_returned == false || match({TokenType::DOT}))
        {
            const auto& name = consume(TokenType::IDENTIFIER, "Expected a name in the condition");
            ret.path.emplace_back(HintName{std::string{name.lexeme}, name.offset});
            if(is_returned == false && match({TokenType::DOT}) == false)
            {
                break;
            }
        }

        if(match({TokenType::EQUAL_EQUAL, TokenType::BANG_EQUAL}))
        {
            if(previous().type == TokenType::BANG_EQUAL)
            {
                ret.is_equal = ret.is_equal == false;
            }
            if(match({TokenType::DOT}))
            {
                ret.value = std::string{consume(TokenType::IDENTIFIER, "Expected variant name after '.'").lexeme};
            }
            else if(match({TokenType::TRUE, TokenType::FALSE}))
            {
                ret.value = previous().type == TokenType::TRUE;
            }
            else if(match({TokenType::NULL_VALUE}))
            {
                ret.value = std::monostate{};
            }
            else
            {
                throw error(peek().offset, fmt::format("Expected .Variant, true, false or null but found {}", token_to_string(peek())));
            }
        }
        ret.offset = offset_start_end(start, previous_offset());
        return ret;
    }


    OverloadDeclaration
    parse_overload(std::vector<Attribute> attributes, bool is_exported)
    {
        auto documentation = take_documentation();
        if(match({TokenType::FUNC, TokenType::PROC}) == false)
        {
            throw error(peek().offset, fmt::format("Expected 'func' or 'proc' after #overload but found {}", token_to_string(peek())));
        }
        const auto kind = previous().type == TokenType::FUNC ? FunctionKind::func : FunctionKind::proc;
        const auto& name = consume(TokenType::IDENTIFIER, "Expected a name for the overload");
        auto ret = OverloadDeclaration{std::move(attributes), is_exported, kind, std::string{name.lexeme}, name.offset, {}, std::move(documentation)};
        consume(TokenType::LEFT_BRACE, "Expected '{' before the functions in the overload");
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            const auto& function = consume(TokenType::IDENTIFIER, "Expected the name of a function");
            ret.functions.emplace_back(OverloadDeclaration::Function{std::string{function.lexeme}, function.offset});
            if(match({TokenType::COMMA}) == false) { break; }
        }
        consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after the function");
        consume_semicolon("overload");
        return ret;
    }

    // --------------------------------------------------------------------------------------------
    // types

    TypedefDeclaration
    parse_typedef(std::vector<Attribute> attributes, bool is_exported)
    {
        const auto is_strong = previous().type == TokenType::TYPE;
        auto documentation = take_documentation();
        const auto& name = consume(TokenType::IDENTIFIER, is_strong ? "Expected type name" : "Expected alias name");
        auto type_parameters = parse_type_parameters();
        consume(TokenType::EQUAL, "Expected '=' after the name");
        auto type = parse_type(TypeUse::field);
        auto rules = parse_number_rules();
        consume_semicolon(is_strong ? "type" : "alias");
        return TypedefDeclaration{std::move(attributes), is_exported, is_strong, std::string{name.lexeme}, name.offset, std::move(type), std::move(type_parameters), std::move(documentation), std::move(rules)};
    }

    /// `#range 0...10`, `#mod 10` and `#fixed 0.01`, they can be in any order
    NumberRulesDeclaration
    parse_number_rules()
    {
        NumberRulesDeclaration ret;
        const auto report_if_known = [this](const auto& known, const Offset& offset)
        {
            if(known) { error(offset, fmt::format("There is already a {}", offset.source->source.substr(offset.start, offset.end - offset.start))); }
        };
        while(match({TokenType::HASH_RANGE, TokenType::HASH_MOD, TokenType::HASH_FIXED}))
        {
            const auto type = previous().type;
            const auto offset = previous_offset();
            if(type != TokenType::HASH_RANGE)
            {
                auto& value = type == TokenType::HASH_MOD ? ret.modulus : ret.step;
                report_if_known(value, offset);
                value = NumberRulesDeclaration::Value{offset, parse_term()};
                continue;
            }

            report_if_known(ret.range, offset);
            auto range = NumberRulesDeclaration::Range{offset, nullptr, nullptr};
            if(check(TokenType::ELLIPSIS) == false) { range.min = parse_term(); }
            consume(TokenType::ELLIPSIS, "Expected '...' after the smallest value, like #range 0...10");
            const auto is_at_end = check(TokenType::SEMICOLON) || check(TokenType::HASH_MOD) || check(TokenType::HASH_FIXED);
            if(range.min == nullptr || is_at_end == false) { range.max = parse_term(); }
            ret.range = std::move(range);
        }
        return ret;
    }

    VariantDeclaration
    parse_variant()
    {
        const auto& name = consume(TokenType::IDENTIFIER, "Expected variant name");
        auto ret = VariantDeclaration{std::string{name.lexeme}, name.offset, std::nullopt, take_documentation()};

        if(match({TokenType::LEFT_BRACE}))
        {
            ret.fields.emplace();
            while(check(TokenType::RIGHT_BRACE) == false)
            {
                if(parse_member_documentation() == false) { break; }
                ret.fields->emplace_back(parse_field());
                if(match({TokenType::COMMA}) == false)
                {
                    break;
                }
            }
            consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after variant field");
        }

        return ret;
    }

    enum class TypeUse
    {
        field, parameter, variable, return_type
    };

    /// Parse a type that is after a :
    TypeName
    parse_type(TypeUse use)
    {
        if(match({TokenType::STRUCT}))
        {
            const auto start = previous_offset();
            consume(TokenType::LEFT_BRACE, "Expected '{' after struct");
            auto fields = std::make_shared<std::vector<FieldDeclaration>>(parse_struct_fields());
            return parse_pointers(TypeName{"", "", offset_start_end(start, previous_offset()), TypeNameKind::anonymous, std::move(fields)});
        }

        if(match({TokenType::ENUM}))
        {
            const auto start = previous_offset();
            consume(TokenType::UNION, "Expected 'union' after 'enum'");
            consume(TokenType::LEFT_BRACE, "Expected '{' after union");
            auto variants = parse_variants();
            const auto offset = offset_start_end(start, previous_offset());
            auto ret = TypeName{"", "", offset, TypeNameKind::anonymous_union};
            ret.onion = std::make_shared<UnionDeclaration>(UnionDeclaration{{}, false, "", offset, std::move(variants)});
            return parse_pointers(std::move(ret));
        }

        if(match({TokenType::HASH_AUTO}))
        {
            if(use == TypeUse::field || use == TypeUse::parameter)
            {
                error(previous_offset(), "#auto can only be used for variables and return types");
            }
            return TypeName{"", "", previous_offset(), TypeNameKind::automatic};
        }

        return parse_pointers(parse_named_type());
    }

    /// The & and * after a type, each of them could be followed by a ?
    TypeName
    parse_pointers(TypeName type, bool is_cast = false)
    {
        while(true)
        {
            if(is_cast == false && (check(TokenType::STAREQ) || check(TokenType::AMPERSANDEQ)))
            {
                // the = belongs to what is after the type, there was no space between them
                auto& token = tokens[current];
                type.pointers.emplace_back(PointerName{token.type == TokenType::AMPERSANDEQ, false});
                token.type = TokenType::EQUAL;
                token.lexeme = token.lexeme.substr(1);
                token.offset.start += 1;
                return type;
            }
            if(is_cast == false && check(TokenType::AND))
            {
                // a pointer to a pointer, split it in two
                auto& token = tokens[current];
                token.type = TokenType::AMPERSAND;
                token.lexeme = token.lexeme.substr(1);
                token.offset.start += 1;
                type.pointers.emplace_back(PointerName{true, false});
                continue;
            }
            if((check(TokenType::AMPERSAND) || check(TokenType::STAR)) && (is_cast == false || is_pointer_in_cast()))
            {
                const auto is_owning = advance().type == TokenType::AMPERSAND;
                type.pointers.emplace_back(PointerName{is_owning, match({TokenType::QUESTION})});
            }
            else if(match({TokenType::QUESTION, TokenType::QUESTION_QUESTION}))
            {
                error
                (
                    previous_offset(),
                    type.pointers.empty() ? "Only pointers can be null, write &? or *? after the type" : "There can only be one ? after each & or *"
                );
            }
            else
            {
                return type;
            }
            type.offset = offset_start_end(type.offset, previous_offset());
        }
    }

    /// `a #as int * b` is a multiplication, unless there is nothing after the * to multiply with. The same goes for &.
    bool
    is_pointer_in_cast() const
    {
        std::size_t index = 0;
        while(is_type(index, TokenType::STAR) || is_type(index, TokenType::AMPERSAND) || is_type(index, TokenType::QUESTION))
        {
            index += 1;
        }
        const TokenType after_type[] =
        {
            TokenType::RIGHT_PAREN, TokenType::RIGHT_BRACKET, TokenType::COLON, TokenType::FORMAT_COLON, TokenType::FORMAT_VALUE_END, TokenType::QUESTION_QUESTION, TokenType::RIGHT_BRACE, TokenType::COMMA, TokenType::SEMICOLON, TokenType::EOF,
            TokenType::EQUAL_EQUAL, TokenType::BANG_EQUAL, TokenType::PIPE, TokenType::HASH_AS, TokenType::AND, TokenType::OR
        };
        return std::any_of(std::begin(after_type), std::end(after_type), [&](TokenType x) { return is_type(index, x); });
    }

    /// In a expression the < could also be a operator
    TypeName
    parse_named_type(bool is_in_expression = false)
    {
        if(check(TokenType::LEFT_PAREN))
        {
            const auto is_function = is_type(1, TokenType::RIGHT_PAREN) || is_type(1, TokenType::MUT)
                || (is_type(1, TokenType::IDENTIFIER) && (is_type(2, TokenType::COLON) || is_type(2, TokenType::IDENTIFIER)));
            return is_function ? parse_function_type() : parse_tuple_type();
        }
        const auto first = consume(TokenType::IDENTIFIER, "Expected type");
        auto ret = TypeName{"", std::string{first.lexeme}, first.offset};
        if(check(TokenType::LESS) && (is_in_expression == false || find_type_arguments_end(current)))
        {
            ret.arguments = parse_type_arguments();
            ret.offset = offset_start_end(first.offset, previous_offset());
        }
        if(match({TokenType::DOT}))
        {
            const auto& second = consume(TokenType::IDENTIFIER, "Expected variant name after '.'");
            ret.scope = std::exchange(ret.name, std::string{second.lexeme});
            ret.offset = offset_start_end(first.offset, second.offset);
        }
        return ret;
    }

    /// `(int, string)`
    TypeName
    parse_tuple_type()
    {
        const auto start = consume(TokenType::LEFT_PAREN, "Expected '('").offset;
        auto ret = TypeName{"", "", start, TypeNameKind::tuple};
        do
        {
            ret.arguments.emplace_back(parse_pointers(parse_named_type()));
        } while(match({TokenType::COMMA}));
        consume(TokenType::RIGHT_PAREN, "Expected ',' or ')' after the type");
        ret.offset = offset_start_end(start, previous_offset());
        if(check(TokenType::ARROW) && is_lambda_result == false)
        {
            throw error(ret.offset, "The parameters need names, a function type is written like (a: int) => int");
        }
        if(ret.arguments.size() < 2)
        {
            throw error(ret.offset, "A tuple needs at least two types");
        }
        return ret;
    }

    /// `(a: int, mut b: int) => int`, where the result is `void` if there is none
    TypeName
    parse_function_type()
    {
        const auto start = consume(TokenType::LEFT_PAREN, "Expected '('").offset;
        auto function = std::make_shared<FunctionTypeName>(FunctionTypeName{{}, TypeName{"", "", start}});
        if(check(TokenType::RIGHT_PAREN) == false)
        {
            do
            {
                const auto is_mutable = match({TokenType::MUT});
                const auto is_moved = is_mutable == false && match_move();
                const auto& name = consume(TokenType::IDENTIFIER, "Expected parameter name");
                consume(TokenType::COLON, "Expected ':' after parameter name, a function type is written like (a: int) => int");
                function->parameters.emplace_back(FunctionTypeParameter{std::string{name.lexeme}, name.offset, parse_pointers(parse_named_type()), is_mutable, is_moved});
            } while(match({TokenType::COMMA}));
        }
        consume(TokenType::RIGHT_PAREN, "Expected ')' after parameters");
        consume(TokenType::ARROW, "Expected '=>' and what the function returns, or void");
        if(is_void())
        {
            function->result = TypeName{"", "void", advance().offset, TypeNameKind::nothing};
        }
        else
        {
            function->result = parse_pointers(parse_named_type());
        }
        auto ret = TypeName{"", "", offset_start_end(start, previous_offset()), TypeNameKind::function};
        ret.function = std::move(function);
        return ret;
    }

    std::vector<TypeName>
    parse_type_arguments()
    {
        std::vector<TypeName> ret;
        consume(TokenType::LESS, "Expected '<'");
        do
        {
            ret.emplace_back(parse_pointers(parse_named_type()));
        } while(match({TokenType::COMMA}));

        consume_type_end("Expected ',' or '>' after type argument");
        return ret;
    }

    /// The > after types
    void
    consume_type_end(const std::string& message)
    {
        if(check(TokenType::GREATER_EQUAL))
        {
            // the = belongs to what is after the type, there was no space between them
            auto& token = tokens[current];
            token.type = TokenType::EQUAL;
            token.lexeme = token.lexeme.substr(1);
            token.offset.start += 1;
            return;
        }
        consume(TokenType::GREATER, message);
    }

    /// Start is the < after a name. Returns the index of what is after the >, or nullopt if this can't be type arguments.
    std::optional<std::size_t>
    find_type_arguments_end(std::size_t start) const
    {
        std::size_t depth = 0;
        auto has_function = false;
        std::size_t parens = 0; // of tuples
        for(auto index = start; index < tokens.size(); index += 1)
        {
            switch(tokens[index].type)
            {
            case TokenType::LEFT_PAREN:
                {
                    if(is_tuple_type(index))
                    {
                        parens += 1;
                        break;
                    }
                    // `(name:` and `() =>` can't be a part of a expression
                    const auto is_at = [&](std::size_t steps, TokenType type) { return index + steps < tokens.size() && tokens[index + steps].type == type; };
                    const std::size_t name = is_at(1, TokenType::MUT) || is_at(2, TokenType::IDENTIFIER) ? 2 : 1;
                    if((is_at(1, TokenType::RIGHT_PAREN) && is_at(2, TokenType::ARROW)) == false && (is_at(name, TokenType::IDENTIFIER) && is_at(name + 1, TokenType::COLON)) == false)
                    {
                        return std::nullopt;
                    }
                    has_function = true;
                    break;
                }
            case TokenType::RIGHT_PAREN:
                if(parens > 0)
                {
                    parens -= 1;
                    break;
                }
                if(has_function == false) { return std::nullopt; }
                break;
            case TokenType::ARROW:
            case TokenType::COLON:
            case TokenType::MUT:
                if(has_function == false) { return std::nullopt; }
                break;
            case TokenType::LESS:
                depth += 1;
                break;
            case TokenType::GREATER:
                depth -= 1;
                if(depth == 0)
                {
                    return index + 1;
                }
                break;
            case TokenType::IDENTIFIER:
            case TokenType::COMMA:
            case TokenType::DOT:
            case TokenType::QUESTION:
                break;
            case TokenType::STAR:
            case TokenType::AMPERSAND:
            case TokenType::AND:
                // otherwise it is a operator
                if(index + 1 >= tokens.size())
                {
                    return std::nullopt;
                }
                switch(tokens[index + 1].type)
                {
                case TokenType::STAR: case TokenType::AMPERSAND: case TokenType::AND: case TokenType::QUESTION: case TokenType::COMMA: case TokenType::GREATER: case TokenType::RIGHT_PAREN: break;
                default: return std::nullopt;
                }
                break;
            default:
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    /// Is there a struct literal here? Like `Name{`, `Name.Variant{` or `Name<T>{`
    bool
    is_at_struct_literal() const
    {
        auto index = current + 1;
        const auto is_type = [&](TokenType type) { return index < tokens.size() && tokens[index].type == type; };
        if(is_type(TokenType::LESS))
        {
            const auto end = find_type_arguments_end(index);
            if(end.has_value() == false)
            {
                return false;
            }
            index = *end;
        }
        if(is_type(TokenType::DOT))
        {
            index += 1;
            if(is_type(TokenType::IDENTIFIER) == false)
            {
                return false;
            }
            index += 1;
        }
        return is_type(TokenType::LEFT_BRACE);
    }

    /// Is there a function in a generic type or a array here? Like `Name<T>.function` or `Name<T>[`
    bool
    is_at_generic_type() const
    {
        const auto end = is_type(1, TokenType::LESS) ? find_type_arguments_end(current + 1) : std::nullopt;
        return end && *end + 1 < tokens.size()
            && (tokens[*end].type == TokenType::LEFT_BRACKET || tokens[*end].type == TokenType::HASH_VALUES || (tokens[*end].type == TokenType::DOT && tokens[*end + 1].type == TokenType::IDENTIFIER));
    }

    std::vector<Attribute>
    parse_attributes()
    {
        std::vector<Attribute> ret;
        while(match({TokenType::LEFT_BRACKET}))
        {
            parse_attribute_list(&ret);
        }
        return ret;
    }

    /// The part after the [
    void
    parse_attribute_list(std::vector<Attribute>* attributes)
    {
        do
        {
            attributes->emplace_back(parse_attribute());
        } while(match({TokenType::COMMA}));
        consume(TokenType::RIGHT_BRACKET, "Expected ']' after attribute");
    }

    static constexpr auto wrong_attribute_message = "#attribute has to be directly after a declaration that can have attributes";

    /// `#attribute [...]` after a declaration is the same as `[...]` before it. There is only one list after each #attribute,
    /// since the next one belongs to the next declaration. If something is wrong then it is added to syntax_error.
    void
    parse_attributes_after(std::vector<Attribute>* attributes, std::optional<std::string>* syntax_error)
    {
        const auto add_error = [syntax_error](const std::optional<std::string>& message)
        {
            if(syntax_error->has_value() == false) { *syntax_error = message; }
        };
        while(match({TokenType::HASH_ATTRIBUTE}))
        {
            try
            {
                consume(TokenType::LEFT_BRACKET, "Expected '[' after #attribute");
                parse_attribute_list(attributes);
            }
            catch(const ParseError&)
            {
                add_error(last_error);
                skip_attribute_list();
            }
            add_error(take_scan_error());
        }
    }

    void
    skip_attributes_after()
    {
        while(match({TokenType::HASH_ATTRIBUTE}))
        {
            skip_attribute_list();
        }
    }

    /// Continue after the ], or before something that can't be in the list
    void
    skip_attribute_list()
    {
        while(match({TokenType::RIGHT_BRACKET}) == false)
        {
            const auto is_argument = check(TokenType::TYPE) && current + 1 < tokens.size() && tokens[current + 1].type == TokenType::COLON;
            const auto is_after = check(TokenType::SEMICOLON) || check(TokenType::RIGHT_BRACE) || check(TokenType::HASH_ATTRIBUTE);
            if(is_after || (is_argument == false && is_at_declaration_or_end()))
            {
                return;
            }
            advance();
        }
    }

    Attribute
    parse_attribute()
    {
        const auto& name = consume(TokenType::IDENTIFIER, "Expected attribute name");
        auto ret = Attribute{std::string{name.lexeme}, name.offset, {}};

        if(match({TokenType::LEFT_PAREN}))
        {
            if(check(TokenType::RIGHT_PAREN) == false)
            {
                do
                {
                    // type is a keyword
                    const auto& argument = match({TokenType::TYPE}) ? previous() : consume(TokenType::IDENTIFIER, "Expected attribute argument name");
                    consume(TokenType::COLON, "Expected ':' after attribute argument name");
                    ret.arguments.emplace_back(AttributeArgument{std::string{argument.lexeme}, argument.offset, parse_literal()});
                } while(match({TokenType::COMMA}));
            }
            consume(TokenType::RIGHT_PAREN, "Expected ')' after attribute arguments");
        }

        return ret;
    }

    Literal
    parse_literal()
    {
        auto literal = parse_literal_or_none();
        if(std::holds_alternative<std::monostate>(literal))
        {
            throw error(peek().offset, fmt::format("Expected a string, number or bool but found {}", token_to_string(peek())));
        }
        return literal;
    }

    Literal
    parse_literal_or_none()
    {
        if(match({TokenType::FALSE})) { return false; }
        if(match({TokenType::TRUE})) { return true; }
        if(match({TokenType::NUMBER_INT, TokenType::NUMBER_FLOAT, TokenType::STRING})) { return previous().literal; }
        return std::monostate{};
    }

    FunctionDeclaration
    parse_function(std::vector<Attribute> attributes, bool is_exported, bool is_in_struct = false)
    {
        const auto kind = previous().type == TokenType::FUNC ? FunctionKind::func : FunctionKind::proc;
        const auto kind_name = kind == FunctionKind::func ? "function" : "procedure";

        const auto is_this_mutable = match({TokenType::MUT});
        if(is_this_mutable && is_in_struct == false)
        {
            error(previous_offset(), "Only functions in a struct can have mut before the name");
        }

        const auto& name = consume(TokenType::IDENTIFIER, fmt::format("Expected {} name", kind_name));
        auto ret = FunctionDeclaration
        {
            std::move(attributes), is_exported, kind, std::string{name.lexeme}, name.offset, {}, std::nullopt, std::nullopt, {}, {}, {}, {},
            is_this_mutable, std::nullopt
        };
        ret.documentation = take_documentation();

        ret.type_parameters = parse_type_parameters();
        if(is_in_struct && ret.type_parameters.empty() == false)
        {
            error(ret.type_parameters[0].offset, "Functions in a struct can't have type parameters, but the struct can");
        }

        consume(TokenType::LEFT_PAREN, fmt::format("Expected '(' after {} name", kind_name));
        if(check(TokenType::RIGHT_PAREN) == false)
        {
            do
            {
                auto parameter_attributes = parse_attributes();
                const auto is_mutable = match({TokenType::MUT});
                const auto is_moved = is_mutable == false && match_move();

                // the first argument has no name, and for the others it's the same as in the function
                const auto has_argument_name = is_word(0) && is_word(1) && is_type(2, TokenType::COLON);
                const auto argument_name = has_argument_name ? std::string{advance().lexeme} : "";
                const auto& parameter = consume(TokenType::IDENTIFIER, "Expected parameter name");
                const auto default_name = ret.parameters.empty() ? "" : std::string{parameter.lexeme};
                const auto used_name = has_argument_name ? argument_name : default_name;
                consume(TokenType::COLON, "Expected ':' after parameter name");
                ret.parameters.emplace_back(ParameterDeclaration
                {
                    std::move(parameter_attributes), is_mutable, used_name == "_" ? "" : used_name, std::string{parameter.lexeme}, parameter.offset, parse_type(TypeUse::parameter), is_moved
                });
            } while(match({TokenType::COMMA}));
        }
        consume(TokenType::RIGHT_PAREN, "Expected ')' after parameters");

        if(match({TokenType::COLON}))
        {
            ret.return_type = parse_return_type();
            if(ret.return_type->kind == TypeNameKind::nothing) { ret.return_type = std::nullopt; }
        }
        ret.hints = parse_function_hints();

        ret.syntax_error = take_scan_error();
        if(match({TokenType::SEMICOLON}) == false)
        {
            parse_function_body(&ret, fmt::format("Expected '{{' before {} body", kind_name), is_in_struct);
        }

        // errors that aren't in a statement
        if(auto scan_error = take_scan_error(); scan_error && ret.syntax_error.has_value() == false)
        {
            ret.syntax_error = std::move(scan_error);
        }

        return ret;
    }

    /// `slow, math]` after the [
    std::vector<std::string>
    parse_test_tags()
    {
        std::vector<std::string> ret;
        do
        {
            const auto tag = consume_name("Expected the name of a tag");
            if(std::find(ret.begin(), ret.end(), tag.name) != ret.end()) { error(tag.offset, fmt::format("The test already has the tag {}", tag.name)); }
            else { ret.emplace_back(tag.name); }
        } while(match({TokenType::COMMA}));
        consume(TokenType::RIGHT_BRACKET, "Expected ',' or ']' after the tag");
        return ret;
    }

    /// `"name" [tag, tag] { code }` after #test, the name and tags are optional
    FunctionDeclaration
    parse_test()
    {
        const auto start = previous_offset();
        test_count += 1;
        auto ret = FunctionDeclaration
        {
            {}, false, FunctionKind::proc, fmt::format("cz_test_{}", test_count), start, {}, std::nullopt, std::nullopt, {}, {}, {}, {}, false, std::nullopt
        };
        ret.test_name = "";
        if(match({TokenType::STRING}))
        {
            ret.test_name = std::get<std::string>(previous().literal);
            const auto is_new = test_names.insert(*ret.test_name).second;
            if(is_new == false && ret.test_name->empty() == false)
            {
                error(previous_offset(), fmt::format("There is already a test named {}", previous().lexeme));
            }
        }
        if(match({TokenType::LEFT_BRACKET}))
        {
            try { ret.test_tags = parse_test_tags(); }
            catch(const ParseError&)
            {
                // the code can still be parsed
                while(check(TokenType::LEFT_BRACE) == false && is_at_declaration_or_end() == false) { advance(); }
            }
        }
        ret.syntax_error = take_scan_error();
        parse_function_body(&ret, "Expected a optional name and then '{' after #test", false);
        if(auto scan_error = take_scan_error(); scan_error && ret.syntax_error.has_value() == false)
        {
            ret.syntax_error = std::move(scan_error);
        }
        return ret;
    }

    void
    parse_function_body(FunctionDeclaration* function, const std::string& expected_start, bool is_in_struct)
    {
        auto& ret = *function;
        // the function could be in a struct that is in another function
        const auto body_start = current;
        auto old_structs = std::exchange(local_structs, {});
        auto old_unions = std::exchange(local_unions, {});
        auto old_typedefs = std::exchange(local_typedefs, {});
        auto old_enums = std::exchange(local_enums, {});
        const auto old_macro_calls = macro_calls;
        try
        {
            consume(TokenType::LEFT_BRACE, expected_start);
            ret.body = parse_block_to_statements();
        }
        catch(const ParseError&)
        {
            // the head is ok, so the function can still be called
            ret.body.emplace();
            ret.syntax_error = last_error;
            if(is_in_struct == false)
            {
                synchronize_to_declaration();
            }
            else if(const auto end = find_function_end(body_start))
            {
                current = *end;
            }
            else
            {
                local_structs = std::move(old_structs);
                local_unions = std::move(old_unions);
                local_typedefs = std::move(old_typedefs);
                local_enums = std::move(old_enums);
                throw;
            }
        }
        ret.has_macro_calls = macro_calls != old_macro_calls;
        ret.structs = std::exchange(local_structs, std::move(old_structs));
        ret.unions = std::exchange(local_unions, std::move(old_unions));
        ret.typedefs = std::exchange(local_typedefs, std::move(old_typedefs));
        ret.enums = std::exchange(local_enums, std::move(old_enums));
    }


    // --------------------------------------------------------------------------------------------
    // macros

    /// A name, that also could be `#(name)` in the code that a macro generates
    ParsedName
    consume_name(const std::string& message)
    {
        if(macro_level != MacroLevel::emit || check(TokenType::HASH_PAREN) == false)
        {
            const auto& name = consume(TokenType::IDENTIFIER, message);
            return {std::string{name.lexeme}, name.offset};
        }
        const auto start = advance().offset;
        const auto name = std::string{consume(TokenType::IDENTIFIER, "Expected the name of a parameter after '#('").lexeme};
        consume(TokenType::RIGHT_PAREN, "Expected ')' after the name");
        return {std::string(1, inserted_name_prefix) + name, offset_start_end(start, previous_offset())};
    }

    /// Also accepts keywords, is_word needs to be checked first
    ParsedName
    consume_word()
    {
        const auto& word = advance();
        return {std::string{word.lexeme}, word.offset};
    }

    template<typename F>
    auto
    parse_at_level(MacroLevel level, F&& parse)
    {
        struct Restore
        {
            MacroLevel* current;
            MacroLevel old;
            ~Restore() { *current = old; }
        };
        const auto restore = Restore{&macro_level, std::exchange(macro_level, level)};
        return parse();
    }

    std::shared_ptr<MacroDeclaration>
    parse_macro(std::vector<Attribute> attributes, bool is_exported)
    {
        const auto& name = consume(TokenType::MACRO, "Expected the name of a macro, like @name,");
        auto ret = std::make_shared<MacroDeclaration>(MacroDeclaration{std::move(attributes), is_exported, std::string{name.lexeme}, name.offset, {}, {}, std::nullopt});
        const auto old_errors = error_count;
        try
        {
            consume(TokenType::LEFT_PAREN, "Expected '(' after macro name");
            ret->parameters = parse_macro_parameters(false);
            consume(TokenType::COLON, "Expected ': Body' after the parameters");
            const auto& type = consume(TokenType::IDENTIFIER, "Expected Body as the type of the macro");
            if(type.lexeme != "Body")
            {
                throw error(type.offset, fmt::format("A macro can only generate a Body and not {}", token_to_string(type)));
            }
            consume(TokenType::LEFT_BRACE, "Expected '{' before macro body");
            ret->body = parse_at_level(MacroLevel::compile, [this]() { return parse_block_to_statements(); });
        }
        catch(const ParseError&)
        {
            ret->error = last_error;
            synchronize_to_declaration();
        }
        if(error_count != old_errors)
        {
            ret->error = last_error;
        }
        if(auto scan_error = take_scan_error(); scan_error && ret->error.has_value() == false)
        {
            ret->error = std::move(scan_error);
        }
        return ret;
    }

    void
    check_many_after_mut(bool is_mutable)
    {
        if(is_mutable && check(TokenType::HASH_MANY))
        {
            throw error(peek().offset, "#many needs to be before mut");
        }
    }

    /// after the (
    std::vector<MacroParameter>
    parse_macro_parameters(bool is_command)
    {
        std::vector<MacroParameter> ret;
        if(check(TokenType::RIGHT_PAREN) == false)
        {
            do
            {
                const auto start = peek().offset;
                const auto is_body = match({TokenType::HASH_BODY});
                const auto is_many = is_body == false && match({TokenType::HASH_MANY});
                const auto is_mutable = match({TokenType::MUT});
                check_many_after_mut(is_mutable);
                const auto& name = consume(TokenType::IDENTIFIER, "Expected parameter name");
                consume(TokenType::COLON, "Expected ':' after parameter name");
                auto parameter = MacroParameter{std::string{name.lexeme}, name.offset, MacroType::body, is_many, is_mutable, std::nullopt, {}};
                parse_macro_type(&parameter);

                const auto needs_body = parameter.type == MacroType::body || parameter.type == MacroType::bodies;
                if(is_command && needs_body)
                {
                    error(start, "A command can't have a body");
                }
                else if(needs_body != is_body)
                {
                    error(start, is_body ? "The type after #body needs to be Body or {name: Body}" : "A parameter with a body needs #body before the name");
                }
                else if(is_body && check(TokenType::COMMA))
                {
                    error(start, "The body needs to be the last parameter");
                }
                if(is_many && parameter.type != MacroType::expression)
                {
                    error(start, "#many can only be used for a Expression, the others aren't evaluated when the program runs");
                }
                if(is_mutable && parameter.type != MacroType::expression && parameter.type != MacroType::identifier)
                {
                    error(start, "mut can only be used for a Expression or a Ident, a macro can't change the others");
                }
                ret.emplace_back(std::move(parameter));
            } while(match({TokenType::COMMA}));
        }
        consume(TokenType::RIGHT_PAREN, "Expected ')' after parameters");
        return ret;
    }

    void
    parse_macro_type(MacroParameter* parameter)
    {
        if(match({TokenType::LEFT_BRACE}))
        {
            parameter->type = MacroType::bodies;
            do
            {
                if(is_word(0) == false)
                {
                    throw error(peek().offset, fmt::format("Expected the name of a body but found {}", token_to_string(peek())));
                }
                const auto name = consume_word();
                const auto is_known = std::any_of(parameter->bodies.begin(), parameter->bodies.end(), [&name](const MacroBodyName& x) { return x.name == name.name; });
                if(is_known)
                {
                    error(name.offset, fmt::format("There already is a body named '{}'", name.name));
                }
                parameter->bodies.emplace_back(MacroBodyName{name.name, name.offset});
                consume(TokenType::COLON, "Expected ':' after the name of the body");
                const auto& type = consume(TokenType::IDENTIFIER, "Expected Body");
                if(type.lexeme != "Body")
                {
                    throw error(type.offset, fmt::format("Expected Body but found {}", token_to_string(type)));
                }
            } while(match({TokenType::COMMA}) && check(TokenType::RIGHT_BRACE) == false);
            consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after Body");
            return;
        }

        const auto& type = consume(TokenType::IDENTIFIER, "Expected the type of the parameter");
        if(type.lexeme == "int" || type.lexeme == "i64") { parameter->type = MacroType::int_value; }
        else if(type.lexeme == "bool") { parameter->type = MacroType::bool_value; }
        else if(type.lexeme == "string") { parameter->type = MacroType::string_value; }
        else if(type.lexeme == "Ident") { parameter->type = MacroType::identifier; }
        else if(type.lexeme == "Body") { parameter->type = MacroType::body; }
        else if(type.lexeme == "Expression")
        {
            parameter->type = MacroType::expression;
            if(check(TokenType::LESS))
            {
                const auto start = peek().offset;
                auto arguments = parse_type_arguments();
                if(arguments.size() != 1)
                {
                    throw error(offset_start_end(start, previous_offset()), "A Expression only has one type");
                }
                parameter->value_type = std::move(arguments[0]);
            }
        }
        else
        {
            throw error(type.offset, fmt::format("A macro can't have a {} parameter, use Expression<{}> for a value that is known when the program runs", token_to_string(type), type.lexeme));
        }
    }

    /// `@name(arguments)` and then either a body or a ;
    std::shared_ptr<Statement>
    parse_macro_call()
    {
        const auto name = previous();
        if(macro_level == MacroLevel::compile)
        {
            throw error(name.offset, fmt::format("'{}' needs to be in #emit, to be a part of the generated code", name.lexeme));
        }
        macro_calls += 1;

        std::vector<MacroArgument> arguments;
        if(match({TokenType::LEFT_PAREN}))
        {
            if(check(TokenType::RIGHT_PAREN) == false)
            {
                do
                {
                    auto argument = MacroArgument{std::nullopt, std::nullopt, std::nullopt, nullptr};
                    if(is_word(0) && is_type(1, TokenType::COLON))
                    {
                        const auto word = consume_word();
                        argument.name = ArgumentName{word.name, word.offset};
                        advance();
                    }
                    if(match({TokenType::HASH_MANY})) { argument.many = previous_offset(); }
                    if(match({TokenType::MUT})) { argument.mut = previous_offset(); }
                    check_many_after_mut(argument.mut.has_value());
                    argument.value = parse_expression();
                    arguments.emplace_back(std::move(argument));
                } while(match({TokenType::COMMA}));
            }
            consume(TokenType::RIGHT_PAREN, "Expected ')' after arguments");
        }
        const auto offset = offset_start_end(name.offset, previous_offset());

        std::vector<MacroBody> bodies;
        if(match({TokenType::LEFT_BRACE}) == false)
        {
            consume_semicolon("macro");
        }
        else if(is_word(0) && is_type(1, TokenType::COLON))
        {
            do
            {
                if(is_word(0) == false)
                {
                    throw error(peek().offset, fmt::format("Expected the name of a body but found {}", token_to_string(peek())));
                }
                const auto body_name = consume_word();
                consume(TokenType::COLON, "Expected ':' after the name of the body");
                consume(TokenType::LEFT_BRACE, "Expected '{' after the name of the body");
                bodies.emplace_back(MacroBody{body_name.name, body_name.offset, parse_block_to_statements()});
            } while(match({TokenType::COMMA}) && check(TokenType::RIGHT_BRACE) == false);
            consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after the body");
        }
        else
        {
            const auto start = previous_offset();
            bodies.emplace_back(MacroBody{"", start, parse_block_to_statements()});
        }
        return std::make_shared<MacroCallStatement>(offset, new_stmt(), std::string{name.lexeme}, name.offset, std::move(arguments), std::move(bodies));
    }

    /// `#emit {}` or `#emit(value);`
    std::shared_ptr<Statement>
    parse_emit_statement()
    {
        const auto start = previous_offset();
        if(macro_level != MacroLevel::compile)
        {
            throw error(start, macro_level == MacroLevel::none ? "#emit can only be used in macros" : "This is already in a #emit");
        }
        std::vector<std::shared_ptr<Statement>> statements;
        if(match({TokenType::LEFT_PAREN}))
        {
            auto value = parse_expression();
            auto commands = parse_macro_commands();
            consume(TokenType::RIGHT_PAREN, "Expected ')' after what to emit");
            consume_semicolon("#emit");
            statements.emplace_back(std::make_shared<InsertStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(value), std::move(commands)));
        }
        else
        {
            consume(TokenType::LEFT_BRACE, "Expected '{' or '(' after #emit");
            statements = parse_at_level(MacroLevel::emit, [this]() { return parse_block_to_statements(); });
        }
        return std::make_shared<EmitStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(statements));
    }

    /// `#(value);` or `#(body, commands: {});`, or returns null if this is the start of something else
    std::shared_ptr<Statement>
    parse_insert_statement()
    {
        const auto first = current;
        const auto start = advance().offset;
        std::vector<MacroCommand> commands;
        auto value = parse_at_level(MacroLevel::compile, [&]()
        {
            auto ret = parse_expression();
            commands = parse_macro_commands();
            return ret;
        });
        consume(TokenType::RIGHT_PAREN, "Expected ')' after what to insert");
        if(commands.empty() && check(TokenType::SEMICOLON) == false)
        {
            current = first;
            return nullptr;
        }
        consume_semicolon("#()");
        return std::make_shared<InsertStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(value), std::move(commands));
    }

    /// `, commands: {name: {}, name(parameters): {}}`, or nothing
    std::vector<MacroCommand>
    parse_macro_commands()
    {
        std::vector<MacroCommand> ret;
        if(match({TokenType::COMMA}) == false)
        {
            return ret;
        }
        if(peek().lexeme != "commands")
        {
            throw error(peek().offset, fmt::format("Expected 'commands' but found {}", token_to_string(peek())));
        }
        advance();
        consume(TokenType::COLON, "Expected ':' after commands");
        consume(TokenType::LEFT_BRACE, "Expected '{' before the commands");
        do
        {
            const auto is_keyword = check(TokenType::BREAK) || check(TokenType::CONTINUE);
            const auto name = is_keyword ? consume_word() : ParsedName{std::string{consume(TokenType::IDENTIFIER, "Expected the name of a command").lexeme}, previous_offset()};
            const auto is_known = std::any_of(ret.begin(), ret.end(), [&name](const MacroCommand& x) { return x.name == name.name; });
            if(is_known)
            {
                error(name.offset, fmt::format("There already is a command named '{}'", name.name));
            }
            auto command = MacroCommand{name.name, name.offset, {}, {}};
            if(match({TokenType::LEFT_PAREN}))
            {
                if(is_keyword)
                {
                    error(name.offset, fmt::format("'{}' can't have parameters", name.name));
                }
                command.parameters = parse_macro_parameters(true);
            }
            consume(TokenType::COLON, "Expected ':' after the command");
            consume(TokenType::LEFT_BRACE, "Expected '{' after the command");
            command.body = parse_at_level(MacroLevel::emit, [this]() { return parse_block_to_statements(); });
            ret.emplace_back(std::move(command));
        } while(match({TokenType::COMMA}) && check(TokenType::RIGHT_BRACE) == false);
        consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after the command");
        return ret;
    }


    // --------------------------------------------------------------------------------------------
    // statements

    /// The initializer could be `...` for a export, that is the variable with the same name.
    std::shared_ptr<VarStatement>
    parse_var_declaration(std::vector<Attribute> attributes, VariableKind kind, bool is_export = false)
    {
        const auto start = previous_offset();
        const auto name = consume_name("Expected variable name");

        std::optional<TypeName> type;
        if(match({TokenType::COLON}))
        {
            type = parse_type(TypeUse::variable);
        }

        consume(TokenType::EQUAL, "Expected '=', variables need a initial value");
        auto initializer = is_export && match({TokenType::ELLIPSIS})
            ? std::make_shared<VariableExpression>(previous_offset(), new_expr(), name.name)
            : parse_stored_value();

        consume_semicolon("variable declaration");
        return std::make_shared<VarStatement>
        (
            offset_start_end(start, previous_offset()), new_stmt(),
            std::move(attributes), kind, name.name, name.offset, std::move(type), std::move(initializer)
        );
    }

    std::shared_ptr<Statement>
    make_error_statement(const std::string& message)
    {
        return std::make_shared<ErrorStatement>(previous_offset(), new_stmt(), message);
    }

    /// The variable and the attributes after it
    std::shared_ptr<Statement>
    parse_local_variable(std::vector<Attribute> attributes, VariableKind kind)
    {
        if(check(TokenType::LEFT_PAREN)) { return parse_tuple_variables(attributes, kind); }
        auto ret = parse_var_declaration(std::move(attributes), kind);
        std::optional<std::string> error;
        parse_attributes_after(&ret->attributes, &error);
        if(error) { return make_error_statement(*error); }
        return ret;
    }

    /// `let (a, b) = value;` is a variable with the tuple, and then a regular variable for each name. All but the first are placed in following_statements.
    std::shared_ptr<Statement>
    parse_tuple_variables(const std::vector<Attribute>& attributes, VariableKind kind)
    {
        const auto start = previous_offset();
        const auto paren = advance().offset;
        std::vector<ParsedName> names;
        std::string text;
        do
        {
            if(check(TokenType::RIGHT_PAREN) && names.empty() == false) { break; }
            names.emplace_back(consume_name("Expected variable name"));
            const auto& name = names.back().name;
            text += (names.size() == 1 ? "(" : ", ") + (name[0] == inserted_name_prefix ? name.substr(1) : name);
        } while(match({TokenType::COMMA}));
        consume(TokenType::RIGHT_PAREN, "Expected ',' or ')' after the name");
        const auto offset = offset_start_end(paren, previous_offset());
        if(attributes.empty() == false) { error(attributes[0].offset, "Attributes can't be used when there is more than one variable"); }
        if(kind == VariableKind::const_variable) { throw error(offset, "A const can only have one name"); }
        if(names.size() < 2) { throw error(offset, "A tuple needs at least two names"); }
        if(std::all_of(names.begin(), names.end(), [](const ParsedName& x) { return x.name == ignored_name; }))
        {
            throw error(offset, "There needs to be at least one name, write _ = value; to ignore all of it");
        }

        std::optional<TypeName> type;
        if(match({TokenType::COLON})) { type = parse_type(TypeUse::variable); }
        consume(TokenType::EQUAL, "Expected '=', variables need a initial value");
        auto value = parse_expression();
        consume_semicolon("variable declaration");
        const auto all = offset_start_end(start, previous_offset());

        // what is after the separator is never shown
        const auto tuple = fmt::format("{}){}{}", text, macro_name_separator, offset.start);
        std::vector<std::shared_ptr<Statement>> statements;
        statements.emplace_back(std::make_shared<VarStatement>
        (
            all, new_stmt(), std::vector<Attribute>{}, VariableKind::let_variable, tuple, offset, std::move(type), std::move(value)
        ));
        for(std::size_t index = 0; index < names.size(); index += 1)
        {
            const auto& name = names[index];
            if(name.name == ignored_name) { continue; }
            auto object = std::make_shared<VariableExpression>(name.offset, new_expr(), tuple);
            auto part = std::make_shared<GetPropertyExpression>(name.offset, new_expr(), std::move(object), std::to_string(index), name.offset);
            auto moved = std::make_shared<MoveExpression>(name.offset, new_expr(), std::move(part));
            statements.emplace_back(std::make_shared<VarStatement>
            (
                all, new_stmt(), std::vector<Attribute>{}, kind, name.name, name.offset, std::nullopt, std::move(moved)
            ));
        }
        following_statements.assign(statements.begin() + 1, statements.end());
        return statements[0];
    }

    /// Adds a type to the function, and returns null if it is ok
    template<typename T>
    std::shared_ptr<Statement>
    add_local_type(std::vector<T>* types, T type)
    {
        check_is_not_generic(type.type_parameters);
        std::optional<std::string> error;
        parse_attributes_after(&type.attributes, &error);
        types->emplace_back(std::move(type));
        if(error) { return make_error_statement(*error); }
        return nullptr;
    }

    /// Returns null if it was a struct or union, those belong to the function
    std::shared_ptr<Statement>
    parse_statement_or_declaration()
    {
        if(check(TokenType::HASH_ATTRIBUTE))
        {
            error(peek().offset, wrong_attribute_message);
            skip_attributes_after();
            return make_error_statement(last_error);
        }

        if(check(TokenType::DOC_START))
        {
            error(parse_documentation()->offset, "#doc can only be used outside of functions, write a comment with // instead");
            if(check(TokenType::RIGHT_BRACE)) { return nullptr; }
        }

        auto attributes = parse_attributes();
        const auto has_attributes = attributes.empty() == false;

        if(match({TokenType::VAR})) { return parse_local_variable(std::move(attributes), VariableKind::var_variable); }
        if(match({TokenType::LET})) { return parse_local_variable(std::move(attributes), VariableKind::let_variable); }
        if(match({TokenType::CONST})) { return parse_local_variable(std::move(attributes), VariableKind::const_variable); }

        if(macro_level != MacroLevel::none && (check(TokenType::STRUCT) || check(TokenType::ENUM) || check(TokenType::TYPE) || check(TokenType::ALIAS)))
        {
            const auto offset = peek().offset;
            advance(); // or it would look like the macro ended here
            throw error(offset, "Types can't be declared in macros");
        }
        if(match({TokenType::STRUCT}))
        {
            const auto start = current;
            try
            {
                return add_local_type(&local_structs, parse_struct(std::move(attributes), false));
            }
            catch(const ParseError&)
            {
                const auto message = last_error;
                if(skip_struct(start) == false) { throw; }
                return make_error_statement(message);
            }
        }
        if(match({TokenType::ENUM}))
        {
            return check(TokenType::UNION)
                ? add_local_type(&local_unions, parse_union(std::move(attributes), false))
                : add_local_type(&local_enums, parse_enum(std::move(attributes), false));
        }
        if(match({TokenType::TYPE, TokenType::ALIAS}))
        {
            return add_local_type(&local_typedefs, parse_typedef(std::move(attributes), false));
        }

        if(has_attributes)
        {
            throw error(peek().offset, fmt::format("Expected a variable or type after the attributes but found {}", token_to_string(peek())));
        }

        if(match({TokenType::USE})) { return parse_use_statement(); }

        return parse_statement();
    }

    void
    check_is_not_generic(const std::vector<TypeParameter>& parameters)
    {
        if(parameters.empty() == false)
        {
            error(parameters[0].offset, "Generic types can't be declared in functions");
        }
    }

    std::shared_ptr<Statement>
    parse_statement()
    {
        if(match({TokenType::IF})) { return parse_if_statement(); }
        if(match({TokenType::RETURN})) { return parse_return_statement(); }
        if(match({TokenType::WHILE})) { return parse_while_statement(); }
        if(match({TokenType::FOR})) { return parse_for_statement(); }
        if(match({TokenType::BREAK}))
        {
            const auto start = previous_offset();
            consume_semicolon("break");
            return std::make_shared<BreakStatement>(offset_start_end(start, previous_offset()), new_stmt());
        }
        if(match({TokenType::CONTINUE}))
        {
            const auto start = previous_offset();
            consume_semicolon("continue");
            return std::make_shared<ContinueStatement>(offset_start_end(start, previous_offset()), new_stmt());
        }
        if(match({TokenType::SWITCH})) { return parse_switch_statement(); }
        if(match({TokenType::LEFT_BRACE})) { return parse_block_statement(); }
        if(match({TokenType::MACRO})) { return parse_macro_call(); }
        if(match({TokenType::HASH_ASSERT, TokenType::HASH_CHECK, TokenType::HASH_CHECK_FALSE})) { return parse_assert_statement(); }
        if(match({TokenType::HASH_SECTION})) { return parse_section_statement(); }
        if(match({TokenType::HASH_EMIT})) { return parse_emit_statement(); }
        if(check(TokenType::HASH_PAREN) && macro_level == MacroLevel::emit)
        {
            if(auto insert = parse_insert_statement()) { return insert; }
        }
        if(check(TokenType::USE))
        {
            // the exported variables would be useless
            throw error(peek().offset, "A use section needs to be directly in a block, add {} around it");
        }

        return parse_expression_or_assign_statement();
    }

    std::shared_ptr<Statement>
    parse_return_statement()
    {
        const auto start = previous_offset();

        std::shared_ptr<Expression> value;
        if(check(TokenType::SEMICOLON) == false)
        {
            value = parse_expression();
        }

        consume_semicolon("return");
        return std::make_shared<ReturnStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(value));
    }

    std::shared_ptr<Statement>
    parse_assert_statement()
    {
        const auto start = previous_offset();
        const auto type = previous().type;
        const auto kind = type == TokenType::HASH_CHECK ? AssertKind::check : type == TokenType::HASH_CHECK_FALSE ? AssertKind::check_false : AssertKind::assert;
        auto condition = parse_expression();
        auto message = match({TokenType::COMMA}) ? parse_expression() : nullptr;
        consume_semicolon(std::string{tokentype_to_string(type)});
        return std::make_shared<AssertStatement>(offset_start_end(start, previous_offset()), new_stmt(), kind, std::move(condition), std::move(message));
    }

    std::shared_ptr<Statement>
    parse_section_statement()
    {
        const auto start = previous_offset();
        const auto name = match({TokenType::STRING}) ? std::get<std::string>(previous().literal) : std::string{};
        consume(TokenType::LEFT_BRACE, "Expected a optional name and then '{' after #section");
        auto body = parse_block_statement();
        return std::make_shared<SectionStatement>(offset_start_end(start, previous_offset()), new_stmt(), name, std::move(body));
    }

    std::shared_ptr<Statement>
    parse_use_statement()
    {
        const auto start = previous_offset();
        consume(TokenType::LEFT_PAREN, "Expected '(' after use");
        std::vector<UsedVariable> variables;
        if(check(TokenType::RIGHT_PAREN) == false)
        {
            do
            {
                auto attributes = parse_attributes();
                const auto is_mutable = match({TokenType::MUT});
                const auto name = consume_name("Expected the name of a variable to use");
                variables.emplace_back(UsedVariable{std::move(attributes), is_mutable, name.name, name.offset});
            } while(match({TokenType::COMMA}));
        }
        consume(TokenType::RIGHT_PAREN, "Expected ')' after the variables to use");
        consume(TokenType::LEFT_BRACE, "Expected '{' before use body");
        auto body = parse_block_to_statements();

        std::vector<std::shared_ptr<VarStatement>> exports;
        if(match({TokenType::WITH}))
        {
            consume(TokenType::LEFT_PAREN, "Expected '(' after with");
            const auto exports_start = current;
            try
            {
                while(check(TokenType::RIGHT_PAREN) == false)
                {
                    auto attributes = parse_attributes();
                    consume(TokenType::EXPORT, "Expected 'export' or ')' in with");
                    exports.emplace_back(parse_var_declaration(std::move(attributes), VariableKind::let_variable, true));
                }
                consume(TokenType::RIGHT_PAREN, "Expected ')' after the exports");
                consume_semicolon("with");
            }
            catch(const ParseError&)
            {
                // The normal recovery would stop at the next export, and think that it is outside of the function.
                current = exports_start;
                skip_to_end_of_with();
                return std::make_shared<ErrorStatement>(previous_offset(), new_stmt(), last_error);
            }
        }

        return std::make_shared<UseStatement>
        (
            offset_start_end(start, previous_offset()), new_stmt(), std::move(variables), std::move(body), std::move(exports)
        );
    }

    void
    skip_to_end_of_with()
    {
        std::size_t depth = 0;
        while(is_at_end() == false && check(TokenType::FUNC) == false && check(TokenType::PROC) == false)
        {
            if(check(TokenType::LEFT_PAREN) || check(TokenType::LEFT_BRACE))
            {
                depth += 1;
            }
            else if(check(TokenType::RIGHT_PAREN) || check(TokenType::RIGHT_BRACE))
            {
                if(depth == 0)
                {
                    if(match({TokenType::RIGHT_PAREN}))
                    {
                        match({TokenType::SEMICOLON});
                    }
                    return;
                }
                depth -= 1;
            }
            advance();
        }
    }

    std::shared_ptr<Statement>
    parse_while_statement()
    {
        const auto start = previous_offset();
        consume(TokenType::LEFT_PAREN, "Expected '(' after while");
        auto condition = parse_expression();
        consume(TokenType::RIGHT_PAREN, "Expected ')' after while condition");

        auto body = parse_statement();

        return std::make_shared<WhileStatement>
        (
            offset_start_end(start, previous_offset()), new_stmt(), std::move(condition), std::move(body)
        );
    }

    std::shared_ptr<Statement>
    parse_for_statement()
    {
        const auto start = previous_offset();
        consume(TokenType::LEFT_PAREN, "Expected '(' after for");

        std::shared_ptr<Statement> initializer;
        if(match({TokenType::VAR})) { initializer = parse_var_declaration({}, VariableKind::var_variable); }
        else if(match({TokenType::LET})) { initializer = parse_var_declaration({}, VariableKind::let_variable); }
        else if(match({TokenType::SEMICOLON}) == false)
        {
            // each is only a keyword here, so it can be used as a name
            const auto first = current;
            auto container = parse_expression();
            if(check(TokenType::IDENTIFIER) && peek().lexeme == "each")
            {
                advance();
                return parse_for_each(start, std::move(container));
            }
            current = first;
            initializer = parse_expression_or_assign_statement();
        }

        auto condition = check(TokenType::SEMICOLON) ? nullptr : parse_expression();
        consume(TokenType::SEMICOLON, "Expected ';' after for condition");
        auto step = check(TokenType::RIGHT_PAREN) ? nullptr : parse_expression_or_assign_statement(false);
        consume(TokenType::RIGHT_PAREN, "Expected ')' after for");
        auto body = parse_statement();

        return std::make_shared<ForStatement>
        (
            offset_start_end(start, previous_offset()), new_stmt(), std::move(initializer), std::move(condition), std::move(step), std::move(body)
        );
    }

    /// `each` is already parsed
    std::shared_ptr<Statement>
    parse_for_each(const Offset& start, std::shared_ptr<Expression> container)
    {
        std::vector<LoopVariable> variables;
        do
        {
            const auto name = consume_name("Expected a variable name after each");
            variables.emplace_back(LoopVariable{name.name, name.offset});
        } while(match({TokenType::COMMA}));
        consume(TokenType::RIGHT_PAREN, "Expected ')' after for");
        auto body = parse_statement();

        return std::make_shared<ForEachStatement>
        (
            offset_start_end(start, previous_offset()), new_stmt(), std::move(container), std::move(variables), std::move(body)
        );
    }

    std::shared_ptr<Statement>
    parse_if_statement()
    {
        const auto start = previous_offset();
        consume(TokenType::LEFT_PAREN, "Expected '(' after if");
        auto condition = parse_expression();
        consume(TokenType::RIGHT_PAREN, "Expected ')' after if condition");

        auto then_branch = parse_statement();
        std::shared_ptr<Statement> else_branch;
        if(match({TokenType::ELSE}))
        {
            else_branch = parse_statement();
        }

        return std::make_shared<IfStatement>
        (
            offset_start_end(start, previous_offset()), new_stmt(),
            std::move(condition), std::move(then_branch), std::move(else_branch)
        );
    }

    /// default is only a keyword before a :, or before a => in a switch expression
    bool
    is_at_case(TokenType end = TokenType::COLON) const
    {
        return check(TokenType::CASE) || check(TokenType::HASH_CASE)
            || (check(TokenType::IDENTIFIER) && peek().lexeme == "default" && is_type(1, end));
    }

    SwitchLabel
    parse_switch_label(TokenType end = TokenType::COLON)
    {
        const auto kind = advance().type;
        const auto start = previous_offset();
        auto ret = SwitchLabel{SwitchLabelKind::fallback, start, nullptr, std::nullopt};
        if(kind == TokenType::HASH_CASE)
        {
            ret.kind = SwitchLabelKind::condition;
            const auto old_count = placeholder_count;
            ret.value = parse_expression();
            placeholder_count = old_count; // $ is the value of the switch
        }
        else if(kind == TokenType::CASE)
        {
            ret.kind = SwitchLabelKind::value;
            // a name before a ( can't be a call, since the value needs to be known while compiling
            if(check(TokenType::IDENTIFIER) && is_type(1, TokenType::LEFT_PAREN))
            {
                const auto name = advance();
                ret.value = std::make_shared<VariableExpression>(name.offset, new_expr(), std::string{name.lexeme});
            }
            else if(macro_level == MacroLevel::emit && check(TokenType::HASH_PAREN))
            {
                ret.value = parse_primary();
            }
            else if(check(TokenType::IDENTIFIER) && is_type(1, TokenType::DOT) && is_type(2, TokenType::IDENTIFIER) && is_type(3, TokenType::LEFT_PAREN))
            {
                const auto scope = advance();
                advance();
                const auto name = advance();
                ret.value = std::make_shared<GetPropertyExpression>
                (
                    offset_start_end(scope.offset, name.offset), new_expr(),
                    std::make_shared<VariableExpression>(scope.offset, new_expr(), std::string{scope.lexeme}), std::string{name.lexeme}, name.offset
                );
            }
            else if(check(TokenType::DOT) && is_type(1, TokenType::IDENTIFIER) && is_type(2, TokenType::LEFT_PAREN))
            {
                const auto dot = advance();
                const auto name = advance();
                ret.value = std::make_shared<VariantNameExpression>(offset_start_end(dot.offset, name.offset), new_expr(), std::string{name.lexeme});
            }
            else
            {
                ret.value = parse_expression();
            }

            if(match({TokenType::LEFT_PAREN}))
            {
                auto attributes = parse_attributes();
                const auto binding = consume_name("Expected a name for the value");
                ret.binding = SwitchBinding{std::move(attributes), binding.name, binding.offset};
                consume(TokenType::RIGHT_PAREN, "Expected ')' after the name of the value");
            }
        }
        consume(end, fmt::format("Expected '{}' after case", tokentype_to_string(end)));
        if(ret.value != nullptr)
        {
            ret.offset = ret.value->offset;
        }
        return ret;
    }

    std::shared_ptr<Statement>
    parse_switch_statement()
    {
        const auto start = previous_offset();
        consume(TokenType::LEFT_PAREN, "Expected '(' after switch");
        auto subject = parse_expression();
        consume(TokenType::RIGHT_PAREN, "Expected ')' after switch subject");
        const auto end = previous_offset();

        consume(TokenType::LEFT_BRACE, "Expected '{' before switch cases");
        std::vector<SwitchCase> cases;
        std::optional<std::string> failure;
        while(is_at_case())
        {
            auto c = SwitchCase{};
            while(is_at_case())
            {
                try
                {
                    c.labels.emplace_back(parse_switch_label());
                }
                catch(const ParseError&)
                {
                    // continue with the code in the case, to not get errors about the rest of the switch
                    failure = failure.value_or(last_error);
                    while(check(TokenType::COLON) == false && check(TokenType::SEMICOLON) == false && check(TokenType::RIGHT_BRACE) == false && is_at_declaration_or_end() == false)
                    {
                        advance();
                    }
                    match({TokenType::COLON});
                }
            }
            c.body = parse_statements();
            cases.emplace_back(std::move(c));
        }
        consume(TokenType::RIGHT_BRACE, "Expected 'case', '#case', 'default' or '}' in switch");

        if(failure)
        {
            return make_error_statement(*failure);
        }
        // use the head as the location, since missing cases are reported there
        return std::make_shared<SwitchStatement>(offset_start_end(start, end), new_stmt(), std::move(subject), std::move(cases));
    }

    /// `subject switch : type { case 1 => value, case 2 => case 3 => value, default => return }`, after the switch.
    std::shared_ptr<Expression>
    parse_switch_expression(std::shared_ptr<Expression> subject)
    {
        const auto start = subject->offset;
        const auto head = offset_start_end(start, previous_offset());
        std::optional<std::size_t> first; // after the {
        try
        {
            std::optional<TypeName> type;
            if(match({TokenType::COLON}))
            {
                type = parse_pointers(parse_named_type());
            }
            consume(TokenType::LEFT_BRACE, "Expected '{' before switch cases");
            first = current;

            std::vector<SwitchCase> cases;
            while(is_at_case(TokenType::ARROW))
            {
                cases.emplace_back(parse_case_with_value());
                if(match({TokenType::COMMA}) == false)
                {
                    break;
                }
            }
            const auto is_after_case = cases.empty() == false && previous().type != TokenType::COMMA;
            consume(TokenType::RIGHT_BRACE, is_after_case ? "Expected ',' or '}' after the value of the case" : "Expected 'case', '#case', 'default' or '}' in switch");
            auto body = std::make_shared<SwitchStatement>(head, new_stmt(), std::move(subject), std::move(cases));
            return std::make_shared<SwitchExpression>(offset_start_end(start, previous_offset()), new_expr(), std::move(type), std::move(body));
        }
        catch(const ParseError&)
        {
            // a case looks like the start of something else, so skip all of them
            const auto end = first ? find_brace_end(*first) : find_end_of_cases();
            if(end) { current = std::max(current, *end); }
            throw;
        }
    }

    /// Before the { of a switch expression, returns the index after the }
    std::optional<std::size_t>
    find_end_of_cases() const
    {
        for(auto index = current; index < tokens.size(); index += 1)
        {
            const auto type = tokens[index].type;
            if(type == TokenType::LEFT_BRACE) { return find_brace_end(index + 1); }
            if(type == TokenType::SEMICOLON || type == TokenType::RIGHT_BRACE || is_declaration_or_end(type)) { break; }
        }
        return std::nullopt;
    }

    /// `#generate(a, b)` is the same as `index switch { case 0 => a, default => b }`, so only the value that is used is evaluated.
    /// If there is a `each` then nothing is known about how many there are, so all values are stored instead.
    std::shared_ptr<Expression>
    parse_generate()
    {
        const auto start = previous_offset();
        consume(TokenType::LEFT_PAREN, "Expected '(' after #generate");
        if(check(TokenType::RIGHT_PAREN)) { throw error(peek().offset, "#generate needs at least one value"); }
        struct Value { std::shared_ptr<Expression> value; bool is_each; };
        std::vector<Value> all;
        do
        {
            if(all.empty() == false && check(TokenType::RIGHT_PAREN)) { break; }
            // each is only a keyword here and in a for
            const auto is_each = check(TokenType::IDENTIFIER) && peek().lexeme == "each" && is_type(1, TokenType::COMMA) == false && is_type(1, TokenType::RIGHT_PAREN) == false;
            if(is_each) { advance(); }
            all.emplace_back(Value{parse_expression(), is_each});
        } while(match({TokenType::COMMA}));
        consume(TokenType::RIGHT_PAREN, "Expected ',' or ')' after the value");
        const auto offset = offset_start_end(start, previous_offset());

        if(std::any_of(all.begin(), all.end(), [](const Value& x) { return x.is_each; }))
        {
            std::vector<std::shared_ptr<Statement>> statements;
            for(auto& [value, is_each]: all)
            {
                const auto at = value->offset;
                if(is_each == false)
                {
                    statements.emplace_back(std::make_shared<AddGeneratedStatement>(at, new_stmt(), std::move(value)));
                    continue;
                }
                // what is after the separator is never shown
                const auto name = fmt::format("(each){}{}", macro_name_separator, at.start);
                auto body = std::make_shared<AddGeneratedStatement>(at, new_stmt(), std::make_shared<VariableExpression>(at, new_expr(), name));
                statements.emplace_back(std::make_shared<ForEachStatement>(at, new_stmt(), std::move(value), std::vector<LoopVariable>{{name, at}}, std::move(body)));
            }
            return std::make_shared<GeneratedValuesExpression>(offset, new_expr(), std::move(statements));
        }

        std::vector<Offset> values;
        std::vector<SwitchCase> cases;
        for(auto& [value, is_each]: all)
        {
            const auto at = value->offset;
            auto label = SwitchLabel{SwitchLabelKind::value, at, std::make_shared<LiteralExpression>(at, new_expr(), Literal{u64{cases.size()}}), std::nullopt};
            values.emplace_back(at);
            cases.emplace_back(SwitchCase{{std::move(label)}, {std::make_shared<CaseValueStatement>(at, new_stmt(), std::move(value))}});
        }
        cases.back().labels = {SwitchLabel{SwitchLabelKind::fallback, values.back(), nullptr, std::nullopt}};

        auto index = std::make_shared<GeneratedIndexExpression>(offset, new_expr(), std::move(values));
        auto body = std::make_shared<SwitchStatement>(offset, new_stmt(), std::move(index), std::move(cases));
        return std::make_shared<SwitchExpression>(offset, new_expr(), std::nullopt, std::move(body));
    }

    SwitchCase
    parse_case_with_value()
    {
        auto ret = SwitchCase{};
        while(is_at_case(TokenType::ARROW))
        {
            ret.labels.emplace_back(parse_switch_label(TokenType::ARROW));
        }
        if(match({TokenType::RETURN}))
        {
            const auto start = previous_offset();
            auto value = check(TokenType::COMMA) || check(TokenType::RIGHT_BRACE) ? nullptr : parse_expression();
            ret.body.emplace_back(std::make_shared<ReturnStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(value)));
            return ret;
        }
        if(check(TokenType::COMMA) || check(TokenType::RIGHT_BRACE))
        {
            throw error(peek().offset, "Expected a value or return after =>");
        }
        auto value = parse_expression();
        const auto offset = value->offset;
        ret.body.emplace_back(std::make_shared<CaseValueStatement>(offset, new_stmt(), std::move(value)));
        return ret;
    }

    /// The index after the }, where start is after the {. Returns nullopt if there is none, or if it looks like the end of the function.
    std::optional<std::size_t>
    find_brace_end(std::size_t start) const
    {
        std::size_t depth = 1;
        for(auto index = start; index < tokens.size(); index += 1)
        {
            if(tokens[index].type == TokenType::LEFT_BRACE) { depth += 1; }
            if(tokens[index].type == TokenType::RIGHT_BRACE)
            {
                depth -= 1;
                if(depth == 0) { return is_declaration_or_end(tokens[index + 1].type) ? std::nullopt : std::optional{index + 1}; }
            }
        }
        return std::nullopt;
    }

    /// parse until something that can't be in a block
    std::vector<std::shared_ptr<Statement>>
    parse_statements()
    {
        std::vector<std::shared_ptr<Statement>> statements;
        const auto is_at_statement = [this]()
        {
            return check(TokenType::STRUCT) || check(TokenType::ENUM) || check(TokenType::TYPE) || check(TokenType::ALIAS)
                || (check(TokenType::RIGHT_BRACE) == false && is_at_case() == false && is_at_declaration_or_end() == false);
        };
        while(is_at_statement())
        {
            try
            {
                auto statement = parse_statement_or_declaration();
                if(auto scan_error = take_scan_error())
                {
                    statement = std::make_shared<ErrorStatement>(previous_offset(), new_stmt(), std::move(*scan_error));
                }
                if(statement != nullptr)
                {
                    const auto is_error = statement->get_type() == StatementType::error_statement;
                    statements.emplace_back(std::move(statement));
                    auto following = std::exchange(following_statements, {});
                    if(is_error == false) { statements.insert(statements.end(), following.begin(), following.end()); }
                }
            }
            catch(const ParseError&)
            {
                following_statements.clear();
                auto message = last_error;
                synchronize_to_statement();
                skip_attributes_after();
                message = take_scan_error().value_or(message);
                statements.emplace_back(std::make_shared<ErrorStatement>(previous_offset(), new_stmt(), std::move(message)));
            }
        }
        return statements;
    }

    std::vector<std::shared_ptr<Statement>>
    parse_block_to_statements()
    {
        auto statements = parse_statements();
        consume(TokenType::RIGHT_BRACE, "Expected '}' after block");
        return statements;
    }

    std::shared_ptr<Statement>
    parse_block_statement()
    {
        const auto start = previous_offset();
        auto statements = parse_block_to_statements();
        return std::make_shared<BlockStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(statements));
    }

    /// `a[index] = value` is `a.set(index, value: value)`, and for += the value is `a[index] + value`. Returns null if it isn't a index.
    std::shared_ptr<Expression>
    make_index_set(const std::shared_ptr<Expression>& target, TokenType op, const Offset& op_offset, const std::shared_ptr<Expression>& value)
    {
        if(target->get_type() != ExpressionType::index_expression)
        {
            return nullptr;
        }
        const auto& index = static_cast<const IndexExpression&>(*target);
        if(index.values.size() != 1)
        {
            return nullptr;
        }

        auto stored = value;
        if(op != TokenType::EQUAL)
        {
            const auto calculation =
                op == TokenType::PLUSEQ ? TokenType::PLUS :
                op == TokenType::MINUSEQ ? TokenType::MINUS :
                op == TokenType::STAREQ ? TokenType::STAR :
                op == TokenType::SLASHEQ ? TokenType::SLASH :
                op == TokenType::DOT_SLASHEQ ? TokenType::DOT_SLASH :
                op == TokenType::BAREQ ? TokenType::BAR :
                op == TokenType::AMPERSANDEQ ? TokenType::AMPERSAND :
                op == TokenType::CARETEQ ? TokenType::CARET :
                TokenType::PERCENT;
            stored = std::make_shared<BinaryExpression>(offset_start_end(target->offset, value->offset), new_expr(), std::shared_ptr{target}, calculation, op_offset, std::shared_ptr{value});
        }
        std::vector<Argument> arguments;
        arguments.emplace_back(Argument{std::nullopt, std::nullopt, index.values[0]});
        arguments.emplace_back(Argument{ArgumentName{"value", op_offset}, std::nullopt, std::move(stored)});
        const auto& brackets = static_cast<const GetPropertyExpression&>(*static_cast<const CallExpression&>(*index.get).callee).name_offset;
        return make_index_call("set", index.object, std::move(arguments), brackets, target->offset);
    }

    std::shared_ptr<Statement>
    parse_expression_or_assign_statement(bool has_semicolon = true)
    {
        auto expression = parse_expression();
        const auto start = expression->offset;

        if(match
        ({
            TokenType::EQUAL, TokenType::PLUSEQ, TokenType::MINUSEQ,
            TokenType::STAREQ, TokenType::SLASHEQ, TokenType::DOT_SLASHEQ, TokenType::PERCENTEQ,
            TokenType::BAREQ, TokenType::AMPERSANDEQ, TokenType::CARETEQ
        }))
        {
            const auto op = previous().type;
            const auto op_offset = previous_offset();
            auto value = op == TokenType::EQUAL ? parse_stored_value() : parse_expression();
            if(has_semicolon) { consume_semicolon("assignment"); }
            auto set = make_index_set(expression, op, op_offset, value);
            return std::make_shared<AssignStatement>
            (
                offset_start_end(start, previous_offset()), new_stmt(), std::move(expression), op, std::move(value), std::move(set)
            );
        }

        if(match({TokenType::QUESTION_QUESTION_EQUAL}))
        {
            const auto op_offset = previous_offset();
            auto value = parse_expression();
            if(has_semicolon) { consume_semicolon("assignment"); }
            return make_nullish_assign
            (
                offset_start_end(start, previous_offset()), std::move(expression), op_offset, std::move(value),
                [this]() { return new_expr(); }, [this]() { return new_stmt(); }
            );
        }

        if(has_semicolon) { consume_semicolon("expression"); }
        return std::make_shared<ExpressionStatement>(offset_start_end(start, previous_offset()), new_stmt(), std::move(expression));
    }


    // --------------------------------------------------------------------------------------------
    // expressions

    /// The value of a variable or a field, the only places where #undefined makes sense
    std::shared_ptr<Expression>
    parse_stored_value()
    {
        return match({TokenType::HASH_UNDEFINED})
            ? std::make_shared<UndefinedExpression>(previous_offset(), new_expr())
            : parse_expression();
    }

    std::shared_ptr<Expression>
    parse_expression()
    {
        return parse_pipeline();
    }

    std::shared_ptr<Expression>
    parse_pipeline()
    {
        auto left = parse_nullish();

        while(match({TokenType::PIPE}))
        {
            pipeline_step = current;
            // the ones on the right side aren't for a pipeline around this
            const auto old_count = std::exchange(placeholder_count, 0);
            auto right = parse_nullish();
            const auto is_using_placeholder = std::exchange(placeholder_count, old_count) > 0;
            const auto offset = offset_start_end(left->offset, right->offset);
            if(is_using_placeholder == false)
            {
                right = add_placeholder(std::move(right));
            }

            left = std::make_shared<PipelineExpression>(offset, new_expr(), std::move(left), std::move(right));
        }

        return left;
    }

    /// `a |> f` and `a |> f()` is the same as `a |> f($)`
    std::shared_ptr<Expression>
    add_placeholder(std::shared_ptr<Expression> right)
    {
        const auto function = right->offset;
        const auto make_argument = [&](const Offset& offset)
        {
            return Argument{std::nullopt, std::nullopt, std::make_shared<PlaceholderExpression>(offset, new_expr()), true};
        };
        switch(right->get_type())
        {
        case ExpressionType::variable_expression:
        case ExpressionType::getproperty_expression:
        case ExpressionType::lambda_expression:
            {
                std::vector<Argument> arguments;
                arguments.emplace_back(make_argument(function));
                return std::make_shared<CallExpression>(function, new_expr(), std::move(right), std::move(arguments));
            }
        case ExpressionType::call_expression:
            {
                auto& call = static_cast<CallExpression&>(*right);
                call.arguments.insert(call.arguments.begin(), make_argument(call.callee->offset));
                return right;
            }
        case ExpressionType::unnamedcall_expression:
            {
                auto& call = static_cast<UnnamedCallExpression&>(*right);
                call.arguments.insert(call.arguments.begin(), make_argument(function));
                return right;
            }
        default:
            // the checker reports that the value isn't used
            return right;
        }
    }

    using ParseFunction = std::shared_ptr<Expression> (Parser::*)();

    template<typename T>
    std::shared_ptr<Expression>
    make_binary(const Offset& offset, std::shared_ptr<Expression> left, const Token& op, std::shared_ptr<Expression> right)
    {
        if constexpr(std::is_same_v<T, BinaryExpression>)
        {
            return std::make_shared<T>(offset, new_expr(), std::move(left), op.type, op.offset, std::move(right));
        }
        else
        {
            return std::make_shared<T>(offset, new_expr(), std::move(left), op.type, std::move(right));
        }
    }

    /// left associative operators with the same precedence
    template<typename T>
    std::shared_ptr<Expression>
    parse_binary(std::initializer_list<TokenType> operators, ParseFunction parse_operand)
    {
        auto left = (this->*parse_operand)();

        while(match(operators))
        {
            const auto& op = previous();
            auto right = (this->*parse_operand)();
            const auto offset = offset_start_end(left->offset, right->offset);
            left = make_binary<T>(offset, std::move(left), op, std::move(right));
        }

        return left;
    }

    /// `a ?? b ?? c` is `a ?? (b ?? c)`
    std::shared_ptr<Expression>
    parse_nullish()
    {
        auto left = parse_or();
        if(match({TokenType::QUESTION_QUESTION}) == false)
        {
            return left;
        }
        const auto op_offset = previous_offset();
        auto right = parse_nullish();
        for(const auto& side: {left, right})
        {
            if(side->get_type() == ExpressionType::logical_expression)
            {
                const auto op = tokentype_to_string(static_cast<const LogicalExpression&>(*side).op);
                throw error(side->offset, fmt::format("Add () around this, since it isn't clear if ?? or {} is first", op));
            }
        }

        const auto offset = offset_start_end(left->offset, right->offset);
        auto [value, has] = make_nullish_value(left, op_offset);
        auto present = make_present(std::move(value), op_offset);
        return std::make_shared<NullishExpression>(offset, new_expr(), std::move(left), op_offset, std::move(has), std::move(present), std::move(right));
    }

    /// The value after it is evaluated, and the call that knows if there is something in it
    std::pair<std::shared_ptr<Expression>, std::shared_ptr<Expression>>
    make_nullish_value(const std::shared_ptr<Expression>& object, const Offset& op_offset)
    {
        const auto offset = object->offset;
        std::shared_ptr<Expression> value = std::make_shared<NullishValueExpression>(offset, new_expr(), std::shared_ptr{object});
        auto has = make_index_call("has_value", value, {}, op_offset, offset);
        return {std::move(value), std::move(has)};
    }

    std::shared_ptr<Expression>
    make_present(std::shared_ptr<Expression> value, const Offset& op_offset)
    {
        const auto offset = value->offset;
        auto get = make_index_call("get", value, {}, op_offset, offset);
        return std::make_shared<PresentExpression>(offset, new_expr(), std::move(value), std::move(get));
    }

    std::shared_ptr<Expression>
    parse_or()
    {
        return parse_binary<LogicalExpression>({TokenType::OR}, &Parser::parse_and);
    }

    std::shared_ptr<Expression>
    parse_and()
    {
        return parse_binary<LogicalExpression>({TokenType::AND}, &Parser::parse_equality);
    }

    std::shared_ptr<Expression>
    parse_equality()
    {
        return parse_binary<BinaryExpression>({TokenType::BANG_EQUAL, TokenType::EQUAL_EQUAL}, &Parser::parse_comparison);
    }

    std::shared_ptr<Expression>
    parse_comparison()
    {
        return parse_binary<BinaryExpression>
        (
            {TokenType::GREATER, TokenType::GREATER_EQUAL, TokenType::LESS, TokenType::LESS_EQUAL},
            &Parser::parse_bit_or
        );
    }

    /// Unlike in C, `a & b == c` is `(a & b) == c`
    std::shared_ptr<Expression>
    parse_bit_or()
    {
        return parse_binary<BinaryExpression>({TokenType::BAR}, &Parser::parse_bit_xor);
    }

    std::shared_ptr<Expression>
    parse_bit_xor()
    {
        return parse_binary<BinaryExpression>({TokenType::CARET}, &Parser::parse_bit_and);
    }

    std::shared_ptr<Expression>
    parse_bit_and()
    {
        return parse_binary<BinaryExpression>({TokenType::AMPERSAND}, &Parser::parse_shift);
    }

    std::shared_ptr<Expression>
    parse_shift()
    {
        return parse_binary<BinaryExpression>({TokenType::SHIFT_LEFT}, &Parser::parse_term);
    }

    std::shared_ptr<Expression>
    parse_term()
    {
        return parse_binary<BinaryExpression>({TokenType::MINUS, TokenType::PLUS}, &Parser::parse_factor);
    }

    std::shared_ptr<Expression>
    parse_factor()
    {
        return parse_binary<BinaryExpression>({TokenType::SLASH, TokenType::DOT_SLASH, TokenType::STAR, TokenType::PERCENT}, &Parser::parse_switch);
    }

    std::shared_ptr<Expression>
    parse_switch()
    {
        auto value = parse_as();
        while(match({TokenType::SWITCH}))
        {
            value = parse_switch_expression(std::move(value));
        }
        return value;
    }

    std::shared_ptr<Expression>
    parse_as()
    {
        auto value = parse_unary();
        while(match({TokenType::HASH_AS}))
        {
            std::optional<TypeName> type;
            if(match({TokenType::HASH_BASE}) == false)
            {
                type = parse_pointers(parse_named_type(true), true);
            }
            const auto type_offset = type ? type->offset : previous_offset();
            const auto offset = offset_start_end(value->offset, type_offset);
            value = std::make_shared<AsExpression>(offset, new_expr(), std::move(value), std::move(type), type_offset);
        }
        return value;
    }

    std::shared_ptr<Expression>
    parse_unary()
    {
        if(match({TokenType::BANG, TokenType::MINUS, TokenType::TILDE}))
        {
            const auto& op = previous();
            auto right = parse_unary();
            const auto offset = offset_start_end(op.offset, right->offset);
            return std::make_shared<UnaryExpression>(offset, new_expr(), op.type, std::move(right));
        }
        if(match({TokenType::STAR}))
        {
            const auto start = previous_offset();
            auto value = parse_unary();
            return std::make_shared<DereferenceExpression>(offset_start_end(start, value->offset), new_expr(), std::move(value));
        }
        if(match_move())
        {
            const auto start = previous_offset();
            auto value = parse_unary();
            return std::make_shared<MoveExpression>(offset_start_end(start, value->offset), new_expr(), std::move(value));
        }

        return parse_call();
    }

    /// Move is only a keyword if there is a name, $ or * after it, so functions can still be named move
    bool
    match_move()
    {
        const auto is_move = check(TokenType::IDENTIFIER) && peek().lexeme == "move" && (is_word(1) || is_type(1, TokenType::DOLLAR) || is_type(1, TokenType::HASH_PAREN) || is_type(1, TokenType::STAR));
        if(is_move)
        {
            advance();
        }
        return is_move;
    }

    std::shared_ptr<Expression>
    parse_call()
    {
        return parse_after_value(parse_primary());
    }

    /// Everything that could be after a value, like the fields and calls in `value.field.call()`
    std::shared_ptr<Expression>
    parse_after_value(std::shared_ptr<Expression> expr)
    {
        while(true)
        {
            if(match({TokenType::LEFT_PAREN}))
            {
                auto arguments = parse_arguments();
                const auto offset = offset_start_end(expr->offset, previous_offset());
                expr = std::make_shared<CallExpression>(offset, new_expr(), std::move(expr), std::move(arguments));
            }
            else if(match({TokenType::LEFT_BRACKET}))
            {
                expr = parse_index(std::move(expr));
            }
            else if(match({TokenType::HASH_VALUES}))
            {
                const auto offset = offset_start_end(expr->offset, previous_offset());
                expr = std::make_shared<ValuesExpression>(offset, new_expr(), std::move(expr));
            }
            else if(check(TokenType::DOT) && (is_type(1, TokenType::NUMBER_INT) || is_type(1, TokenType::NUMBER_FLOAT)))
            {
                advance();
                expr = parse_tuple_access(std::move(expr));
            }
            else if(match({TokenType::DOT}))
            {
                // a body could be named else
                const auto is_keyword = macro_level == MacroLevel::compile && is_word(0);
                const auto name = is_keyword ? consume_word() : consume_name("Expected field name after '.'");
                const auto offset = offset_start_end(expr->offset, name.offset);
                expr = std::make_shared<GetPropertyExpression>(offset, new_expr(), std::move(expr), name.name, name.offset);
            }
            else if(match({TokenType::QUESTION_DOT}))
            {
                // all of the rest is skipped if there is nothing in it
                const auto op_offset = previous_offset();
                const auto name = consume_name("Expected field name after '?.'");
                auto [value, has] = make_nullish_value(expr, op_offset);
                auto present = make_present(std::move(value), op_offset);
                const auto offset = offset_start_end(expr->offset, name.offset);
                auto rest = parse_after_value(std::make_shared<GetPropertyExpression>(offset, new_expr(), std::move(present), name.name, name.offset));
                const auto all = offset_start_end(expr->offset, previous_offset());
                return std::make_shared<SafeAccessExpression>(all, new_expr(), std::move(expr), op_offset, std::move(has), std::move(rest));
            }
            else
            {
                break;
            }
        }

        return expr;
    }

    /// The number in `tuple.0`, and `a.0.1` has a float in it
    std::shared_ptr<Expression>
    parse_tuple_access(std::shared_ptr<Expression> object)
    {
        const auto& number = advance();
        auto offset = number.offset;
        auto text = number.lexeme;
        while(true)
        {
            const auto dot = text.find('.');
            const auto name = text.substr(0, dot);
            offset.end = offset.start + name.size();
            const auto all = offset_start_end(object->offset, offset);
            object = std::make_shared<GetPropertyExpression>(all, new_expr(), std::move(object), std::string{name}, offset);
            if(dot == std::string_view::npos) { return object; }
            text = text.substr(dot + 1);
            offset.start = offset.end + 1;
        }
    }

    /// After the [. The type of the object isn't known, so this could also be the values in a array.
    std::shared_ptr<Expression>
    parse_index(std::shared_ptr<Expression> object)
    {
        const auto start = previous_offset();
        std::vector<std::shared_ptr<Expression>> values;
        while(check(TokenType::RIGHT_BRACKET) == false)
        {
            values.emplace_back(parse_expression());
            if(match({TokenType::COMMA}) == false)
            {
                break;
            }
        }
        consume(TokenType::RIGHT_BRACKET, "Expected ',' or ']' after value");

        const auto brackets = offset_start_end(start, previous_offset());
        const auto offset = offset_start_end(object->offset, brackets);
        std::shared_ptr<Expression> get;
        if(values.size() == 1)
        {
            get = make_index_call("get", object, {Argument{std::nullopt, std::nullopt, values[0]}}, brackets, offset);
        }
        return std::make_shared<IndexExpression>(offset, new_expr(), std::move(object), std::move(values), std::move(get));
    }

    /// `object[index]` is syntax sugar for functions in the struct
    std::shared_ptr<Expression>
    make_index_call(const std::string& function, const std::shared_ptr<Expression>& object, std::vector<Argument> arguments, const Offset& brackets, const Offset& offset)
    {
        auto callee = std::make_shared<GetPropertyExpression>(offset, new_expr(), std::shared_ptr{object}, function, brackets);
        return std::make_shared<CallExpression>(offset, new_expr(), std::move(callee), std::move(arguments));
    }

    /// Is the ( the start of a tuple, and not a function?
    bool
    is_tuple_type(std::size_t start) const
    {
        const auto is_at = [&](std::size_t steps, TokenType type) { return start + steps < tokens.size() && tokens[start + steps].type == type; };
        if(is_at(1, TokenType::LEFT_PAREN)) { return true; }
        return is_at(1, TokenType::IDENTIFIER) && is_at(2, TokenType::COLON) == false && is_at(2, TokenType::IDENTIFIER) == false;
    }

    bool
    is_type(std::size_t steps, TokenType type) const
    {
        const auto index = static_cast<std::size_t>(current) + steps;
        return index < tokens.size() && tokens[index].type == type;
    }

    /// The names of arguments can be keywords, like in `move(from: a, to: b)`
    bool
    is_word(std::size_t steps) const
    {
        const auto index = static_cast<std::size_t>(current) + steps;
        if(index >= tokens.size() || tokens[index].lexeme.empty() || tokens[index].type == TokenType::STRING
            || tokens[index].type == TokenType::FORMAT_START || tokens[index].type == TokenType::FORMAT_TEXT)
        {
            return false;
        }
        const auto first = tokens[index].lexeme[0];
        return first == '_' || (first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z');
    }

    std::vector<Argument>
    parse_arguments()
    {
        std::vector<Argument> arguments;
        if(check(TokenType::RIGHT_PAREN) == false)
        {
            do
            {
                std::optional<ArgumentName> name;
                if(is_word(0) && is_type(1, TokenType::COLON))
                {
                    const auto word = consume_word();
                    name = ArgumentName{word.name, word.offset};
                    advance();
                }
                else if(macro_level == MacroLevel::emit && check(TokenType::HASH_PAREN) && is_type(2, TokenType::RIGHT_PAREN) && is_type(3, TokenType::COLON))
                {
                    const auto inserted = consume_name("Expected argument name");
                    name = ArgumentName{inserted.name, inserted.offset};
                    advance();
                }
                std::optional<Offset> mut;
                if(match({TokenType::MUT}))
                {
                    mut = previous_offset();
                }
                arguments.emplace_back(Argument{std::move(name), std::move(mut), parse_expression()});
            } while(match({TokenType::COMMA}));
        }
        consume(TokenType::RIGHT_PAREN, "Expected ')' after arguments");

        return arguments;
    }

    std::shared_ptr<Expression>
    parse_primary()
    {
        if(auto literal = parse_literal_or_none(); std::holds_alternative<std::monostate>(literal) == false)
        {
            return std::make_shared<LiteralExpression>(previous_offset(), new_expr(), std::move(literal));
        }

        if(match({TokenType::HASH_GENERATE})) { return parse_generate(); }

        if(match({TokenType::HASH_EMBED}))
        {
            const auto offset = previous_offset();
            const auto& path = consume(TokenType::STRING, "Expected the path to a file after #embed, like #embed \"file.txt\"");
            const auto& name = std::get<std::string>(path.literal);
            if(const auto message = find_path_error(name)) { throw error(path.offset, *message); }
            embedded_files.emplace_back(std::make_shared<EmbeddedFile>(EmbeddedFile{name, path.offset}));
            return std::make_shared<EmbedExpression>(offset, new_expr(), std::shared_ptr<EmbeddedFile>{embedded_files.back()});
        }

        if(match({TokenType::FORMAT_START}))
        {
            return parse_format_string();
        }

        if(match({TokenType::NULL_VALUE}))
        {
            return std::make_shared<NullExpression>(previous_offset(), new_expr());
        }

        if(check(TokenType::HASH_UNDEFINED))
        {
            throw error(peek().offset, "#undefined can only be all of the value for a variable or a field");
        }

        if(check(TokenType::IDENTIFIER))
        {
            if(is_at_struct_literal())
            {
                auto type = parse_named_type();
                const auto start = type.offset;
                consume(TokenType::LEFT_BRACE, "Expected '{' after struct name");
                return parse_struct_literal(start, std::move(type));
            }

            if(is_at_generic_type())
            {
                const auto& generic = advance();
                auto type = TypeName{"", std::string{generic.lexeme}, generic.offset};
                type.arguments = parse_type_arguments();
                type.offset = offset_start_end(type.offset, previous_offset());
                const auto offset = type.offset;
                return std::make_shared<TypeExpression>(offset, new_expr(), std::move(type));
            }

            const auto& name = advance();
            used_variables.emplace_back(ParsedName{std::string{name.lexeme}, name.offset});
            return std::make_shared<VariableExpression>(name.offset, new_expr(), std::string{name.lexeme});
        }

        if(match({TokenType::DOT}))
        {
            // a call to a function that isn't decided yet, the name is optional
            const auto start = previous_offset();
            const auto is_after_pipe = current > 1 && tokens[current - 2].type == TokenType::PIPE;
            const auto name = match({TokenType::IDENTIFIER}) ? std::string{previous().lexeme} : "";
            if(name.empty() == false && check(TokenType::LEFT_PAREN) == false && is_after_pipe == false)
            {
                // a variant in the union that is expected here, or a value in a enum
                const auto offset = offset_start_end(start, previous_offset());
                if(match({TokenType::LEFT_BRACE}))
                {
                    return parse_struct_literal(start, TypeName{"", name, offset, TypeNameKind::variant});
                }
                return std::make_shared<VariantNameExpression>(offset, new_expr(), name);
            }
            consume(TokenType::LEFT_PAREN, name.empty() ? "Expected a name or '(' after '.'" : "Expected '(' after the name");
            auto arguments = parse_arguments();
            has_unnamed_calls = true;
            return std::make_shared<UnnamedCallExpression>
            (
                offset_start_end(start, previous_offset()), new_expr(), name, std::move(arguments)
            );
        }

        if(match({TokenType::LEFT_BRACE}))
        {
            return parse_struct_literal(previous_offset(), std::nullopt);
        }

        if(match({TokenType::LEFT_BRACKET}))
        {
            return parse_lambda();
        }

        if(match({TokenType::DOLLAR}))
        {
            placeholder_count += 1;
            return std::make_shared<PlaceholderExpression>(previous_offset(), new_expr());
        }

        if(match({TokenType::LEFT_PAREN}))
        {
            const auto start = previous_offset();
            auto expr = parse_expression();
            if(check(TokenType::COMMA)) { return parse_tuple(start, std::move(expr)); }
            consume(TokenType::RIGHT_PAREN, "Expected ')' after expression");
            return std::make_shared<GroupingExpression>(offset_start_end(start, previous_offset()), new_expr(), std::move(expr), std::nullopt);
        }

        if(check(TokenType::HASH_PAREN))
        {
            const auto start = peek().offset;
            if(macro_level != MacroLevel::emit)
            {
                throw error(start, macro_level == MacroLevel::none ? "#() can only be used in macros" : "#() can only be used in #emit, the value can be used directly here");
            }
            advance();
            auto value = parse_at_level(MacroLevel::compile, [this]() { return parse_expression(); });
            consume(TokenType::RIGHT_PAREN, "Expected ')' after what to insert");
            return std::make_shared<InsertExpression>(offset_start_end(start, previous_offset()), new_expr(), std::move(value));
        }

        if(check(TokenType::MACRO))
        {
            throw error(peek().offset, "Macros can only be used as statements, they have no value");
        }

        throw error(peek().offset, fmt::format("Expected expression but found {}", token_to_string(peek())));
    }

    /// `(a, b)`, after the first value. It is a struct literal where the names of the fields are numbers.
    std::shared_ptr<Expression>
    parse_tuple(const Offset& start, std::shared_ptr<Expression> first)
    {
        std::vector<FieldInitializer> fields;
        const auto first_offset = first->offset;
        fields.emplace_back(FieldInitializer{"0", first_offset, std::move(first)});
        while(match({TokenType::COMMA}) && check(TokenType::RIGHT_PAREN) == false)
        {
            auto value = parse_expression();
            const auto offset = value->offset;
            fields.emplace_back(FieldInitializer{std::to_string(fields.size()), offset, std::move(value)});
        }
        consume(TokenType::RIGHT_PAREN, "Expected ',' or ')' after the value");
        const auto offset = offset_start_end(start, previous_offset());
        if(fields.size() < 2)
        {
            throw error(offset, "A tuple needs at least two values");
        }
        return std::make_shared<StructLiteralExpression>(offset, new_expr(), TypeName{"", "", offset, TypeNameKind::tuple}, nullptr, std::move(fields));
    }

    /// It isn't reserved, but it can only be used where something is returned
    bool
    is_void()
    {
        return check(TokenType::IDENTIFIER) && peek().lexeme == "void";
    }

    TypeName
    parse_return_type()
    {
        return is_void() ? TypeName{"", "void", advance().offset, TypeNameKind::nothing} : parse_type(TypeUse::return_type);
    }

    /// `[captures](parameters): type => value` or `[captures](parameters): type { }`, after the [
    std::shared_ptr<Expression>
    parse_lambda()
    {
        // in `a |> [](b) => b + 1 |> c` the value isn't piped to c in the function, it is the next step
        const auto is_step = pipeline_step == current - 1;
        const auto start = previous_offset();
        const auto first_used = used_variables.size();
        std::vector<Capture> captures;
        std::optional<Capture> all; // from [=] or [&]
        auto function = std::make_shared<FunctionDeclaration>(FunctionDeclaration{{}, false, FunctionKind::func, "", start, {}, std::nullopt, std::nullopt, {}, {}, {}, {}});
        try
        {
            all = parse_captures(&captures);
            consume(TokenType::LEFT_PAREN, "Expected '(' after what the function captures");
            parse_lambda_parameters(function.get());
            if(match({TokenType::COLON}))
            {
                is_lambda_result = true;
                function->return_type = parse_return_type();
                is_lambda_result = false;
            }
            if(check(TokenType::ARROW) == false && check(TokenType::LEFT_BRACE) == false)
            {
                throw error(peek().offset, fmt::format("Expected '=>' and a value, or a '{{' before the function body but found {}", token_to_string(peek())));
            }
        }
        catch(const ParseError&)
        {
            is_lambda_result = false;
            // the body looks like it belongs to the function around this
            if(const auto end = find_end_of_cases()) { current = *end; }
            throw;
        }

        const auto head = offset_start_end(start, previous_offset());
        const auto old_count = placeholder_count;
        function->is_lambda = true;
        function->name = lambda_name(captures, *function);
        function->offset = head;
        function->body.emplace();
        if(match({TokenType::ARROW}))
        {
            if(check(TokenType::LEFT_BRACE) && is_type(1, TokenType::RETURN))
            {
                error(previous_offset(), "Remove the => before {, it is only for functions that are a single value");
                advance();
                function->body = parse_block_to_statements();
            }
            else
            {
                function->is_single_value = true;
                auto value = is_step ? parse_nullish() : parse_expression();
                const auto offset = value->offset;
                function->body->emplace_back(std::make_shared<ReturnStatement>(offset, new_stmt(), std::move(value)));
            }
        }
        else
        {
            advance();
            function->body = parse_block_to_statements();
        }
        placeholder_count = old_count; // $ from the outside can't be used in the function

        if(all)
        {
            const auto is_known = [&](const std::string& used)
            {
                return std::any_of(captures.begin(), captures.end(), [&used](const Capture& x) { return x.name == used; })
                    || std::any_of(function->parameters.begin(), function->parameters.end(), [&used](const ParameterDeclaration& x) { return x.name == used; });
            };
            const auto last_used = used_variables.size();
            for(auto index = first_used; index < last_used; index += 1)
            {
                const auto used = used_variables[index];
                if(is_known(used.name) == false)
                {
                    captures.emplace_back(Capture{all->kind, used.name, used.offset, std::make_shared<VariableExpression>(used.offset, new_expr(), used.name), true});
                }
            }
        }
        return std::make_shared<LambdaExpression>(offset_start_end(start, previous_offset()), new_expr(), std::move(captures), std::move(function));
    }

    /// Everything until the ]. Returns what to do with the rest, if there was a = or &.
    std::optional<Capture>
    parse_captures(std::vector<Capture>* captures)
    {
        std::optional<Capture> all;
        while(check(TokenType::RIGHT_BRACKET) == false)
        {
            const auto is_reference = match({TokenType::AMPERSAND});
            const auto is_mutable = is_reference == false && match({TokenType::MUT});
            const auto is_all = (is_reference && (check(TokenType::RIGHT_BRACKET) || check(TokenType::COMMA))) || (is_mutable == false && is_reference == false && match({TokenType::EQUAL}));
            if(is_all)
            {
                if(all || captures->empty() == false)
                {
                    error(previous_offset(), "'=' or '&' for everything that is used needs to be first");
                }
                all = Capture{is_reference ? CaptureKind::reference : CaptureKind::copy, "", previous_offset(), nullptr};
            }
            else
            {
                const auto name = consume_name("Expected the name of a variable to capture");
                std::shared_ptr<Expression> value;
                if(match({TokenType::EQUAL}))
                {
                    if(is_reference || is_mutable)
                    {
                        throw error(previous_offset(), fmt::format("Only a copy can have a value, remove the {} before the name", is_reference ? "'&'" : "'mut'"));
                    }
                    value = parse_expression();
                }
                else
                {
                    used_variables.emplace_back(name);
                    value = std::make_shared<VariableExpression>(name.offset, new_expr(), name.name);
                }
                const auto kind = is_reference ? CaptureKind::reference : is_mutable ? CaptureKind::mutable_reference : CaptureKind::copy;
                captures->emplace_back(Capture{kind, name.name, name.offset, std::move(value)});
            }
            if(match({TokenType::COMMA}) == false)
            {
                break;
            }
        }
        consume(TokenType::RIGHT_BRACKET, "Expected ',' or ']' after what the function captures");
        return all;
    }

    /// Everything until the ). The types are optional, those without are #auto.
    void
    parse_lambda_parameters(FunctionDeclaration* function)
    {
        if(check(TokenType::RIGHT_PAREN) == false)
        {
            do
            {
                auto attributes = parse_attributes();
                const auto is_mutable = match({TokenType::MUT});
                const auto is_moved = is_mutable == false && match_move();
                const auto name = consume_name("Expected parameter name");
                auto type = TypeName{"", "", name.offset, TypeNameKind::automatic};
                if(match({TokenType::COLON}))
                {
                    type = parse_pointers(parse_named_type());
                }
                function->parameters.emplace_back(ParameterDeclaration{std::move(attributes), is_mutable, "", name.name, name.offset, std::move(type), is_moved});
            } while(match({TokenType::COMMA}));
        }
        consume(TokenType::RIGHT_PAREN, "Expected ')' after parameters");
    }

    /// `text {value:format} text"`
    std::shared_ptr<Expression>
    parse_format_string()
    {
        const auto start = previous_offset();
        const auto is_template = std::get<bool>(previous().literal);
        if(is_template && template_offset.has_value() == false)
        {
            template_offset = start;
        }

        std::vector<std::string> texts;
        std::vector<FormatValue> values;
        while(true)
        {
            texts.emplace_back(consume_format_text());
            if(match({TokenType::FORMAT_VALUE}) == false)
            {
                break;
            }
            values.emplace_back(parse_format_value(is_template));
        }
        consume(TokenType::FORMAT_END, "Expected the end of the string");
        return std::make_shared<FormatExpression>(offset_start_end(start, previous_offset()), new_expr(), is_template, std::move(texts), std::move(values));
    }

    std::string
    consume_format_text()
    {
        return std::get<std::string>(consume(TokenType::FORMAT_TEXT, "Expected text").literal);
    }

    /// The expression between { and : or }
    std::shared_ptr<Expression>
    parse_value_in_format()
    {
        if(check(TokenType::FORMAT_VALUE_END) && peek().lexeme.empty())
        {
            // the scanner has already reported that the } is missing
            return std::make_shared<NullExpression>(peek().offset, new_expr());
        }
        if(check(TokenType::FORMAT_VALUE_END) || check(TokenType::FORMAT_COLON))
        {
            throw error(offset_start_end(previous_offset(), peek().offset), "Expected a value between { and }, write {{ to get a { in the string");
        }
        return parse_expression();
    }

    /// `value:format}`
    FormatValue
    parse_format_value(bool is_template)
    {
        auto value = parse_value_in_format();
        const auto& offset = value->offset;
        auto source = offset.source->source.substr(offset.start, offset.end - offset.start);
        std::erase(source, '\r');
        auto ret = FormatValue{std::move(value), std::move(source), "", peek().offset, {}, {}};
        if(match({TokenType::FORMAT_COLON}))
        {
            const auto start = peek().offset;
            while(true)
            {
                ret.format += consume_format_text();
                if(match({TokenType::FORMAT_VALUE}) == false)
                {
                    break;
                }
                ret.format += "{}";
                ret.format_values.emplace_back(parse_value_in_format());
                consume(TokenType::FORMAT_VALUE_END, "Expected '}' after the value in the format");
            }
            ret.format_offset = offset_start_end(start, previous_offset());
            if(is_template == false)
            {
                const auto parsed = parse_format(ret.format);
                if(parsed.error.empty() == false) { throw error(ret.format_offset, parsed.error); }
                ret.spec = parsed.spec;
            }
        }
        consume(TokenType::FORMAT_VALUE_END, "Expected ':' or '}' after the value");
        return ret;
    }

    /// `(key: value), (key: value)}`
    std::shared_ptr<Expression>
    parse_dictionary(const Offset& start, std::optional<TypeName> type)
    {
        if(type.has_value() == false || type->kind != TypeNameKind::named || type->scope.empty() == false)
        {
            throw error(start, "Expected the name of a #dictionary before the values");
        }

        std::vector<DictionaryEntry> entries;
        while(match({TokenType::LEFT_PAREN}))
        {
            auto key = parse_expression();
            consume(TokenType::COLON, "Expected ':' after the key");
            auto value = parse_expression();
            consume(TokenType::RIGHT_PAREN, "Expected ')' after the value");
            entries.emplace_back(DictionaryEntry{std::move(key), std::move(value)});
            if(match({TokenType::COMMA}) == false)
            {
                break;
            }
        }
        consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after (key: value)");
        return std::make_shared<DictionaryExpression>(offset_start_end(start, previous_offset()), new_expr(), std::move(*type), std::move(entries));
    }

    /// parse the fields, without a type it depends on where the literal is used
    std::shared_ptr<Expression>
    parse_struct_literal(const Offset& start, std::optional<TypeName> type)
    {
        if(check(TokenType::LEFT_PAREN))
        {
            return parse_dictionary(start, std::move(type));
        }

        std::shared_ptr<Expression> spread;
        if(match({TokenType::ELLIPSIS}))
        {
            spread = parse_expression();
            if(match({TokenType::COMMA}) == false && check(TokenType::RIGHT_BRACE) == false)
            {
                throw error(peek().offset, fmt::format("Expected ',' or '}}' after the value to copy but found {}", token_to_string(peek())));
            }
        }

        std::vector<FieldInitializer> fields;
        while(check(TokenType::RIGHT_BRACE) == false)
        {
            if(match({TokenType::ELLIPSIS}))
            {
                error(previous_offset(), "Only the first thing in a struct can be a value to copy");
                parse_expression();
                if(match({TokenType::COMMA}) == false)
                {
                    break;
                }
                continue;
            }
            const auto name = consume_name("Expected field name");
            consume(TokenType::COLON, "Expected ':' after field name");
            fields.emplace_back(FieldInitializer{name.name, name.offset, parse_stored_value()});
            if(match({TokenType::COMMA}) == false)
            {
                break;
            }
        }
        consume(TokenType::RIGHT_BRACE, "Expected ',' or '}' after field value");

        return std::make_shared<StructLiteralExpression>
        (
            offset_start_end(start, previous_offset()), new_expr(), std::move(type), std::move(spread), std::move(fields)
        );
    }


    // --------------------------------------------------------------------------------------------
    // token functions

    /// This checks to see if the current token has any of the given types.
    /// If so, it consumes the token and returns true.
    /// Otherwise, it returns false and leaves the current token alone.
    bool
    match(std::initializer_list<TokenType> types)
    {
        for(const TokenType type: types)
        {
            if(check(type))
            {
                advance();
                return true;
            }
        }

        return false;
    }

    bool
    check(TokenType type) const
    {
        return is_at_end() == false && peek().type == type;
    }

    /// consumes the current token and returns it
    const Token&
    advance()
    {
        if(is_at_end() == false)
        {
            current += 1;
        }

        return previous();
    }

    bool
    is_at_end() const
    {
        return peek().type == TokenType::EOF;
    }

    const Token&
    peek(std::size_t steps = 0) const
    {
        const auto index = current + steps;
        return index < tokens.size() ? tokens[index] : tokens.back();
    }

    const Token&
    previous() const
    {
        assert(current != 0);
        return tokens[current - 1];
    }

    Offset
    previous_offset() const
    {
        return previous().offset;
    }

    void
    consume_semicolon(std::string_view after)
    {
        if(match({TokenType::SEMICOLON}) == false)
        {
            // point to where the semicolon should have been
            const auto end = previous_offset();
            throw error({end.source, end.end}, fmt::format("Missing ';' after {}", after));
        }
    }

    const Token&
    consume(TokenType type, const std::string& message)
    {
        if(check(type))
        {
            return advance();
        }

        throw error(peek().offset, fmt::format("{} but found {}", message, token_to_string(peek())));
    }

    ParseError
    error(const Offset& offset, const std::string& message)
    {
        error_count += 1;
        last_error = describe_error(offset, message);
        error_handler->on_error(offset, message);
        return ParseError{};
    }


    // --------------------------------------------------------------------------------------------
    // error recovery

    /// tokens that only can be used outside of functions, except for the ones that declare a type
    bool
    is_at_declaration_or_end() const
    {
        if(check(TokenType::DOC_START))
        {
            // it could be written in a function by mistake, but that shouldn't end the function
            auto index = current;
            while(index < tokens.size() && tokens[index].type == TokenType::DOC_START) { index = find_documentation_end(index) + 1; }
            const auto type = index < tokens.size() ? tokens[index].type : TokenType::EOF;
            const auto is_type = type == TokenType::STRUCT || type == TokenType::ENUM || type == TokenType::TYPE || type == TokenType::ALIAS;
            return type == TokenType::LEFT_BRACKET || (is_type == false && is_declaration_or_end(type));
        }
        return is_declaration_or_end(peek().type);
    }

    static bool
    is_declaration_or_end(TokenType type)
    {
        switch(type)
        {
        case TokenType::FROM:
        case TokenType::STRUCT:
        case TokenType::TRAIT:
        case TokenType::INTERFACE:
        case TokenType::ENUM:
        case TokenType::TYPE:
        case TokenType::ALIAS:
        case TokenType::FUNC:
        case TokenType::PROC:
        case TokenType::HASH_DEFINE:
        case TokenType::HASH_OVERLOAD:
        case TokenType::HASH_TEST:
        case TokenType::EXPORT:
        case TokenType::EOF:
            return true;
        default:
            return false;
        }
    }

    void
    synchronize_to_declaration()
    {
        // skip something if we haven't moved, or the same error would be reported forever
        if(last_synchronize == current)
        {
            advance();
        }

        // the declaration may start with attributes
        while(is_at_declaration_or_end() == false && check(TokenType::LEFT_BRACKET) == false && check(TokenType::DOC_START) == false)
        {
            if(check(TokenType::HASH_ATTRIBUTE))
            {
                skip_attributes_after();
                continue;
            }
            advance();
        }
        last_synchronize = current;
    }

    void
    synchronize_to_statement()
    {
        while(is_at_declaration_or_end() == false && is_at_case() == false)
        {
            switch(peek().type)
            {
            case TokenType::SEMICOLON:
                advance();
                return;
            case TokenType::RIGHT_BRACE:
                return;
            case TokenType::BREAK:
            case TokenType::CONST:
            case TokenType::CONTINUE:
            case TokenType::HASH_ASSERT:
            case TokenType::HASH_CHECK:
            case TokenType::HASH_CHECK_FALSE:
            case TokenType::HASH_SECTION:
            case TokenType::FOR:
            case TokenType::IF:
            case TokenType::LET:
            case TokenType::RETURN:
            case TokenType::SWITCH:
            case TokenType::USE:
            case TokenType::WHILE:
                if(check(TokenType::SWITCH) && is_type(1, TokenType::LEFT_PAREN) == false)
                {
                    // in the middle of a expression, and the cases aren't the start of something else
                    if(const auto end = find_end_of_cases())
                    {
                        current = *end;
                        continue;
                    }
                    break;
                }
                if(last_synchronize != current)
                {
                    last_synchronize = current;
                    return;
                }
                break;
            default:
                break;
            }
            advance();
        }
    }

    std::shared_ptr<const Documentation> next_documentation; // for the declaration that is after it
    bool has_unnamed_calls = false;
    std::optional<Offset> template_offset; // the first t-string
    std::vector<std::shared_ptr<EmbeddedFile>> embedded_files;
    std::size_t macro_calls = 0;
    std::size_t test_count = 0;
    std::set<std::string> test_names;
    MacroLevel macro_level = MacroLevel::none;

    // in the current function
    std::vector<StructDeclaration> local_structs;
    std::vector<TypedefDeclaration> local_typedefs;
    std::vector<EnumDeclaration> local_enums;
    std::vector<UnionDeclaration> local_unions;

    std::optional<std::size_t> last_synchronize; // where the last error recovery ended
};


}}


namespace cz
{


ParseResult
parse_module(const std::string& name, std::vector<Token> tokens, ErrorHandler* error_handler, std::vector<ReportedError> scan_errors)
{
    auto parser = Parser{std::move(tokens), error_handler, std::move(scan_errors)};
    auto module = parser.parse_module(name);
    return {parser.error_count, std::move(module)};
}


}
