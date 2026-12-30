#ifndef BEIZE_STRING
#define BEIZE_STRING

#include "common/types.h"

typedef struct {
    uint8_t* bytes;
    size_t length;
} beize_string;

typedef struct {
    uint8_t* bytes;
    size_t length;
    size_t capacity;
} beize_string_builder;

/*
 * beize_string destinations must be initialized with beize_string_init or
 * previously freed; copy and builder finish release any existing contents.
 */
void beize_string_init(beize_string* string);

void beize_string_free(beize_string* string);

int beize_string_copy(beize_string* string, const uint8_t* bytes, size_t length);

bool beize_string_equals(const beize_string* left, const beize_string* right);

bool beize_string_equals_bytes(const beize_string* string, const uint8_t* bytes, size_t length);

void beize_string_builder_init(beize_string_builder* builder);

void beize_string_builder_free(beize_string_builder* builder);

int beize_string_builder_reserve(beize_string_builder* builder, size_t additional);

int beize_string_builder_append_byte(beize_string_builder* builder, uint8_t byte);

int beize_string_builder_append_bytes(beize_string_builder* builder, const uint8_t* bytes, size_t length);

int beize_string_builder_finish(beize_string_builder* builder, beize_string* string);

#endif
