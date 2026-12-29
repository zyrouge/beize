#ifndef BEIZE_CONSTANT
#define BEIZE_CONSTANT

#include "common/beize_string.h"
#include "common/types.h"

typedef enum {
    BEIZE_CONSTANT_NUMBER,
    BEIZE_CONSTANT_STRING,
} beize_constant_type;

typedef struct {
    beize_constant_type type;
    union {
        double number;
        beize_string string;
    } as;
} beize_constant;

typedef struct {
    int count;
    int capacity;
    beize_constant* constants;
} beize_constant_array;

void beize_constant_array_init(beize_constant_array* constant_array);

void beize_constant_array_free(beize_constant_array* constant_array);

int beize_constant_array_find_string(const beize_constant_array* constant_array, const uint8_t* bytes, size_t length, int* index);

int beize_constant_array_add_number(beize_constant_array* constant_array, double number, int* index);

int beize_constant_array_add_string(beize_constant_array* constant_array, const uint8_t* bytes, size_t length, int* index);

#endif
