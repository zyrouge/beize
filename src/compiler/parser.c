#include "compiler/parser.h"

#include "common/op_code.h"
#include "compiler/lexer.h"

typedef enum {
    BEIZE_PREC_NONE,
    BEIZE_PREC_EQUALITY,
    BEIZE_PREC_COMPARISON,
    BEIZE_PREC_SUM,
    BEIZE_PREC_FACTOR,
    BEIZE_PREC_UNARY,
    BEIZE_PREC_PRIMARY,
} beize_precedence;

typedef struct {
    beize_lexer lexer;
    beize_token current;
    beize_chunk* chunk;
    beize_constant_array* constants;
    beize_compile_error* error;
    bool had_error;
    size_t expression_depth;
} beize_parser;

static void parser_error(beize_parser* parser, const char* message) {
    if (parser->had_error) {
        return;
    }
    parser->had_error = true;
    if (parser->error != NULL) {
        parser->error->line = parser->current.span.start.line;
        parser->error->column = parser->current.span.start.column;
        parser->error->message = message;
    }
}

static void parser_error_current(beize_parser* parser, const char* fallback) {
    const char* message = fallback;
    if (parser->current.type == BEIZE_TOKEN_ILLEGAL && parser->current.error != NULL) {
        message = parser->current.error;
    }
    parser_error(parser, message);
}

static bool parser_check(const beize_parser* parser, beize_token_type type) {
    return parser->current.type == type;
}

static void parser_advance(beize_parser* parser) {
    beize_token_free(&parser->current);
    parser->current = beize_lexer_next_token(&parser->lexer);
}

static bool parser_match(beize_parser* parser, beize_token_type type) {
    if (!parser_check(parser, type)) {
        return false;
    }
    parser_advance(parser);
    return true;
}

static bool parser_emit_byte(beize_parser* parser, uint8_t byte, size_t line) {
    if (beize_chunk_append(parser->chunk, byte, (int)line) != 0) {
        parser_error(parser, "out of memory");
        return false;
    }
    return true;
}

static bool parser_emit_opcode(beize_parser* parser, beize_op_code op_code, size_t line) {
    return parser_emit_byte(parser, (uint8_t)op_code, line);
}

static bool parser_emit_constant_index(beize_parser* parser, int index, size_t line) {
    if (index < 0 || index > 255) {
        parser_error(parser, "too many constants");
        return false;
    }
    if (!parser_emit_opcode(parser, BEIZE_OP_CONSTANT, line)) {
        return false;
    }
    return parser_emit_byte(parser, (uint8_t)index, line);
}

static bool parser_emit_constant_number(beize_parser* parser, double number, size_t line) {
    if (parser->constants->count >= 256) {
        parser_error(parser, "too many constants");
        return false;
    }
    int index = -1;
    if (beize_constant_array_add_number(parser->constants, number, &index) != 0) {
        parser_error(parser, "out of memory");
        return false;
    }
    return parser_emit_constant_index(parser, index, line);
}

static bool parser_emit_constant_string(beize_parser* parser, const beize_string* string, size_t line) {
    int index = -1;
    if (beize_constant_array_find_string(parser->constants, string->bytes, string->length, &index) != 0) {
        if (parser->constants->count >= 256) {
            parser_error(parser, "too many constants");
            return false;
        }
        if (beize_constant_array_add_string(parser->constants, string->bytes, string->length, &index) != 0) {
            parser_error(parser, "out of memory");
            return false;
        }
    }
    return parser_emit_constant_index(parser, index, line);
}

static bool parser_parse_expression(beize_parser* parser, beize_precedence min_precedence);

static beize_precedence parser_infix_precedence(const beize_parser* parser) {
    switch (parser->current.type) {
        case BEIZE_TOKEN_EQUAL_EQUAL:
        case BEIZE_TOKEN_BANG_EQUAL:
            return BEIZE_PREC_EQUALITY;
        case BEIZE_TOKEN_LESS:
        case BEIZE_TOKEN_LESS_EQUAL:
        case BEIZE_TOKEN_GREATER:
        case BEIZE_TOKEN_GREATER_EQUAL:
            return BEIZE_PREC_COMPARISON;
        case BEIZE_TOKEN_PLUS:
        case BEIZE_TOKEN_MINUS:
            return BEIZE_PREC_SUM;
        case BEIZE_TOKEN_STAR:
        case BEIZE_TOKEN_SLASH:
            return BEIZE_PREC_FACTOR;
        default:
            return BEIZE_PREC_NONE;
    }
}

static bool parser_parse_prefix(beize_parser* parser) {
    beize_token_type type = parser->current.type;
    size_t line = parser->current.span.start.line;
    switch (type) {
        case BEIZE_TOKEN_NUMBER: {
            double number = parser->current.number;
            if (!parser_emit_constant_number(parser, number, line)) {
                return false;
            }
            parser_advance(parser);
            return true;
        }
        case BEIZE_TOKEN_STRING: {
            if (!parser_emit_constant_string(parser, &parser->current.string, line)) {
                return false;
            }
            parser_advance(parser);
            return true;
        }
        case BEIZE_TOKEN_TRUE: {
            if (!parser_emit_opcode(parser, BEIZE_OP_TRUE, line)) {
                return false;
            }
            parser_advance(parser);
            return true;
        }
        case BEIZE_TOKEN_FALSE: {
            if (!parser_emit_opcode(parser, BEIZE_OP_FALSE, line)) {
                return false;
            }
            parser_advance(parser);
            return true;
        }
        case BEIZE_TOKEN_NULL: {
            if (!parser_emit_opcode(parser, BEIZE_OP_NULL, line)) {
                return false;
            }
            parser_advance(parser);
            return true;
        }
        case BEIZE_TOKEN_MINUS: {
            parser_advance(parser);
            if (!parser_parse_expression(parser, BEIZE_PREC_UNARY)) {
                return false;
            }
            return parser_emit_opcode(parser, BEIZE_OP_NEGATE, line);
        }
        case BEIZE_TOKEN_PLUS: {
            parser_advance(parser);
            return parser_parse_expression(parser, BEIZE_PREC_UNARY);
        }
        case BEIZE_TOKEN_BANG: {
            parser_advance(parser);
            if (!parser_parse_expression(parser, BEIZE_PREC_UNARY)) {
                return false;
            }
            return parser_emit_opcode(parser, BEIZE_OP_NOT, line);
        }
        case BEIZE_TOKEN_LEFT_PAREN: {
            parser_advance(parser);
            if (!parser_parse_expression(parser, BEIZE_PREC_NONE)) {
                return false;
            }
            if (!parser_check(parser, BEIZE_TOKEN_RIGHT_PAREN)) {
                parser_error_current(parser, "expected ')' after expression");
                return false;
            }
            parser_advance(parser);
            return true;
        }
        default:
            parser_error_current(parser, "expected expression");
            return false;
    }
}

static bool parser_parse_infix(beize_parser* parser, beize_precedence precedence) {
    beize_token_type operator_type = parser->current.type;
    size_t line = parser->current.span.start.line;
    parser_advance(parser);
    beize_precedence right_precedence = (beize_precedence)(precedence + 1);
    if (!parser_parse_expression(parser, right_precedence)) {
        return false;
    }
    switch (operator_type) {
        case BEIZE_TOKEN_PLUS:
            return parser_emit_opcode(parser, BEIZE_OP_ADD, line);
        case BEIZE_TOKEN_MINUS:
            return parser_emit_opcode(parser, BEIZE_OP_SUBTRACT, line);
        case BEIZE_TOKEN_STAR:
            return parser_emit_opcode(parser, BEIZE_OP_MULTIPLY, line);
        case BEIZE_TOKEN_SLASH:
            return parser_emit_opcode(parser, BEIZE_OP_DIVIDE, line);
        case BEIZE_TOKEN_EQUAL_EQUAL:
            return parser_emit_opcode(parser, BEIZE_OP_EQUAL, line);
        case BEIZE_TOKEN_BANG_EQUAL:
            if (!parser_emit_opcode(parser, BEIZE_OP_EQUAL, line)) {
                return false;
            }
            return parser_emit_opcode(parser, BEIZE_OP_NOT, line);
        case BEIZE_TOKEN_LESS:
            return parser_emit_opcode(parser, BEIZE_OP_LESS, line);
        case BEIZE_TOKEN_LESS_EQUAL:
            if (!parser_emit_opcode(parser, BEIZE_OP_GREATER, line)) {
                return false;
            }
            return parser_emit_opcode(parser, BEIZE_OP_NOT, line);
        case BEIZE_TOKEN_GREATER:
            return parser_emit_opcode(parser, BEIZE_OP_GREATER, line);
        case BEIZE_TOKEN_GREATER_EQUAL:
            if (!parser_emit_opcode(parser, BEIZE_OP_LESS, line)) {
                return false;
            }
            return parser_emit_opcode(parser, BEIZE_OP_NOT, line);
        default:
            parser_error_current(parser, "unexpected operator");
            return false;
    }
}

static bool parser_parse_expression_inner(beize_parser* parser, beize_precedence min_precedence) {
    if (!parser_parse_prefix(parser)) {
        return false;
    }
    for (;;) {
        if (parser->had_error) {
            return false;
        }
        beize_precedence next_precedence = parser_infix_precedence(parser);
        if (next_precedence == BEIZE_PREC_NONE || next_precedence < min_precedence) {
            break;
        }
        if (!parser_parse_infix(parser, next_precedence)) {
            return false;
        }
    }
    return true;
}

static bool parser_parse_expression(beize_parser* parser, beize_precedence min_precedence) {
    if (parser->expression_depth >= BEIZE_MAX_EXPRESSION_DEPTH) {
        parser_error_current(parser, "expression nesting too deep");
        return false;
    }
    parser->expression_depth++;
    bool result = parser_parse_expression_inner(parser, min_precedence);
    parser->expression_depth--;
    return result;
}

static bool parser_parse_statement(beize_parser* parser) {
    if (parser_check(parser, BEIZE_TOKEN_PRINT)) {
        size_t line = parser->current.span.start.line;
        parser_advance(parser);
        if (!parser_check(parser, BEIZE_TOKEN_LEFT_PAREN)) {
            parser_error_current(parser, "expected '(' after 'print'");
            return false;
        }
        parser_advance(parser);
        if (!parser_parse_expression(parser, BEIZE_PREC_NONE)) {
            return false;
        }
        if (!parser_check(parser, BEIZE_TOKEN_RIGHT_PAREN)) {
            parser_error_current(parser, "expected ')' after expression");
            return false;
        }
        parser_advance(parser);
        if (!parser_check(parser, BEIZE_TOKEN_SEMICOLON)) {
            parser_error_current(parser, "expected ';' after print statement");
            return false;
        }
        parser_advance(parser);
        return parser_emit_opcode(parser, BEIZE_OP_PRINT, line);
    }
    size_t line = parser->current.span.start.line;
    if (!parser_parse_expression(parser, BEIZE_PREC_NONE)) {
        return false;
    }
    if (!parser_check(parser, BEIZE_TOKEN_SEMICOLON)) {
        parser_error_current(parser, "expected ';' after expression");
        return false;
    }
    parser_advance(parser);
    return parser_emit_opcode(parser, BEIZE_OP_POP, line);
}

static void parser_synchronize(beize_parser* parser) {
    while (!parser_check(parser, BEIZE_TOKEN_EOF)) {
        if (parser_match(parser, BEIZE_TOKEN_SEMICOLON)) {
            return;
        }
        parser_advance(parser);
    }
}

bool beize_compile(const uint8_t* source, size_t length, beize_chunk* chunk, beize_constant_array* constants, beize_compile_error* error) {
    if (error != NULL) {
        error->line = 1;
        error->column = 1;
        error->message = NULL;
    }
    if (chunk == NULL || constants == NULL || (source == NULL && length > 0)) {
        if (chunk != NULL) {
            beize_chunk_free(chunk);
        }
        if (constants != NULL) {
            beize_constant_array_free(constants);
        }
        if (error != NULL) {
            error->message = "invalid compiler arguments";
        }
        return false;
    }

    beize_chunk new_chunk;
    beize_chunk_init(&new_chunk);
    beize_constant_array new_constants;
    beize_constant_array_init(&new_constants);

    beize_parser parser;
    parser.chunk = &new_chunk;
    parser.constants = &new_constants;
    parser.error = error;
    parser.had_error = false;
    parser.expression_depth = 0;
    beize_lexer_init(&parser.lexer, source, length);
    beize_token_init(&parser.current);
    parser.current = beize_lexer_next_token(&parser.lexer);

    while (!parser_check(&parser, BEIZE_TOKEN_EOF)) {
        if (!parser_parse_statement(&parser)) {
            parser_synchronize(&parser);
        }
    }

    bool succeeded = !parser.had_error;
    if (succeeded) {
        size_t return_line = parser.current.span.start.line;
        if (!parser_emit_opcode(&parser, BEIZE_OP_RETURN, return_line)) {
            succeeded = false;
        }
    }
    beize_token_free(&parser.current);

    if (succeeded) {
        beize_chunk_free(chunk);
        beize_constant_array_free(constants);
        *chunk = new_chunk;
        *constants = new_constants;
        return true;
    }

    beize_chunk_free(&new_chunk);
    beize_constant_array_free(&new_constants);
    beize_chunk_free(chunk);
    beize_constant_array_free(constants);
    return false;
}
