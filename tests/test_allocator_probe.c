#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "common/beize_string.h"
#include "common/chunk.h"
#include "common/constant.h"
#include "common/darray.h"
#include "common/op_code.h"
#include "compiler/parser.h"
#include "vm/value.h"
#include "vm/vm.h"

void* __real_malloc(size_t size);
void* __real_realloc(void* pointer, size_t size);
void __real_free(void* pointer);
void __wrap_free(void* pointer);

typedef struct {
    size_t size;
} alloc_probe_header_info;

typedef union {
    max_align_t align;
    alloc_probe_header_info info;
} alloc_probe_header;

static bool alloc_probe_fail_next = false;
static bool alloc_probe_fail_after_enabled = false;
static size_t alloc_probe_fail_after_remaining = 0;
static size_t alloc_probe_attempt_count = 0;
static size_t alloc_probe_live_count = 0;

static void alloc_probe_reset(void) {
    alloc_probe_fail_next = false;
    alloc_probe_fail_after_enabled = false;
    alloc_probe_fail_after_remaining = 0;
    alloc_probe_attempt_count = 0;
}

static void alloc_probe_fail_after_allocations(size_t count) {
    alloc_probe_fail_next = false;
    alloc_probe_fail_after_enabled = true;
    alloc_probe_fail_after_remaining = count;
}

static bool alloc_probe_should_fail(void) {
    alloc_probe_attempt_count++;
    if (alloc_probe_fail_next) {
        alloc_probe_fail_next = false;
        return true;
    }
    if (alloc_probe_fail_after_enabled) {
        if (alloc_probe_fail_after_remaining == 0) {
            alloc_probe_fail_after_enabled = false;
            return true;
        }
        alloc_probe_fail_after_remaining--;
    }
    return false;
}

static void alloc_probe_poison(void* pointer, size_t size) {
    uint8_t* bytes = (uint8_t*)pointer;
    for (size_t i = 0; i < size; i++) {
        bytes[i] = (uint8_t)0xA5;
    }
}

void* __wrap_malloc(size_t size) {
    if (alloc_probe_should_fail()) {
        return NULL;
    }
    if (size > SIZE_MAX - sizeof(alloc_probe_header)) {
        return NULL;
    }
    alloc_probe_header* header = (alloc_probe_header*)__real_malloc(sizeof(alloc_probe_header) + size);
    if (header == NULL) {
        return NULL;
    }
    header->info.size = size;
    alloc_probe_live_count++;
    return (void*)(header + 1);
}

void* __wrap_realloc(void* pointer, size_t size) {
    if (pointer == NULL) {
        return __wrap_malloc(size);
    }
    if (size == 0) {
        __wrap_free(pointer);
        return NULL;
    }
    if (alloc_probe_should_fail()) {
        return NULL;
    }
    if (size > SIZE_MAX - sizeof(alloc_probe_header)) {
        return NULL;
    }
    alloc_probe_header* old_header = ((alloc_probe_header*)pointer) - 1;
    size_t old_size = old_header->info.size;
    alloc_probe_header* new_header = (alloc_probe_header*)__real_malloc(sizeof(alloc_probe_header) + size);
    if (new_header == NULL) {
        return NULL;
    }
    new_header->info.size = size;
    uint8_t* new_bytes = (uint8_t*)(new_header + 1);
    uint8_t* old_bytes = (uint8_t*)pointer;
    size_t copy_size = old_size < size ? old_size : size;
    for (size_t i = 0; i < copy_size; i++) {
        new_bytes[i] = old_bytes[i];
    }
    alloc_probe_poison(old_bytes, old_size);
    __real_free(old_header);
    return (void*)new_bytes;
}

void __wrap_free(void* pointer) {
    if (pointer == NULL) {
        return;
    }
    alloc_probe_header* header = ((alloc_probe_header*)pointer) - 1;
    alloc_probe_poison(pointer, header->info.size);
    if (alloc_probe_live_count > 0) {
        alloc_probe_live_count--;
    }
    __real_free(header);
}

static int probe_checks = 0;
static int probe_failures = 0;

#define CHECK(condition)                                                          \
    do {                                                                          \
        probe_checks++;                                                           \
        if (!(condition)) {                                                       \
            probe_failures++;                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
        }                                                                         \
    } while (0)

static bool bytes_equal(const uint8_t* left, const uint8_t* right, size_t length) {
    for (size_t i = 0; i < length; i++) {
        if (left[i] != right[i]) {
            return false;
        }
    }
    return true;
}

static size_t bytes_length(const char* text) {
    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

static bool constant_string_matches(const beize_constant_array* constants, int index, const uint8_t* expected, size_t length) {
    if (index < 0 || index >= constants->count) {
        return false;
    }
    const beize_constant* constant = &constants->constants[index];
    if (constant->type != BEIZE_CONSTANT_STRING) {
        return false;
    }
    if (constant->as.string.length != length) {
        return false;
    }
    return bytes_equal(constant->as.string.bytes, expected, length);
}

static bool constant_numbers_intact(const beize_constant_array* constants) {
    if (constants->count != 8) {
        return false;
    }
    for (int i = 0; i < 8; i++) {
        if (constants->constants[i].type != BEIZE_CONSTANT_NUMBER) {
            return false;
        }
        if (constants->constants[i].as.number != (double)(i + 1)) {
            return false;
        }
    }
    return true;
}

static void test_constant_alias_poison(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    beize_constant_array constants;
    beize_constant_array_init(&constants);
    for (int i = 0; i < 8; i++) {
        CHECK(beize_constant_array_add_number(&constants, (double)(i + 1), NULL) == 0);
    }
    CHECK(constants.count == 8);
    CHECK(constants.capacity == 8);
    CHECK(alloc_probe_live_count == 1);
    if (constants.constants != NULL) {
        const uint8_t* alias = (const uint8_t*)&constants.constants[7].as.number;
        uint8_t saved[sizeof(double)];
        for (size_t i = 0; i < sizeof(double); i++) {
            saved[i] = alias[i];
        }
        int index = -1;
        CHECK(beize_constant_array_add_string(&constants, alias, sizeof(double), &index) == 0);
        CHECK(index == 8);
        CHECK(constants.count == 9);
        CHECK(constants.capacity == 16);
        CHECK(constant_string_matches(&constants, 8, saved, sizeof(saved)));
        CHECK(alloc_probe_live_count == 2);
    }
    beize_constant_array_free(&constants);
    CHECK(alloc_probe_live_count == 0);
}

static void test_constant_add_string_failures(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    beize_constant_array constants;
    beize_constant_array_init(&constants);
    for (int i = 0; i < 8; i++) {
        CHECK(beize_constant_array_add_number(&constants, (double)(i + 1), NULL) == 0);
    }
    CHECK(constants.count == 8);
    CHECK(constants.capacity == 8);
    CHECK(alloc_probe_live_count == 1);
    beize_constant* original_table = constants.constants;
    const uint8_t text[] = {'n', 'e', 'w'};

    alloc_probe_reset();
    alloc_probe_fail_after_allocations(0);
    int index = -1;
    CHECK(beize_constant_array_add_string(&constants, text, sizeof(text), &index) == -1);
    CHECK(constants.count == 8);
    CHECK(constants.capacity == 8);
    CHECK(constants.constants == original_table);
    CHECK(constant_numbers_intact(&constants));
    CHECK(alloc_probe_live_count == 1);

    alloc_probe_reset();
    alloc_probe_fail_after_allocations(1);
    index = -1;
    CHECK(beize_constant_array_add_string(&constants, text, sizeof(text), &index) == -1);
    CHECK(constants.count == 8);
    CHECK(constants.capacity == 8);
    CHECK(constants.constants == original_table);
    CHECK(constant_numbers_intact(&constants));
    CHECK(alloc_probe_live_count == 1);

    alloc_probe_reset();
    alloc_probe_fail_next = true;
    index = -1;
    CHECK(beize_constant_array_add_string(&constants, text, sizeof(text), &index) == -1);
    CHECK(constants.count == 8);
    CHECK(constants.capacity == 8);
    CHECK(constants.constants == original_table);
    CHECK(constant_numbers_intact(&constants));
    CHECK(alloc_probe_live_count == 1);

    beize_constant_array_free(&constants);
    CHECK(alloc_probe_live_count == 0);
}

static void test_builder_relocation_and_alias(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    const uint8_t alphabet8[] = "abcdefgh";
    const uint8_t alphabet16[] = "abcdefghijklmnop";

    beize_string_builder builder;
    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet8, 8) == 0);
    CHECK(builder.length == 8 && builder.capacity == 8);
    CHECK(alloc_probe_live_count == 1);
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes, builder.length) == 0);
    const uint8_t expected_full[] = "abcdefghabcdefgh";
    CHECK(builder.length == 16);
    CHECK(builder.length == 16 && bytes_equal(builder.bytes, expected_full, 16));
    beize_string_builder_free(&builder);
    CHECK(alloc_probe_live_count == 0);

    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet16, 16) == 0);
    CHECK(builder.length == 16 && builder.capacity == 16);
    builder.length = 10;
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes + 4, 8) == 0);
    const uint8_t expected_overlap[] = "abcdefghijefghijkl";
    CHECK(builder.length == 18);
    CHECK(builder.length == 18 && bytes_equal(builder.bytes, expected_overlap, 18));
    beize_string_builder_free(&builder);
    CHECK(alloc_probe_live_count == 0);

    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet8, 8) == 0);
    CHECK(beize_string_builder_append_bytes(&builder, builder.bytes + 4, 8) == -1);
    CHECK(builder.length == 8 && builder.capacity == 8);
    CHECK(bytes_equal(builder.bytes, alphabet8, 8));
    beize_string_builder_free(&builder);
    CHECK(alloc_probe_live_count == 0);

    beize_string_builder_init(&builder);
    CHECK(beize_string_builder_append_bytes(&builder, alphabet8, 8) == 0);
    const uint8_t external[] = "12345678";
    alloc_probe_reset();
    alloc_probe_fail_next = true;
    CHECK(beize_string_builder_append_bytes(&builder, external, 8) == -1);
    CHECK(builder.length == 8 && builder.capacity == 8);
    CHECK(bytes_equal(builder.bytes, alphabet8, 8));
    beize_string_builder_free(&builder);
    CHECK(alloc_probe_live_count == 0);
}

static void test_string_copy_poison(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    beize_string string;
    beize_string_init(&string);
    const uint8_t text[] = "abcdef";
    CHECK(beize_string_copy(&string, text, 6) == 0);
    CHECK(alloc_probe_live_count == 1);
    const uint8_t expected_slice[] = "cde";
    CHECK(beize_string_copy(&string, string.bytes + 2, 3) == 0);
    CHECK(string.length == 3);
    CHECK(string.length == 3 && bytes_equal(string.bytes, expected_slice, 3));
    CHECK(alloc_probe_live_count == 1);

    alloc_probe_reset();
    alloc_probe_fail_next = true;
    const uint8_t replacement[] = "xyz";
    CHECK(beize_string_copy(&string, replacement, 3) == -1);
    CHECK(string.length == 3);
    CHECK(string.length == 3 && bytes_equal(string.bytes, expected_slice, 3));
    CHECK(alloc_probe_live_count == 1);

    beize_string_free(&string);
    CHECK(alloc_probe_live_count == 0);
}

static void test_concat_cleanup(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    beize_value a;
    beize_value b;
    beize_value_init_string_borrowed(&a, (const uint8_t*)"a", 1);
    beize_value_init_string_borrowed(&b, (const uint8_t*)"b", 1);

    beize_value fresh;
    CHECK(beize_value_concat(&a, &b, &fresh) == 0);
    CHECK(alloc_probe_live_count == 2);
    CHECK(fresh.type == BEIZE_VALUE_STRING && fresh.as.string.owned != NULL);
    beize_value_release(&fresh);
    CHECK(alloc_probe_live_count == 0);

    for (size_t fail_after = 0; fail_after < 2; fail_after++) {
        alloc_probe_reset();
        alloc_probe_fail_after_allocations(fail_after);
        beize_value failed;
        CHECK(beize_value_concat(&a, &b, &failed) == -1);
        CHECK(failed.type == BEIZE_VALUE_NULL);
        CHECK(alloc_probe_live_count == 0);
    }

    beize_value invalid;
    beize_value_init_string_borrowed(&invalid, NULL, 1);
    beize_value rejected;
    CHECK(beize_value_concat(&invalid, &b, &rejected) == -1);
    CHECK(rejected.type == BEIZE_VALUE_NULL);
    CHECK(alloc_probe_live_count == 0);

    alloc_probe_reset();
    CHECK(beize_value_concat_replace(&a, &b, &a) == 0);
    CHECK(alloc_probe_live_count == 2);
    CHECK(a.type == BEIZE_VALUE_STRING && a.as.string.owned != NULL);
    CHECK(beize_value_concat_replace(&a, &b, &a) == 0);
    CHECK(alloc_probe_live_count == 2);
    for (size_t fail_after = 0; fail_after < 2; fail_after++) {
        alloc_probe_reset();
        alloc_probe_fail_after_allocations(fail_after);
        CHECK(beize_value_concat_replace(&a, &b, &a) == -1);
        CHECK(alloc_probe_live_count == 2);
        CHECK(a.type == BEIZE_VALUE_STRING && a.as.string.owned != NULL);
    }
    alloc_probe_reset();
    beize_value_release(&a);
    CHECK(alloc_probe_live_count == 0);
    beize_value_release(&invalid);
}

static void test_compiler_and_vm_cleanup(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    const char* source =
        "i := 0; total := \"\";\n"
        "while (i < 50) {\n"
        "  s := \"a\\0\" + i;\n"
        "  total = total + s;\n"
        "  i = i + 1;\n"
        "}\n"
        "print(total == \"\");\n"
        "print(\"ok\\0\");\n";
    beize_chunk chunk;
    beize_constant_array constants;
    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    beize_compile_error error;
    error.line = 0;
    error.column = 0;
    error.message = NULL;
    bool compiled = beize_compile((const uint8_t*)source, bytes_length(source), &chunk, &constants, &error);
    CHECK(compiled);
    if (compiled) {
        FILE* output = fopen("/dev/null", "wb");
        CHECK(output != NULL);
        if (output != NULL) {
            beize_runtime_error runtime_error;
            bool ran = beize_vm_run(&chunk, &constants, output, &runtime_error);
            CHECK(ran);
            fclose(output);
        }
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
    CHECK(alloc_probe_live_count == 0);
}

static void test_vm_allocation_failure_cleanup(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    const char* source = "a := \"x\" + \"y\"; b := a + \"z\"; print(b);";
    beize_chunk chunk;
    beize_constant_array constants;
    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    beize_compile_error error;
    error.line = 0;
    error.column = 0;
    error.message = NULL;
    bool compiled = beize_compile((const uint8_t*)source, bytes_length(source), &chunk, &constants, &error);
    CHECK(compiled);
    if (!compiled) {
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        return;
    }
    size_t baseline = alloc_probe_live_count;
    for (size_t fail_after = 0; fail_after < 32; fail_after++) {
        alloc_probe_reset();
        alloc_probe_fail_after_allocations(fail_after);
        FILE* output = fopen("/dev/null", "wb");
        CHECK(output != NULL);
        if (output != NULL) {
            beize_runtime_error runtime_error;
            bool ran = beize_vm_run(&chunk, &constants, output, &runtime_error);
            if (fail_after == 0) {
                CHECK(!ran);
                CHECK(runtime_error.message != NULL);
                if (runtime_error.message != NULL) {
                    const uint8_t expected_message[] = "out of memory";
                    CHECK(bytes_length(runtime_error.message) == 13);
                    CHECK(bytes_equal((const uint8_t*)runtime_error.message, expected_message, 13));
                }
            }
            if (fail_after == 31) {
                CHECK(ran);
            }
            fclose(output);
        }
        CHECK(alloc_probe_live_count == baseline);
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
    CHECK(alloc_probe_live_count == 0);
}

static void test_vm_runtime_error_cleanup(void) {
    alloc_probe_reset();
    CHECK(alloc_probe_live_count == 0);
    beize_chunk chunk;
    beize_chunk_init(&chunk);
    CHECK(beize_chunk_append(&chunk, (uint8_t)BEIZE_OP_TRUE, 1) == 0);
    size_t baseline = alloc_probe_live_count;
    FILE* output = fopen("/dev/null", "wb");
    CHECK(output != NULL);
    if (output != NULL) {
        beize_runtime_error runtime_error;
        bool ran = beize_vm_run(&chunk, NULL, output, &runtime_error);
        CHECK(!ran);
        CHECK(runtime_error.message != NULL);
        if (runtime_error.message != NULL) {
            const uint8_t expected_message[] = "unexpected end of bytecode";
            CHECK(bytes_length(runtime_error.message) == 26);
            CHECK(bytes_equal((const uint8_t*)runtime_error.message, expected_message, 26));
        }
        CHECK(alloc_probe_live_count == baseline);
        fclose(output);
    }
    beize_chunk_free(&chunk);
    CHECK(alloc_probe_live_count == 0);
}

static void test_compiler_allocation_failure_cleanup(void) {
    const char* source =
        "x := \"ab\";\n"
        "while (x) {\n"
        "  y := x + \"c\";\n"
        "  print(y);\n"
        "  x = \"\";\n"
        "}\n";
    for (size_t fail_after = 0; fail_after < 80; fail_after++) {
        alloc_probe_reset();
        CHECK(alloc_probe_live_count == 0);
        alloc_probe_fail_after_allocations(fail_after);
        beize_chunk chunk;
        beize_constant_array constants;
        beize_chunk_init(&chunk);
        beize_constant_array_init(&constants);
        beize_compile_error error;
        error.line = 0;
        error.column = 0;
        error.message = NULL;
        bool compiled = beize_compile((const uint8_t*)source, bytes_length(source), &chunk, &constants, &error);
        (void)compiled;
        beize_chunk_free(&chunk);
        beize_constant_array_free(&constants);
        CHECK(alloc_probe_live_count == 0);
    }
}

int main(void) {
    test_constant_alias_poison();
    test_constant_add_string_failures();
    test_builder_relocation_and_alias();
    test_string_copy_poison();
    test_concat_cleanup();
    test_compiler_and_vm_cleanup();
    test_vm_allocation_failure_cleanup();
    test_vm_runtime_error_cleanup();
    test_compiler_allocation_failure_cleanup();

    CHECK(alloc_probe_live_count == 0);
    printf("test_allocator_probe: %d checks, %d failures\n", probe_checks, probe_failures);
    return probe_failures == 0 ? 0 : 1;
}
