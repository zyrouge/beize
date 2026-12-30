#include "compiler/parser.h"

#include <limits.h>
#include <stdlib.h>

#include "common/op_code.h"
#include "compiler/lexer.h"

/* Keep recursive parser frames small and stable on constrained stacks under -O2. */
#if defined(__GNUC__) || defined(__clang__)
#define BEIZE_PARSER_NOINLINE __attribute__((noinline))
#else
#define BEIZE_PARSER_NOINLINE
#endif

typedef enum {
    BEIZE_PREC_NONE,
    BEIZE_PREC_ASSIGNMENT,
    BEIZE_PREC_EQUALITY,
    BEIZE_PREC_COMPARISON,
    BEIZE_PREC_SUM,
    BEIZE_PREC_FACTOR,
    BEIZE_PREC_UNARY,
    BEIZE_PREC_PRIMARY,
} beize_precedence;

typedef struct {
    const uint8_t* name;
    size_t length;
    int slot;
} beize_local;

typedef struct {
    beize_lexer lexer;
    beize_token current;
    beize_chunk* chunk;
    beize_constant_array* constants;
    beize_compile_error* error;
    bool had_error;
    size_t expression_depth;
    size_t statement_depth;
    size_t nesting_depth;
    beize_local* locals;
    int local_count;
    int* scope_starts;
    int scope_count;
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

static BEIZE_PARSER_NOINLINE void parser_advance(beize_parser* parser) {
    beize_token_free(&parser->current);
    parser->current = beize_lexer_next_token(&parser->lexer);
}

static BEIZE_PARSER_NOINLINE bool parser_next_is(beize_parser* parser, beize_token_type type) {
    beize_lexer lookahead = parser->lexer;
    beize_token next = beize_lexer_next_token(&lookahead);
    bool matches = next.type == type;
    beize_token_free(&next);
    return matches;
}

static bool parser_emit_byte(beize_parser* parser, uint8_t byte, size_t line) {
    if (parser->chunk->count == INT_MAX) {
        parser_error(parser, "bytecode too large");
        return false;
    }
    if (line > (size_t)INT_MAX) {
        parser_error(parser, "line number too large");
        return false;
    }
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

static bool parser_emit_local(beize_parser* parser, beize_op_code op_code, int slot, size_t line) {
    if (slot < 0 || slot >= BEIZE_MAX_LOCALS) {
        parser_error(parser, "too many locals");
        return false;
    }
    if (!parser_emit_opcode(parser, op_code, line)) {
        return false;
    }
    return parser_emit_byte(parser, (uint8_t)slot, line);
}

static int parser_emit_jump_placeholder(beize_parser* parser, beize_op_code op_code, size_t line) {
    if (!parser_emit_opcode(parser, op_code, line)) {
        return -1;
    }
    int operand_index = parser->chunk->count;
    if (!parser_emit_byte(parser, 0, line) || !parser_emit_byte(parser, 0, line)) {
        return -1;
    }
    return operand_index;
}

static bool parser_patch_forward_jump(beize_parser* parser, int operand_index, int target) {
    int after_operand = operand_index + 2;
    if (target < after_operand) {
        parser_error(parser, "invalid jump target");
        return false;
    }
    int offset = target - after_operand;
    if (offset > 65535) {
        parser_error(parser, "jump offset too large");
        return false;
    }
    parser->chunk->codes[operand_index] = (uint8_t)(((unsigned int)offset >> 8) & 0xFFu);
    parser->chunk->codes[operand_index + 1] = (uint8_t)((unsigned int)offset & 0xFFu);
    return true;
}

static bool parser_emit_loop(beize_parser* parser, int target, size_t line) {
    if (parser->chunk->count > INT_MAX - 3) {
        parser_error(parser, "bytecode too large");
        return false;
    }
    int after_operand = parser->chunk->count + 3;
    if (target < 0 || target >= after_operand) {
        parser_error(parser, "invalid loop target");
        return false;
    }
    int distance = after_operand - target;
    if (distance > 65535) {
        parser_error(parser, "loop offset too large");
        return false;
    }
    if (!parser_emit_opcode(parser, BEIZE_OP_LOOP, line)) {
        return false;
    }
    if (!parser_emit_byte(parser, (uint8_t)(((unsigned int)distance >> 8) & 0xFFu), line)) {
        return false;
    }
    return parser_emit_byte(parser, (uint8_t)((unsigned int)distance & 0xFFu), line);
}

static bool parser_names_equal(const uint8_t* left, size_t left_length, const uint8_t* right, size_t right_length) {
    if (left_length != right_length) {
        return false;
    }
    for (size_t i = 0; i < left_length; i++) {
        if (left[i] != right[i]) {
            return false;
        }
    }
    return true;
}

static const uint8_t* parser_token_name_bytes(const beize_parser* parser, size_t* out_length) {
    size_t start = parser->current.span.start.offset;
    size_t end = parser->current.span.end.offset;
    *out_length = end >= start ? end - start : 0;
    return parser->lexer.source + start;
}

static int parser_find_local(const beize_parser* parser, const uint8_t* name, size_t length) {
    for (int i = parser->local_count - 1; i >= 0; i--) {
        if (parser_names_equal(parser->locals[i].name, parser->locals[i].length, name, length)) {
            return parser->locals[i].slot;
        }
    }
    return -1;
}

static bool parser_same_scope_has_local(const beize_parser* parser, const uint8_t* name, size_t length) {
    int scope_start = parser->scope_count > 0 ? parser->scope_starts[parser->scope_count - 1] : 0;
    for (int i = parser->local_count - 1; i >= scope_start; i--) {
        if (parser_names_equal(parser->locals[i].name, parser->locals[i].length, name, length)) {
            return true;
        }
    }
    return false;
}

static bool parser_begin_scope(beize_parser* parser) {
    if (parser->scope_count >= BEIZE_MAX_STATEMENT_DEPTH + 2) {
        parser_error_current(parser, "statement nesting too deep");
        return false;
    }
    parser->scope_starts[parser->scope_count] = parser->local_count;
    parser->scope_count++;
    return true;
}

static bool parser_end_scope(beize_parser* parser, size_t line) {
    if (parser->scope_count <= 1) {
        parser_error(parser, "internal scope error");
        return false;
    }
    parser->scope_count--;
    int scope_start = parser->scope_starts[parser->scope_count];
    int pop_count = parser->local_count - scope_start;
    for (int i = 0; i < pop_count; i++) {
        if (!parser_emit_opcode(parser, BEIZE_OP_POP, line)) {
            return false;
        }
    }
    parser->local_count = scope_start;
    return true;
}

static bool parser_parse_expression(beize_parser* parser, beize_precedence min_precedence);
static bool parser_parse_statement(beize_parser* parser, bool allow_declaration);

static beize_precedence parser_infix_precedence(const beize_parser* parser) {
    switch (parser->current.type) {
        case BEIZE_TOKEN_EQUAL:
            return BEIZE_PREC_ASSIGNMENT;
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

static BEIZE_PARSER_NOINLINE bool parser_parse_prefix(beize_parser* parser) {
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
        case BEIZE_TOKEN_IDENTIFIER: {
            size_t name_length = 0;
            const uint8_t* name = parser_token_name_bytes(parser, &name_length);
            int slot = parser_find_local(parser, name, name_length);
            if (slot < 0) {
                parser_error_current(parser, "undefined variable");
                return false;
            }
            parser_advance(parser);
            return parser_emit_local(parser, BEIZE_OP_GET_LOCAL, slot, line);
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

static BEIZE_PARSER_NOINLINE bool parser_parse_infix(beize_parser* parser, beize_precedence precedence) {
    beize_token_type operator_type = parser->current.type;
    size_t line = parser->current.span.start.line;
    if (operator_type == BEIZE_TOKEN_EQUAL) {
        parser_error_current(parser, "invalid assignment target");
        return false;
    }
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

static BEIZE_PARSER_NOINLINE bool parser_parse_expression(beize_parser* parser, beize_precedence min_precedence) {
    if (parser->expression_depth >= BEIZE_MAX_EXPRESSION_DEPTH) {
        parser_error_current(parser, "expression nesting too deep");
        return false;
    }
    if (parser->nesting_depth >= BEIZE_MAX_COMBINED_DEPTH) {
        parser_error_current(parser, "nesting too deep");
        return false;
    }
    parser->expression_depth++;
    parser->nesting_depth++;
    bool result = false;
    if (min_precedence <= BEIZE_PREC_ASSIGNMENT && parser_check(parser, BEIZE_TOKEN_IDENTIFIER) && parser_next_is(parser, BEIZE_TOKEN_EQUAL)) {
        size_t line = parser->current.span.start.line;
        size_t name_length = 0;
        const uint8_t* name = parser_token_name_bytes(parser, &name_length);
        int slot = parser_find_local(parser, name, name_length);
        if (slot < 0) {
            parser_error_current(parser, "undefined variable");
            goto finish;
        }
        parser_advance(parser);
        parser_advance(parser);
        if (!parser_parse_expression(parser, BEIZE_PREC_ASSIGNMENT)) {
            goto finish;
        }
        result = parser_emit_local(parser, BEIZE_OP_SET_LOCAL, slot, line);
        goto finish;
    }
    if (!parser_parse_prefix(parser)) {
        goto finish;
    }
    for (;;) {
        if (parser->had_error) {
            goto finish;
        }
        beize_precedence next_precedence = parser_infix_precedence(parser);
        if (next_precedence == BEIZE_PREC_NONE || next_precedence < min_precedence) {
            break;
        }
        if (!parser_parse_infix(parser, next_precedence)) {
            goto finish;
        }
    }
    result = true;
finish:
    parser->expression_depth--;
    parser->nesting_depth--;
    return result;
}

static BEIZE_PARSER_NOINLINE bool parser_parse_if(beize_parser* parser) {
    size_t line = parser->current.span.start.line;
    parser_advance(parser);
    if (!parser_check(parser, BEIZE_TOKEN_LEFT_PAREN)) {
        parser_error_current(parser, "expected '(' after 'if'");
        return false;
    }
    parser_advance(parser);
    if (!parser_parse_expression(parser, BEIZE_PREC_NONE)) {
        return false;
    }
    if (!parser_check(parser, BEIZE_TOKEN_RIGHT_PAREN)) {
        parser_error_current(parser, "expected ')' after if condition");
        return false;
    }
    parser_advance(parser);
    int jif_operand = parser_emit_jump_placeholder(parser, BEIZE_OP_JUMP_IF_FALSE, line);
    if (jif_operand < 0) {
        return false;
    }
    if (!parser_emit_opcode(parser, BEIZE_OP_POP, line)) {
        return false;
    }
    if (!parser_parse_statement(parser, false)) {
        return false;
    }
    int jump_operand = parser_emit_jump_placeholder(parser, BEIZE_OP_JUMP, line);
    if (jump_operand < 0) {
        return false;
    }
    int false_label = parser->chunk->count;
    if (!parser_patch_forward_jump(parser, jif_operand, false_label)) {
        return false;
    }
    if (!parser_emit_opcode(parser, BEIZE_OP_POP, line)) {
        return false;
    }
    if (parser_check(parser, BEIZE_TOKEN_ELSE)) {
        parser_advance(parser);
        if (!parser_parse_statement(parser, false)) {
            return false;
        }
    }
    int end_label = parser->chunk->count;
    return parser_patch_forward_jump(parser, jump_operand, end_label);
}

static BEIZE_PARSER_NOINLINE bool parser_parse_while(beize_parser* parser) {
    size_t line = parser->current.span.start.line;
    parser_advance(parser);
    if (!parser_check(parser, BEIZE_TOKEN_LEFT_PAREN)) {
        parser_error_current(parser, "expected '(' after 'while'");
        return false;
    }
    parser_advance(parser);
    int loop_start = parser->chunk->count;
    if (!parser_parse_expression(parser, BEIZE_PREC_NONE)) {
        return false;
    }
    if (!parser_check(parser, BEIZE_TOKEN_RIGHT_PAREN)) {
        parser_error_current(parser, "expected ')' after while condition");
        return false;
    }
    parser_advance(parser);
    int jif_operand = parser_emit_jump_placeholder(parser, BEIZE_OP_JUMP_IF_FALSE, line);
    if (jif_operand < 0) {
        return false;
    }
    if (!parser_emit_opcode(parser, BEIZE_OP_POP, line)) {
        return false;
    }
    if (!parser_parse_statement(parser, false)) {
        return false;
    }
    if (!parser_emit_loop(parser, loop_start, line)) {
        return false;
    }
    int exit_label = parser->chunk->count;
    if (!parser_patch_forward_jump(parser, jif_operand, exit_label)) {
        return false;
    }
    return parser_emit_opcode(parser, BEIZE_OP_POP, line);
}

static BEIZE_PARSER_NOINLINE bool parser_parse_declaration(beize_parser* parser) {
    size_t name_length = 0;
    const uint8_t* name = parser_token_name_bytes(parser, &name_length);
    if (parser_same_scope_has_local(parser, name, name_length)) {
        parser_error_current(parser, "redeclaration of variable");
        return false;
    }
    if (parser->local_count >= BEIZE_MAX_LOCALS) {
        parser_error_current(parser, "too many locals");
        return false;
    }
    parser_advance(parser);
    if (!parser_check(parser, BEIZE_TOKEN_COLON_EQUAL)) {
        parser_error_current(parser, "expected ':=' after variable name");
        return false;
    }
    parser_advance(parser);
    if (!parser_parse_expression(parser, BEIZE_PREC_NONE)) {
        return false;
    }
    if (!parser_check(parser, BEIZE_TOKEN_SEMICOLON)) {
        parser_error_current(parser, "expected ';' after variable declaration");
        return false;
    }
    parser_advance(parser);
    beize_local* local = &parser->locals[parser->local_count];
    local->name = name;
    local->length = name_length;
    local->slot = parser->local_count;
    parser->local_count++;
    return true;
}

static BEIZE_PARSER_NOINLINE bool parser_parse_block(beize_parser* parser) {
    parser_advance(parser);
    if (!parser_begin_scope(parser)) {
        return false;
    }
    for (;;) {
        if (parser_check(parser, BEIZE_TOKEN_RIGHT_BRACE)) {
            break;
        }
        if (parser_check(parser, BEIZE_TOKEN_EOF)) {
            parser_error_current(parser, "expected '}' after block");
            return false;
        }
        if (!parser_parse_statement(parser, true)) {
            return false;
        }
    }
    size_t end_line = parser->current.span.start.line;
    parser_advance(parser);
    return parser_end_scope(parser, end_line);
}

static BEIZE_PARSER_NOINLINE bool parser_parse_statement_inner(beize_parser* parser, bool allow_declaration) {
    if (parser_check(parser, BEIZE_TOKEN_LEFT_BRACE)) {
        return parser_parse_block(parser);
    }
    if (parser_check(parser, BEIZE_TOKEN_IF)) {
        return parser_parse_if(parser);
    }
    if (parser_check(parser, BEIZE_TOKEN_WHILE)) {
        return parser_parse_while(parser);
    }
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
    if (parser_check(parser, BEIZE_TOKEN_IDENTIFIER) && parser_next_is(parser, BEIZE_TOKEN_COLON_EQUAL)) {
        if (!allow_declaration) {
            parser_error_current(parser, "declaration must be in a block");
            return false;
        }
        return parser_parse_declaration(parser);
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

static BEIZE_PARSER_NOINLINE bool parser_parse_statement(beize_parser* parser, bool allow_declaration) {
    if (parser->statement_depth >= BEIZE_MAX_STATEMENT_DEPTH) {
        parser_error_current(parser, "statement nesting too deep");
        return false;
    }
    if (parser->nesting_depth >= BEIZE_MAX_COMBINED_DEPTH) {
        parser_error_current(parser, "nesting too deep");
        return false;
    }
    parser->statement_depth++;
    parser->nesting_depth++;
    bool result = parser_parse_statement_inner(parser, allow_declaration);
    parser->statement_depth--;
    parser->nesting_depth--;
    return result;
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

    beize_local* locals = (beize_local*)malloc(sizeof(beize_local) * (size_t)BEIZE_MAX_LOCALS);
    int* scope_starts = (int*)malloc(sizeof(int) * (size_t)(BEIZE_MAX_STATEMENT_DEPTH + 2));
    if (locals == NULL || scope_starts == NULL) {
        free(locals);
        free(scope_starts);
        beize_chunk_free(&new_chunk);
        beize_constant_array_free(&new_constants);
        beize_chunk_free(chunk);
        beize_constant_array_free(constants);
        if (error != NULL) {
            error->message = "out of memory";
        }
        return false;
    }
    beize_parser parser;
    parser.chunk = &new_chunk;
    parser.constants = &new_constants;
    parser.error = error;
    parser.had_error = false;
    parser.expression_depth = 0;
    parser.statement_depth = 0;
    parser.nesting_depth = 0;
    parser.locals = locals;
    parser.local_count = 0;
    parser.scope_starts = scope_starts;
    parser.scope_count = 1;
    parser.scope_starts[0] = 0;
    beize_lexer_init(&parser.lexer, source, length);
    beize_token_init(&parser.current);
    parser.current = beize_lexer_next_token(&parser.lexer);

    while (!parser_check(&parser, BEIZE_TOKEN_EOF) && !parser.had_error) {
        if (!parser_parse_statement(&parser, true)) {
            break;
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
    free(locals);
    free(scope_starts);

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
