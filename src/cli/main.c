#include <stdio.h>
#include <stdlib.h>

#include "common/chunk.h"
#include "common/constant.h"
#include "common/types.h"
#include "compiler/disassembler.h"
#include "compiler/parser.h"

static int beize_cli_read_file(const char* path, uint8_t** out_data, size_t* out_length) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        fprintf(stderr, "error: could not open file\n");
        return 1;
    }
    size_t capacity = 1024;
    size_t length = 0;
    uint8_t* data = (uint8_t*)malloc(capacity);
    if (data == NULL) {
        fclose(file);
        fprintf(stderr, "error: out of memory\n");
        return 1;
    }
    for (;;) {
        if (length == capacity) {
            if (capacity > SIZE_MAX / 2) {
                free(data);
                fclose(file);
                fprintf(stderr, "error: file too large\n");
                return 1;
            }
            size_t new_capacity = capacity * 2;
            uint8_t* new_data = (uint8_t*)realloc(data, new_capacity);
            if (new_data == NULL) {
                free(data);
                fclose(file);
                fprintf(stderr, "error: out of memory\n");
                return 1;
            }
            data = new_data;
            capacity = new_capacity;
        }
        size_t available = capacity - length;
        size_t read_count = fread(data + length, 1, available, file);
        length += read_count;
        if (read_count < available) {
            if (ferror(file)) {
                free(data);
                fclose(file);
                fprintf(stderr, "error: could not read file\n");
                return 1;
            }
            break;
        }
    }
    fclose(file);
    *out_data = data;
    *out_length = length;
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        return 0;
    }
    uint8_t* source = NULL;
    size_t length = 0;
    if (beize_cli_read_file(argv[1], &source, &length) != 0) {
        return 1;
    }
    beize_chunk chunk;
    beize_constant_array constants;
    beize_chunk_init(&chunk);
    beize_constant_array_init(&constants);
    beize_compile_error error;
    bool compiled = beize_compile(source, length, &chunk, &constants, &error);
    free(source);
    int exit_code = 0;
    if (compiled) {
        beize_disassemble_chunk(stdout, &chunk, &constants);
        /*
         * Closed pipes keep the default SIGPIPE termination with no diagnostic.
         * Deferred write failures such as /dev/full reach this check: exit 1 and
         * print "error: failed to write output" to stderr.
         */
        if (fflush(stdout) != 0 || ferror(stdout)) {
            fprintf(stderr, "error: failed to write output\n");
            exit_code = 1;
        }
    } else {
        size_t line = error.line == 0 ? 1 : error.line;
        size_t column = error.column == 0 ? 1 : error.column;
        const char* message = error.message != NULL ? error.message : "compile error";
        fprintf(stderr, "%zu:%zu: error: ", line, column);
        for (size_t i = 0; message[i] != '\0'; i++) {
            fputc((unsigned char)message[i], stderr);
        }
        fputc('\n', stderr);
        exit_code = 1;
    }
    beize_chunk_free(&chunk);
    beize_constant_array_free(&constants);
    return exit_code;
}
