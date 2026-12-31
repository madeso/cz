#include "cz/scanner.h"

#include <algorithm>
#include <cassert>
#include <charconv>
#include <optional>
#include <unordered_map>

#include <fmt/format.h>

#include "cz/errorhandler.h"


namespace cz { namespace
{


bool
is_num_char(char c)
{
    return '0' <= c && c <= '9';
}


bool
is_alpha_char(char c)
{
    const bool is_lower_case = 'a' <= c && c <= 'z';
    const bool is_upper_case = 'A' <= c && c <= 'Z';
    return is_lower_case || is_upper_case || c == '_';
}


bool
is_alphanum_char(char c)
{
    return is_alpha_char(c) || is_num_char(c);
}


TokenType
keyword_or_identifier(std::string_view str)
{
    static const std::unordered_map<std::string_view, TokenType> keywords =
    {
        {"alias", TokenType::ALIAS},
        {"break", TokenType::BREAK},
        {"case", TokenType::CASE},
        {"const", TokenType::CONST},
        {"continue", TokenType::CONTINUE},
        {"else", TokenType::ELSE},
        {"enum", TokenType::ENUM},
        {"export", TokenType::EXPORT},
        {"false", TokenType::FALSE},
        {"for", TokenType::FOR},
        {"from", TokenType::FROM},
        {"func", TokenType::FUNC},
        {"if", TokenType::IF},
        {"import", TokenType::IMPORT},
        {"let", TokenType::LET},
        {"mut", TokenType::MUT},
        {"null", TokenType::NULL_VALUE},
        {"proc", TokenType::PROC},
        {"return", TokenType::RETURN},
        {"static", TokenType::STATIC},
        {"struct", TokenType::STRUCT},
        {"switch", TokenType::SWITCH},
        {"trait", TokenType::TRAIT},
        {"interface", TokenType::INTERFACE},
        {"true", TokenType::TRUE},
        {"type", TokenType::TYPE},
        {"union", TokenType::UNION},
        {"use", TokenType::USE},
        {"var", TokenType::VAR},
        {"while", TokenType::WHILE},
        {"with", TokenType::WITH},
        {"#as", TokenType::HASH_AS},
        {"#assert", TokenType::HASH_ASSERT},
        {"#check", TokenType::HASH_CHECK},
        {"#check_false", TokenType::HASH_CHECK_FALSE},
        {"#generate", TokenType::HASH_GENERATE},
        {"#section", TokenType::HASH_SECTION},
        {"#test", TokenType::HASH_TEST},
        {"#attribute", TokenType::HASH_ATTRIBUTE},
        {"#auto", TokenType::HASH_AUTO},
        {"#base", TokenType::HASH_BASE},
        {"#fixed", TokenType::HASH_FIXED},
        {"#mod", TokenType::HASH_MOD},
        {"#overload", TokenType::HASH_OVERLOAD},
        {"#range", TokenType::HASH_RANGE},
        {"#all", TokenType::HASH_ALL},
        {"#array", TokenType::HASH_ARRAY},
        {"#bitset", TokenType::HASH_BITSET},
        {"#body", TokenType::HASH_BODY},
        {"#case", TokenType::HASH_CASE},
        {"#define", TokenType::HASH_DEFINE},
        {"#doc", TokenType::DOC_START},
        {"#embed", TokenType::HASH_EMBED},
        {"#emit", TokenType::HASH_EMIT},
        {"#many", TokenType::HASH_MANY},
        {"#dictionary", TokenType::HASH_DICTIONARY},
        {"#extend", TokenType::HASH_EXTEND},
        {"#imply_after", TokenType::HASH_IMPLY_AFTER},
        {"#imply_require", TokenType::HASH_IMPLY_REQUIRE},
        {"#imply_result", TokenType::HASH_IMPLY_RESULT},
        {"#imply_var", TokenType::HASH_IMPLY_VAR},
        {"#undefined", TokenType::HASH_UNDEFINED},
        {"#values", TokenType::HASH_VALUES}
    };

    const auto found = keywords.find(str);
    return found != keywords.end() ? found->second : TokenType::IDENTIFIER;
}


/// How a string starts and ends
struct Quote
{
    std::string_view text; // the same quote 1 or 3 times
    bool is_raw; // no escape sequences

    bool is_multiline() const { return text.size() == 3; }
};


/// The letters before a string
struct StringPrefix
{
    std::size_t size = 0;
    bool is_raw = false;
    bool is_format = false;
    bool is_template = false;
};


/// Returns nullopt if it isn't a string with a prefix. The r can be both before and after the f or t.
std::optional<StringPrefix>
find_string_prefix(std::string_view source)
{
    StringPrefix ret;
    for(const char c: source.substr(0, 3))
    {
        const auto is_first_format = ret.is_format == false && ret.is_template == false;
        if((c == '"' || c == '\'') && ret.size > 0) { return ret; }
        else if(c == 'r' && ret.is_raw == false) { ret.is_raw = true; }
        else if(c == 'f' && is_first_format) { ret.is_format = true; }
        else if(c == 't' && is_first_format) { ret.is_template = true; }
        else { return std::nullopt; }
        ret.size += 1;
    }
    return std::nullopt;
}


bool
is_documentation_tag(std::string_view name)
{
    return name == "#param" || name == "#return" || name == "#see" || name == "#example" || name == "#module";
}


struct Scanner
{
    std::shared_ptr<Source> file;
    std::string_view source;
    ErrorHandler* error_handler;

    std::size_t start = 0; // first character in lexeme being scanned
    std::size_t current = 0; // character currently being scanned

    ScanResult result; // output "variable"

    explicit Scanner(std::shared_ptr<Source> f, ErrorHandler* eh)
        : file(std::move(f))
        , source(file->source)
        , error_handler(eh)
    {
    }

    void
    scan_many_tokens()
    {
        while(is_at_end() == false)
        {
            // We are at the beginning of the next lexeme.
            start = current;
            scan_single_token();
        }

        start = current;
        add_token(TokenType::EOF);
    }

    void
    scan_single_token()
    {
        const char first_char = advance();
        switch(first_char)
        {
        // single character tokens
        case '(': add_token(TokenType::LEFT_PAREN);    break;
        case ')': add_token(TokenType::RIGHT_PAREN);   break;
        case '{': add_token(TokenType::LEFT_BRACE);    break;
        case '}': add_token(TokenType::RIGHT_BRACE);   break;
        case '[': add_token(TokenType::LEFT_BRACKET);  break;
        case ']': add_token(TokenType::RIGHT_BRACKET); break;
        case ',': add_token(TokenType::COMMA);         break;
        case '.':
            if(peek() == '.' && peek_next() == '.')
            {
                advance();
                advance();
                add_token(TokenType::ELLIPSIS);
            }
            else if(peek() == '/' && peek_next() != '/' && peek_next() != '*') // not a comment after a dot
            {
                advance();
                add_token(match('=') ? TokenType::DOT_SLASHEQ : TokenType::DOT_SLASH);
            }
            else
            {
                add_token(TokenType::DOT);
            }
            break;
        case ';': add_token(TokenType::SEMICOLON);     break;
        case ':': add_token(TokenType::COLON);         break;
        case '$': add_token(TokenType::DOLLAR);        break;
        case '?':
            if(match('.')) { add_token(TokenType::QUESTION_DOT); }
            else if(match('?')) { add_token(match('=') ? TokenType::QUESTION_QUESTION_EQUAL : TokenType::QUESTION_QUESTION); }
            else { add_token(TokenType::QUESTION); }
            break;

        // always a keyword, so new ones can be added without breaking existing code
        case '#':
            if(match('('))
            {
                add_token(TokenType::HASH_PAREN);
                break;
            }
            if(is_alpha_char(peek()) == false)
            {
                report_error("Expected a keyword after '#'");
                break;
            }
            scan_identifier_or_keyword();
            if(result.tokens.back().type == TokenType::DOC_START)
            {
                result.tokens.pop_back();
                scan_documentation();
            }
            else if(is_documentation_tag(get_lexeme()))
            {
                report_error(fmt::format("'{}' can only be used in a #doc", get_lexeme()));
            }
            else if(result.tokens.back().type == TokenType::IDENTIFIER)
            {
                // keep the identifier, to not get more errors about something missing
                report_error(fmt::format("Unknown keyword '{}', names starting with # are reserved for keywords", get_lexeme()));
            }
            break;

        // the @ is a part of the name
        case '@':
            if(is_alpha_char(peek()) == false)
            {
                report_error("Expected the name of a macro after '@'");
                break;
            }
            while(is_alphanum_char(peek()))
            {
                advance();
            }
            add_token(TokenType::MACRO);
            break;

        // 1 or 2 character tokens
        case '!': add_token(match('=') ? TokenType::BANG_EQUAL : TokenType::BANG);       break;
        case '=': add_token(match('=') ? TokenType::EQUAL_EQUAL : match('>') ? TokenType::ARROW : TokenType::EQUAL); break;
        case '<': add_token(match('=') ? TokenType::LESS_EQUAL : match('<') ? TokenType::SHIFT_LEFT : TokenType::LESS); break;
        case '>': add_token(match('=') ? TokenType::GREATER_EQUAL : TokenType::GREATER); break;
        case '+': add_token(match('=') ? TokenType::PLUSEQ : TokenType::PLUS);           break;
        case '-': add_token(match('=') ? TokenType::MINUSEQ : TokenType::MINUS);         break;
        case '*': add_token(match('=') ? TokenType::STAREQ : TokenType::STAR);           break;
        case '%': add_token(match('=') ? TokenType::PERCENTEQ : TokenType::PERCENT);     break;

        case '^': add_token(match('=') ? TokenType::CARETEQ : TokenType::CARET);         break;
        case '~': add_token(TokenType::TILDE);                                           break;
        case '&': add_token(match('&') ? TokenType::AND : match('=') ? TokenType::AMPERSANDEQ : TokenType::AMPERSAND); break;
        case '|':
            if(match('|')) { add_token(TokenType::OR); }
            else if(match('>')) { add_token(TokenType::PIPE); }
            else { add_token(match('=') ? TokenType::BAREQ : TokenType::BAR); }
            break;

        // division or comment?
        case '/':
            if(match('/')) { eat_line(); }
            else if(match('*')) { eat_block_comment(); }
            else if(match('=')) { add_token(TokenType::SLASHEQ); }
            else { add_token(TokenType::SLASH); }
            break;

        // Ignore whitespace.
        case ' ': case '\r': case '\t': case '\n':
            break;

        // string literal
        case '"': case '\'':
            scan_string(scan_quote(false));
            break;

        default:
            if(is_num_char(first_char))
            {
                scan_number();
            }
            else if(const auto prefix = find_string_prefix(source.substr(start)))
            {
                current = start + prefix->size + 1;
                const auto quote = scan_quote(prefix->is_raw);
                if(prefix->is_format || prefix->is_template) { scan_format(prefix->is_template, quote); }
                else { scan_string(quote); }
            }
            else if(is_alpha_char(first_char))
            {
                scan_identifier_or_keyword();
            }
            else
            {
                // report a run of unknown characters once, since non-ascii characters are many bytes
                while(is_at_end() == false && static_cast<unsigned char>(peek()) >= 0x80)
                {
                    advance();
                }
                report_error("Unexpected character");
            }
            break;
        }
    }

    void
    scan_identifier_or_keyword()
    {
        while(is_alphanum_char(peek()))
        {
            advance();
        }

        add_token(keyword_or_identifier(get_lexeme()));
    }

    void
    scan_number()
    {
        while(is_num_char(peek()))
        {
            advance();
        }

        const bool is_float = peek() == '.' && is_num_char(peek_next());
        if(is_float)
        {
            // Consume the "."
            advance();

            while(is_num_char(peek()))
            {
                advance();
            }
        }

        if(is_float)
        {
            add_number<double>(TokenType::NUMBER_FLOAT);
        }
        else
        {
            add_number<u64>(TokenType::NUMBER_INT);
        }
    }

    template<typename T>
    void
    add_number(TokenType type)
    {
        const auto lexeme = get_lexeme();
        T value = {};
        const auto parsed = std::from_chars(lexeme.data(), lexeme.data() + lexeme.size(), value);
        if(parsed.ec != std::errc{})
        {
            report_error("Number is too large");
        }
        add_token(type, value);
    }

    /// The first character is already consumed. Returns what ends the string: the same quote, or 3 of them if it can have several lines.
    Quote
    scan_quote(bool is_raw)
    {
        const auto quote_start = current - 1;
        const auto quote = source[quote_start];
        if(peek() == quote && peek_next() == quote)
        {
            current += 2;
        }
        return {source.substr(quote_start, current - quote_start), is_raw};
    }

    bool
    is_at_quote(const Quote& quote) const
    {
        return source.substr(current).starts_with(quote.text);
    }

    bool
    match_quote(const Quote& quote)
    {
        if(is_at_quote(quote) == false)
        {
            return false;
        }
        current += quote.text.size();
        return true;
    }

    bool
    is_at_end_of_line_or_file(const Quote& quote) const
    {
        return is_at_end() || (quote.is_multiline() == false && peek() == '\n');
    }

    void
    report_unterminated(std::size_t string_start, const Quote& quote)
    {
        if(quote.is_multiline() == false)
        {
            report_error(Offset{file, string_start, current}, "Unterminated string");
            return;
        }
        const auto quote_end = source.find(quote.text, string_start) + quote.text.size();
        report_error(Offset{file, string_start, quote_end}, fmt::format("Unterminated string, there is no {} that ends it", quote.text));
    }

    void
    scan_string(const Quote& quote)
    {
        std::string value;

        while(match_quote(quote) == false)
        {
            if(is_at_end_of_line_or_file(quote))
            {
                report_unterminated(start, quote);
                return;
            }
            scan_character(&value, quote);
        }

        add_token(TokenType::STRING, std::move(value));
    }

    /// A single character in a string, or a escape sequence
    void
    scan_character(std::string* value, const Quote& quote)
    {
        const auto char_start = current;
        const auto c = advance();
        if(quote.is_multiline())
        {
            // a new line is the same in all files
            if(c == '\r' && peek() == '\n')
            {
                return;
            }
            // a \ last on the line joins it with the next
            if(quote.is_raw == false && c == '\\' && (peek() == '\n' || (peek() == '\r' && peek_next() == '\n')))
            {
                match('\r');
                match('\n');
                return;
            }
        }
        if(quote.is_raw)
        {
            // the string can't end after a \, but it is still a part of it
            *value += c;
            if(c == '\\' && (peek() == '\\' || peek() == quote.text[0]))
            {
                *value += advance();
            }
            return;
        }
        if(c != '\\' || is_at_end() || peek() == '\n')
        {
            *value += c;
            return;
        }

        const auto escaped = advance();
        switch(escaped)
        {
        case 'n': *value += '\n'; break;
        case 'r': *value += '\r'; break;
        case 't': *value += '\t'; break;
        case '0': *value += '\0'; break;
        case '\\': case '"': case '\'': *value += escaped; break;
        default:
            report_error(Offset{file, char_start, current}, "Unknown escape sequence");
            break;
        }
    }

    // --------------------------------------------------------------------------------------------
    // f-strings and t-strings

    /// The tokens are always complete, even if there is a error. Then the ones that are missing are empty.
    void
    scan_format(bool is_template, const Quote& quote)
    {
        const auto string_start = start;
        add_token(TokenType::FORMAT_START, is_template);

        while(true)
        {
            scan_format_text(quote, false);
            start = current;
            if(match_quote(quote))
            {
                break;
            }
            if(peek() != '{')
            {
                report_unterminated(string_start, quote);
                break;
            }
            if(scan_format_value(quote) == false)
            {
                start = current;
                add_token(TokenType::FORMAT_TEXT, std::string{});
                match_quote(quote);
                break;
            }
        }
        add_token(TokenType::FORMAT_END);
    }

    /// Is this the end of the string, and not a string in the value? For a single quote it is if it's the last on the line.
    bool
    is_end_of_format(const Quote& quote) const
    {
        if(is_at_end_of_line_or_file(quote))
        {
            return true;
        }
        if(quote.is_multiline())
        {
            return is_at_quote(quote);
        }
        const auto line = source.substr(current, source.find('\n', current) - current);
        return is_at_quote(quote) && line.find(quote.text, 1) == std::string_view::npos;
    }

    /// Ends at a value, the end of the string or the end of the format after a :
    void
    scan_format_text(const Quote& quote, bool is_after_colon)
    {
        start = current;
        std::string text;
        while(is_at_end_of_line_or_file(quote) == false && is_at_quote(quote) == false)
        {
            const auto c = peek();
            if(is_after_colon && (c == '{' || c == '}')) { break; }
            if(c == '{' || c == '}')
            {
                const auto is_escaped = peek_next() == c;
                if(is_escaped == false && c == '{') { break; }
                if(is_escaped == false) { report_error(Offset{file, current, current + 1}, "Write }} to get a } in the string"); }
                else { advance(); }
            }
            scan_character(&text, quote);
        }
        add_token(TokenType::FORMAT_TEXT, std::move(text));
    }

    /// `{value}` or `{value:format}`. Returns false if the end is missing, that is already reported.
    bool
    scan_format_value(const Quote& quote)
    {
        const auto value_start = current;
        const auto old_errors = result.errors;
        const auto fail = [&]()
        {
            if(result.errors == old_errors)
            {
                report_error(Offset{file, value_start, value_start + 1}, "There is no } for this {, write {{ to get a { in the string");
            }
            start = current;
            add_token(TokenType::FORMAT_VALUE_END);
            return false;
        };

        start = current;
        advance();
        add_token(TokenType::FORMAT_VALUE);

        std::vector<TokenType> open;
        while(true)
        {
            while(peek() == ' ' || peek() == '\t' || peek() == '\r' || (quote.is_multiline() && peek() == '\n')) { advance(); }
            start = current;
            if(is_end_of_format(quote)) { return fail(); }
            if(peek() == ':' && open.empty()) { break; }
            if(peek() == '}' && std::find(open.begin(), open.end(), TokenType::LEFT_BRACE) == open.end()) { break; }

            const auto token_count = result.tokens.size();
            scan_single_token();
            if(result.tokens.size() == token_count) { continue; }
            switch(const auto type = result.tokens.back().type; type)
            {
            case TokenType::LEFT_PAREN: case TokenType::LEFT_BRACE: case TokenType::LEFT_BRACKET: case TokenType::HASH_PAREN:
                open.emplace_back(type);
                break;
            case TokenType::RIGHT_PAREN: case TokenType::RIGHT_BRACE: case TokenType::RIGHT_BRACKET:
                if(open.empty() == false) { open.pop_back(); }
                break;
            default:
                break;
            }
        }

        if(match(':'))
        {
            add_token(TokenType::FORMAT_COLON);
            while(true)
            {
                scan_format_text(quote, true);
                if(peek() == '}') { break; }
                if(peek() != '{') { return fail(); }
                if(scan_format_value(quote) == false)
                {
                    start = current;
                    add_token(TokenType::FORMAT_TEXT, std::string{});
                    return fail();
                }
            }
        }

        start = current;
        advance();
        add_token(TokenType::FORMAT_VALUE_END);
        return true;
    }

    // --------------------------------------------------------------------------------------------
    // documentation

    /// The part after #doc. The tokens are always complete, even if there is a error.
    void
    scan_documentation()
    {
        const auto doc_start = start;
        const auto name_end = current;
        eat_space(true);
        constexpr std::string_view module_tag = "#module";
        const auto is_module = source.substr(current).starts_with(module_tag);
        if(is_module)
        {
            current += module_tag.size();
            eat_space(true);
        }

        start = doc_start;
        if(match('{') == false)
        {
            current = is_module ? current : name_end;
            report_error(fmt::format("Expected '{{' after {}", is_module ? module_tag : "#doc"));
            add_token(TokenType::DOC_START, is_module);
            start = current;
            add_token(TokenType::DOC_TEXT, std::string{});
            add_token(TokenType::DOC_END);
            return;
        }
        const auto brace = current - 1;
        add_token(TokenType::DOC_START, is_module);

        auto is_at_line_start = true;
        while(true)
        {
            scan_documentation_text(is_at_line_start);
            start = current;
            if(is_at_end())
            {
                report_missing_brace(brace);
                break;
            }
            if(match('}'))
            {
                break;
            }
            is_at_line_start = scan_documentation_tag();
        }
        add_token(TokenType::DOC_END);
    }

    void
    report_missing_brace(std::size_t brace)
    {
        report_error(Offset{file, brace, brace + 1}, "There is no } for this {, write \\{ or \\} if there only is one of them in the text");
    }

    void
    eat_space(bool include_lines)
    {
        while(peek() == ' ' || peek() == '\t' || peek() == '\r' || (include_lines && peek() == '\n'))
        {
            advance();
        }
    }

    /// Ends at the last }, a tag or the end of the file
    void
    scan_documentation_text(bool is_at_line_start)
    {
        start = current;
        std::string text;
        std::size_t braces = 0;
        auto is_code_block = false;
        while(is_at_end() == false)
        {
            const auto c = peek();
            if(is_at_line_start && source.substr(current).starts_with("```"))
            {
                is_code_block = is_code_block == false;
            }
            if(is_at_line_start && is_code_block == false && braces == 0 && c == '#' && is_alpha_char(peek_next())) { break; }
            if(c == '}' && braces == 0) { break; }
            if(c == '\\' && (peek_next() == '{' || peek_next() == '}'))
            {
                advance();
                text += advance();
                is_at_line_start = false;
                continue;
            }
            if(c == '{') { braces += 1; }
            if(c == '}') { braces -= 1; }
            is_at_line_start = c == '\n' || (is_at_line_start && (c == ' ' || c == '\t' || c == '\r'));
            text += advance();
        }
        add_token(TokenType::DOC_TEXT, remove_indentation(text));
    }

    /// Returns true if there can be another tag on the same line
    bool
    scan_documentation_tag()
    {
        start = current;
        advance();
        while(is_alphanum_char(peek())) { advance(); }
        const auto tag = get_lexeme();
        if(tag == "#return")
        {
            add_token(TokenType::DOC_RETURN);
        }
        else if(tag == "#param" || tag == "#see")
        {
            const auto is_param = tag == "#param";
            const auto tag_end = current;
            eat_space(false);
            const auto name_start = current;
            eat_documented_name(is_param == false);
            const auto name = std::string{source.substr(name_start, current - name_start)};
            if(name.empty())
            {
                current = tag_end;
                report_error(is_param ? "Expected the name of a parameter after #param" : "Expected a name or a link after #see");
            }
            else
            {
                start = name_start;
            }
            add_token(is_param ? TokenType::DOC_PARAM : TokenType::DOC_SEE, name);
        }
        else if(tag == "#example")
        {
            scan_example();
            return true;
        }
        else
        {
            report_error(fmt::format("Unknown tag '{}' in #doc, write \\{} if it is a part of the text", tag, tag));
        }
        return false;
    }

    /// A `name`, `Type.name`, `@macro` or a link
    void
    eat_documented_name(bool can_be_link)
    {
        const auto rest = source.substr(current);
        const auto word = rest.substr(0, rest.find_first_of(" \t\r\n{}"));
        if(can_be_link && word.find("://") != std::string_view::npos)
        {
            current += word.size();
            return;
        }
        if(can_be_link) { match('@'); }
        while(is_alphanum_char(peek()) || (can_be_link && peek() == '.' && is_alpha_char(peek_next())))
        {
            advance();
        }
    }

    /// The part after #example, ends after the }
    void
    scan_example()
    {
        const auto example_start = start;
        const auto tag_end = current;
        const auto title_end = std::min(source.find_first_of("{\n", current), source.size());
        const auto title = remove_indentation(source.substr(current, title_end - current));
        current = title_end;
        eat_space(true);
        if(match('{') == false)
        {
            current = tag_end;
            report_error("Expected a optional title and then '{' after #example");
            add_token(TokenType::DOC_EXAMPLE, title);
            start = current;
            add_token(TokenType::DOC_EXAMPLE_END);
            return;
        }
        const auto brace = current - 1;
        start = example_start;
        add_token(TokenType::DOC_EXAMPLE, title);

        std::size_t braces = 0;
        while(true)
        {
            eat_space(true);
            start = current;
            if(is_at_end())
            {
                report_missing_brace(brace);
                break;
            }
            if(braces == 0 && match('}'))
            {
                break;
            }
            const auto token_count = result.tokens.size();
            scan_single_token();
            if(result.tokens.size() == token_count) { continue; }
            if(result.tokens.back().type == TokenType::LEFT_BRACE) { braces += 1; }
            if(result.tokens.back().type == TokenType::RIGHT_BRACE) { braces -= 1; }
        }
        add_token(TokenType::DOC_EXAMPLE_END);
    }

    void
    eat_line()
    {
        while(is_at_end() == false && peek() != '\n')
        {
            advance();
        }
    }

    void
    eat_block_comment()
    {
        while(is_at_end() == false)
        {
            if(advance() == '*' && match('/'))
            {
                return;
            }
        }

        report_error(Offset{file, start, start + 2}, "Unterminated comment");
    }

    // --------------------------------------------------------------------------------------------
    // util functions

    std::string_view
    get_lexeme() const
    {
        return source.substr(start, current - start);
    }

    void
    add_token(TokenType type, Literal literal = {})
    {
        result.tokens.emplace_back(Token{type, get_lexeme(), std::move(literal), Offset{file, start, current}});
    }

    void
    report_error(const std::string& message)
    {
        report_error(Offset{file, start, current}, message);
    }

    void
    report_error(const Offset& where, const std::string& message)
    {
        result.errors += 1;
        result.error_list.emplace_back(ReportedError{where, message});
        error_handler->on_error(where, message);
    }

    /// only consume if the character is what we are looking for
    bool
    match(char expected)
    {
        if(is_at_end() || source[current] != expected)
        {
            return false;
        }

        current += 1;
        return true;
    }

    /// one character look-ahead
    char
    peek() const
    {
        return is_at_end() ? '\0' : source[current];
    }

    /// two character look-ahead
    char
    peek_next() const
    {
        return current + 1 >= source.length() ? '\0' : source[current + 1];
    }

    /// have all characters been consumed?
    bool
    is_at_end() const
    {
        return current >= source.length();
    }

    /// consume character and return it
    char
    advance()
    {
        assert(is_at_end() == false);
        const auto r = source[current];
        current += 1;
        return r;
    }
};


}}


namespace cz
{


bool
is_keyword(std::string_view name)
{
    return keyword_or_identifier(name) != TokenType::IDENTIFIER;
}


std::string
remove_indentation(std::string_view text)
{
    constexpr std::string_view space = " \t\r";
    std::vector<std::string_view> lines;
    auto shared = std::string_view::npos;
    for(std::size_t start = 0; start <= text.size();)
    {
        const auto end = std::min(text.find('\n', start), text.size());
        auto line = text.substr(start, end - start);
        line = line.substr(0, line.find_last_not_of(space) + 1);
        const auto indentation = line.find_first_not_of(space);
        if(lines.empty()) { line = line.substr(std::min(indentation, line.size())); }
        else if(indentation != std::string_view::npos) { shared = std::min(shared, indentation); }
        lines.emplace_back(line);
        start = end + 1;
    }

    std::string ret;
    std::size_t empty_lines = 0;
    for(std::size_t index = 0; index < lines.size(); index += 1)
    {
        const auto line = index == 0 ? lines[index] : lines[index].substr(std::min(shared, lines[index].size()));
        if(line.empty())
        {
            empty_lines += 1;
            continue;
        }
        if(ret.empty() == false) { ret += std::string(empty_lines + 1, '\n'); }
        empty_lines = 0;
        ret += line;
    }
    return ret;
}


ScanResult
scan_tokens(std::shared_ptr<Source> source, ErrorHandler* error_handler)
{
    auto scanner = Scanner{std::move(source), error_handler};
    scanner.scan_many_tokens();
    return std::move(scanner.result);
}


}
