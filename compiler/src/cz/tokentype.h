#pragma once

#ifdef EOF
#undef EOF
#endif

#include <cassert>
#include <string_view>


namespace cz
{
    enum class TokenType
    {
        // Single-character tokens.
        LEFT_PAREN, RIGHT_PAREN,
        LEFT_BRACE, RIGHT_BRACE,
        LEFT_BRACKET, RIGHT_BRACKET,
        COMMA, DOT, ELLIPSIS, SEMICOLON, COLON, DOLLAR, QUESTION, QUESTION_DOT, QUESTION_QUESTION, QUESTION_QUESTION_EQUAL,
        HASH_ALL, HASH_ARRAY, HASH_AS, HASH_ASSERT, HASH_ATTRIBUTE, HASH_AUTO, HASH_BASE, HASH_BITSET, HASH_BODY, HASH_CASE, HASH_CHECK, HASH_CHECK_FALSE, HASH_DEFINE, HASH_DICTIONARY, HASH_EMBED, HASH_EMIT, HASH_EXTEND, HASH_FIXED, HASH_GENERATE, HASH_IMPLY_AFTER, HASH_IMPLY_REQUIRE, HASH_IMPLY_RESULT, HASH_IMPLY_VAR, HASH_MANY, HASH_MOD, HASH_OVERLOAD, HASH_PAREN, HASH_RANGE, HASH_SECTION, HASH_TEST, HASH_UNDEFINED, HASH_VALUES,

        // One or two character tokens.
        BANG, BANG_EQUAL,
        EQUAL, EQUAL_EQUAL,
        GREATER, GREATER_EQUAL,
        LESS, LESS_EQUAL,

        PLUS, PLUSEQ,
        MINUS, MINUSEQ,
        AMPERSAND, AMPERSANDEQ, STAR, STAREQ,
        SLASH, SLASHEQ, // `/`, always a float
        DOT_SLASH, DOT_SLASHEQ, // `./`, only for ints
        PERCENT, PERCENTEQ,
        BAR, BAREQ, CARET, CARETEQ, TILDE, SHIFT_LEFT,

        AND, OR, PIPE, ARROW,

        // Literals.
        IDENTIFIER, MACRO, STRING, NUMBER_INT, NUMBER_FLOAT,

        // The parts of `f"text {value:format} text"`. There is always a text (that could be empty) before each value and the end.
        FORMAT_START, FORMAT_TEXT, FORMAT_VALUE, FORMAT_COLON, FORMAT_VALUE_END, FORMAT_END,

        // The parts of `#doc { text #param name text #example title { code } }`. There is a text (that could be empty) after the start and
        // each tag, and the regular tokens for the code are between a example and the end of it.
        DOC_START, DOC_TEXT, DOC_PARAM, DOC_RETURN, DOC_SEE, DOC_EXAMPLE, DOC_EXAMPLE_END, DOC_END,

        // Keywords.
        ALIAS, BREAK, CASE, CONST, CONTINUE, ELSE, ENUM, EXPORT, FALSE, FOR, FROM, FUNC, IF, IMPORT, LET, MUT, NULL_VALUE, PROC,
        RETURN, INTERFACE, STATIC, STRUCT, SWITCH, TRAIT, TRUE, TYPE, UNION, USE, VAR, WHILE, WITH,

        EOF
    };

    /// How the token is written in the source, or a description if that varies.
    constexpr std::string_view
    tokentype_to_string(TokenType tt)
    {
        switch(tt)
        {
        case TokenType::LEFT_PAREN:     return "(";
        case TokenType::RIGHT_PAREN:    return ")";
        case TokenType::LEFT_BRACE:     return "{";
        case TokenType::RIGHT_BRACE:    return "}";
        case TokenType::LEFT_BRACKET:   return "[";
        case TokenType::RIGHT_BRACKET:  return "]";
        case TokenType::COMMA:          return ",";
        case TokenType::DOT:            return ".";
        case TokenType::ELLIPSIS:       return "...";
        case TokenType::SEMICOLON:      return ";";
        case TokenType::COLON:          return ":";
        case TokenType::DOLLAR:         return "$";
        case TokenType::QUESTION:       return "?";
        case TokenType::QUESTION_DOT:   return "?.";
        case TokenType::QUESTION_QUESTION: return "??";
        case TokenType::QUESTION_QUESTION_EQUAL: return "??=";
        case TokenType::HASH_AS:        return "#as";
        case TokenType::HASH_ASSERT:    return "#assert";
        case TokenType::HASH_CHECK:     return "#check";
        case TokenType::HASH_CHECK_FALSE: return "#check_false";
        case TokenType::HASH_GENERATE:  return "#generate";
        case TokenType::HASH_SECTION:   return "#section";
        case TokenType::HASH_TEST:      return "#test";
        case TokenType::HASH_ATTRIBUTE: return "#attribute";
        case TokenType::HASH_AUTO:      return "#auto";
        case TokenType::HASH_BASE:      return "#base";
        case TokenType::HASH_BITSET:    return "#bitset";
        case TokenType::HASH_BODY:      return "#body";
        case TokenType::HASH_CASE:      return "#case";
        case TokenType::HASH_DEFINE:    return "#define";
        case TokenType::HASH_EMBED:     return "#embed";
        case TokenType::HASH_EMIT:      return "#emit";
        case TokenType::HASH_MANY:      return "#many";
        case TokenType::HASH_PAREN:     return "#(";
        case TokenType::HASH_ALL:       return "#all";
        case TokenType::HASH_ARRAY:     return "#array";
        case TokenType::HASH_DICTIONARY:return "#dictionary";
        case TokenType::HASH_EXTEND:    return "#extend";
        case TokenType::HASH_FIXED:     return "#fixed";
        case TokenType::HASH_MOD:       return "#mod";
        case TokenType::HASH_OVERLOAD:  return "#overload";
        case TokenType::HASH_RANGE:     return "#range";
        case TokenType::HASH_IMPLY_AFTER: return "#imply_after";
        case TokenType::HASH_IMPLY_REQUIRE: return "#imply_require";
        case TokenType::HASH_IMPLY_RESULT: return "#imply_result";
        case TokenType::HASH_IMPLY_VAR: return "#imply_var";
        case TokenType::HASH_UNDEFINED: return "#undefined";
        case TokenType::HASH_VALUES:    return "#values";
        case TokenType::BANG:           return "!";
        case TokenType::BANG_EQUAL:     return "!=";
        case TokenType::EQUAL:          return "=";
        case TokenType::EQUAL_EQUAL:    return "==";
        case TokenType::GREATER:        return ">";
        case TokenType::GREATER_EQUAL:  return ">=";
        case TokenType::LESS:           return "<";
        case TokenType::LESS_EQUAL:     return "<=";
        case TokenType::PLUS:           return "+";
        case TokenType::PLUSEQ:         return "+=";
        case TokenType::MINUS:          return "-";
        case TokenType::MINUSEQ:        return "-=";
        case TokenType::AMPERSAND:      return "&";
        case TokenType::AMPERSANDEQ:    return "&=";
        case TokenType::BAR:            return "|";
        case TokenType::BAREQ:          return "|=";
        case TokenType::CARET:          return "^";
        case TokenType::CARETEQ:        return "^=";
        case TokenType::TILDE:          return "~";
        case TokenType::SHIFT_LEFT:     return "<<";
        case TokenType::STAR:           return "*";
        case TokenType::STAREQ:         return "*=";
        case TokenType::SLASH:          return "/";
        case TokenType::SLASHEQ:        return "/=";
        case TokenType::DOT_SLASH:      return "./";
        case TokenType::DOT_SLASHEQ:    return "./=";
        case TokenType::PERCENT:        return "%";
        case TokenType::PERCENTEQ:      return "%=";
        case TokenType::AND:            return "&&";
        case TokenType::OR:             return "||";
        case TokenType::PIPE:           return "|>";
        case TokenType::ARROW:          return "=>";
        case TokenType::IDENTIFIER:     return "identifier";
        case TokenType::MACRO:          return "macro";
        case TokenType::STRING:         return "string";
        case TokenType::FORMAT_START:   return "start of format";
        case TokenType::FORMAT_TEXT:    return "format text";
        case TokenType::FORMAT_VALUE:   return "format {";
        case TokenType::FORMAT_COLON:   return "format :";
        case TokenType::FORMAT_VALUE_END: return "format }";
        case TokenType::FORMAT_END:     return "end of format";
        case TokenType::DOC_START:      return "#doc";
        case TokenType::DOC_TEXT:       return "doc text";
        case TokenType::DOC_PARAM:      return "#param";
        case TokenType::DOC_RETURN:     return "#return";
        case TokenType::DOC_SEE:        return "#see";
        case TokenType::DOC_EXAMPLE:    return "#example";
        case TokenType::DOC_EXAMPLE_END: return "end of example";
        case TokenType::DOC_END:        return "end of doc";
        case TokenType::NUMBER_INT:     return "int number";
        case TokenType::NUMBER_FLOAT:   return "float number";
        case TokenType::ALIAS:          return "alias";
        case TokenType::BREAK:          return "break";
        case TokenType::CASE:           return "case";
        case TokenType::CONST:          return "const";
        case TokenType::CONTINUE:       return "continue";
        case TokenType::ELSE:           return "else";
        case TokenType::ENUM:           return "enum";
        case TokenType::EXPORT:         return "export";
        case TokenType::FALSE:          return "false";
        case TokenType::FOR:            return "for";
        case TokenType::FROM:           return "from";
        case TokenType::FUNC:           return "func";
        case TokenType::IF:             return "if";
        case TokenType::IMPORT:         return "import";
        case TokenType::LET:            return "let";
        case TokenType::MUT:            return "mut";
        case TokenType::NULL_VALUE:     return "null";
        case TokenType::PROC:           return "proc";
        case TokenType::RETURN:         return "return";
        case TokenType::STATIC:         return "static";
        case TokenType::STRUCT:         return "struct";
        case TokenType::SWITCH:         return "switch";
        case TokenType::INTERFACE:      return "interface";
        case TokenType::TRAIT:          return "trait";
        case TokenType::TRUE:           return "true";
        case TokenType::TYPE:           return "type";
        case TokenType::UNION:          return "union";
        case TokenType::USE:            return "use";
        case TokenType::VAR:            return "var";
        case TokenType::WHILE:          return "while";
        case TokenType::WITH:           return "with";
        case TokenType::EOF:            return "end of file";
        default:                        assert(false); return "???";
        }
    }
}
