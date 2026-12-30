#include "vm/vm.h"

#include <limits.h>
#include <stdlib.h>

#include "common/op_code.h"
#include "vm/value.h"

typedef struct {
    const beize_chunk* chunk;
    const beize_constant_array* constants;
    FILE* output;
    beize_runtime_error* error;
    beize_value stack[BEIZE_VM_STACK_CAPACITY];
    int stack_count;
    int ip;
    int instruction_offset;
    uint8_t* boundaries;
} beize_vm;

static uint64_t vm_double_bits(double value) {
    union {
        double value;
        uint64_t bits;
    } converter;
    converter.value = value;
    return converter.bits;
}

static double vm_double_from_bits(uint64_t bits) {
    union {
        uint64_t bits;
        double value;
    } converter;
    converter.bits = bits;
    return converter.value;
}

static double vm_divide_numbers(double left, double right) {
    if (right == 0.0) {
        if (left == 0.0 || left != left) {
            return vm_double_from_bits(0x7FF8000000000000ULL);
        }
        bool negative = ((vm_double_bits(left) >> 63) != 0) ^ ((vm_double_bits(right) >> 63) != 0);
        return vm_double_from_bits(negative ? 0xFFF0000000000000ULL : 0x7FF0000000000000ULL);
    }
    return left / right;
}

static bool vm_finish(beize_vm* vm, bool success) {
    for (int i = 0; i < vm->stack_count; i++) {
        beize_value_release(&vm->stack[i]);
    }
    vm->stack_count = 0;
    return success;
}

static void vm_fail(beize_vm* vm, const char* message) {
    if (vm->error == NULL) {
        return;
    }
    int line = 1;
    int offset = vm->instruction_offset;
    if (vm->chunk != NULL && offset >= 0 && offset < vm->chunk->count && vm->chunk->lines != NULL) {
        line = vm->chunk->lines[offset];
    } else if (offset < 0) {
        offset = 0;
    }
    vm->error->line = line;
    vm->error->offset = offset;
    vm->error->message = message;
}

static bool vm_abort(beize_vm* vm, const char* message) {
    vm_fail(vm, message);
    return vm_finish(vm, false);
}

static bool vm_push_copy(beize_vm* vm, const beize_value* value) {
    if (vm->stack_count >= BEIZE_VM_STACK_CAPACITY) {
        return vm_abort(vm, "stack overflow");
    }
    beize_value* slot = &vm->stack[vm->stack_count];
    *slot = *value;
    beize_value_retain(slot);
    vm->stack_count++;
    return true;
}

static bool vm_push_take(beize_vm* vm, beize_value value) {
    if (vm->stack_count >= BEIZE_VM_STACK_CAPACITY) {
        beize_value_release(&value);
        return vm_abort(vm, "stack overflow");
    }
    vm->stack[vm->stack_count] = value;
    vm->stack_count++;
    return true;
}

static void vm_replace_top_two(beize_vm* vm, beize_value result) {
    beize_value_release(&vm->stack[vm->stack_count - 1]);
    beize_value_release(&vm->stack[vm->stack_count - 2]);
    vm->stack[vm->stack_count - 2] = result;
    beize_value_init_null(&vm->stack[vm->stack_count - 1]);
    vm->stack_count--;
}

static void vm_replace_top(beize_vm* vm, beize_value result) {
    beize_value_release(&vm->stack[vm->stack_count - 1]);
    vm->stack[vm->stack_count - 1] = result;
}

static bool vm_read_byte(beize_vm* vm, uint8_t* out) {
    if (vm->ip < 0 || vm->ip >= vm->chunk->count) {
        return false;
    }
    *out = vm->chunk->codes[vm->ip];
    vm->ip++;
    return true;
}

static bool vm_read_short_be(beize_vm* vm, int* out) {
    if (vm->ip < 0 || vm->ip >= vm->chunk->count || vm->chunk->count - vm->ip < 2) {
        return false;
    }
    *out = ((int)vm->chunk->codes[vm->ip] << 8) | (int)vm->chunk->codes[vm->ip + 1];
    vm->ip += 2;
    return true;
}

static uint8_t* vm_build_boundaries(const beize_chunk* chunk) {
    if (chunk->count <= 0) {
        return NULL;
    }
    uint8_t* boundaries = (uint8_t*)malloc((size_t)chunk->count);
    if (boundaries == NULL) {
        return NULL;
    }
    for (int i = 0; i < chunk->count; i++) {
        boundaries[i] = 0;
    }
    int offset = 0;
    while (offset < chunk->count) {
        boundaries[offset] = 1;
        uint8_t op_code = chunk->codes[offset];
        int size = 1;
        switch (op_code) {
            case BEIZE_OP_CONSTANT:
            case BEIZE_OP_GET_LOCAL:
            case BEIZE_OP_SET_LOCAL:
                size = 2;
                break;
            case BEIZE_OP_JUMP:
            case BEIZE_OP_JUMP_IF_FALSE:
            case BEIZE_OP_LOOP:
                size = 3;
                break;
            default:
                if (op_code > (uint8_t)BEIZE_OP_LOOP) {
                    return boundaries;
                }
                break;
        }
        if (size > chunk->count - offset) {
            return boundaries;
        }
        offset += size;
    }
    return boundaries;
}

static bool vm_jump_target_valid(const beize_vm* vm, int target) {
    return target >= 0 && target < vm->chunk->count && vm->boundaries[target] != 0;
}

static bool vm_execute(beize_vm* vm) {
    const beize_chunk* chunk = vm->chunk;
    for (;;) {
        if (vm->ip < 0 || vm->ip >= chunk->count) {
            vm->instruction_offset = chunk->count > 0 ? chunk->count - 1 : 0;
            return vm_abort(vm, "unexpected end of bytecode");
        }
        vm->instruction_offset = vm->ip;
        uint8_t op_code = chunk->codes[vm->ip];
        vm->ip++;
        switch (op_code) {
            case BEIZE_OP_CONSTANT: {
                uint8_t index = 0;
                if (!vm_read_byte(vm, &index)) {
                    return vm_abort(vm, "truncated instruction");
                }
                if (vm->constants == NULL || (int)index >= vm->constants->count) {
                    return vm_abort(vm, "invalid constant index");
                }
                const beize_constant* constant = &vm->constants->constants[index];
                beize_value value;
                if (constant->type == BEIZE_CONSTANT_NUMBER) {
                    beize_value_init_number(&value, constant->as.number);
                } else if (constant->type == BEIZE_CONSTANT_STRING) {
                    beize_value_init_string_borrowed(&value, constant->as.string.bytes, constant->as.string.length);
                } else {
                    return vm_abort(vm, "invalid constant");
                }
                if (!vm_push_take(vm, value)) {
                    return false;
                }
                break;
            }
            case BEIZE_OP_NULL: {
                beize_value value;
                beize_value_init_null(&value);
                if (!vm_push_take(vm, value)) {
                    return false;
                }
                break;
            }
            case BEIZE_OP_TRUE: {
                beize_value value;
                beize_value_init_boolean(&value, true);
                if (!vm_push_take(vm, value)) {
                    return false;
                }
                break;
            }
            case BEIZE_OP_FALSE: {
                beize_value value;
                beize_value_init_boolean(&value, false);
                if (!vm_push_take(vm, value)) {
                    return false;
                }
                break;
            }
            case BEIZE_OP_NEGATE: {
                if (vm->stack_count <= 0) {
                    return vm_abort(vm, "stack underflow");
                }
                beize_value* top = &vm->stack[vm->stack_count - 1];
                if (top->type != BEIZE_VALUE_NUMBER) {
                    return vm_abort(vm, "operand must be a number");
                }
                beize_value result;
                beize_value_init_number(&result, -top->as.number);
                vm_replace_top(vm, result);
                break;
            }
            case BEIZE_OP_NOT: {
                if (vm->stack_count <= 0) {
                    return vm_abort(vm, "stack underflow");
                }
                beize_value result;
                beize_value_init_boolean(&result, !beize_value_is_truthy(&vm->stack[vm->stack_count - 1]));
                vm_replace_top(vm, result);
                break;
            }
            case BEIZE_OP_ADD: {
                if (vm->stack_count < 2) {
                    return vm_abort(vm, "stack underflow");
                }
                beize_value* left = &vm->stack[vm->stack_count - 2];
                beize_value* right = &vm->stack[vm->stack_count - 1];
                if (left->type == BEIZE_VALUE_STRING || right->type == BEIZE_VALUE_STRING) {
                    beize_value result;
                    if (beize_value_concat(left, right, &result) != 0) {
                        return vm_abort(vm, "out of memory");
                    }
                    vm_replace_top_two(vm, result);
                } else if (left->type == BEIZE_VALUE_NUMBER && right->type == BEIZE_VALUE_NUMBER) {
                    beize_value result;
                    beize_value_init_number(&result, left->as.number + right->as.number);
                    vm_replace_top_two(vm, result);
                } else {
                    return vm_abort(vm, "operands must be numbers or strings");
                }
                break;
            }
            case BEIZE_OP_SUBTRACT:
            case BEIZE_OP_MULTIPLY:
            case BEIZE_OP_DIVIDE:
            case BEIZE_OP_LESS:
            case BEIZE_OP_GREATER: {
                if (vm->stack_count < 2) {
                    return vm_abort(vm, "stack underflow");
                }
                beize_value* left = &vm->stack[vm->stack_count - 2];
                beize_value* right = &vm->stack[vm->stack_count - 1];
                if (left->type != BEIZE_VALUE_NUMBER || right->type != BEIZE_VALUE_NUMBER) {
                    return vm_abort(vm, "operands must be numbers");
                }
                beize_value result;
                if (op_code == BEIZE_OP_SUBTRACT) {
                    beize_value_init_number(&result, left->as.number - right->as.number);
                } else if (op_code == BEIZE_OP_MULTIPLY) {
                    beize_value_init_number(&result, left->as.number * right->as.number);
                } else if (op_code == BEIZE_OP_DIVIDE) {
                    beize_value_init_number(&result, vm_divide_numbers(left->as.number, right->as.number));
                } else if (op_code == BEIZE_OP_LESS) {
                    beize_value_init_boolean(&result, left->as.number < right->as.number);
                } else {
                    beize_value_init_boolean(&result, left->as.number > right->as.number);
                }
                vm_replace_top_two(vm, result);
                break;
            }
            case BEIZE_OP_EQUAL: {
                if (vm->stack_count < 2) {
                    return vm_abort(vm, "stack underflow");
                }
                beize_value* left = &vm->stack[vm->stack_count - 2];
                beize_value* right = &vm->stack[vm->stack_count - 1];
                beize_value result;
                beize_value_init_boolean(&result, beize_value_equals(left, right));
                vm_replace_top_two(vm, result);
                break;
            }
            case BEIZE_OP_POP: {
                if (vm->stack_count <= 0) {
                    return vm_abort(vm, "stack underflow");
                }
                vm->stack_count--;
                beize_value_release(&vm->stack[vm->stack_count]);
                break;
            }
            case BEIZE_OP_PRINT: {
                if (vm->stack_count <= 0) {
                    return vm_abort(vm, "stack underflow");
                }
                if (beize_value_write(&vm->stack[vm->stack_count - 1], vm->output) != 0) {
                    return vm_abort(vm, "failed to write output");
                }
                if (fputc('\n', vm->output) == EOF) {
                    return vm_abort(vm, "failed to write output");
                }
                vm->stack_count--;
                beize_value_release(&vm->stack[vm->stack_count]);
                break;
            }
            case BEIZE_OP_GET_LOCAL: {
                uint8_t slot = 0;
                if (!vm_read_byte(vm, &slot)) {
                    return vm_abort(vm, "truncated instruction");
                }
                if ((int)slot >= vm->stack_count) {
                    return vm_abort(vm, "invalid local slot");
                }
                if (!vm_push_copy(vm, &vm->stack[slot])) {
                    return false;
                }
                break;
            }
            case BEIZE_OP_SET_LOCAL: {
                uint8_t slot = 0;
                if (!vm_read_byte(vm, &slot)) {
                    return vm_abort(vm, "truncated instruction");
                }
                if (vm->stack_count <= 0) {
                    return vm_abort(vm, "stack underflow");
                }
                if ((int)slot >= vm->stack_count) {
                    return vm_abort(vm, "invalid local slot");
                }
                beize_value* source = &vm->stack[vm->stack_count - 1];
                beize_value* destination = &vm->stack[slot];
                if (destination != source) {
                    beize_value_retain(source);
                    beize_value_release(destination);
                    *destination = *source;
                }
                break;
            }
            case BEIZE_OP_JUMP: {
                int distance = 0;
                if (!vm_read_short_be(vm, &distance)) {
                    return vm_abort(vm, "truncated instruction");
                }
                if (distance > INT_MAX - vm->ip) {
                    return vm_abort(vm, "invalid jump target");
                }
                int target = vm->ip + distance;
                if (!vm_jump_target_valid(vm, target)) {
                    return vm_abort(vm, "invalid jump target");
                }
                vm->ip = target;
                break;
            }
            case BEIZE_OP_JUMP_IF_FALSE: {
                int distance = 0;
                if (!vm_read_short_be(vm, &distance)) {
                    return vm_abort(vm, "truncated instruction");
                }
                if (distance > INT_MAX - vm->ip) {
                    return vm_abort(vm, "invalid jump target");
                }
                int target = vm->ip + distance;
                if (!vm_jump_target_valid(vm, target)) {
                    return vm_abort(vm, "invalid jump target");
                }
                if (vm->stack_count <= 0) {
                    return vm_abort(vm, "stack underflow");
                }
                if (!beize_value_is_truthy(&vm->stack[vm->stack_count - 1])) {
                    vm->ip = target;
                }
                break;
            }
            case BEIZE_OP_LOOP: {
                int distance = 0;
                if (!vm_read_short_be(vm, &distance)) {
                    return vm_abort(vm, "truncated instruction");
                }
                if (distance <= 0) {
                    return vm_abort(vm, "invalid jump target");
                }
                int target = vm->ip - distance;
                if (!vm_jump_target_valid(vm, target)) {
                    return vm_abort(vm, "invalid jump target");
                }
                vm->ip = target;
                break;
            }
            case BEIZE_OP_RETURN:
                return vm_finish(vm, true);
            default:
                return vm_abort(vm, "invalid opcode");
        }
    }
}

bool beize_vm_run(const beize_chunk* chunk, const beize_constant_array* constants, FILE* output, beize_runtime_error* error) {
    if (error != NULL) {
        error->line = 1;
        error->offset = 0;
        error->message = NULL;
    }
    if (chunk == NULL || output == NULL || chunk->count < 0 || (chunk->count > 0 && (chunk->codes == NULL || chunk->lines == NULL))) {
        if (error != NULL) {
            error->message = "invalid vm arguments";
        }
        return false;
    }
    beize_vm vm;
    vm.chunk = chunk;
    vm.constants = constants;
    vm.output = output;
    vm.error = error;
    vm.stack_count = 0;
    vm.ip = 0;
    vm.instruction_offset = 0;
    vm.boundaries = NULL;
    if (chunk->count > 0) {
        vm.boundaries = vm_build_boundaries(chunk);
        if (vm.boundaries == NULL) {
            vm_fail(&vm, "out of memory");
            return false;
        }
    }
    bool succeeded = vm_execute(&vm);
    free(vm.boundaries);
    return succeeded;
}
