#include <limits.h>
#include <locale.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif

#include "common/beize_string.h"
#include "common/chunk.h"
#include "common/constant.h"
#include "common/darray.h"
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

static uint64_t double_bits(double value) {
    union {
        double value;
        uint64_t bits;
    } converter;
    converter.value = value;
    return converter.bits;
}

static void expect_number_bits(const char* name, const char* source, uint64_t expected_bits) {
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
        if (constants.count != 1 || constants.constants[0].type != BEIZE_CONSTANT_NUMBER || double_bits(constants.constants[0].as.number) != expected_bits) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: unexpected number bits\n", name);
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

    beize_string populated;
    beize_string_init(&populated);
    const uint8_t old_text[] = {'o', 'l', 'd'};
    CHECK(beize_string_copy(&populated, old_text, sizeof(old_text)) == 0);
    const uint8_t new_text[] = {'n', 'e', 'w'};
    CHECK(beize_string_copy(&populated, new_text, sizeof(new_text)) == 0);
    CHECK(beize_string_equals_bytes(&populated, new_text, sizeof(new_text)));
    beize_string_builder_init(&builder);
    const uint8_t replacement[] = {'r', 'e', 'p', 'l', 'a', 'c', 'e', 'd'};
    CHECK(beize_string_builder_append_bytes(&builder, replacement, sizeof(replacement)) == 0);
    CHECK(beize_string_builder_finish(&builder, &populated) == 0);
    CHECK(beize_string_equals_bytes(&populated, replacement, sizeof(replacement)));
    CHECK(builder.bytes == NULL && builder.length == 0 && builder.capacity == 0);
    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_finish(&builder, &populated) == 0);
    CHECK(populated.bytes == NULL && populated.length == 0);
    beize_string_free(&populated);
}

static void test_string_builder_self_append(void) {
    const uint8_t alphabet[] = "abcdefgh";
    beize_string_builder builder;
    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet, 8) == 0);
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes, builder.length) == 0);
    const uint8_t expected_full[] = "abcdefghabcdefgh";
    CHECK(builder.length == sizeof(expected_full) - 1);
    CHECK(builder.length == sizeof(expected_full) - 1 && memcmp(builder.bytes, expected_full, sizeof(expected_full) - 1) == 0);
    beize_string_builder_free(&builder);

    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet, 8) == 0);
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes + 2, 4) == 0);
    const uint8_t expected_slice[] = "abcdefghcdef";
    CHECK(builder.length == sizeof(expected_slice) - 1);
    CHECK(builder.length == sizeof(expected_slice) - 1 && memcmp(builder.bytes, expected_slice, sizeof(expected_slice) - 1) == 0);
    beize_string_builder_free(&builder);

    const uint8_t alphabet16[] = "abcdefghijklmnop";
    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet16, 16) == 0);
    CHECK(builder.length == 16 && builder.capacity == 16);
    builder.length = 8;
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes + 2, 8) == 0);
    const uint8_t expected_overlap[] = "abcdefghcdefghij";
    CHECK(builder.length == 16);
    CHECK(builder.length == 16 && memcmp(builder.bytes, expected_overlap, 16) == 0);
    beize_string_builder_free(&builder);

    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet16, 16) == 0);
    builder.length = 10;
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes + 4, 8) == 0);
    const uint8_t expected_overlap_grow[] = "abcdefghijefghijkl";
    CHECK(builder.length == 18);
    CHECK(builder.length == 18 && memcmp(builder.bytes, expected_overlap_grow, 18) == 0);
    beize_string_builder_free(&builder);

    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet, 8) == 0);
    CHECK(builder.length == 8 && builder.capacity == 8);
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes + 4, 8) == -1);
    CHECK(builder.length == 8 && builder.capacity == 8);
    CHECK(memcmp(builder.bytes, alphabet, 8) == 0);
    beize_string_builder_free(&builder);
}

static void test_darray_growth_overflow(void) {
    const size_t too_many = SIZE_MAX / sizeof(uint64_t) + 2;
    uint64_t* overflow_new = DARRAY_GROW(uint64_t, NULL, 0, too_many);
    CHECK(overflow_new == NULL);
    uint64_t* overflow_old = DARRAY_GROW(uint64_t, NULL, too_many, 2);
    CHECK(overflow_old == NULL);
    CHECK(darrary_grow_impl(NULL, 0, 0, 2) == NULL);

    uint64_t* valid = DARRAY_GROW(uint64_t, NULL, 0, 4);
    CHECK(valid != NULL);
    if (valid != NULL) {
        for (size_t i = 0; i < 4; i++) {
            valid[i] = (uint64_t)(i + 10);
        }
        uint64_t* grown = DARRAY_GROW(uint64_t, valid, 4, 8);
        CHECK(grown != NULL);
        if (grown != NULL) {
            for (size_t i = 0; i < 4; i++) {
                CHECK(grown[i] == (uint64_t)(i + 10));
            }
            for (size_t i = 4; i < 8; i++) {
                grown[i] = (uint64_t)i;
            }
            uint64_t* overflow_retained = DARRAY_GROW(uint64_t, grown, too_many, 16);
            CHECK(overflow_retained == NULL);
            CHECK(grown[0] == 10 && grown[7] == 7);
            DARRAY_FREE(uint64_t, grown, 8);
        } else {
            DARRAY_FREE(uint64_t, valid, 4);
        }
    }

    const size_t huge_capacity = SIZE_MAX / 2 + 2;
    CHECK(DARRAY_GROW_CAPACITY(huge_capacity) == 0);
    CHECK(DARRAY_GROW_CAPACITY(SIZE_MAX) == 0);
    CHECK(DARRAY_GROW_CAPACITY((size_t)8) == (size_t)16);
    volatile int narrow_signed_capacity = INT_MAX / 2 + 1;
    volatile unsigned int narrow_unsigned_capacity = UINT_MAX / 2 + 3u;
    volatile size_t wide_capacity = SIZE_MAX / 2 + 1;
    CHECK(DARRAY_GROW_CAPACITY(narrow_signed_capacity) == (size_t)(INT_MAX / 2 + 1) * (size_t)2);
#if UINT_MAX <= SIZE_MAX / 2
    const size_t narrow_unsigned_expected = (size_t)(UINT_MAX / 2 + 3u) * (size_t)2;
#else
    const size_t narrow_unsigned_expected = (size_t)0;
#endif
    CHECK(DARRAY_GROW_CAPACITY(narrow_unsigned_capacity) == narrow_unsigned_expected);
    CHECK(DARRAY_GROW_CAPACITY(wide_capacity) == (size_t)0);
    uint64_t* live = DARRAY_GROW(uint64_t, NULL, 0, 4);
    CHECK(live != NULL);
    if (live != NULL) {
        for (size_t i = 0; i < 4; i++) {
            live[i] = (uint64_t)(i + 1);
        }
        uint64_t* wrapped_growth = DARRAY_GROW(uint64_t, live, 4, DARRAY_GROW_CAPACITY(huge_capacity));
        CHECK(wrapped_growth == NULL);
        CHECK(live[0] == 1 && live[3] == 4);
        uint64_t* shrunk = DARRAY_GROW(uint64_t, live, 4, 2);
        CHECK(shrunk == NULL);
        CHECK(live[0] == 1 && live[3] == 4);
        DARRAY_FREE(uint64_t, live, 4);
    }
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

    const char* identifier_source = "foo";
    beize_lexer_init(&lexer, (const uint8_t*)identifier_source, strlen(identifier_source));
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_IDENTIFIER);
    CHECK(token.error == NULL);
    CHECK(token.span.start.line == 1 && token.span.start.column == 1);
    CHECK(token.span.end.offset == 3 && token.span.end.column == 4);
    beize_token_free(&token);

    const char* reserved_source = "for";
    beize_lexer_init(&lexer, (const uint8_t*)reserved_source, strlen(reserved_source));
    token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_ILLEGAL);
    CHECK(token.error != NULL);
    CHECK(token.error != NULL && strstr(token.error, "reserved") != NULL);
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
        "OP_GET_LOCAL",
        "OP_SET_LOCAL",
        "OP_JUMP",
        "OP_JUMP_IF_FALSE",
        "OP_LOOP",
    };
    CHECK((int)BEIZE_OP_CONSTANT == 0);
    CHECK((int)BEIZE_OP_RETURN == 15);
    CHECK((int)BEIZE_OP_GET_LOCAL == 16);
    CHECK((int)BEIZE_OP_SET_LOCAL == 17);
    CHECK((int)BEIZE_OP_JUMP == 18);
    CHECK((int)BEIZE_OP_JUMP_IF_FALSE == 19);
    CHECK((int)BEIZE_OP_LOOP == 20);
    for (int i = 0; i < 21; i++) {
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

static void test_new_lexer_tokens(void) {
    const char* source = "if else while { } = := ident";
    beize_lexer lexer;
    beize_lexer_init(&lexer, (const uint8_t*)source, strlen(source));
    beize_token_type expected[] = {
        BEIZE_TOKEN_IF,
        BEIZE_TOKEN_ELSE,
        BEIZE_TOKEN_WHILE,
        BEIZE_TOKEN_LEFT_BRACE,
        BEIZE_TOKEN_RIGHT_BRACE,
        BEIZE_TOKEN_EQUAL,
        BEIZE_TOKEN_COLON_EQUAL,
        BEIZE_TOKEN_IDENTIFIER,
        BEIZE_TOKEN_EOF,
    };
    for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
        beize_token token = beize_lexer_next_token(&lexer);
        CHECK(token.type == expected[i]);
        beize_token_free(&token);
    }

    const char* reserved_words[] = {
        "return", "break", "continue", "try", "catch", "throw", "import",
        "as", "when", "match", "for", "async", "await", "only", "is", "static",
    };
    for (size_t i = 0; i < sizeof(reserved_words) / sizeof(reserved_words[0]); i++) {
        beize_lexer_init(&lexer, (const uint8_t*)reserved_words[i], strlen(reserved_words[i]));
        beize_token token = beize_lexer_next_token(&lexer);
        CHECK(token.type == BEIZE_TOKEN_ILLEGAL);
        CHECK(token.error != NULL && strstr(token.error, "reserved") != NULL);
        beize_token_free(&token);
    }

    const char* identifier_prefixes[] = {"format", "iffy", "elsewhere", "while1", "r"};
    for (size_t i = 0; i < sizeof(identifier_prefixes) / sizeof(identifier_prefixes[0]); i++) {
        beize_lexer_init(&lexer, (const uint8_t*)identifier_prefixes[i], strlen(identifier_prefixes[i]));
        beize_token token = beize_lexer_next_token(&lexer);
        CHECK(token.type == BEIZE_TOKEN_IDENTIFIER);
        CHECK(token.error == NULL);
        beize_token_free(&token);
    }

    beize_lexer_init(&lexer, (const uint8_t*)":", 1);
    beize_token token = beize_lexer_next_token(&lexer);
    CHECK(token.type == BEIZE_TOKEN_ILLEGAL);
    beize_token_free(&token);
}

static void test_control_flow_bytecode(void) {
    const uint8_t expected_if[] = {
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_JUMP_IF_FALSE, 0, 7,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_JUMP, 0, 1,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("if bytecode layout", "if (true) print(1);", expected_if, sizeof(expected_if));

    const uint8_t expected_if_else[] = {
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_JUMP_IF_FALSE, 0, 7,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_JUMP, 0, 4,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("if else bytecode layout", "if (true) print(1); else print(2);", expected_if_else, sizeof(expected_if_else));

    const uint8_t expected_while[] = {
        (uint8_t)BEIZE_OP_FALSE,
        (uint8_t)BEIZE_OP_JUMP_IF_FALSE, 0, 7,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_LOOP, 0, 11,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("while bytecode layout", "while (false) print(1);", expected_while, sizeof(expected_while));

    const uint8_t expected_locals[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_SET_LOCAL, 0,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_GET_LOCAL, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("local declaration assignment and read layout", "x := 1; x = 2; print(x);", expected_locals, sizeof(expected_locals));

    const uint8_t expected_block_pop[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("block local pop on scope exit", "{ x := 1; }", expected_block_pop, sizeof(expected_block_pop));

    const uint8_t expected_block_shadow[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_CONSTANT, 1,
        (uint8_t)BEIZE_OP_POP,
        (uint8_t)BEIZE_OP_GET_LOCAL, 0,
        (uint8_t)BEIZE_OP_PRINT,
        (uint8_t)BEIZE_OP_RETURN,
    };
    expect_codes("outer local survives block exit", "x := 1; { y := 2; } print(x);", expected_block_shadow, sizeof(expected_block_shadow));

    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text("x := 1; if (x == 1) { y := x + 1; print(y); } else { x = 2; } while (x < 3) x = x + 1;", &chunk, &constants, &error);
    CHECK(compiled);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_local_errors(void) {
    expect_failure("self reference in initializer", "x := x;", "undefined variable");
    expect_failure("self reference with outer missing", "x := x + 1;", "undefined variable");
    expect_failure("same scope redeclaration", "x := 1; x := 2;", "redeclaration");
    expect_failure("block redeclaration", "{ x := 1; x := 2; }", "redeclaration");
    expect_failure("undefined read", "print(x);", "undefined variable");
    expect_failure("undefined assignment", "x = 1;", "undefined variable");
    expect_failure("undefined chained assignment", "a := 1; a = b = 2;", "undefined variable");
    expect_failure("declaration directly under if", "if (true) x := 1;", "declaration must be in a block");
    expect_failure("declaration directly under while", "while (false) x := 1;", "declaration must be in a block");
    expect_failure("declaration directly under else", "if (true) print(1); else x := 1;", "declaration must be in a block");
    expect_failure("block local escapes scope", "if (true) { x := 1; } print(x);", "undefined variable");
    expect_failure("invalid numeric assignment target", "1 = 2;", "invalid assignment target");
    expect_failure("invalid grouped assignment target", "a := 1; (a) = 2;", "invalid assignment target");
    expect_failure("missing declaration semicolon", "x := 1", "expected ';' after variable declaration");
    expect_failure("missing declaration initializer", "x := ;", "expected expression");
    expect_failure("reserved keyword rejected", "return 1;", "reserved");
    expect_failure("missing closing brace", "{ x := 1;", "expected '}'");
    expect_failure("stray closing brace", "}", "expected expression");
    expect_failure("missing if paren", "if true print(1);", "expected '('");
    expect_failure("missing while paren", "while true print(1);", "expected '('");

    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text("x := 1; { x := x + 1; print(x); } print(x);", &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        CHECK(constants.count == 2);
        CHECK(chunk.count > 0);
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_disassembler_new_opcodes(void) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    bool compiled = compile_text("if (true) print(1);", &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        FILE* file = tmpfile();
        CHECK(file != NULL);
        if (file != NULL) {
            beize_disassemble_chunk(file, &chunk, &constants);
            rewind(file);
            char output[2048];
            size_t read_count = fread(output, 1, sizeof(output) - 1, file);
            output[read_count] = '\0';
            CHECK(strstr(output, "OP_JUMP_IF_FALSE\t7 -> 11") != NULL);
            CHECK(strstr(output, "OP_JUMP\t1 -> 12") != NULL);
            CHECK(strstr(output, "OP_POP") != NULL);
            CHECK(beize_disassemble_instruction(file, &chunk, &constants, 1) == 3);
            fclose(file);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("while (false) print(1);", &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        FILE* file = tmpfile();
        CHECK(file != NULL);
        if (file != NULL) {
            beize_disassemble_chunk(file, &chunk, &constants);
            rewind(file);
            char output[2048];
            size_t read_count = fread(output, 1, sizeof(output) - 1, file);
            output[read_count] = '\0';
            CHECK(strstr(output, "OP_JUMP_IF_FALSE\t7 -> 11") != NULL);
            CHECK(strstr(output, "OP_LOOP\t11 -> 0") != NULL);
            fclose(file);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("x := 1; print(x); x = 2;", &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        FILE* file = tmpfile();
        CHECK(file != NULL);
        if (file != NULL) {
            beize_disassemble_chunk(file, &chunk, &constants);
            rewind(file);
            char output[2048];
            size_t read_count = fread(output, 1, sizeof(output) - 1, file);
            output[read_count] = '\0';
            CHECK(strstr(output, "OP_GET_LOCAL\t0") != NULL);
            CHECK(strstr(output, "OP_SET_LOCAL\t0") != NULL);
            fclose(file);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    beize_chunk truncated;
    beize_chunk_init(&truncated);
    CHECK(beize_chunk_append(&truncated, (uint8_t)BEIZE_OP_GET_LOCAL, 4) == 0);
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

    beize_chunk_init(&truncated);
    CHECK(beize_chunk_append(&truncated, (uint8_t)BEIZE_OP_JUMP_IF_FALSE, 5) == 0);
    CHECK(beize_chunk_append(&truncated, 0, 5) == 0);
    truncated_file = tmpfile();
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

    beize_chunk_init(&truncated);
    CHECK(beize_chunk_append(&truncated, (uint8_t)BEIZE_OP_JUMP, 6) == 0);
    CHECK(beize_chunk_append(&truncated, (uint8_t)BEIZE_OP_RETURN, 7) == 0);
    truncated_file = tmpfile();
    CHECK(truncated_file != NULL);
    if (truncated_file != NULL) {
        beize_disassemble_chunk(truncated_file, &truncated, &constants);
        rewind(truncated_file);
        char output[256];
        size_t read_count = fread(output, 1, sizeof(output) - 1, truncated_file);
        output[read_count] = '\0';
        CHECK(strstr(output, "<truncated>") != NULL);
        CHECK(strstr(output, "OP_RETURN") == NULL);
        fclose(truncated_file);
    }
    beize_chunk_free(&truncated);
}

static void test_disassembler_sparse_overflow(void) {
#if defined(MAP_ANONYMOUS)
    if ((size_t)INT_MAX > SIZE_MAX / sizeof(int)) {
        return;
    }
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#if defined(MAP_NORESERVE)
    flags |= MAP_NORESERVE;
#endif
    size_t codes_size = (size_t)INT_MAX;
    size_t lines_size = (size_t)INT_MAX * sizeof(int);
    uint8_t* codes = (uint8_t*)mmap(NULL, codes_size, PROT_READ | PROT_WRITE, flags, -1, 0);
    int* lines = (int*)mmap(NULL, lines_size, PROT_READ | PROT_WRITE, flags, -1, 0);
    CHECK(codes != MAP_FAILED);
    CHECK(lines != MAP_FAILED);
    if (codes != MAP_FAILED && lines != MAP_FAILED) {
        int offset = INT_MAX - 3;
        codes[offset] = (uint8_t)BEIZE_OP_JUMP;
        codes[offset + 1] = 0;
        codes[offset + 2] = 1;
        lines[offset] = 7;
        beize_chunk chunk;
        beize_chunk_init(&chunk);
        chunk.count = INT_MAX;
        chunk.capacity = INT_MAX;
        chunk.codes = codes;
        chunk.lines = lines;
        FILE* file = tmpfile();
        CHECK(file != NULL);
        if (file != NULL) {
            CHECK(beize_disassemble_instruction(file, &chunk, NULL, offset) == 3);
            rewind(file);
            char output[256];
            size_t read_count = fread(output, 1, sizeof(output) - 1, file);
            output[read_count] = '\0';
            CHECK(strstr(output, "1 -> 2147483648") != NULL);
            fclose(file);
        }
    }
    if (codes != MAP_FAILED) {
        munmap(codes, codes_size);
    }
    if (lines != MAP_FAILED) {
        munmap(lines, lines_size);
    }
#endif
}

static void test_limits_and_overflow(void) {
    char* source = (char*)malloc(8192);
    CHECK(source != NULL);
    if (source != NULL) {
        size_t length = 0;
        for (int i = 0; i < 256; i++) {
            int written = snprintf(source + length, 8192 - length, "x%d := null;\n", i);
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
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);

        int written = snprintf(source + length, 8192 - length, "x256 := null;\n");
        CHECK(written > 0);
        if (written > 0) {
            length += (size_t)written;
        }
        compiled = compile_bytes((const uint8_t*)source, length, &chunk, &constants, &error);
        CHECK(!compiled);
        CHECK(error.message != NULL && strstr(error.message, "too many locals") != NULL);
        check_outputs_empty("max locals overflow", &chunk, &constants);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(source);
    }

    char* nested = (char*)malloc(300);
    CHECK(nested != NULL);
    if (nested != NULL) {
        for (int i = 0; i < 128; i++) {
            nested[i] = '{';
            nested[128 + i] = '}';
        }
        nested[256] = '\0';
        beize_chunk chunk;
        beize_constant_array constants;
        beize_compile_error error;
        bool compiled = compile_text(nested, &chunk, &constants, &error);
        CHECK(compiled);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);

        for (int i = 0; i < 129; i++) {
            nested[i] = '{';
            nested[129 + i] = '}';
        }
        nested[258] = '\0';
        compiled = compile_text(nested, &chunk, &constants, &error);
        CHECK(!compiled);
        CHECK(error.message != NULL && strstr(error.message, "statement nesting too deep") != NULL);
        check_outputs_empty("statement nesting overflow", &chunk, &constants);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(nested);
    }

    const int repeats = 14000;
    size_t source_length = strlen("x := null; while (true) {") + (size_t)repeats * 6 + 2;
    char* big = (char*)malloc(source_length);
    CHECK(big != NULL);
    if (big != NULL) {
        size_t length = 0;
        const char* prefix = "x := null; if (true) {";
        for (size_t i = 0; prefix[i] != '\0'; i++) {
            big[length++] = prefix[i];
        }
        for (int i = 0; i < repeats; i++) {
            const char* statement = "x = x;";
            for (size_t j = 0; statement[j] != '\0'; j++) {
                big[length++] = statement[j];
            }
        }
        big[length++] = '}';
        big[length] = '\0';
        beize_chunk chunk;
        beize_constant_array constants;
        beize_compile_error error;
        bool compiled = compile_bytes((const uint8_t*)big, length, &chunk, &constants, &error);
        CHECK(!compiled);
        CHECK(error.message != NULL && strstr(error.message, "jump offset too large") != NULL);
        check_outputs_empty("if jump offset overflow", &chunk, &constants);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);

        length = 0;
        const char* while_prefix = "x := null; while (true) {";
        for (size_t i = 0; while_prefix[i] != '\0'; i++) {
            big[length++] = while_prefix[i];
        }
        for (int i = 0; i < repeats; i++) {
            const char* statement = "x = x;";
            for (size_t j = 0; statement[j] != '\0'; j++) {
                big[length++] = statement[j];
            }
        }
        big[length++] = '}';
        big[length] = '\0';
        compiled = compile_bytes((const uint8_t*)big, length, &chunk, &constants, &error);
        CHECK(!compiled);
        CHECK(error.message != NULL && strstr(error.message, "loop offset too large") != NULL);
        check_outputs_empty("while loop offset overflow", &chunk, &constants);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(big);
    }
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
    CHECK(error.message != NULL && strstr(error.message, "expected expression") != NULL);
    check_outputs_empty("bare assignment token cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    compiled = compile_text("\"unterminated", &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "unterminated") != NULL);
    check_outputs_empty("unterminated string cleanup", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    CHECK(!beize_compile(NULL, 1, &chunk, &constants, &error));
    CHECK(error.message != NULL && strstr(error.message, "invalid compiler arguments") != NULL);
    CHECK(error.line == 1 && error.column == 1);
    check_outputs_empty("invalid source arguments", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    CHECK(beize_compile(NULL, 0, &chunk, &constants, &error));
    CHECK(chunk.count == 1 && chunk.codes[0] == (uint8_t)BEIZE_OP_RETURN);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_numeric_literal_length_limit(void) {
    CHECK(BEIZE_MAX_NUMBER_LITERAL_LENGTH == 512);
    char* buffer = (char*)malloc(1024);
    CHECK(buffer != NULL);
    if (buffer == NULL) {
        return;
    }

    for (size_t i = 0; i < 511; i++) {
        buffer[i] = '0';
    }
    buffer[511] = '1';
    buffer[512] = ';';
    buffer[513] = '\0';
    expect_number_bits("512-char decimal leading zeros accepted", buffer, double_bits(1.0));

    for (size_t i = 0; i < 511; i++) {
        buffer[i] = '0';
    }
    buffer[511] = '1';
    buffer[512] = '2';
    buffer[513] = ';';
    buffer[514] = '\0';
    expect_failure("513-char decimal rejected", buffer, "number literal too long");

    buffer[0] = '0';
    buffer[1] = '.';
    for (size_t i = 2; i < 511; i++) {
        buffer[i] = '0';
    }
    buffer[511] = '1';
    buffer[512] = ';';
    buffer[513] = '\0';
    expect_number_bits("512-char decimal with dot accepted", buffer, 0);

    buffer[0] = '0';
    buffer[1] = 'x';
    for (size_t i = 2; i < 511; i++) {
        buffer[i] = '0';
    }
    buffer[511] = '1';
    buffer[512] = ';';
    buffer[513] = '\0';
    expect_number_bits("512-char hex accepted", buffer, double_bits(1.0));

    buffer[0] = '0';
    buffer[1] = 'x';
    for (size_t i = 2; i < 512; i++) {
        buffer[i] = '0';
    }
    buffer[512] = '1';
    buffer[513] = ';';
    buffer[514] = '\0';
    expect_failure("513-char hex rejected", buffer, "number literal too long");

    free(buffer);
}

static void test_number_rounding(void) {
    const uint64_t expected_boundary = 0x4374000000000000ULL;
    CHECK(double_bits(90071992547409912.0) == expected_boundary);
    expect_number_bits("90071992547409912 integer rounding", "90071992547409912;", expected_boundary);
    expect_number_bits("90071992547409912 decimal rounding", "90071992547409912.0;", expected_boundary);
    expect_number_bits("2^53 exact", "9007199254740992;", 0x4340000000000000ULL);
    expect_number_bits("2^53 + 1 ties to even", "9007199254740993;", 0x4340000000000000ULL);
    expect_number_bits("2^53 + 1 decimal ties to even", "9007199254740993.0;", 0x4340000000000000ULL);
    expect_number_bits("hex integer exact", "0xFF;", 0x406FE00000000000ULL);
    expect_number_bits("hex 2^53 + 1 ties to even", "0x20000000000001;", 0x4340000000000000ULL);
    expect_number_bits("zero", "0;", 0);
    expect_number_bits("decimal zero with exponent", "0.000e100;", 0);
    expect_number_bits("min subnormal 5e-324", "5e-324;", 1);
    expect_number_bits("2.4e-324 underflows to zero", "2.4e-324;", 0);
    expect_number_bits("2.5e-324 rounds to min subnormal", "2.5e-324;", 1);
    expect_number_bits("1e-323 rounds to two min subnormals", "1e-323;", 2);
    expect_number_bits("min normal", "2.2250738585072014e-308;", 0x0010000000000000ULL);
    expect_number_bits("max finite", "1.7976931348623157e308;", 0x7FEFFFFFFFFFFFFFULL);
    expect_number_bits("overflow 1e309", "1e309;", 0x7FF0000000000000ULL);
    expect_number_bits("overflow above round-to-even boundary", "1.7976931348623159e308;", 0x7FF0000000000000ULL);
    expect_number_bits("underflow 1e-325", "1e-325;", 0);

    const size_t long_length = 10000;
    char* long_source = (char*)malloc(long_length + 2);
    CHECK(long_source != NULL);
    if (long_source != NULL) {
        for (size_t i = 0; i < long_length; i++) {
            long_source[i] = '9';
        }
        long_source[long_length] = ';';
        long_source[long_length + 1] = '\0';
        expect_failure("very long number literal", long_source, "too long");
        free(long_source);
    }
}

static void test_locale_independent_numbers(void) {
    const char* locale_result = setlocale(LC_NUMERIC, "en_DK.utf8");
    if (locale_result == NULL) {
        locale_result = setlocale(LC_NUMERIC, "en_DK");
    }
    if (locale_result == NULL) {
        printf("note: en_DK locale unavailable; skipping locale independence test\n");
        return;
    }
    CHECK(locale_result != NULL);
    expect_number_bits("locale-independent 1.5", "1.5;", double_bits(1.5));
    expect_number_bits("locale-independent 0.1", "0.1;", double_bits(0.1));
    expect_number_bits("locale-independent exponent", "2.5e2;", double_bits(250.0));
    expect_failure("locale comma rejected", "1,5;", "unexpected character");
    setlocale(LC_NUMERIC, "C");
}

static char* make_group_source(size_t depth) {
    if (depth > (SIZE_MAX - 4) / 2) {
        return NULL;
    }
    size_t length = depth * 2 + 3;
    char* source = (char*)malloc(length);
    if (source == NULL) {
        return NULL;
    }
    size_t position = 0;
    for (size_t i = 0; i < depth; i++) {
        source[position++] = '(';
    }
    source[position++] = '1';
    for (size_t i = 0; i < depth; i++) {
        source[position++] = ')';
    }
    source[position++] = ';';
    source[position] = '\0';
    return source;
}

static char* make_unary_source(size_t depth) {
    if (depth > SIZE_MAX - 4) {
        return NULL;
    }
    size_t length = depth + 3;
    char* source = (char*)malloc(length);
    if (source == NULL) {
        return NULL;
    }
    size_t position = 0;
    for (size_t i = 0; i < depth; i++) {
        source[position++] = '-';
    }
    source[position++] = '1';
    source[position++] = ';';
    source[position] = '\0';
    return source;
}

static char* make_nesting_source(size_t blocks, size_t groups) {
    if (blocks > (SIZE_MAX - 8) / 2 || groups > (SIZE_MAX - 8) / 2) {
        return NULL;
    }
    size_t length = (blocks + groups) * 2 + 8;
    char* source = (char*)malloc(length);
    if (source == NULL) {
        return NULL;
    }
    size_t position = 0;
    for (size_t i = 0; i < blocks; i++) {
        source[position++] = '{';
    }
    for (size_t i = 0; i < groups; i++) {
        source[position++] = '(';
    }
    const char statement[] = "null";
    for (size_t i = 0; statement[i] != '\0'; i++) {
        source[position++] = statement[i];
    }
    for (size_t i = 0; i < groups; i++) {
        source[position++] = ')';
    }
    source[position++] = ';';
    for (size_t i = 0; i < blocks; i++) {
        source[position++] = '}';
    }
    source[position] = '\0';
    return source;
}

static char* make_empty_blocks_source(size_t depth) {
    if (depth > (SIZE_MAX - 2) / 2) {
        return NULL;
    }
    size_t length = depth * 2 + 1;
    char* source = (char*)malloc(length);
    if (source == NULL) {
        return NULL;
    }
    size_t position = 0;
    for (size_t i = 0; i < depth; i++) {
        source[position++] = '{';
    }
    for (size_t i = 0; i < depth; i++) {
        source[position++] = '}';
    }
    source[position] = '\0';
    return source;
}

static void test_recursion_limit(void) {
    size_t just_under = BEIZE_MAX_EXPRESSION_DEPTH - 1;
    size_t over_limit = BEIZE_MAX_EXPRESSION_DEPTH;
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;

    char* source = make_group_source(just_under);
    CHECK(source != NULL);
    if (source != NULL) {
        bool compiled = compile_text(source, &chunk, &constants, &error);
        CHECK(compiled);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(source);
    }

    source = make_group_source(over_limit);
    CHECK(source != NULL);
    if (source != NULL) {
        bool compiled = compile_text(source, &chunk, &constants, &error);
        CHECK(!compiled);
        CHECK(error.message != NULL && strstr(error.message, "nesting too deep") != NULL);
        check_outputs_empty("group recursion limit", &chunk, &constants);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(source);
    }

    source = make_unary_source(just_under);
    CHECK(source != NULL);
    if (source != NULL) {
        bool compiled = compile_text(source, &chunk, &constants, &error);
        CHECK(compiled);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(source);
    }

    source = make_unary_source(over_limit);
    CHECK(source != NULL);
    if (source != NULL) {
        bool compiled = compile_text(source, &chunk, &constants, &error);
        CHECK(!compiled);
        CHECK(error.message != NULL && strstr(error.message, "nesting too deep") != NULL);
        check_outputs_empty("unary recursion limit", &chunk, &constants);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        free(source);
    }
}

typedef struct {
    const char* source;
    size_t length;
    bool compiled;
    beize_compile_error error;
} beize_thread_compile_job;

static void* beize_thread_compile(void* argument) {
    beize_thread_compile_job* job = (beize_thread_compile_job*)argument;
    beize_chunk chunk;
    beize_constant_array constants;
    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    beize_compile_error error;
    error.line = 0;
    error.column = 0;
    error.message = NULL;
    job->compiled = beize_compile((const uint8_t*)job->source, job->length, &chunk, &constants, &error);
    job->error = error;
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
    return NULL;
}

static void run_stack_compile(const char* name, char* source, size_t stack_size, bool expect_compiled, const char* expected_message_part) {
    beize_thread_compile_job job;
    job.source = source;
    job.length = strlen(source);
    job.compiled = false;
    job.error.line = 0;
    job.error.column = 0;
    job.error.message = NULL;

    pthread_attr_t attributes;
    bool attributes_ready = pthread_attr_init(&attributes) == 0;
    CHECK(attributes_ready);
    if (attributes_ready) {
        CHECK(pthread_attr_setstacksize(&attributes, stack_size) == 0);
        pthread_t thread;
        int create_result = pthread_create(&thread, &attributes, beize_thread_compile, &job);
        CHECK(create_result == 0);
        if (create_result == 0) {
            CHECK(pthread_join(thread, NULL) == 0);
        }
        pthread_attr_destroy(&attributes);
        if (create_result == 0) {
            test_checks++;
            if (expect_compiled) {
                if (!job.compiled) {
                    test_failures++;
                    fprintf(stderr, "FAIL [%s]: expected compile success, got '%s'\n", name, job.error.message != NULL ? job.error.message : "(null)");
                }
            } else if (job.compiled || job.error.message == NULL || (expected_message_part != NULL && strstr(job.error.message, expected_message_part) == NULL)) {
                test_failures++;
                fprintf(stderr, "FAIL [%s]: constrained stack compile did not fail cleanly\n", name);
            }
        }
    }
}

static void test_constrained_stack_recursion(void) {
    char* deepest = make_group_source(BEIZE_MAX_EXPRESSION_DEPTH - 1);
    CHECK(deepest != NULL);
    if (deepest != NULL) {
        run_stack_compile("127 nested groups on 32 KiB stack", deepest, 32 * 1024, true, NULL);
        free(deepest);
    }
    char* null_groups = make_nesting_source(0, BEIZE_MAX_EXPRESSION_DEPTH - 1);
    CHECK(null_groups != NULL);
    if (null_groups != NULL) {
        run_stack_compile("127 nested groups around null on 32 KiB stack", null_groups, 32 * 1024, true, NULL);
        free(null_groups);
    }
    char* blocks = make_empty_blocks_source(BEIZE_MAX_STATEMENT_DEPTH);
    CHECK(blocks != NULL);
    if (blocks != NULL) {
        run_stack_compile("128 empty nested blocks on 32 KiB stack", blocks, 32 * 1024, true, NULL);
        free(blocks);
    }
    char* blocks_with_statement = make_nesting_source(127, 0);
    CHECK(blocks_with_statement != NULL);
    if (blocks_with_statement != NULL) {
        run_stack_compile("127 nested blocks around statement on 32 KiB stack", blocks_with_statement, 32 * 1024, true, NULL);
        free(blocks_with_statement);
    }
    char* combined = make_nesting_source(127, 80);
    CHECK(combined != NULL);
    if (combined != NULL) {
        run_stack_compile("127 nested blocks plus 80 groups on 32 KiB stack", combined, 32 * 1024, false, "nesting too deep");
        free(combined);
    }
    char* near_limit = make_nesting_source(1, 127);
    CHECK(near_limit != NULL);
    if (near_limit != NULL) {
        run_stack_compile("1 block plus 127 groups on 32 KiB stack", near_limit, 32 * 1024, true, NULL);
        free(near_limit);
    }
    char* too_deep = make_group_source(BEIZE_MAX_EXPRESSION_DEPTH);
    CHECK(too_deep != NULL);
    if (too_deep != NULL) {
        run_stack_compile("128 nested groups on 32 KiB stack", too_deep, 32 * 1024, false, "nesting too deep");
        free(too_deep);
    }
    char* groups = make_group_source(10000);
    CHECK(groups != NULL);
    if (groups != NULL) {
        run_stack_compile("10000 nested groups on 256 KiB stack", groups, 256 * 1024, false, "nesting too deep");
        free(groups);
    }
    char* unary = make_unary_source(10000);
    CHECK(unary != NULL);
    if (unary != NULL) {
        run_stack_compile("10000 nested unary operators on 256 KiB stack", unary, 256 * 1024, false, "nesting too deep");
        free(unary);
    }
}

static void test_constant_string_aliasing_and_limits(void) {
    beize_constant_array constants;
    beize_constant_array_init(&constants);
    for (int i = 0; i < 8; i++) {
        int index = -1;
        CHECK(beize_constant_array_add_number(&constants, (double)(i + 1), &index) == 0);
        CHECK(index == i);
    }
    CHECK(constants.count == 8);
    CHECK(constants.capacity == 8);
    CHECK(constants.constants != NULL);
    if (constants.constants != NULL) {
        uint8_t saved[sizeof(double)];
        const uint8_t* alias_bytes = (const uint8_t*)&constants.constants[7].as.number;
        for (size_t i = 0; i < sizeof(double); i++) {
            saved[i] = alias_bytes[i];
        }
        int index = -1;
        CHECK(beize_constant_array_add_string(&constants, alias_bytes, sizeof(double), &index) == 0);
        CHECK(index == 8);
        CHECK(constants.count == 9);
        CHECK(constants.capacity == 16);
        CHECK(constant_string_equals(&constants, 8, saved, sizeof(saved)));
        CHECK(constant_number_near(&constants, 7, 8.0));
    }
    beize_constant_array_free(&constants);

    beize_constant_array_init(&constants);
    int index = -1;
    CHECK(beize_constant_array_add_number(&constants, 1.5, &index) == 0);
    int old_count = constants.count;
    int old_capacity = constants.capacity;
    beize_constant* old_constants = constants.constants;
    const uint8_t huge_text[] = {'x'};
    index = -1;
    CHECK(beize_constant_array_add_string(&constants, huge_text, SIZE_MAX, &index) == -1);
    CHECK(constants.count == old_count);
    CHECK(constants.capacity == old_capacity);
    CHECK(constants.constants == old_constants);
    CHECK(constant_number_near(&constants, 0, 1.5));
    beize_constant_array_free(&constants);
}

static void test_overflow_guards(void) {
    beize_chunk chunk;
    beize_chunk_init(&chunk);
    chunk.count = INT_MAX;
    chunk.capacity = INT_MAX;
    CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_RETURN, 1) == -1);
    beize_chunk_init(&chunk);
    chunk.count = 2;
    chunk.capacity = 1;
    CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_RETURN, 1) == -1);
    beize_chunk_init(&chunk);
    beize_chunk_free(&chunk);

    beize_constant_array constants;
    beize_constant_array_init(&constants);
    constants.count = INT_MAX;
    constants.capacity = INT_MAX;
    int index = -1;
    CHECK(beize_constant_array_add_number(&constants, 1.0, &index) == -1);
    const uint8_t text[] = {'x'};
    CHECK(beize_constant_array_add_string(&constants, text, sizeof(text), &index) == -1);
    beize_constant_array_init(&constants);
    constants.count = 2;
    constants.capacity = 1;
    CHECK(beize_constant_array_add_number(&constants, 1.0, &index) == -1);
    beize_constant_array_init(&constants);
    beize_constant_array_free(&constants);
}

static void test_compiler_alias_outputs(void) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);

    const char* first = "\"1;\";";
    bool compiled = beize_compile((const uint8_t*)first, strlen(first), &chunk, &constants, &error);
    CHECK(compiled);
    CHECK(constants.count == 1);
    CHECK(constants.constants[0].type == BEIZE_CONSTANT_STRING);
    const beize_string* alias_string = &constants.constants[0].as.string;
    compiled = beize_compile(alias_string->bytes, alias_string->length, &chunk, &constants, &error);
    CHECK(compiled);
    CHECK(chunk.count == 4);
    if (chunk.count == 4) {
        CHECK(chunk.codes[0] == (uint8_t)BEIZE_OP_CONSTANT);
        CHECK(chunk.codes[1] == 0);
        CHECK(chunk.codes[2] == (uint8_t)BEIZE_OP_POP);
        CHECK(chunk.codes[3] == (uint8_t)BEIZE_OP_RETURN);
    }
    CHECK(constants.count == 1);
    if (constants.count == 1) {
        CHECK(constants.constants[0].type == BEIZE_CONSTANT_NUMBER);
        CHECK(constants.constants[0].type == BEIZE_CONSTANT_NUMBER && constants.constants[0].as.number == 1.0);
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    const char* bad_first = "\"1 +;\";";
    compiled = beize_compile((const uint8_t*)bad_first, strlen(bad_first), &chunk, &constants, &error);
    CHECK(compiled);
    CHECK(constants.count == 1);
    const beize_string* bad_alias = &constants.constants[0].as.string;
    compiled = beize_compile(bad_alias->bytes, bad_alias->length, &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "expected expression") != NULL);
    check_outputs_empty("alias failure", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void test_ownership_and_reuse(void) {
    beize_chunk chunk;
    beize_constant_array constants;
    beize_compile_error error;
    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);

    const char* first = "\"first\"; 1;";
    bool compiled = beize_compile((const uint8_t*)first, strlen(first), &chunk, &constants, &error);
    CHECK(compiled);
    CHECK(constants.count == 2);
    const uint8_t expected_first[] = {'f', 'i', 'r', 's', 't'};
    CHECK(constant_string_equals(&constants, 0, expected_first, sizeof(expected_first)));
    CHECK(constant_number_near(&constants, 1, 1.0));

    const char* second = "\"second\"; 2; 3;";
    compiled = beize_compile((const uint8_t*)second, strlen(second), &chunk, &constants, &error);
    CHECK(compiled);
    CHECK(constants.count == 3);
    const uint8_t expected_second[] = {'s', 'e', 'c', 'o', 'n', 'd'};
    CHECK(constant_string_equals(&constants, 0, expected_second, sizeof(expected_second)));
    CHECK(constant_number_near(&constants, 1, 2.0));
    CHECK(constant_number_near(&constants, 2, 3.0));
    CHECK(chunk.count == 10);

    const char* bad = "1 +;";
    compiled = beize_compile((const uint8_t*)bad, strlen(bad), &chunk, &constants, &error);
    CHECK(!compiled);
    check_outputs_empty("failed compile into populated outputs", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    const char* populated = "\"keep\"; 4;";
    compiled = beize_compile((const uint8_t*)populated, strlen(populated), &chunk, &constants, &error);
    CHECK(compiled);
    compiled = beize_compile(NULL, 1, &chunk, &constants, &error);
    CHECK(!compiled);
    CHECK(error.message != NULL && strstr(error.message, "invalid compiler arguments") != NULL);
    check_outputs_empty("invalid args into populated outputs", &chunk, &constants);
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

int main(void) {
    test_string_helpers();
    test_string_builder_self_append();
    test_darray_growth_overflow();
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
    test_new_lexer_tokens();
    test_control_flow_bytecode();
    test_local_errors();
    test_disassembler_new_opcodes();
    test_disassembler_sparse_overflow();
    test_limits_and_overflow();
    test_error_recovery_and_cleanup();
    test_numeric_literal_length_limit();
    test_number_rounding();
    test_locale_independent_numbers();
    test_recursion_limit();
    test_constrained_stack_recursion();
    test_constant_string_aliasing_and_limits();
    test_overflow_guards();
    test_compiler_alias_outputs();
    test_ownership_and_reuse();

    printf("test_compiler: %d checks, %d failures\n", test_checks, test_failures);
    return test_failures == 0 ? 0 : 1;
}
