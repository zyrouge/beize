#include "common/chunk.h"

#include <limits.h>
#include <stdlib.h>

#include "common/darray.h"

void beize_chunk_init(beize_chunk* chunk) {
    chunk->count = 0;
    chunk->capacity = 0;
    chunk->codes = NULL;
    chunk->lines = NULL;
}

void beize_chunk_free(beize_chunk* chunk) {
    DARRAY_FREE(uint8_t, chunk->codes, chunk->capacity);
    DARRAY_FREE(int, chunk->lines, chunk->capacity);
    beize_chunk_init(chunk);
}

static int beize_chunk_grow(beize_chunk* chunk) {
    if (chunk->capacity < 0 || chunk->count < 0 || chunk->count > chunk->capacity) {
        return -1;
    }
    int old_capacity = chunk->capacity;
    if (old_capacity > INT_MAX / 2) {
        return -1;
    }
    int new_capacity = DARRAY_GROW_CAPACITY(old_capacity);
    if (new_capacity <= old_capacity) {
        return -1;
    }
    if ((size_t)new_capacity > SIZE_MAX / sizeof(uint8_t)) {
        return -1;
    }
    if ((size_t)new_capacity > SIZE_MAX / sizeof(int)) {
        return -1;
    }
    uint8_t* new_codes = (uint8_t*)malloc(sizeof(uint8_t) * (size_t)new_capacity);
    if (new_codes == NULL) {
        return -1;
    }
    int* new_lines = (int*)malloc(sizeof(int) * (size_t)new_capacity);
    if (new_lines == NULL) {
        free(new_codes);
        return -1;
    }
    for (int i = 0; i < chunk->count; i++) {
        new_codes[i] = chunk->codes[i];
        new_lines[i] = chunk->lines[i];
    }
    if (chunk->codes != NULL) {
        free(chunk->codes);
    }
    if (chunk->lines != NULL) {
        free(chunk->lines);
    }
    chunk->codes = new_codes;
    chunk->lines = new_lines;
    chunk->capacity = new_capacity;
    return 0;
}

int beize_chunk_append(beize_chunk* chunk, uint8_t code, int line) {
    if (chunk == NULL || chunk->count < 0 || chunk->capacity < 0 || chunk->count > chunk->capacity) {
        return -1;
    }
    if (chunk->count == INT_MAX) {
        return -1;
    }
    if (chunk->capacity < chunk->count + 1) {
        if (beize_chunk_grow(chunk) != 0) {
            return -1;
        }
    }
    chunk->codes[chunk->count] = code;
    chunk->lines[chunk->count] = line;
    chunk->count++;
    return 0;
}
