#include "common/beize_string.h"

#include <stdlib.h>

void beize_string_init(beize_string* string) {
    if (string == NULL) {
        return;
    }
    string->bytes = NULL;
    string->length = 0;
}

void beize_string_free(beize_string* string) {
    if (string == NULL) {
        return;
    }
    if (string->bytes != NULL) {
        free(string->bytes);
    }
    beize_string_init(string);
}

int beize_string_copy(beize_string* string, const uint8_t* bytes, size_t length) {
    if (string == NULL) {
        return -1;
    }
    if (length > 0 && bytes == NULL) {
        return -1;
    }
    uint8_t* copy = NULL;
    if (length > 0) {
        copy = (uint8_t*)malloc(length);
        if (copy == NULL) {
            return -1;
        }
        for (size_t i = 0; i < length; i++) {
            copy[i] = bytes[i];
        }
    }
    if (string->bytes != NULL) {
        free(string->bytes);
    }
    string->bytes = copy;
    string->length = length;
    return 0;
}

bool beize_string_equals(const beize_string* left, const beize_string* right) {
    if (left == NULL || right == NULL) {
        return false;
    }
    if (left->length != right->length) {
        return false;
    }
    if (left->length > 0 && (left->bytes == NULL || right->bytes == NULL)) {
        return false;
    }
    for (size_t i = 0; i < left->length; i++) {
        if (left->bytes[i] != right->bytes[i]) {
            return false;
        }
    }
    return true;
}

bool beize_string_equals_bytes(const beize_string* string, const uint8_t* bytes, size_t length) {
    if (string == NULL) {
        return false;
    }
    if (string->length != length) {
        return false;
    }
    if (length > 0 && (string->bytes == NULL || bytes == NULL)) {
        return false;
    }
    for (size_t i = 0; i < length; i++) {
        if (string->bytes[i] != bytes[i]) {
            return false;
        }
    }
    return true;
}

void beize_string_builder_init(beize_string_builder* builder) {
    if (builder == NULL) {
        return;
    }
    builder->bytes = NULL;
    builder->length = 0;
    builder->capacity = 0;
}

void beize_string_builder_free(beize_string_builder* builder) {
    if (builder == NULL) {
        return;
    }
    if (builder->bytes != NULL) {
        free(builder->bytes);
    }
    beize_string_builder_init(builder);
}

int beize_string_builder_reserve(beize_string_builder* builder, size_t additional) {
    if (builder == NULL) {
        return -1;
    }
    if (additional > SIZE_MAX - builder->length) {
        return -1;
    }
    size_t needed = builder->length + additional;
    if (needed <= builder->capacity) {
        return 0;
    }
    size_t new_capacity = builder->capacity < 8 ? 8 : builder->capacity;
    while (new_capacity < needed) {
        if (new_capacity > SIZE_MAX / 2) {
            new_capacity = needed;
            break;
        }
        new_capacity *= 2;
    }
    uint8_t* new_bytes = (uint8_t*)realloc(builder->bytes, new_capacity);
    if (new_bytes == NULL) {
        return -1;
    }
    builder->bytes = new_bytes;
    builder->capacity = new_capacity;
    return 0;
}

int beize_string_builder_append_byte(beize_string_builder* builder, uint8_t byte) {
    if (beize_string_builder_reserve(builder, 1) != 0) {
        return -1;
    }
    builder->bytes[builder->length] = byte;
    builder->length++;
    return 0;
}

int beize_string_builder_append_bytes(beize_string_builder* builder, const uint8_t* bytes, size_t length) {
    if (builder == NULL) {
        return -1;
    }
    if (length == 0) {
        return 0;
    }
    if (bytes == NULL) {
        return -1;
    }
    bool aliases_builder = false;
    size_t source_offset = 0;
    if (builder->bytes != NULL) {
        uintptr_t builder_start = (uintptr_t)builder->bytes;
        uintptr_t source_start = (uintptr_t)bytes;
        if (source_start >= builder_start) {
            uintptr_t offset = source_start - builder_start;
            if (offset < (uintptr_t)builder->capacity) {
                source_offset = (size_t)offset;
                if (length > builder->capacity - source_offset) {
                    return -1;
                }
                aliases_builder = true;
            }
        }
    }
    size_t old_length = builder->length;
    if (beize_string_builder_reserve(builder, length) != 0) {
        return -1;
    }
    if (aliases_builder) {
        bytes = builder->bytes + source_offset;
    }
    uint8_t* destination = builder->bytes + old_length;
    if (aliases_builder && destination > bytes) {
        for (size_t i = length; i > 0; i--) {
            destination[i - 1] = bytes[i - 1];
        }
    } else {
        for (size_t i = 0; i < length; i++) {
            destination[i] = bytes[i];
        }
    }
    builder->length = old_length + length;
    return 0;
}

int beize_string_builder_finish(beize_string_builder* builder, beize_string* string) {
    if (builder == NULL || string == NULL) {
        return -1;
    }
    if (builder->length == 0) {
        beize_string_builder_free(builder);
        beize_string_free(string);
        return 0;
    }
    beize_string_free(string);
    string->bytes = builder->bytes;
    string->length = builder->length;
    beize_string_builder_init(builder);
    return 0;
}
