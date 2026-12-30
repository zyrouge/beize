#include "compiler/disassembler.h"

#include <inttypes.h>
#include <stdio.h>

#include "common/op_code.h"

static void beize_disassemble_write_text(FILE* stream, const char* text) {
    for (size_t i = 0; text[i] != '\0'; i++) {
        fputc((unsigned char)text[i], stream);
    }
}

static void beize_disassemble_write_prefix(FILE* stream, int offset, int line, const char* name) {
    fprintf(stream, "%04d\t%d\t", offset, line);
    beize_disassemble_write_text(stream, name);
}

static void beize_disassemble_write_escaped_byte(FILE* stream, uint8_t byte) {
    switch (byte) {
        case 0x00:
            beize_disassemble_write_text(stream, "\\0");
            return;
        case '\\':
            beize_disassemble_write_text(stream, "\\\\");
            return;
        case '\'':
            beize_disassemble_write_text(stream, "\\'");
            return;
        case '"':
            beize_disassemble_write_text(stream, "\\\"");
            return;
        case '\n':
            beize_disassemble_write_text(stream, "\\n");
            return;
        case '\r':
            beize_disassemble_write_text(stream, "\\r");
            return;
        case '\t':
            beize_disassemble_write_text(stream, "\\t");
            return;
        case '\f':
            beize_disassemble_write_text(stream, "\\f");
            return;
        case '\b':
            beize_disassemble_write_text(stream, "\\b");
            return;
        case '\v':
            beize_disassemble_write_text(stream, "\\v");
            return;
        default:
            if (byte >= 0x20 && byte <= 0x7E) {
                fputc((int)byte, stream);
            } else {
                fprintf(stream, "\\x%02X", (unsigned int)byte);
            }
            return;
    }
}

static int beize_disassemble_constant_instruction(FILE* stream, const beize_chunk* chunk, const beize_constant_array* constants, int offset) {
    int line = chunk->lines[offset];
    beize_disassemble_write_prefix(stream, offset, line, beize_op_code_name(BEIZE_OP_CONSTANT));
    if (chunk->count - offset < 2) {
        beize_disassemble_write_text(stream, "\t<truncated>\n");
        return 1;
    }
    int index = (int)chunk->codes[offset + 1];
    fprintf(stream, "\t%d", index);
    if (constants != NULL && index < constants->count) {
        const beize_constant* constant = &constants->constants[index];
        beize_disassemble_write_text(stream, "\t");
        if (constant->type == BEIZE_CONSTANT_NUMBER) {
            fprintf(stream, "%.17g", constant->as.number);
        } else if (constant->type == BEIZE_CONSTANT_STRING) {
            fputc('"', stream);
            for (size_t i = 0; i < constant->as.string.length; i++) {
                beize_disassemble_write_escaped_byte(stream, constant->as.string.bytes[i]);
            }
            fputc('"', stream);
        } else {
            beize_disassemble_write_text(stream, "<unknown>");
        }
    } else {
        beize_disassemble_write_text(stream, "\t<invalid constant>");
    }
    fputc('\n', stream);
    return 2;
}

static int beize_disassemble_local_instruction(FILE* stream, const beize_chunk* chunk, int offset, beize_op_code op_code) {
    int line = chunk->lines[offset];
    beize_disassemble_write_prefix(stream, offset, line, beize_op_code_name(op_code));
    if (chunk->count - offset < 2) {
        beize_disassemble_write_text(stream, "\t<truncated>\n");
        return 1;
    }
    fprintf(stream, "\t%d\n", (int)chunk->codes[offset + 1]);
    return 2;
}

static int beize_disassemble_instruction_width(uint8_t op_code) {
    if (op_code == (uint8_t)BEIZE_OP_CONSTANT || op_code == (uint8_t)BEIZE_OP_GET_LOCAL || op_code == (uint8_t)BEIZE_OP_SET_LOCAL) {
        return 2;
    }
    if (op_code == (uint8_t)BEIZE_OP_JUMP || op_code == (uint8_t)BEIZE_OP_JUMP_IF_FALSE || op_code == (uint8_t)BEIZE_OP_LOOP) {
        return 3;
    }
    return 1;
}

static int beize_disassemble_jump_instruction(FILE* stream, const beize_chunk* chunk, int offset, beize_op_code op_code) {
    int line = chunk->lines[offset];
    beize_disassemble_write_prefix(stream, offset, line, beize_op_code_name(op_code));
    if (chunk->count - offset < 3) {
        beize_disassemble_write_text(stream, "\t<truncated>\n");
        return 1;
    }
    int64_t distance = ((int64_t)chunk->codes[offset + 1] << 8) | (int64_t)chunk->codes[offset + 2];
    int64_t after_operand = (int64_t)offset + 3;
    int64_t target = op_code == BEIZE_OP_LOOP ? after_operand - distance : after_operand + distance;
    fprintf(stream, "\t%" PRId64 " -> %" PRId64 "\n", distance, target);
    return 3;
}

void beize_disassemble_chunk(FILE* stream, const beize_chunk* chunk, const beize_constant_array* constants) {
    if (stream == NULL || chunk == NULL) {
        return;
    }
    for (int offset = 0; offset < chunk->count;) {
        uint8_t op_code = chunk->codes[offset];
        int width = beize_disassemble_instruction_width(op_code);
        if (chunk->count - offset < width) {
            (void)beize_disassemble_instruction(stream, chunk, constants, offset);
            break;
        }
        int size = beize_disassemble_instruction(stream, chunk, constants, offset);
        if (size <= 0) {
            break;
        }
        offset += size;
    }
}

int beize_disassemble_instruction(FILE* stream, const beize_chunk* chunk, const beize_constant_array* constants, int offset) {
    if (stream == NULL || chunk == NULL || offset < 0 || offset >= chunk->count) {
        return 0;
    }
    uint8_t op_code = chunk->codes[offset];
    if (op_code == (uint8_t)BEIZE_OP_CONSTANT) {
        return beize_disassemble_constant_instruction(stream, chunk, constants, offset);
    }
    if (op_code == (uint8_t)BEIZE_OP_GET_LOCAL || op_code == (uint8_t)BEIZE_OP_SET_LOCAL) {
        return beize_disassemble_local_instruction(stream, chunk, offset, (beize_op_code)op_code);
    }
    if (op_code == (uint8_t)BEIZE_OP_JUMP || op_code == (uint8_t)BEIZE_OP_JUMP_IF_FALSE || op_code == (uint8_t)BEIZE_OP_LOOP) {
        return beize_disassemble_jump_instruction(stream, chunk, offset, (beize_op_code)op_code);
    }
    int line = chunk->lines[offset];
    beize_disassemble_write_prefix(stream, offset, line, beize_op_code_name((beize_op_code)op_code));
    fputc('\n', stream);
    return 1;
}
