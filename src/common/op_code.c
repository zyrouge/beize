#include "common/op_code.h"

const char* beize_op_code_name(beize_op_code op_code) {
    switch (op_code) {
        case BEIZE_OP_CONSTANT:
            return "OP_CONSTANT";
        case BEIZE_OP_NULL:
            return "OP_NULL";
        case BEIZE_OP_TRUE:
            return "OP_TRUE";
        case BEIZE_OP_FALSE:
            return "OP_FALSE";
        case BEIZE_OP_NEGATE:
            return "OP_NEGATE";
        case BEIZE_OP_NOT:
            return "OP_NOT";
        case BEIZE_OP_ADD:
            return "OP_ADD";
        case BEIZE_OP_SUBTRACT:
            return "OP_SUBTRACT";
        case BEIZE_OP_MULTIPLY:
            return "OP_MULTIPLY";
        case BEIZE_OP_DIVIDE:
            return "OP_DIVIDE";
        case BEIZE_OP_EQUAL:
            return "OP_EQUAL";
        case BEIZE_OP_LESS:
            return "OP_LESS";
        case BEIZE_OP_GREATER:
            return "OP_GREATER";
        case BEIZE_OP_POP:
            return "OP_POP";
        case BEIZE_OP_PRINT:
            return "OP_PRINT";
        case BEIZE_OP_RETURN:
            return "OP_RETURN";
        case BEIZE_OP_GET_LOCAL:
            return "OP_GET_LOCAL";
        case BEIZE_OP_SET_LOCAL:
            return "OP_SET_LOCAL";
        case BEIZE_OP_JUMP:
            return "OP_JUMP";
        case BEIZE_OP_JUMP_IF_FALSE:
            return "OP_JUMP_IF_FALSE";
        case BEIZE_OP_LOOP:
            return "OP_LOOP";
        default:
            return "OP_?";
    }
}
