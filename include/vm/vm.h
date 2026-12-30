#ifndef BEIZE_VM_VM
#define BEIZE_VM_VM

#include <stdio.h>

#include "common/chunk.h"
#include "common/constant.h"
#include "common/types.h"

#define BEIZE_VM_STACK_CAPACITY 512

typedef struct {
    int line;
    int offset;
    const char* message;
} beize_runtime_error;

/*
 * Executes a compiler-produced chunk. The chunk, constants, and output stream
 * are borrowed; the caller retains ownership. On failure the VM drains its
 * value stack, leaves error populated when provided, and returns false.
 */
bool beize_vm_run(const beize_chunk* chunk, const beize_constant_array* constants, FILE* output, beize_runtime_error* error);

#endif
