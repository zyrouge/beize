#ifndef BEIZE_OP_CODE
#define BEIZE_OP_CODE

#include "common/types.h"

typedef enum {
    BEIZE_OP_CONSTANT,
    BEIZE_OP_NULL,
    BEIZE_OP_TRUE,
    BEIZE_OP_FALSE,
    BEIZE_OP_NEGATE,
    BEIZE_OP_NOT,
    BEIZE_OP_ADD,
    BEIZE_OP_SUBTRACT,
    BEIZE_OP_MULTIPLY,
    BEIZE_OP_DIVIDE,
    BEIZE_OP_EQUAL,
    BEIZE_OP_LESS,
    BEIZE_OP_GREATER,
    BEIZE_OP_POP,
    BEIZE_OP_PRINT,
    BEIZE_OP_RETURN,
    BEIZE_OP_GET_LOCAL,
    BEIZE_OP_SET_LOCAL,
    BEIZE_OP_JUMP,
    BEIZE_OP_JUMP_IF_FALSE,
    BEIZE_OP_LOOP,
} beize_op_code;

const char* beize_op_code_name(beize_op_code op_code);

#endif
