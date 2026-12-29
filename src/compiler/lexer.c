#include "compiler/lexer.h"

#include <stdlib.h>

void beize_token_init(beize_token* token) {
    if (token == NULL) {
        return;
    }
    token->type = BEIZE_TOKEN_EOF;
    token->span.start.offset = 0;
    token->span.start.line = 1;
    token->span.start.column = 1;
    token->span.end.offset = 0;
    token->span.end.line = 1;
    token->span.end.column = 1;
    token->number = 0.0;
    beize_string_init(&token->string);
    token->error = NULL;
}

void beize_token_free(beize_token* token) {
    if (token == NULL) {
        return;
    }
    if (token->type == BEIZE_TOKEN_STRING) {
        beize_string_free(&token->string);
    }
    beize_token_init(token);
}

void beize_lexer_init(beize_lexer* lexer, const uint8_t* source, size_t length) {
    lexer->source = source;
    lexer->length = length;
    lexer->offset = 0;
    lexer->line = 1;
    lexer->column = 1;
}

static beize_cursor lexer_cursor(const beize_lexer* lexer) {
    beize_cursor cursor;
    cursor.offset = lexer->offset;
    cursor.line = lexer->line;
    cursor.column = lexer->column;
    return cursor;
}

static int lexer_peek(const beize_lexer* lexer, size_t ahead) {
    if (lexer == NULL || lexer->source == NULL) {
        return -1;
    }
    if (lexer->offset >= lexer->length) {
        return -1;
    }
    if (ahead >= lexer->length - lexer->offset) {
        return -1;
    }
    return (int)lexer->source[lexer->offset + ahead];
}

static uint8_t lexer_advance(beize_lexer* lexer) {
    if (lexer->offset >= lexer->length) {
        return 0;
    }
    uint8_t byte = lexer->source[lexer->offset];
    lexer->offset++;
    if (byte == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    return byte;
}

static bool is_digit(int c) {
    return c >= '0' && c <= '9';
}

static bool is_alpha(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_ident_start(int c) {
    return is_alpha(c) || c == '_';
}

static bool is_ident_continue(int c) {
    return is_alpha(c) || is_digit(c) || c == '_';
}

static bool is_hex_digit(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int hex_value(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return c - 'A' + 10;
}

static beize_token lexer_make_token(beize_lexer* lexer, beize_token_type type, beize_cursor start) {
    beize_token token;
    beize_token_init(&token);
    token.type = type;
    token.span.start = start;
    token.span.end = lexer_cursor(lexer);
    return token;
}

static beize_token lexer_make_illegal(beize_lexer* lexer, beize_cursor start, const char* message) {
    beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_ILLEGAL, start);
    token.error = message;
    return token;
}

static void lexer_skip_whitespace_and_comments(beize_lexer* lexer) {
    for (;;) {
        int c = lexer_peek(lexer, 0);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f') {
            lexer_advance(lexer);
            continue;
        }
        if (c == '#') {
            for (;;) {
                int comment_byte = lexer_peek(lexer, 0);
                if (comment_byte == -1 || comment_byte == '\n') {
                    break;
                }
                lexer_advance(lexer);
            }
            continue;
        }
        break;
    }
}

static bool lexer_slice_equals(const beize_lexer* lexer, size_t start, size_t end, const char* text, size_t text_length) {
    if (end - start != text_length) {
        return false;
    }
    for (size_t i = 0; i < text_length; i++) {
        if (lexer->source[start + i] != (uint8_t)text[i]) {
            return false;
        }
    }
    return true;
}

static beize_token lexer_scan_identifier(beize_lexer* lexer, beize_cursor start) {
    while (is_ident_continue(lexer_peek(lexer, 0))) {
        lexer_advance(lexer);
    }
    size_t start_offset = start.offset;
    size_t end_offset = lexer->offset;
    if (lexer_slice_equals(lexer, start_offset, end_offset, "true", 4)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_TRUE, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "false", 5)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_FALSE, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "null", 4)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_NULL, start);
    }
    if (lexer_slice_equals(lexer, start_offset, end_offset, "print", 5)) {
        return lexer_make_token(lexer, BEIZE_TOKEN_PRINT, start);
    }
    return lexer_make_illegal(lexer, start, "unknown identifier");
}

static void lexer_consume_number_tail(beize_lexer* lexer) {
    for (;;) {
        int c = lexer_peek(lexer, 0);
        if (c == -1) {
            break;
        }
        if (!is_ident_continue(c) && c != '.') {
            break;
        }
        lexer_advance(lexer);
    }
}

static beize_token lexer_scan_number(beize_lexer* lexer, beize_cursor start) {
    if (lexer_peek(lexer, 0) == '0' && (lexer_peek(lexer, 1) == 'x' || lexer_peek(lexer, 1) == 'X')) {
        lexer_advance(lexer);
        lexer_advance(lexer);
        bool has_digit = false;
        double value = 0.0;
        while (is_hex_digit(lexer_peek(lexer, 0))) {
            has_digit = true;
            value = value * 16.0 + (double)hex_value(lexer_peek(lexer, 0));
            lexer_advance(lexer);
        }
        if (!has_digit) {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid hexadecimal literal");
        }
        int next = lexer_peek(lexer, 0);
        if (is_ident_continue(next) || next == '.') {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid hexadecimal literal");
        }
        beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
        token.number = value;
        return token;
    }

    double integer_value = 0.0;
    while (is_digit(lexer_peek(lexer, 0))) {
        int digit = lexer_peek(lexer, 0) - '0';
        integer_value = integer_value * 10.0 + (double)digit;
        lexer_advance(lexer);
    }

    bool is_decimal = false;
    if (lexer_peek(lexer, 0) == '.') {
        is_decimal = true;
        lexer_advance(lexer);
        if (!is_digit(lexer_peek(lexer, 0))) {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid number literal");
        }
        while (is_digit(lexer_peek(lexer, 0))) {
            lexer_advance(lexer);
        }
    }

    int exponent = lexer_peek(lexer, 0);
    if (exponent == 'e' || exponent == 'E') {
        is_decimal = true;
        lexer_advance(lexer);
        if (lexer_peek(lexer, 0) == '+' || lexer_peek(lexer, 0) == '-') {
            lexer_advance(lexer);
        }
        if (!is_digit(lexer_peek(lexer, 0))) {
            lexer_consume_number_tail(lexer);
            return lexer_make_illegal(lexer, start, "invalid exponent in number");
        }
        while (is_digit(lexer_peek(lexer, 0))) {
            lexer_advance(lexer);
        }
    }

    int next = lexer_peek(lexer, 0);
    if (is_ident_continue(next) || next == '.') {
        lexer_consume_number_tail(lexer);
        return lexer_make_illegal(lexer, start, "invalid number literal");
    }

    double value = integer_value;
    if (is_decimal) {
        char scratch[128];
        size_t length = lexer->offset - start.offset;
        if (length >= sizeof(scratch)) {
            return lexer_make_illegal(lexer, start, "number literal too long");
        }
        for (size_t i = 0; i < length; i++) {
            scratch[i] = (char)lexer->source[start.offset + i];
        }
        scratch[length] = '\0';
        char* end = NULL;
        value = strtod(scratch, &end);
        if (end != scratch + length) {
            return lexer_make_illegal(lexer, start, "invalid number literal");
        }
    }

    beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_NUMBER, start);
    token.number = value;
    return token;
}

static beize_token lexer_string_error(beize_lexer* lexer, beize_cursor start, beize_string_builder* builder, const char* message) {
    beize_string_builder_free(builder);
    return lexer_make_illegal(lexer, start, message);
}

static beize_token lexer_scan_string(beize_lexer* lexer, beize_cursor start, uint8_t quote, bool raw) {
    beize_string_builder builder;
    beize_string_builder_init(&builder);

    for (;;) {
        int c = lexer_peek(lexer, 0);
        if (c == -1) {
            return lexer_string_error(lexer, start, &builder, raw ? "unterminated raw string literal" : "unterminated string literal");
        }
        if (c == (int)quote) {
            lexer_advance(lexer);
            beize_token token = lexer_make_token(lexer, BEIZE_TOKEN_STRING, start);
            if (beize_string_builder_finish(&builder, &token.string) != 0) {
                beize_string_builder_free(&builder);
                token.type = BEIZE_TOKEN_ILLEGAL;
                token.error = "out of memory";
                return token;
            }
            return token;
        }
        if (raw) {
            lexer_advance(lexer);
            if (beize_string_builder_append_byte(&builder, (uint8_t)c) != 0) {
                return lexer_string_error(lexer, start, &builder, "out of memory");
            }
            continue;
        }
        if (c != '\\') {
            lexer_advance(lexer);
            if (beize_string_builder_append_byte(&builder, (uint8_t)c) != 0) {
                return lexer_string_error(lexer, start, &builder, "out of memory");
            }
            continue;
        }

        lexer_advance(lexer);
        int escape = lexer_peek(lexer, 0);
        if (escape == -1) {
            return lexer_string_error(lexer, start, &builder, "unterminated string literal");
        }
        switch (escape) {
            case '\\':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\\') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '\'':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\'') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '"':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '"') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '`':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '`') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 't':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\t') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'r':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\r') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'n':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\n') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'f':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\f') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'b':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\b') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'v':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, '\v') != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case '0':
                lexer_advance(lexer);
                if (beize_string_builder_append_byte(&builder, 0x00) != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            case 'x': {
                lexer_advance(lexer);
                int high = lexer_peek(lexer, 0);
                int low = lexer_peek(lexer, 1);
                if (!is_hex_digit(high) || !is_hex_digit(low)) {
                    return lexer_string_error(lexer, start, &builder, "invalid \\x escape sequence");
                }
                lexer_advance(lexer);
                lexer_advance(lexer);
                uint8_t byte = (uint8_t)((hex_value(high) << 4) | hex_value(low));
                if (beize_string_builder_append_byte(&builder, byte) != 0) {
                    return lexer_string_error(lexer, start, &builder, "out of memory");
                }
                break;
            }
            case 'u': {
                lexer_advance(lexer);
                int h0 = lexer_peek(lexer, 0);
                int h1 = lexer_peek(lexer, 1);
                int h2 = lexer_peek(lexer, 2);
                int h3 = lexer_peek(lexer, 3);
                if (!is_hex_digit(h0) || !is_hex_digit(h1) || !is_hex_digit(h2) || !is_hex_digit(h3)) {
                    return lexer_string_error(lexer, start, &builder, "invalid \\u escape sequence");
                }
                uint32_t code_point = ((uint32_t)hex_value(h0) << 12) | ((uint32_t)hex_value(h1) << 8) | ((uint32_t)hex_value(h2) << 4) | (uint32_t)hex_value(h3);
                lexer_advance(lexer);
                lexer_advance(lexer);
                lexer_advance(lexer);
                lexer_advance(lexer);
                if (code_point >= 0xD800 && code_point <= 0xDFFF) {
                    return lexer_string_error(lexer, start, &builder, "invalid unicode escape sequence");
                }
                if (code_point <= 0x7F) {
                    if (beize_string_builder_append_byte(&builder, (uint8_t)code_point) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                } else if (code_point <= 0x7FF) {
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0xC0 | (code_point >> 6))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0x80 | (code_point & 0x3F))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                } else {
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0xE0 | (code_point >> 12))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0x80 | ((code_point >> 6) & 0x3F))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                    if (beize_string_builder_append_byte(&builder, (uint8_t)(0x80 | (code_point & 0x3F))) != 0) {
                        return lexer_string_error(lexer, start, &builder, "out of memory");
                    }
                }
                break;
            }
            default:
                return lexer_string_error(lexer, start, &builder, "unknown escape sequence");
        }
    }
}

beize_token beize_lexer_next_token(beize_lexer* lexer) {
    lexer_skip_whitespace_and_comments(lexer);
    beize_cursor start = lexer_cursor(lexer);
    int c = lexer_peek(lexer, 0);
    if (c == -1) {
        return lexer_make_token(lexer, BEIZE_TOKEN_EOF, start);
    }
    if (is_digit(c)) {
        return lexer_scan_number(lexer, start);
    }
    if (is_ident_start(c)) {
        if (c == 'r') {
            int next = lexer_peek(lexer, 1);
            if (next == '\'' || next == '"' || next == '`') {
                lexer_advance(lexer);
                uint8_t quote = lexer_advance(lexer);
                return lexer_scan_string(lexer, start, quote, true);
            }
        }
        return lexer_scan_identifier(lexer, start);
    }
    switch (c) {
        case '\'':
        case '"':
        case '`': {
            uint8_t quote = lexer_advance(lexer);
            return lexer_scan_string(lexer, start, quote, false);
        }
        case '(':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_LEFT_PAREN, start);
        case ')':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_RIGHT_PAREN, start);
        case ';':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_SEMICOLON, start);
        case '+':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_PLUS, start);
        case '-':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_MINUS, start);
        case '*':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_STAR, start);
        case '/':
            lexer_advance(lexer);
            return lexer_make_token(lexer, BEIZE_TOKEN_SLASH, start);
        case '!':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_BANG_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_BANG, start);
        case '=':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_EQUAL_EQUAL, start);
            }
            return lexer_make_illegal(lexer, start, "unexpected character");
        case '<':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_LESS_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_LESS, start);
        case '>':
            lexer_advance(lexer);
            if (lexer_peek(lexer, 0) == '=') {
                lexer_advance(lexer);
                return lexer_make_token(lexer, BEIZE_TOKEN_GREATER_EQUAL, start);
            }
            return lexer_make_token(lexer, BEIZE_TOKEN_GREATER, start);
        default:
            lexer_advance(lexer);
            return lexer_make_illegal(lexer, start, "unexpected character");
    }
}
