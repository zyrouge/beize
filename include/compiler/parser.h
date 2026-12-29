#ifndef BEIZE_PARSER
#define BEIZE_PARSER

#include "common/chunk.h"
#include "common/constant.h"
#include "common/types.h"

typedef struct {
    size_t line;
    size_t column;
    const char* message;
} beize_compile_error;

/* Outputs are initialized by beize_compile; on failure they are freed and left initialized and empty. */
bool beize_compile(const uint8_t* source, size_t length, beize_chunk* chunk, beize_constant_array* constants, beize_compile_error* error);

#endif
