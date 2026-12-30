#ifndef BEIZE_PARSER
#define BEIZE_PARSER

#include "common/chunk.h"
#include "common/constant.h"
#include "common/types.h"

#define BEIZE_MAX_EXPRESSION_DEPTH 128
#define BEIZE_MAX_STATEMENT_DEPTH 128
/* Shared recursion budget for nested statements and expressions. */
#define BEIZE_MAX_COMBINED_DEPTH 130
#define BEIZE_MAX_LOCALS 256

typedef struct {
    size_t line;
    size_t column;
    const char* message;
} beize_compile_error;

/*
 * chunk and constants must be initialized with beize_chunk_init /
 * beize_constant_array_init (or previously freed). Existing output storage is
 * kept alive until parsing completes, so source may alias bytes owned by the
 * previous chunk or constants (for example a prior string constant). Old
 * outputs are released afterward. On success the caller owns the new outputs;
 * on failure, or on invalid arguments, valid outputs are freed and left
 * initialized and empty. Callers must free outputs when done, and freeing
 * after a failure is safe.
 */
bool beize_compile(const uint8_t* source, size_t length, beize_chunk* chunk, beize_constant_array* constants, beize_compile_error* error);

#endif
