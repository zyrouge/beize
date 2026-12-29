#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/beize_string.h"
#include "common/chunk.h"
#include "common/constant.h"
#include "common/op_code.h"
#include "compiler/disassembler.h"
#include "compiler/lexer.h"
#include "compiler/parser.h"

static int test_checks = 0;
static int test_failures = 0;

#define CHECK(condition)                                                          \
    do {                                                                          \
        test_checks++;                                                            \
        if (!(condition)) {                                                       \
            test_failures++;                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
        }                                                                         \
    } while (0)

static bool compile_bytes(const uint8_t* source, size_t length, beize_chunk* chunk, beize_constant_array* constants, beize_compile_error* error) {
    beize_chunk_init(chunk);
    beize_constant_array_init(constants);
    if (error != NULL) {
        error->line = 0;
        error->column = 0;
        error->message = NULL;
    }
    return beize_compile(source, length, chunk, constants, error);
}

static bool compile_text(const char* text, beize_chunk* chunk, beize_constant_array* constants, beize_compile_error* error) {
    return compile_bytes((const uint8_t*)text, strlen(text), chunk, constants, error);
}

static bool constant_string_equals(const beize_constant_array* constants, int index, const uint8_t* expected, size_t expected_length) {
    if (index < 0 || index >= constants->count) {
        return false;
    }
    const beize_constant* constant = &constants->constants[index];
    if (constant->type != BEIZE_CONSTANT_STRING) {
        return false;
    }
    if (constant->as.string.length != expected_length) {
        return false;
    }
    for (size_t i = 0; i < expected_length; i++) {
        if (constant->as.string.bytes[i] != expected[i]) {
            return false;
        }
    }
    return true;
}

static bool constant_number_near(const beize_constant_array* constants, int index, double expected) {
    if (index < 0 || index >= constants->count) {
        return false;
    }
    const beize_constant* constant = &constants->constants[index];
    if (constant->type != BEIZE_CONSTANT_NUMBER) {
        return false;
    }
    double difference = constant->as.number - expected;
    if (difference < 0.0) {
        difference = -difference;
    }
    return difference < 1e-9;
}

static void expect_string_literal_bytes(const char* name, const uint8_t* source, size_t source_length, const uint8_t* expected, size_t expected_length) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_bytes(source, source_length, &chunk, &constants, &error);
    test_checks++;
    if (!compiled) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: compile failed at %zu:%zu: %s\n", name, error.line, error.column, error.message != NULL ? error.message : "(null)");
    } else {
        test_checks++;
        if (constants.count != 1 || !constant_string_equals(&constants, 0, expected, expected_length)) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: unexpected string constant\n", name);
        }
        test_checks++;
        if (chunk.count != 4 || chunk.codes[0] != (uint8_t)BEIZE_OP_CONSTANT || chunk.codes[1] != 0 || chunk.codes[2] != (uint8_t)BEIZE_OP_POP || chunk.codes[3] != (uint8_t)BEIZE_OP_RETURN) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: unexpected chunk bytes\n", name);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void expect_string_literal(const char* name, const char* source, const uint8_t* expected, size_t expected_length) {
    expect_string_literal_bytes(name, (const uint8_t*)source, strlen(source), expected, expected_length);
}

static void check_outputs_empty(const char* name, const beize_chunk* chunk, const beize_constant_array* constants) {
    test_checks++;
    if (chunk->count != 0 || chunk->capacity != 0 || chunk->codes != NULL || chunk->lines != NULL || constants->count != 0 || constants->capacity != 0 || constants->constants != NULL) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: outputs were not reset after failure\n", name);
    }
}

static void expect_number_literal(const char* name, const char* source, double expected) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text(source, &chunk, &constants, &error);
    test_checks++;
    if (!compiled) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: compile failed at %zu:%zu: %s\n", name, error.line, error.column, error.message != NULL ? error.message : "(null)");
    } else {
        test_checks++;
        if (constants.count != 1 || !constant_number_near(&constants, 0, expected)) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: unexpected number constant\n", name);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void expect_failure_bytes(const char* name, const uint8_t* source, size_t source_length, const char* message_part) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_bytes(source, source_length, &chunk, &constants, &error);
    test_checks++;
    if (compiled) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: expected compile failure but succeeded\n", name);
    } else {
        test_checks++;
        if (error.message == NULL) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: missing error message\n", name);
        } else if (message_part != NULL && strstr(error.message, message_part) == NULL) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: unexpected message '%s'\n", name, error.message);
        }
        test_checks++;
        if (error.line < 1 || error.column < 1) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: invalid error location %zu:%zu\n", name, error.line, error.column);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void expect_failure(const char* name, const char* source, const char* message_part) {
    expect_failure_bytes(name, (const uint8_t*)source, strlen(source), message_part);
}

static void expect_codes(const char* name, const char* source, const uint8_t* expected, size_t expected_length) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text(source, &chunk, &constants, &error);
    test_checks++;
    if (!compiled) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: compile failed at %zu:%zu: %s\n", name, error.line, error.column, error.message != NULL ? error.message : "(null)");
    } else {
        bool matches = chunk.count == (int)expected_length;
        if (matches) {
            for (size_t i = 0; i < expected_length; i++) {
                if (chunk.codes[i] != expected[i]) {
                    matches = false;
                    break;
                }
            }
        }
        test_checks++;
        if (!matches) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: unexpected opcode sequence\n", name);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_string_helpers(void) {
    beize_string empty;
    beize_string_init(&empty);
    CHECK(empty.bytes == NULL);
    CHECK(empty.length == 0);
    beize_string_free(&empty);
    beize_string_free(&empty);

    const uint8_t data[] = {'a', 0x00, 'b', 'c'};
    beize_string copy;
    beize_string_init(&copy);
    CHECK(beize_string_copy(&copy, data, sizeof(data)) == 0);
    CHECK(copy.length == sizeof(data));
    CHECK(beize_string_equals_bytes(&copy, data, sizeof(data)));
    beize_string same;
    beize_string_init(&same);
    CHECK(beize_string_copy(&same, data, sizeof(data)) == 0);
    CHECK(beize_string_equals(&copy, &same));
    beize_string_free(&copy);
    beize_string_free(&same);

    beize_string empty_copy;
    beize_string_init(&empty_copy);
    CHECK(beize_string_copy(&empty_copy, NULL, 0) == 0);
    CHECK(empty_copy.bytes == NULL);
    CHECK(empty_copy.length == 0);
    beize_string_free(&empty_copy);

    beize_string_builder builder;
    beize_string_builder_init(&builder);
    for (size_t i = 0; i < 20; i++) {
        CHECK(beize_string_builder_append_byte(&builder, (uint8_t)('a' + (int)(i % 26))) == 0);
    }
    CHECK(beize_string_builder_append_bytes(&builder, data, sizeof(data)) == 0);
    CHECK(beize_string_builder_append_bytes(&builder, NULL, 0) == 0);
    beize_string built;
    beize_string_init(&built);
    CHECK(beize_string_builder_finish(&builder, &built) == 0);
    CHECK(built.length == 24);
    CHECK(builder.bytes == NULL && builder.length == 0 && builder.capacity == 0);
    CHECK(built.bytes[20] == 'a');
    CHECK(built.bytes[21] == 0x00);
    CHECK(built.bytes[22] == 'b');
    CHECK(built.bytes[23] == 'c');
    beize_string_free(&built);
    beize_string_builder_free(&builder);

    beize_string_builder_init(&builder);
    beize_string empty_built;
    beize_string_init(&empty_built);
    CHECK(beize_string_builder_finish(&builder, &empty_built) == 0);
    CHECK(empty_built.bytes == NULL && empty_built.length == 0);
    beize_string_free(&empty_built);
}

static void test_lexer_basics_and_spans(void) {
    const char* source = "print(1);";
    beize_lexer lexer;
    beize_lexer_init(&lexer, (const uint8_t*)source, strlen(source));
    beize_token token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_PRINT);
    CHECK(token.span.start.offset == 0 && token.span.start.line == 1 && token.span.start.column == 1);
    CHECK(token.span.end.offset == 5 && token.span.end.line == 1 && token.span.end.column == 6);
    beize_token_free(&token);

    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_LEFT_PAREN);
    CHECK(token.span.start.offset == 5 && token.span.start.column == 6);
    beize_token_free(&token);

    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_NUMBER);
    CHECK(token.number == 1.0);
    CHECK(token.span.start.offset == 6 && token.span.end.offset == 7);
    beize_token_free(&token);

    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_RIGHT_PAREN);
    beize_token_free(&token);

    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_SEMICOLON);
    beize_token_free(&token);

    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_EOF);
    CHECK(token.span.start.offset == 9 && token.span.end.offset == 9);
    beize_token_free(&token);

    const char* illegal_source = "foo";
    beize_lexer_init(&lexer, (const uint8_t*)illegal_source, strlen(illegal_source));
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_ILLEGAL);
    CHECK(token.error != NULL);
    CHECK(token.error != NULL && strstr(token.error, "identifier") != NULL);
    CHECK(token.span.start.line == 1 && token.span.start.column == 1);
    CHECK(token.span.end.offset == 3);
    beize_token_free(&token);

    const uint8_t nul_outside[] = {'1', 0x00, ';'};
    beize_lexer_init(&lexer, nul_outside, sizeof(nul_outside));
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_NUMBER);
    CHECK(token.number == 1.0);
    beize_token_free(&token);
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_ILLEGAL);
    CHECK(token.span.start.offset == 1 && token.span.start.column == 2);
    CHECK(token.error != NULL && strstr(token.error, "unexpected character") != NULL);
    beize_token_free(&token);

    const char* slash_source = "//";
    beize_lexer_init(&lexer, (const uint8_t*)slash_source, strlen(slash_source));
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_SLASH);
    CHECK(token.span.start.offset == 0);
    beize_token_free(&token);
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_SLASH);
    CHECK(token.span.start.offset == 1);
    beize_token_free(&token);
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_EOF);
    beize_token_free(&token);

    const char* comment_source = "# comment\n1";
    beize_lexer_init(&lexer, (const uint8_t*)comment_source, strlen(comment_source));
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_NUMBER);
    CHECK(token.span.start.line == 2 && token.span.start.column == 1 && token.span.start.offset == 10);
    beize_token_free(&token);

    const char* all_ops = "() ;+-*/! == != < <= > >=";
    beize_lexer_init(&lexer, (const uint8_t*)all_ops, strlen(all_ops));
    beize_token_type expected_types[] = {
        BEIZE_TOKEN_LEFT_PAREN,
        BEIZE_TOKEN_RIGHT_PAREN,
        BEIZE_TOKEN_SEMICOLON,
        BEIZE_TOKEN_PLUS,
        BEIZE_TOKEN_MINUS,
        BEIZE_TOKEN_STAR,
        BEIZE_TOKEN_SLASH,
        BEIZE_TOKEN_BANG,
        BEIZE_TOKEN_EQUAL_EQUAL,
        BEIZE_TOKEN_BANG_EQUAL,
        BEIZE_TOKEN_LESS,
        BEIZE_TOKEN_LESS_EQUAL,
        BEIZE_TOKEN_GREATER,
        BEIZE_TOKEN_GREATER_EQUAL,
    };
    for (size_t i = 0; i < sizeof(expected_types) / sizeof(expected_types[0]); i++) {
        token = beize_lexer_next_token(&lexer);
        CHECK(token.type == expected_types[i]);
        beize_token_free(&token);
    }
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_EOF);
    beize_token_free(&token);
}

static void test_raw_nul_and_escapes(void) {
    const uint8_t source_raw_nul[] = {'"', 'a', 0x00, 'b', '"', ';'};
    const uint8_t expected_raw_nul[] = {'a', 0x00, 'b'};
    expect_string_literal_bytes("raw embedded NUL in string literal", source_raw_nul, sizeof(source_raw_nul), expected_raw_nul, sizeof(expected_raw_nul));

    const uint8_t raw_double_nul[] = {'r', '"', 'a', 0x00, 'b', '"', ';'};
    expect_string_literal_bytes("raw double-quoted embedded NUL", raw_double_nul, sizeof(raw_double_nul), expected_raw_nul, sizeof(expected_raw_nul));
    const uint8_t raw_single_nul[] = {'r', '\'', 'a', 0x00, 'b', '\'', ';'};
    expect_string_literal_bytes("raw single-quoted embedded NUL", raw_single_nul, sizeof(raw_single_nul), expected_raw_nul, sizeof(expected_raw_nul));
    const uint8_t raw_backtick_nul[] = {'r', '`', 'a', 0x00, 'b', '`', ';'};
    expect_string_literal_bytes("raw backtick embedded NUL", raw_backtick_nul, sizeof(raw_backtick_nul), expected_raw_nul, sizeof(expected_raw_nul));

    const uint8_t expected_nul[] = {0x00};
    expect_string_literal("escape \\0", "\"\\0\";", expected_nul, sizeof(expected_nul));
    expect_string_literal("escape \\x00", "\"\\x00\";", expected_nul, sizeof(expected_nul));
    expect_string_literal("escape \\u0000", "\"\\u0000\";", expected_nul, sizeof(expected_nul));
    const uint8_t expected_no_octal[] = {0x00, '1', '2'};
    expect_string_literal("no octal after \\0", "\"\\012\";", expected_no_octal, sizeof(expected_no_octal));

    const uint8_t expected_x[] = {'A', 0xFF};
    expect_string_literal("hex escapes \\x41\\xFF", "\"\\x41\\xFF\";", expected_x, sizeof(expected_x));
    const uint8_t expected_ascii[] = {'A'};
    expect_string_literal("unicode ASCII \\u0041", "\"\\u0041\";", expected_ascii, sizeof(expected_ascii));
    const uint8_t expected_eacute[] = {0xC3, 0xA9};
    expect_string_literal("unicode U+00E9", "\"\\u00E9\";", expected_eacute, sizeof(expected_eacute));
    const uint8_t expected_euro[] = {0xE2, 0x82, 0xAC};
    expect_string_literal("unicode U+20AC", "\"\\u20AC\";", expected_euro, sizeof(expected_euro));

    const uint8_t expected_controls[] = {'\t', '\r', '\n', '\f', '\b', '\v', '\\'};
    expect_string_literal("control escapes", "\"\\t\\r\\n\\f\\b\\v\\\\\";", expected_controls, sizeof(expected_controls));

    const uint8_t expected_double_quote[] = {'a', '"', 'b'};
    expect_string_literal("escaped double quote", "\"a\\\"b\";", expected_double_quote, sizeof(expected_double_quote));
    const uint8_t expected_single_quote[] = {'a', '\'', 'b'};
    expect_string_literal("escaped single quote", "'a\\'b';", expected_single_quote, sizeof(expected_single_quote));
    expect_string_literal("escaped single quote in double string", "\"a\\'b\";", expected_single_quote, sizeof(expected_single_quote));
    const uint8_t expected_backtick[] = {'a', '`', 'b'};
    expect_string_literal("escaped backtick", "\"a\\`b\";", expected_backtick, sizeof(expected_backtick));

    const uint8_t expected_trailing_x[] = {'a', 'b', 'c', 'A'};
    expect_string_literal("trailing \\x41", "\"abc\\x41\";", expected_trailing_x, sizeof(expected_trailing_x));
    expect_string_literal("trailing \\u0041", "\"\\u0041\";", expected_ascii, sizeof(expected_ascii));
    const uint8_t expected_backslash[] = {'\\'};
    expect_string_literal("trailing escaped backslash", "\"\\\\\";", expected_backslash, sizeof(expected_backslash));
    const uint8_t expected_trailing_nul[] = {'a', 0x00};
    expect_string_literal("trailing \\0", "\"a\\0\";", expected_trailing_nul, sizeof(expected_trailing_nul));

    const uint8_t expected_multiline[] = {'l', 'i', 'n', 'e', '1', '\n', 'l', 'i', 'n', 'e', '2'};
    expect_string_literal("multiline single-quoted", "'line1\nline2';", expected_multiline, sizeof(expected_multiline));
    expect_string_literal("multiline double-quoted", "\"line1\nline2\";", expected_multiline, sizeof(expected_multiline));
    expect_string_literal("multiline backtick", "`line1\nline2`;", expected_multiline, sizeof(expected_multiline));

    const uint8_t expected_raw_backslash[] = {'a', '\\', 'n', 'b'};
    expect_string_literal("raw single quote", "r'a\\nb';", expected_raw_backslash, sizeof(expected_raw_backslash));
    expect_string_literal("raw double quote", "r\"a\\nb\";", expected_raw_backslash, sizeof(expected_raw_backslash));
    expect_string_literal("raw backtick", "r`a\\nb`;", expected_raw_backslash, sizeof(expected_raw_backslash));
    const uint8_t expected_raw_multiline[] = {'a', '\n', 'b'};
    expect_string_literal("raw multiline single", "r'a\nb';", expected_raw_multiline, sizeof(expected_raw_multiline));
    expect_string_literal("raw multiline double", "r\"a\nb\";", expected_raw_multiline, sizeof(expected_raw_multiline));
    expect_string_literal("raw multiline backtick", "r`a\nb`;", expected_raw_multiline, sizeof(expected_raw_multiline));

    const uint8_t raw_multiline_nul_source[] = {'r', '"', 'a', 0x00, '\n', 'b', '"', ';'};
    const uint8_t expected_raw_multiline_nul[] = {'a', 0x00, '\n', 'b'};
    expect_string_literal_bytes("raw multiline embedded NUL", raw_multiline_nul_source, sizeof(raw_multiline_nul_source), expected_raw_multiline_nul, sizeof(expected_raw_multiline_nul));
}

static void test_raw_and_escape_failures(void) {
    expect_failure("unknown escape", "\"\\q\";", "unknown escape");
    expect_failure("unknown digit escape", "\"\\1\";", "unknown escape");
    expect_failure("short hex escape", "\"\\x\";", "\\x");
    expect_failure("short hex escape one digit", "\"\\x4\";", "\\x");
    expect_failure("malformed hex escape", "\"\\xGG\";", "\\x");
    expect_failure("malformed hex escape second digit", "\"\\x4G\";", "\\x");
    expect_failure("short unicode escape", "\"\\u\";", "\\u");
    expect_failure("short unicode escape two digits", "\"\\u12\";", "\\u");
    expect_failure("short unicode escape three digits", "\"\\u123\";", "\\u");
    expect_failure("malformed unicode escape", "\"\\u12G4\";", "\\u");
    expect_failure("lone high surrogate", "\"\\uD800\";", "unicode");
    expect_failure("lone low surrogate", "\"\\uDFFF\";", "unicode");
    expect_failure("lowercase surrogate", "\"\\ud800\";", "unicode");

    expect_failure("unterminated double string", "\"abc", "unterminated");
    expect_failure("unterminated single string", "'abc", "unterminated");
    expect_failure("unterminated backtick string", "`abc", "unterminated");
    expect_failure("unterminated raw double string", "r\"abc", "unterminated");
    expect_failure("unterminated raw single string", "r'abc", "unterminated");
    expect_failure("unterminated raw backtick string", "r`abc", "unterminated");
    expect_failure("backslash at end of string", "\"abc\\", "unterminated");
}

static void test_whitespace_and_line_tracking(void) {
    const char* multiline_sources[] = {
        "'a\nb'\nprint",
        "\"a\nb\"\nprint",
        "`a\nb`\nprint",
        "r'a\nb'\nprint",
        "r\"a\nb\"\nprint",
        "r`a\nb`\nprint",
    };
    const uint8_t expected[] = {'a', '\n', 'b'};
    for (size_t i = 0; i < sizeof(multiline_sources) / sizeof(multiline_sources[0]); i++) {
        beize_lexer lexer;
        beize_lexer_init(&lexer, (const uint8_t*)multiline_sources[i], strlen(multiline_sources[i]));
        beize_token token = beize_lexer_next_token(&lexer);
        CHECK(token.type == BEIZE_TOKEN_STRING);
        CHECK(token.string.length == sizeof(expected));
        CHECK(token.string.length == sizeof(expected) && memcmp(token.string.bytes, expected, sizeof(expected)) == 0);
        CHECK(token.span.start.line == 1 && token.span.start.column == 1);
        CHECK(token.span.end.line == 2 && token.span.end.column == 3);
        beize_token_free(&token);
        token = beize_lexer_next_token(&lexer);
        CHECK(token.type == BEIZE_TOKEN_PRINT);
        CHECK(token.span.start.line == 3 && token.span.start.column == 1);
        beize_token_free(&token);
        token = beize_lexer_next_token(&lexer);
        CHECK(token.type == BEIZE_TOKEN_EOF);
        beize_token_free(&token);
    }

    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text("1;\n@", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.line == 2 && error.column == 1);
    CHECK(error.message != NULL && strstr(error.message, "unexpected character") != NULL);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("1;\n\"abc", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.line == 2 && error.column == 1);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("`a\nb`;\n@", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.line == 3 && error.column == 1);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_comments(void) {
    const uint8_t expected_print[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("hash comment", "# comment\nprint(1);", expected_print, sizeof(expected_print));
    expect_codes("vertical tab and form feed whitespace", "\v\fprint\v(\f1\v)\f;", expected_print, sizeof(expected_print));
    const uint8_t expected_return[] = {(uint8_t)BEIZE_OP_RETURN};
    expect_codes("comment only and empty input", "# comment only", expected_return, sizeof(expected_return));
    expect_codes("empty input", "", expected_return, sizeof(expected_return));
    expect_codes("whitespace input", " \t\r\n", expected_return, sizeof(expected_return));

    const uint8_t expected_hash[] = {'#'};
    expect_string_literal("hash inside string", "\"#\";", expected_hash, sizeof(expected_hash));
    const uint8_t expected_hash_text[] = {'#', ' ', 'n', 'o', 't', ' ', 'a', ' ', 'c', 'o', 'm', 'm', 'e', 'n', 't'};
    expect_string_literal("hash text inside string", "\"# not a comment\";", expected_hash_text, sizeof(expected_hash_text));

    expect_failure("slash slash is not a comment", "// 1\nprint(1);", "expected expression");
    expect_failure("slash slash between expressions", "1 // 2;", "expected expression");
    expect_failure("slash slash trailing", "print(1); // comment", "expected expression");
}

static void test_numbers(void) {
    expect_number_literal("integer", "1;", 1.0);
    expect_number_literal("integer 42", "42;", 42.0);
    expect_number_literal("decimal", "1.5;", 1.5);
    expect_number_literal("exponent positive", "1e3;", 1000.0);
    expect_number_literal("exponent plus", "1E+3;", 1000.0);
    expect_number_literal("exponent negative", "1e-3;", 0.001);
    expect_number_literal("decimal with exponent", "2.5e2;", 250.0);
    expect_number_literal("hex uppercase prefix", "0xFF;", 255.0);
    expect_number_literal("hex mixed", "0X1a;", 26.0);
    expect_number_literal("hex zero", "0x0;", 0.0);

    expect_failure("hex no digits", "0x;", "invalid");
    expect_failure("hex bad digits", "0xGG;", "invalid");
    expect_failure("hex fractional", "0x1.2;", "invalid");
    expect_failure("exponent no digits", "1e;", "invalid");
    expect_failure("exponent plus no digits", "1e+;", "invalid");
    expect_failure("exponent minus no digits", "1e-;", "invalid");
    expect_failure("multiple dots", "1.2.3;", "invalid");
    expect_failure("trailing identifier", "12abc;", "invalid");
    expect_failure("trailing dot", "1.;", "invalid");
    expect_failure("double exponent", "1e2e3;", "invalid");
    expect_failure("binary prefix rejected", "0b101;", "invalid");
}

static void test_precedence_and_statements(void) {
    const uint8_t expected_mul_precedence[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_CONSTANT, 2,
        (uint8_t)BEIZE_OP_MULTIPLY,
        (uint8_t)BEIZE_OP_ADD,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("precedence 1 + 2 * 3", "1 + 2 * 3;", expected_mul_precedence, sizeof(expected_mul_precedence));

    const uint8_t expected_grouping[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_ADD,
        (uint8_t)BEIZE_OP_CONSTANT, 2,
        (uint8_t)BEIZE_OP_MULTIPLY,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("grouping (1 + 2) * 3", "(1 + 2) * 3;", expected_grouping, sizeof(expected_grouping));

    const uint8_t expected_left_assoc[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_SUBTRACT,
        (uint8_t)BEIZE_OP_CONSTANT, 2,
        (uint8_t)BEIZE_OP_SUBTRACT,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("left associativity 1 - 2 - 3", "1 - 2 - 3;", expected_left_assoc, sizeof(expected_left_assoc));

    const uint8_t expected_unary[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_NEGATE,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_MULTIPLY,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("unary minus with multiply", "-1 * 2;", expected_unary, sizeof(expected_unary));

    const uint8_t expected_not_true[] = {
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_NOT,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("not true", "!true;", expected_not_true, sizeof(expected_not_true));

    const uint8_t expected_unary_plus[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("unary plus emits no opcode", "+1;", expected_unary_plus, sizeof(expected_unary_plus));

    const uint8_t expected_literals[] = {
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_FALSE,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_NULL,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("true false null", "true; false; null;", expected_literals, sizeof(expected_literals));

    const uint8_t expected_pop_print[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("expression statements pop", "1; 2;", expected_pop_print, sizeof(expected_pop_print));

    const uint8_t expected_print[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("print statement", "print(1);", expected_print, sizeof(expected_print));

    const uint8_t expected_divide[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_DIVIDE,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("division", "6 / 2;", expected_divide, sizeof(expected_divide));
}

static void test_comparisons(void) {
    const uint8_t expected_equal[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_EQUAL,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("==", "1 == 2;", expected_equal, sizeof(expected_equal));

    const uint8_t expected_not_equal[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_EQUAL,
        (uint8_t)BEIZE_OP_NOT,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("!=", "1 != 2;", expected_not_equal, sizeof(expected_not_equal));

    const uint8_t expected_less[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_LESS,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("<", "1 < 2;", expected_less, sizeof(expected_less));

    const uint8_t expected_less_equal[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_GREATER,
        (uint8_t)BEIZE_OP_NOT,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("<=", "1 <= 2;", expected_less_equal, sizeof(expected_less_equal));

    const uint8_t expected_greater[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_GREATER,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes(">", "1 > 2;", expected_greater, sizeof(expected_greater));

    const uint8_t expected_greater_equal[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_LESS,
        (uint8_t)BEIZE_OP_NOT,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes(">=", "1 >= 2;", expected_greater_equal, sizeof(expected_greater_equal));

    const uint8_t expected_equality_precedence[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_LESS,
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_EQUAL,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("comparison binds tighter than equality", "1 < 2 == true;", expected_equality_precedence, sizeof(expected_equality_precedence));
}

static void test_string_dedup(void) {
    const char* source = "\"ab\"; \"ab\"; \"a\\x00b\"; \"a\\x00c\"; \"a\"; \"abc\"; \"ab\";";
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text(source, &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        CHECK(constants.count == 5);
        const uint8_t ab[] = {'a', 'b'};
        const uint8_t a_zero_b[] = {'a', 0x00, 'b'};
        const uint8_t a_zero_c[] = {'a', 0x00, 'c'};
        const uint8_t a[] = {'a'};
        const uint8_t abc[] = {'a', 'b', 'c'};
        CHECK(constant_string_equals(&constants, 0, ab, sizeof(ab)));
        CHECK(constant_string_equals(&constants, 1, a_zero_b, sizeof(a_zero_b)));
        CHECK(constant_string_equals(&constants, 2, a_zero_c, sizeof(a_zero_c)));
        CHECK(constant_string_equals(&constants, 3, a, sizeof(a)));
        CHECK(constant_string_equals(&constants, 4, abc, sizeof(abc)));
        const uint8_t expected_indices[] = {0, 0, 1, 2, 3, 4, 0};
        CHECK(chunk.count == 22);
        if (chunk.count == 22) {
            for (size_t i = 0; i < sizeof(expected_indices); i++) {
                CHECK(chunk.codes[i * 3] == (uint8_t)BEIZE_OP_CONSTANT);
                CHECK(chunk.codes[i * 3 + 1] == expected_indices[i]);
                CHECK(chunk.codes[i * 3 + 2] == (uint8_t)BEIZE_OP_POP);
            }
            CHECK(chunk.codes[21] == (uint8_t)BEIZE_OP_RETURN);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    const char* empty_source = "\"\"; \"\";";
    compiled = compile_text(empty_source, &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        CHECK(constants.count == 1);
        CHECK(constants.count == 1 && constants.constants[0].type == BEIZE_CONSTANT_STRING && constants.constants[0].as.string.length == 0);
        CHECK(chunk.count == 7);
        if (chunk.count == 7) {
            CHECK(chunk.codes[1] == 0);
            CHECK(chunk.codes[4] == 0);
            CHECK(chunk.codes[6] == (uint8_t)BEIZE_OP_RETURN);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_constant_bounds(void) {
    char source[4096];
    size_t length = 0;
    for (int i = 0; i < 256; i++) {
        int written = snprintf(source + length, sizeof(source) - length, "%d;", i);
        CHECK(written > 0);
        if (written > 0) {
            length += (size_t)written;
        }
    }
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_bytes((const uint8_t*)source, length, &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        CHECK(constants.count == 256);
        CHECK(constant_number_near(&constants, 255, 255.0));
        CHECK(chunk.count == 256 * 3 + 1);
        if (chunk.count == 256 * 3 + 1) {
            int last_expression_offset = 255 * 3;
            CHECK(chunk.codes[last_expression_offset] == (uint8_t)BEIZE_OP_CONSTANT);
            CHECK(chunk.codes[last_expression_offset + 1] == 255);
            CHECK(chunk.codes[last_expression_offset + 2] == (uint8_t)BEIZE_OP_POP);
            CHECK(chunk.codes[chunk.count - 1] == (uint8_t)BEIZE_OP_RETURN);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    int written = snprintf(source + length, sizeof(source) - length, "256;");
    CHECK(written > 0);
    if (written > 0) {
        length += (size_t)written;
    }
    compiled = compile_bytes((const uint8_t*)source, length, &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "too many constants") != NULL);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_op_codes(void) {
    const char* names[] = {
        "OP_CONSTANT",
        "OP_NULL",
        "OP_TRUE",
        "OP_FALSE",
        "OP_NEGATE",
        "OP_NOT",
        "OP_ADD",
        "OP_SUBTRACT",
        "OP_MULTIPLY",
        "OP_DIVIDE",
        "OP_EQUAL",
        "OP_LESS",
        "OP_GREATER",
        "OP_POP",
        "OP_PRINT",
        "OP_RETURN",
    };
    CHECK((int)BEIZE_OP_CONSTANT == 0);
    CHECK((int)BEIZE_OP_RETURN == 15);
    for (int i = 0; i < 16; i++) {
        const char* name = beize_op_code_name((beize_op_code)i);
        CHECK(name != NULL);
        CHECK(name != NULL && strcmp(name, names[i]) == 0);
    }
    CHECK(strcmp(beize_op_code_name((beize_op_code)999), "OP_?") == 0);
}

static void test_disassembler(void) {
    const char* source = "\"a\\x00b\\\"c\\\\d\\n\\x01\"; 42;";
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text(source, &chunk, &constants, &error);
    CHECK(compiled);
    if (!compiled) {
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        return;
    }
    CHECK(constants.count == 2);
    const uint8_t expected_string[] = {'a', 0x00, 'b', '"', 'c', '\\', 'd', '\n', 0x01};
    CHECK(constant_string_equals(&constants, 0, expected_string, sizeof(expected_string)));
    CHECK(constant_number_near(&constants, 1, 42.0));

    FILE* file = tmpfile();
    CHECK(file != NULL);
    if (file != NULL) {
        beize_disassemble_chunk(file, &chunk, &constants);
        rewind(file);
        char output[4096];
        size_t read_count = fread(output, 1, sizeof(output) - 1, file);
        output[read_count] = '\0';
        CHECK(read_count > 0);
        CHECK(strstr(output, "OP_CONSTANT\t0\t") != NULL);
        CHECK(strstr(output, "a\\0b") != NULL);
        CHECK(strstr(output, "b\\\"c") != NULL);
        CHECK(strstr(output, "c\\\\d") != NULL);
        CHECK(strstr(output, "d\\n") != NULL);
        CHECK(strstr(output, "\\x01") != NULL);
        CHECK(strstr(output, "42") != NULL);
        CHECK(strstr(output, "OP_POP") != NULL);
        CHECK(strstr(output, "OP_RETURN") != NULL);
        CHECK(beize_disassemble_instruction(file, &chunk, &constants, 0) == 2);
        CHECK(beize_disassemble_instruction(file, &chunk, &constants, 2) == 1);
        fclose(file);
    }

    beize_chunk truncated;
    beize_chunk_init(&truncated);
    CHECK(beize_chunk_append(&truncated, (uint8_t)BEIZE_OP_CONSTANT, 1) == 0);
    FILE* truncated_file = tmpfile();
    CHECK(truncated_file != NULL);
    if (truncated_file != NULL) {
        CHECK(beize_disassemble_instruction(truncated_file, &truncated, &constants, 0) == 1);
        rewind(truncated_file);
        char output[256];
        size_t read_count = fread(output, 1, sizeof(output) - 1, truncated_file);
        output[read_count] = '\0';
        CHECK(strstr(output, "<truncated>") != NULL);
        fclose(truncated_file);
    }
    beize_chunk_free(&truncated);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_error_recovery_and_cleanup(void) {
    const char* source = "1 +; print(2); @";
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text(source, &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL);
    CHECK(error.line == 1);
    check_outputs_empty("panic recovery", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("print(1);\n1 +; print(2);", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "expected expression") != NULL);
    CHECK(error.line == 2);
    check_outputs_empty("expression error cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("print 1;", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "expected '('") != NULL);
    check_outputs_empty("print error cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("1 + (2;", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "expected ')'") != NULL);
    check_outputs_empty("grouping error cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("1", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "expected ';'") != NULL);
    check_outputs_empty("semicolon error cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("=", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "unexpected character") != NULL);
    check_outputs_empty("illegal token cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("\"unterminated", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "unterminated") != NULL);
    check_outputs_empty("unterminated string cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    CHECK(!beize_compile(NULL, 1, &chunk, &constants, &error));
    CHECK(error.message != NULL && strstr(error.message, "invalid compiler arguments") != NULL);
    CHECK(error.line == 1 && error.column == 1);
    check_outputs_empty("invalid source arguments", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    CHECK(beize_compile(NULL, 0, &chunk, &constants, &error));
    CHECK(chunk.count == 1 && chunk.codes[0] == (uint8_t)BEIZE_OP_RETURN);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

int main(void) {
    test_string_helpers();
    test_lexer_basics_and_spans();
    test_raw_nul_and_escapes();
    test_raw_and_escape_failures();
    test_whitespace_and_line_tracking();
    test_comments();
    test_numbers();
    test_precedence_and_statements();
    test_comparisons();
    test_string_dedup();
    test_constant_bounds();
    test_op_codes();
    test_disassembler();
    test_error_recovery_and_cleanup();

    printf("test_compiler: %d checks, %d failures\n", test_checks, test_failures);
    return test_failures == 0 ? 0 : 1;
}
