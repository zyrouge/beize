#include "common/constant.h"

#include <limits.h>
#include <stdlib.h>

#include "common/darray.h"

void beize_constant_array_init(beize_constant_array* constant_array) {
    constant_array->count = 0;
    constant_array->capacity = 0;
    constant_array->constants = NULL;
}

void beize_constant_array_free(beize_constant_array* constant_array) {
    if (constant_array->constants != NULL) {
        for (int i = 0; i < constant_array->count; i++) {
            if (constant_array->constants[i].type == BEIZE_CONSTANT_STRING) {
                beize_string_free(&constant_array->constants[i].as.string);
            }
        }
    }
    DARRAY_FREE(beize_constant, constant_array->constants, constant_array->capacity);
    beize_constant_array_init(constant_array);
}

static int beize_constant_array_grow(beize_constant_array* constant_array) {
    if (constant_array->capacity < 0 || constant_array->count < 0 || constant_array->count > constant_array->capacity) {
        return -1;
    }
    int old_capacity = constant_array->capacity;
    if (old_capacity > INT_MAX / 2) {
        return -1;
    }
    int new_capacity = DARRAY_GROW_CAPACITY(old_capacity);
    if (new_capacity <= old_capacity) {
        return -1;
    }
    if ((size_t)new_capacity > SIZE_MAX / sizeof(beize_constant)) {
        return -1;
    }
    beize_constant* new_constants = (beize_constant*)malloc(sizeof(beize_constant) * (size_t)new_capacity);
    if (new_constants == NULL) {
        return -1;
    }
    for (int i = 0; i < constant_array->count; i++) {
        new_constants[i] = constant_array->constants[i];
    }
    if (constant_array->constants != NULL) {
        free(constant_array->constants);
    }
    constant_array->constants = new_constants;
    constant_array->capacity = new_capacity;
    return 0;
}

static int beize_constant_array_reserve_one(beize_constant_array* constant_array) {
    if (constant_array == NULL || constant_array->count < 0 || constant_array->capacity < 0 || constant_array->count > constant_array->capacity) {
        return -1;
    }
    if (constant_array->count == INT_MAX) {
        return -1;
    }
    if (constant_array->count >= constant_array->capacity) {
        return beize_constant_array_grow(constant_array);
    }
    return 0;
}

int beize_constant_array_find_string(const beize_constant_array* constant_array, const uint8_t* bytes, size_t length, int* index) {
    if (constant_array == NULL) {
        return -1;
    }
    if (length > 0 && bytes == NULL) {
        return -1;
    }
    if (constant_array->count < 0 || (constant_array->count > 0 && constant_array->constants == NULL)) {
        return -1;
    }
    for (int i = 0; i < constant_array->count; i++) {
        const beize_constant* constant = &constant_array->constants[i];
        if (constant->type != BEIZE_CONSTANT_STRING) {
            continue;
        }
        if (constant->as.string.length != length) {
            continue;
        }
        bool equal = true;
        for (size_t j = 0; j < length; j++) {
            if (constant->as.string.bytes[j] != bytes[j]) {
                equal = false;
                break;
            }
        }
        if (equal) {
            if (index != NULL) {
                *index = i;
            }
            return 0;
        }
    }
    return -1;
}

int beize_constant_array_add_number(beize_constant_array* constant_array, double number, int* index) {
    if (beize_constant_array_reserve_one(constant_array) != 0) {
        return -1;
    }
    int position = constant_array->count;
    beize_constant* constant = &constant_array->constants[position];
    constant->type = BEIZE_CONSTANT_NUMBER;
    constant->as.number = number;
    constant_array->count++;
    if (index != NULL) {
        *index = position;
    }
    return 0;
}

int beize_constant_array_add_string(beize_constant_array* constant_array, const uint8_t* bytes, size_t length, int* index) {
    if (length > 0 && bytes == NULL) {
        return -1;
    }
    int existing = -1;
    if (beize_constant_array_find_string(constant_array, bytes, length, &existing) == 0) {
        if (index != NULL) {
            *index = existing;
        }
        return 0;
    }
    beize_string string;
    beize_string_init(&string);
    if (beize_string_copy(&string, bytes, length) != 0) {
        return -1;
    }
    if (beize_constant_array_reserve_one(constant_array) != 0) {
        beize_string_free(&string);
        return -1;
    }
    int position = constant_array->count;
    constant_array->constants[position].type = BEIZE_CONSTANT_STRING;
    constant_array->constants[position].as.string = string;
    constant_array->count++;
    if (index != NULL) {
        *index = position;
    }
    return 0;
}
