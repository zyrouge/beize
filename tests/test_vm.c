#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/chunk.h"
#include "common/constant.h"
#include "common/op_code.h"
#include "compiler/parser.h"
#include "vm/value.h"
#include "vm/vm.h"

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

static bool compile_text(const char* source, beize_chunk* chunk, beize_constant_array* constants) {
    beize_chunk_init(chunk);
    beize_constant_array_init(constants);
    beize_compile_error error;
    error.line = 0;
    error.column = 0;
    error.message = NULL;
    bool compiled = beize_compile((const uint8_t*)source, strlen(source), chunk, constants, &error);
    if (!compiled) {
        fprintf(stderr, "compile failed at %zu:%zu: %s\n", error.line, error.column, error.message != NULL ? error.message : "(null)");
    }
    return compiled;
}

static bool read_output(FILE* file, uint8_t* buffer, size_t capacity, size_t* out_length) {
    if (fflush(file) != 0) {
        return false;
    }
    rewind(file);
    size_t length = fread(buffer, 1, capacity, file);
    if (ferror(file)) {
        return false;
    }
    *out_length = length;
    return true;
}

static void expect_output(const char* name, const char* source, const uint8_t* expected, size_t expected_length) {
    beize_chunk chunk;
    beize_constant_array constants;
    if (!compile_text(source, &chunk, &constants)) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: compile failed\n", name);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        return;
    }
    FILE* file = tmpfile();
    test_checks++;
    if (file == NULL) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: tmpfile failed\n", name);
    } else {
        beize_runtime_error error;
        bool ran = beize_vm_run(&chunk, &constants, file, &error);
        test_checks++;
        if (!ran) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: runtime failed with '%s'\n", name, error.message != NULL ? error.message : "(null)");
        }
        uint8_t actual[4096];
        size_t actual_length = 0;
        test_checks++;
        if (!read_output(file, actual, sizeof(actual), &actual_length)) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: failed reading output\n", name);
        } else if (actual_length != expected_length) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: expected %zu output bytes, got %zu\n", name, expected_length, actual_length);
        } else {
            for (size_t i = 0; i < expected_length; i++) {
                if (actual[i] != expected[i]) {
                    test_failures++;
                    fprintf(stderr, "FAIL [%s]: output byte %zu expected %u got %u\n", name, i, (unsigned)expected[i], (unsigned)actual[i]);
                    break;
                }
            }
        }
        fclose(file);
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void expect_output_text(const char* name, const char* source, const char* expected) {
    expect_output(name, source, (const uint8_t*)expected, strlen(expected));
}

static void expect_runtime_error(const char* name, const char* source, const char* message_part, int expected_line, int min_offset) {
    beize_chunk chunk;
    beize_constant_array constants;
    if (!compile_text(source, &chunk, &constants)) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: compile failed\n", name);
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        return;
    }
    FILE* file = tmpfile();
    test_checks++;
    if (file == NULL) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: tmpfile failed\n", name);
    } else {
        beize_runtime_error error;
        error.line = 0;
        error.offset = -1;
        error.message = NULL;
        bool ran = beize_vm_run(&chunk, &constants, file, &error);
        test_checks++;
        if (ran) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: expected runtime error but run succeeded\n", name);
        } else {
            test_checks++;
            if (error.message == NULL || strstr(error.message, message_part) == NULL) {
                test_failures++;
                fprintf(stderr, "FAIL [%s]: expected error '%s', got '%s'\n", name, message_part, error.message != NULL ? error.message : "(null)");
            }
            if (expected_line > 0) {
                test_checks++;
                if (error.line != expected_line) {
                    test_failures++;
                    fprintf(stderr, "FAIL [%s]: expected line %d, got %d\n", name, expected_line, error.line);
                }
            }
            if (min_offset > 0) {
                test_checks++;
                if (error.offset < min_offset) {
                    test_failures++;
                    fprintf(stderr, "FAIL [%s]: expected offset >= %d, got %d\n", name, min_offset, error.offset);
                }
            }
        }
        fclose(file);
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static void chunk_append_bytes(beize_chunk* chunk, const uint8_t* bytes, size_t length, int line) {
    for (size_t i = 0; i < length; i++) {
        CHECK(beize_chunk_append(chunk, bytes[i], line) == 0);
    }
}

static void expect_chunk_runtime_error(const char* name, const beize_chunk* chunk, const beize_constant_array* constants, const char* message_part) {
    FILE* file = tmpfile();
    test_checks++;
    if (file == NULL) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: tmpfile failed\n", name);
        return;
    }
    beize_runtime_error error;
    error.line = 0;
    error.offset = -1;
    error.message = NULL;
    bool ran = beize_vm_run(chunk, constants, file, &error);
    test_checks++;
    if (ran) {
        test_failures++;
        fprintf(stderr, "FAIL [%s]: expected runtime error but run succeeded\n", name);
    } else {
        test_checks++;
        if (error.message == NULL || strstr(error.message, message_part) == NULL) {
            test_failures++;
            fprintf(stderr, "FAIL [%s]: expected error '%s', got '%s'\n", name, message_part, error.message != NULL ? error.message : "(null)");
        }
    }
    fclose(file);
}

static void test_control_flow_execution(void) {
    expect_output_text(
        "if else if nested",
        "if (true) print(1);\n"
        "if (false) print(2); else print(3);\n"
        "if (false) print(4); else if (true) print(5); else print(6);\n"
        "if (false) { print(7); } else { print(8); }\n"
        "if (true) if (false) print(9); else print(10);\n"
        "if (false) print(11);\n"
        "print(12);\n"
        "x := 2;\n"
        "if (x == 1) print(\"a\"); else { if (x == 2) print(\"b\"); else print(\"c\"); }\n",
        "1\n3\n5\n8\n10\n12\nb\n");

    expect_output_text(
        "truthiness matrix",
        "if (null) print(\"T\"); else print(\"F\");\n"
        "if (false) print(\"T\"); else print(\"F\");\n"
        "if (true) print(\"T\"); else print(\"F\");\n"
        "if (0) print(\"T\"); else print(\"F\");\n"
        "if (-0) print(\"T\"); else print(\"F\");\n"
        "if (1) print(\"T\"); else print(\"F\");\n"
        "if (-1) print(\"T\"); else print(\"F\");\n"
        "if (\"\") print(\"T\"); else print(\"F\");\n"
        "if (\"a\") print(\"T\"); else print(\"F\");\n"
        "if (\"\\0\") print(\"T\"); else print(\"F\");\n"
        "if (\"0\") print(\"T\"); else print(\"F\");\n"
        "if (0 / 0) print(\"T\"); else print(\"F\");\n",
        "F\nF\nT\nF\nF\nT\nT\nF\nT\nT\nT\nT\n");

    expect_output_text(
        "while zero iterations",
        "i := 0; while (false) { i = i + 1; } print(i);\n",
        "0\n");

    expect_output_text(
        "while sum loop",
        "i := 0; sum := 0;\n"
        "while (i < 5) { sum = sum + i; i = i + 1; }\n"
        "print(sum);\n",
        "10\n");

    expect_output_text(
        "nested while",
        "i := 0;\n"
        "while (i < 2) {\n"
        "  j := 0;\n"
        "  while (j < 3) {\n"
        "    print(i * 10 + j);\n"
        "    j = j + 1;\n"
        "  }\n"
        "  i = i + 1;\n"
        "}\n",
        "0\n1\n2\n10\n11\n12\n");

    expect_output_text(
        "while string truthiness",
        "s := \"go\"; i := 0;\n"
        "while (s) { i = i + 1; if (i == 3) s = \"\"; }\n"
        "print(i);\n",
        "3\n");
}

static void test_locals_execution(void) {
    expect_output_text("explicit null local", "x := null; print(x);\n", "null\n");

    expect_output_text(
        "assignment chaining and value",
        "a := 0; b := 0;\n"
        "a = b = 5;\n"
        "print(a); print(b);\n"
        "print(a = 7);\n"
        "print(a);\n",
        "5\n5\n7\n7\n");

    expect_output_text(
        "shadowing and outer assignment",
        "x := 1;\n"
        "{\n"
        "  x := x + 1;\n"
        "  print(x);\n"
        "  { x := x + 1; print(x); }\n"
        "  print(x);\n"
        "}\n"
        "print(x);\n",
        "2\n3\n2\n1\n");

    expect_output_text(
        "block local slot reuse",
        "x := 1;\n"
        "{ x = 2; y := 3; print(y); }\n"
        "{ z := 4; print(z); }\n"
        "print(x);\n",
        "3\n4\n2\n");

    expect_output_text(
        "loop block locals release",
        "i := 0;\n"
        "while (i < 200) {\n"
        "  s := \"a\" + \"b\";\n"
        "  i = i + 1;\n"
        "}\n"
        "print(i);\n"
        "print(\"done\");\n",
        "200\ndone\n");
}

static void test_strings_and_values(void) {
    const uint8_t expected_string_bytes[] = {
        'a', 0x00, 'b', '\n',
        't', 'r', 'u', 'e', '\n',
        'f', 'a', 'l', 's', 'e', '\n',
        'f', 'a', 'l', 's', 'e', '\n',
        't', 'r', 'u', 'e', '\n',
        'x', 0x00, 'y', '\n',
    };
    expect_output(
        "embedded nul locals comparisons print",
        "s := \"a\\0b\";\n"
        "t := \"a\\0b\";\n"
        "u := \"a\\0c\";\n"
        "print(s);\n"
        "print(s == t);\n"
        "print(s == u);\n"
        "print(s != t);\n"
        "print(s != u);\n"
        "s = \"x\\0y\";\n"
        "print(s);\n",
        expected_string_bytes, sizeof(expected_string_bytes));

    const uint8_t expected_concat[] = {
        'a', 0x00, 'b', '\n',
        'a', 0x00, '1', '\n',
        '2', 'b', '\n',
        'n', 'u', 'l', 'l', '!', '\n',
        't', 'r', 'u', 'e', '!', '\n',
        '\n',
    };
    expect_output(
        "concat mixed types and embedded nul",
        "a := \"a\\0\";\n"
        "b := \"b\";\n"
        "print(a + b);\n"
        "print(a + 1);\n"
        "print(2 + b);\n"
        "print(null + \"!\");\n"
        "print(true + \"!\");\n"
        "print(\"\" + \"\");\n",
        expected_concat, sizeof(expected_concat));

    expect_output_text(
        "primitive equality",
        "print(1 == \"1\");\n"
        "print(null == null);\n"
        "print(null == false);\n"
        "print(true == true);\n"
        "print(1 == 1.0);\n"
        "print(\"a\\0b\" == \"a\\0b\");\n"
        "print(\"a\\0b\" == \"a\\0c\");\n",
        "false\ntrue\nfalse\ntrue\ntrue\ntrue\nfalse\n");

    expect_output_text(
        "zero division boundaries",
        "print(1 / 0);\n"
        "print(-1 / 0);\n"
        "print(0 / 0);\n"
        "print(0 / -0);\n"
        "print(1 / -0);\n"
        "print(-1 / -0);\n",
        "Infinity\n-Infinity\nNaN\nNaN\n-Infinity\nInfinity\n");

    expect_output_text(
        "nan comparison lowering",
        "print((0 / 0) < 1);\n"
        "print((0 / 0) > 1);\n"
        "print((0 / 0) <= 1);\n"
        "print((0 / 0) >= 1);\n"
        "print((0 / 0) == (0 / 0));\n"
        "print((0 / 0) != (0 / 0));\n",
        "false\nfalse\ntrue\ntrue\nfalse\ntrue\n");
}

static void test_runtime_errors(void) {
    expect_runtime_error("negate string", "-\"a\";\n", "operand must be a number", 1, 0);
    expect_runtime_error("subtract bool", "true - 1;\n", "operands must be numbers", 1, 0);
    expect_runtime_error("multiply null", "null * 2;\n", "operands must be numbers", 1, 0);
    expect_runtime_error("divide string", "1 / \"x\";\n", "operands must be numbers", 1, 0);
    expect_runtime_error("less string", "\"a\" < 1;\n", "operands must be numbers", 1, 0);
    expect_runtime_error("greater bool", "true > false;\n", "operands must be numbers", 1, 0);
    expect_runtime_error("add invalid types", "1 + true;\n", "operands must be numbers or strings", 1, 0);
    expect_runtime_error("second line error location", "1;\n-\"a\";\n", "operand must be a number", 2, 1);
}

static void test_handcrafted_chunks(void) {
    beize_constant_array constants;
    beize_constant_array_init(&constants);

    beize_chunk chunk;
    beize_chunk_init(&chunk);
    const uint8_t pop_only[] = {(uint8_t)BEIZE_OP_POP};
    chunk_append_bytes(&chunk, pop_only, sizeof(pop_only), 1);
    expect_chunk_runtime_error("stack underflow pop", &chunk, &constants, "stack underflow");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t add_only[] = {(uint8_t)BEIZE_OP_ADD};
    chunk_append_bytes(&chunk, add_only, sizeof(add_only), 1);
    expect_chunk_runtime_error("stack underflow add", &chunk, &constants, "stack underflow");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t get_local_empty[] = {(uint8_t)BEIZE_OP_GET_LOCAL, 0};
    chunk_append_bytes(&chunk, get_local_empty, sizeof(get_local_empty), 1);
    expect_chunk_runtime_error("invalid local slot read", &chunk, &constants, "invalid local slot");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t set_local_empty[] = {(uint8_t)BEIZE_OP_SET_LOCAL, 0};
    chunk_append_bytes(&chunk, set_local_empty, sizeof(set_local_empty), 1);
    expect_chunk_runtime_error("set local stack underflow", &chunk, &constants, "stack underflow");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t set_local_oob[] = {(uint8_t)BEIZE_OP_TRUE, (uint8_t)BEIZE_OP_SET_LOCAL, 1};
    chunk_append_bytes(&chunk, set_local_oob, sizeof(set_local_oob), 1);
    expect_chunk_runtime_error("invalid local slot write", &chunk, &constants, "invalid local slot");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t truncated_constant[] = {(uint8_t)BEIZE_OP_CONSTANT};
    chunk_append_bytes(&chunk, truncated_constant, sizeof(truncated_constant), 1);
    expect_chunk_runtime_error("truncated constant operand", &chunk, &constants, "truncated instruction");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t truncated_jump[] = {(uint8_t)BEIZE_OP_JUMP, 0x00};
    chunk_append_bytes(&chunk, truncated_jump, sizeof(truncated_jump), 1);
    expect_chunk_runtime_error("truncated jump operand", &chunk, &constants, "truncated instruction");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t invalid_constant[] = {(uint8_t)BEIZE_OP_CONSTANT, 0, (uint8_t)BEIZE_OP_RETURN};
    chunk_append_bytes(&chunk, invalid_constant, sizeof(invalid_constant), 1);
    expect_chunk_runtime_error("invalid constant index", &chunk, &constants, "invalid constant index");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t invalid_opcode[] = {200};
    chunk_append_bytes(&chunk, invalid_opcode, sizeof(invalid_opcode), 1);
    expect_chunk_runtime_error("invalid opcode", &chunk, &constants, "invalid opcode");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t invalid_forward_jump[] = {(uint8_t)BEIZE_OP_JUMP, 0x00, 0x01};
    chunk_append_bytes(&chunk, invalid_forward_jump, sizeof(invalid_forward_jump), 1);
    expect_chunk_runtime_error("invalid forward jump target", &chunk, &constants, "invalid jump target");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t jump_into_constant_operand[] = {
        (uint8_t)BEIZE_OP_JUMP, 0x00, 0x01,
        (uint8_t)BEIZE_OP_CONSTANT, (uint8_t)BEIZE_OP_RETURN,
    };
    chunk_append_bytes(&chunk, jump_into_constant_operand, sizeof(jump_into_constant_operand), 1);
    expect_chunk_runtime_error("jump into constant operand", &chunk, &constants, "invalid jump target");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t loop_into_operand[] = {
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_LOOP, 0x00, 0x01,
    };
    chunk_append_bytes(&chunk, loop_into_operand, sizeof(loop_into_operand), 1);
    expect_chunk_runtime_error("loop into operand", &chunk, &constants, "invalid jump target");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t jump_over_unknown_opcode[] = {
        (uint8_t)BEIZE_OP_JUMP, 0x00, 0x01,
        200,
        (uint8_t)BEIZE_OP_TRUE,
        (uint8_t)BEIZE_OP_RETURN,
    };
    chunk_append_bytes(&chunk, jump_over_unknown_opcode, sizeof(jump_over_unknown_opcode), 1);
    expect_chunk_runtime_error("jump over unknown opcode", &chunk, &constants, "invalid jump target");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t jump_to_unknown_opcode[] = {
        (uint8_t)BEIZE_OP_JUMP, 0x00, 0x00,
        200,
        (uint8_t)BEIZE_OP_RETURN,
    };
    chunk_append_bytes(&chunk, jump_to_unknown_opcode, sizeof(jump_to_unknown_opcode), 1);
    expect_chunk_runtime_error("jump to unknown opcode", &chunk, &constants, "invalid opcode");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t invalid_backward_jump[] = {(uint8_t)BEIZE_OP_LOOP, 0x00, 0x05};
    chunk_append_bytes(&chunk, invalid_backward_jump, sizeof(invalid_backward_jump), 1);
    expect_chunk_runtime_error("invalid backward loop target", &chunk, &constants, "invalid jump target");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t zero_loop_jump[] = {(uint8_t)BEIZE_OP_LOOP, 0x00, 0x00};
    chunk_append_bytes(&chunk, zero_loop_jump, sizeof(zero_loop_jump), 1);
    expect_chunk_runtime_error("zero loop distance", &chunk, &constants, "invalid jump target");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t missing_return[] = {(uint8_t)BEIZE_OP_TRUE};
    chunk_append_bytes(&chunk, missing_return, sizeof(missing_return), 1);
    expect_chunk_runtime_error("unexpected end of bytecode", &chunk, &constants, "unexpected end of bytecode");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    for (int i = 0; i < 513; i++) {
        CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_TRUE, 1) == 0);
    }
    CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_RETURN, 1) == 0);
    expect_chunk_runtime_error("stack overflow", &chunk, &constants, "stack overflow");
    beize_chunk_free(&chunk);

    beize_chunk_init(&chunk);
    const uint8_t string_constant[] = {'a'};
    int string_index = -1;
    CHECK(beize_constant_array_add_string(&constants, string_constant, sizeof(string_constant), &string_index) == 0);
    const uint8_t concat_prefix[] = {
        (uint8_t)BEIZE_OP_CONSTANT, 0,
        (uint8_t)BEIZE_OP_GET_LOCAL, 0,
        (uint8_t)BEIZE_OP_ADD,
    };
    chunk_append_bytes(&chunk, concat_prefix, sizeof(concat_prefix), 1);
    for (int i = 0; i < 511; i++) {
        CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_TRUE, 1) == 0);
    }
    CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_TRUE, 1) == 0);
    CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_RETURN, 1) == 0);
    expect_chunk_runtime_error("stack overflow drains owned string", &chunk, &constants, "stack overflow");
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);

    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    beize_runtime_error error;
    FILE* file = tmpfile();
    CHECK(file != NULL);
    if (file != NULL) {
        CHECK(!beize_vm_run(NULL, &constants, file, &error));
        CHECK(error.message != NULL && strstr(error.message, "invalid vm arguments") != NULL);
        CHECK(!beize_vm_run(&chunk, &constants, NULL, &error));
        CHECK(error.message != NULL && strstr(error.message, "invalid vm arguments") != NULL);
        CHECK(!beize_vm_run(&chunk, &constants, file, &error));
        CHECK(error.message != NULL && strstr(error.message, "unexpected end of bytecode") != NULL);
        fclose(file);
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
}

static bool value_string_is(const beize_value* value, const char* text, size_t length) {
    if (value == NULL || value->type != BEIZE_VALUE_STRING || value->as.string.length != length) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        if (value->as.string.bytes == NULL || value->as.string.bytes[i] != (uint8_t)text[i]) {
            return false;
        }
    }
    return true;
}

static void test_value_concat_replace_aliasing(void) {
    beize_value a;
    beize_value b;

    beize_value_init_string_borrowed(&a, (const uint8_t*)"a", 1);
    beize_value_init_string_borrowed(&b, (const uint8_t*)"b", 1);
    CHECK(beize_value_concat_replace(&a, &b, &a) == 0);
    CHECK(value_string_is(&a, "ab", 2));
    CHECK(value_string_is(&b, "b", 1));
    beize_value_release(&a);

    beize_value_init_string_borrowed(&a, (const uint8_t*)"a", 1);
    beize_value_init_string_borrowed(&b, (const uint8_t*)"b", 1);
    CHECK(beize_value_concat_replace(&a, &b, &b) == 0);
    CHECK(value_string_is(&a, "a", 1));
    CHECK(value_string_is(&b, "ab", 2));
    beize_value_release(&b);

    beize_value_init_string_borrowed(&a, (const uint8_t*)"a", 1);
    beize_value_init_string_borrowed(&b, (const uint8_t*)"b", 1);
    CHECK(beize_value_concat_replace(&a, &b, &a) == 0);
    CHECK(beize_value_concat_replace(&a, &b, &a) == 0);
    CHECK(value_string_is(&a, "abb", 3));
    CHECK(value_string_is(&b, "b", 1));
    beize_value_release(&a);

    beize_value_init_string_borrowed(&a, (const uint8_t*)"a", 1);
    beize_value_init_string_borrowed(&b, (const uint8_t*)"b", 1);
    CHECK(beize_value_concat_replace(&a, &b, &b) == 0);
    CHECK(beize_value_concat_replace(&a, &b, &b) == 0);
    CHECK(value_string_is(&a, "a", 1));
    CHECK(value_string_is(&b, "aab", 3));
    beize_value_release(&b);

    beize_value_init_string_borrowed(&a, (const uint8_t*)"x", 1);
    CHECK(beize_value_concat_replace(&a, &a, &a) == 0);
    CHECK(value_string_is(&a, "xx", 2));
    beize_value_release(&a);

    beize_value invalid;
    beize_value_init_string_borrowed(&invalid, NULL, 1);
    beize_value_init_string_borrowed(&a, (const uint8_t*)"keep", 4);
    CHECK(beize_value_concat_replace(&invalid, &a, &a) == -1);
    CHECK(value_string_is(&a, "keep", 4));
    beize_value_release(&a);
    beize_value_release(&invalid);

    CHECK(beize_value_concat_replace(NULL, NULL, NULL) == -1);
}

static void test_value_helpers(void) {
    beize_value left;
    beize_value right;
    beize_value result;

    beize_value_init_number(&left, 1.5);
    beize_value_init_number(&right, 1.5);
    CHECK(beize_value_equals(&left, &right));
    beize_value_init_number(&right, -0.0);
    beize_value_init_number(&left, 0.0);
    CHECK(beize_value_equals(&left, &right));
    CHECK(!beize_value_is_truthy(&right));

    beize_value_init_string_borrowed(&left, (const uint8_t*)"a\0b", 3);
    beize_value_init_string_borrowed(&right, (const uint8_t*)"a\0b", 3);
    CHECK(beize_value_equals(&left, &right));
    CHECK(beize_value_is_truthy(&left));
    beize_value_release(&left);
    beize_value_release(&right);

    beize_value_init_null(&left);
    beize_value_init_boolean(&right, false);
    CHECK(beize_value_equals(&left, &right) == false);
    CHECK(!beize_value_is_truthy(&left));
    CHECK(!beize_value_is_truthy(&right));

    beize_value_init_string_borrowed(&left, (const uint8_t*)"", 0);
    CHECK(!beize_value_is_truthy(&left));
    beize_value_init_string_borrowed(&left, (const uint8_t*)"\0", 1);
    CHECK(beize_value_is_truthy(&left));

    beize_value_init_number(&left, 1.0);
    beize_value_init_string_borrowed(&right, (const uint8_t*)"x", 1);
    /* Fresh output storage intentionally left uninitialized before concat. */
    CHECK(beize_value_concat(&left, &right, &result) == 0);
    CHECK(value_string_is(&result, "1x", 2));
    beize_value_release(&result);

    beize_value invalid;
    beize_value_init_string_borrowed(&invalid, NULL, 1);
    /* Failure still initializes fresh output to null. */
    CHECK(beize_value_concat(&invalid, &right, &result) == -1);
    CHECK(result.type == BEIZE_VALUE_NULL);
    beize_value_release(&result);
    beize_value_release(&invalid);
    CHECK(beize_value_concat(NULL, &right, &result) == -1);
    CHECK(result.type == BEIZE_VALUE_NULL);
    CHECK(beize_value_concat(&left, &right, NULL) == -1);
}

int main(void) {
    test_control_flow_execution();
    test_locals_execution();
    test_strings_and_values();
    test_runtime_errors();
    test_handcrafted_chunks();
    test_value_helpers();
    test_value_concat_replace_aliasing();

    printf("test_vm: %d checks, %d failures\n", test_checks, test_failures);
    return test_failures == 0 ? 0 : 1;
}
