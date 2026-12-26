#include "cz/scanner.h"

#include <algorithm>
#include <cassert>
#include <charconv>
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
        {"true", TokenType::TRUE},
        {"type", TokenType::TYPE},
        {"union", TokenType::UNION},
        {"use", TokenType::USE},
        {"var", TokenType::VAR},
        {"while", TokenType::WHILE},
        {"with", TokenType::WITH},
        {"#as", TokenType::HASH_AS},
        {"#auto", TokenType::HASH_AUTO},
        {"#base", TokenType::HASH_BASE},
        {"#array", TokenType::HASH_ARRAY},
        {"#body", TokenType::HASH_BODY},
        {"#define", TokenType::HASH_DEFINE},
        {"#emit", TokenType::HASH_EMIT},
        {"#many", TokenType::HASH_MANY},
        {"#dictionary", TokenType::HASH_DICTIONARY},
        {"#extend", TokenType::HASH_EXTEND},
        {"#imply_after", TokenType::HASH_IMPLY_AFTER},
        {"#imply_require", TokenType::HASH_IMPLY_REQUIRE},
        {"#imply_result", TokenType::HASH_IMPLY_RESULT},
        {"#imply_var", TokenType::HASH_IMPLY_VAR}
    };

    const auto found = keywords.find(str);
    return found != keywords.end() ? found->second : TokenType::IDENTIFIER;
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
            else
            {
                add_token(TokenType::DOT);
            }
            break;
        case ';': add_token(TokenType::SEMICOLON);     break;
        case ':': add_token(TokenType::COLON);         break;
        case '$': add_token(TokenType::DOLLAR);        break;
        case '?': add_token(TokenType::QUESTION);      break;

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
            if(result.tokens.back().type == TokenType::IDENTIFIER)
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
        case '<': add_token(match('=') ? TokenType::LESS_EQUAL : TokenType::LESS);       break;
        case '>': add_token(match('=') ? TokenType::GREATER_EQUAL : TokenType::GREATER); break;
        case '+': add_token(match('=') ? TokenType::PLUSEQ : TokenType::PLUS);           break;
        case '-': add_token(match('=') ? TokenType::MINUSEQ : TokenType::MINUS);         break;
        case '*': add_token(match('=') ? TokenType::STAREQ : TokenType::STAR);           break;
        case '%': add_token(match('=') ? TokenType::PERCENTEQ : TokenType::PERCENT);     break;

        case '&': add_token(match('&') ? TokenType::AND : TokenType::AMPERSAND);         break;

        // always 2 characters
        case '|':
            if(match('|')) { add_token(TokenType::OR); }
            else if(match('>')) { add_token(TokenType::PIPE); }
            else { report_error("Expected '||' or '|>'"); }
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
            scan_string(first_char);
            break;

        default:
            if(is_num_char(first_char))
            {
                scan_number();
            }
            else if((first_char == 'f' || first_char == 't') && (peek() == '"' || peek() == '\''))
            {
                scan_format(first_char == 't');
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

    void
    scan_string(char end_char)
    {
        std::string value;

        while(true)
        {
            if(is_at_end() || peek() == '\n')
            {
                report_error("Unterminated string");
                return;
            }

            if(match(end_char))
            {
                break;
            }
            scan_character(&value);
        }

        add_token(TokenType::STRING, std::move(value));
    }

    /// A single character in a string, or a escape sequence
    void
    scan_character(std::string* value)
    {
        const auto char_start = current;
        const auto c = advance();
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
    scan_format(bool is_template)
    {
        const auto string_start = start;
        const auto end_char = advance();
        add_token(TokenType::FORMAT_START, is_template);

        while(true)
        {
            scan_format_text(end_char, false);
            start = current;
            if(match(end_char))
            {
                break;
            }
            if(peek() != '{')
            {
                report_error(Offset{file, string_start, current}, "Unterminated string");
                break;
            }
            if(scan_format_value(end_char) == false)
            {
                start = current;
                add_token(TokenType::FORMAT_TEXT, std::string{});
                match(end_char);
                break;
            }
        }
        add_token(TokenType::FORMAT_END);
    }

    /// Is this the last quote on the line? Then it is the end of the string and not a string in the value.
    bool
    is_last_on_line(char quote) const
    {
        const auto line = source.substr(current, source.find('\n', current) - current);
        return peek() == quote && line.find(quote, 1) == std::string_view::npos;
    }

    /// Ends at a value, the end of the string or the end of the format after a :
    void
    scan_format_text(char end_char, bool is_after_colon)
    {
        start = current;
        std::string text;
        while(is_at_end() == false && peek() != '\n' && peek() != end_char)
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
            scan_character(&text);
        }
        add_token(TokenType::FORMAT_TEXT, std::move(text));
    }

    /// `{value}` or `{value:format}`. Returns false if the end is missing, that is already reported.
    bool
    scan_format_value(char end_char)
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
            while(peek() == ' ' || peek() == '\t' || peek() == '\r') { advance(); }
            start = current;
            if(is_at_end() || peek() == '\n' || is_last_on_line(end_char)) { return fail(); }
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
                scan_format_text(end_char, true);
                if(peek() == '}') { break; }
                if(peek() != '{') { return fail(); }
                if(scan_format_value(end_char) == false)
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


ScanResult
scan_tokens(std::shared_ptr<Source> source, ErrorHandler* error_handler)
{
    auto scanner = Scanner{std::move(source), error_handler};
    scanner.scan_many_tokens();
    return std::move(scanner.result);
}


}
