#ifndef BEIZE_DISASSEMBLER
#define BEIZE_DISASSEMBLER

#include <stdio.h>

#include "common/chunk.h"
#include "common/constant.h"

void beize_disassemble_chunk(FILE* stream, const beize_chunk* chunk, const beize_constant_array* constants);

int beize_disassemble_instruction(FILE* stream, const beize_chunk* chunk, const beize_constant_array* constants, int offset);

#endif
