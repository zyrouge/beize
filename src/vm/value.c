#include "vm/value.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>

struct beize_value_string_object {
    size_t ref_count;
    beize_string string;
};

void beize_value_init_null(beize_value* value) {
    if (value == NULL) {
        return;
    }
    value->type = BEIZE_VALUE_NULL;
    value->as.boolean = false;
    value->as.number = 0.0;
    value->as.string.bytes = NULL;
    value->as.string.length = 0;
    value->as.string.owned = NULL;
}

void beize_value_init_boolean(beize_value* value, bool boolean) {
    if (value == NULL) {
        return;
    }
    beize_value_init_null(value);
    value->type = BEIZE_VALUE_BOOLEAN;
    value->as.boolean = boolean;
}

void beize_value_init_number(beize_value* value, double number) {
    if (value == NULL) {
        return;
    }
    beize_value_init_null(value);
    value->type = BEIZE_VALUE_NUMBER;
    value->as.number = number;
}

void beize_value_init_string_borrowed(beize_value* value, const uint8_t* bytes, size_t length) {
    if (value == NULL) {
        return;
    }
    beize_value_init_null(value);
    value->type = BEIZE_VALUE_STRING;
    value->as.string.bytes = bytes;
    value->as.string.length = length;
    value->as.string.owned = NULL;
}

void beize_value_retain(beize_value* value) {
    if (value == NULL || value->type != BEIZE_VALUE_STRING || value->as.string.owned == NULL) {
        return;
    }
    if (value->as.string.owned->ref_count < SIZE_MAX) {
        value->as.string.owned->ref_count++;
    }
}

void beize_value_release(beize_value* value) {
    if (value == NULL) {
        return;
    }
    if (value->type == BEIZE_VALUE_STRING && value->as.string.owned != NULL) {
        beize_value_string_object* object = value->as.string.owned;
        value->as.string.owned = NULL;
        value->as.string.bytes = NULL;
        value->as.string.length = 0;
        value->type = BEIZE_VALUE_NULL;
        if (object->ref_count > 1) {
            object->ref_count--;
        } else {
            beize_string_free(&object->string);
            free(object);
        }
        return;
    }
    beize_value_init_null(value);
}

bool beize_value_is_truthy(const beize_value* value) {
    if (value == NULL) {
        return false;
    }
    switch (value->type) {
        case BEIZE_VALUE_NULL:
            return false;
        case BEIZE_VALUE_BOOLEAN:
            return value->as.boolean;
        case BEIZE_VALUE_NUMBER:
            return value->as.number != 0.0;
        case BEIZE_VALUE_STRING:
            return value->as.string.length != 0;
        default:
            return false;
    }
}

bool beize_value_equals(const beize_value* left, const beize_value* right) {
    if (left == NULL || right == NULL) {
        return left == right;
    }
    if (left->type != right->type) {
        return false;
    }
    switch (left->type) {
        case BEIZE_VALUE_NULL:
            return true;
        case BEIZE_VALUE_BOOLEAN:
            return left->as.boolean == right->as.boolean;
        case BEIZE_VALUE_NUMBER:
            return left->as.number == right->as.number;
        case BEIZE_VALUE_STRING: {
            size_t length = left->as.string.length;
            if (length != right->as.string.length) {
                return false;
            }
            if (length == 0) {
                return true;
            }
            if (left->as.string.bytes == NULL || right->as.string.bytes == NULL) {
                return false;
            }
            for (size_t i = 0; i < length; i++) {
                if (left->as.string.bytes[i] != right->as.string.bytes[i]) {
                    return false;
                }
            }
            return true;
        }
        default:
            return false;
    }
}

static void value_copy_short_text(char* buffer, size_t* length, const char* text, size_t text_length) {
    for (size_t i = 0; i < text_length; i++) {
        buffer[i] = text[i];
    }
    *length = text_length;
}

static int value_format_number(double number, char* buffer, size_t capacity, size_t* out_length) {
    if (number != number) {
        value_copy_short_text(buffer, out_length, "NaN", 3);
        return 0;
    }
    if (number > DBL_MAX) {
        value_copy_short_text(buffer, out_length, "Infinity", 8);
        return 0;
    }
    if (number < -DBL_MAX) {
        value_copy_short_text(buffer, out_length, "-Infinity", 9);
        return 0;
    }
    int written = snprintf(buffer, capacity, "%.17g", number);
    if (written < 0 || (size_t)written >= capacity) {
        return -1;
    }
    *out_length = (size_t)written;
    return 0;
}

static int value_write_bytes(FILE* stream, const uint8_t* bytes, size_t length) {
    if (length == 0) {
        return 0;
    }
    if (bytes == NULL) {
        return -1;
    }
    return fwrite(bytes, 1, length, stream) == length ? 0 : -1;
}

int beize_value_write(const beize_value* value, FILE* stream) {
    if (value == NULL || stream == NULL) {
        return -1;
    }
    switch (value->type) {
        case BEIZE_VALUE_NULL:
            return value_write_bytes(stream, (const uint8_t*)"null", 4);
        case BEIZE_VALUE_BOOLEAN:
            if (value->as.boolean) {
                return value_write_bytes(stream, (const uint8_t*)"true", 4);
            }
            return value_write_bytes(stream, (const uint8_t*)"false", 5);
        case BEIZE_VALUE_NUMBER: {
            char buffer[64];
            size_t length = 0;
            if (value_format_number(value->as.number, buffer, sizeof(buffer), &length) != 0) {
                return -1;
            }
            return value_write_bytes(stream, (const uint8_t*)buffer, length);
        }
        case BEIZE_VALUE_STRING:
            return value_write_bytes(stream, value->as.string.bytes, value->as.string.length);
        default:
            return -1;
    }
}

static int value_append_text(const beize_value* value, beize_string_builder* builder) {
    switch (value->type) {
        case BEIZE_VALUE_NULL:
            return beize_string_builder_append_bytes(builder, (const uint8_t*)"null", 4);
        case BEIZE_VALUE_BOOLEAN:
            if (value->as.boolean) {
                return beize_string_builder_append_bytes(builder, (const uint8_t*)"true", 4);
            }
            return beize_string_builder_append_bytes(builder, (const uint8_t*)"false", 5);
        case BEIZE_VALUE_NUMBER: {
            char buffer[64];
            size_t length = 0;
            if (value_format_number(value->as.number, buffer, sizeof(buffer), &length) != 0) {
                return -1;
            }
            return beize_string_builder_append_bytes(builder, (const uint8_t*)buffer, length);
        }
        case BEIZE_VALUE_STRING:
            if (value->as.string.length > 0 && value->as.string.bytes == NULL) {
                return -1;
            }
            return beize_string_builder_append_bytes(builder, value->as.string.bytes, value->as.string.length);
        default:
            return -1;
    }
}

static int value_concat_build(const beize_value* left, const beize_value* right, beize_value* result) {
    beize_value_init_null(result);
    if (left == NULL || right == NULL) {
        return -1;
    }
    beize_string_builder builder;
    beize_string_builder_init(&builder);
    if (value_append_text(left, &builder) != 0 || value_append_text(right, &builder) != 0) {
        beize_string_builder_free(&builder);
        return -1;
    }
    beize_value_string_object* object = (beize_value_string_object*)malloc(sizeof(beize_value_string_object));
    if (object == NULL) {
        beize_string_builder_free(&builder);
        return -1;
    }
    object->ref_count = 1;
    beize_string_init(&object->string);
    if (beize_string_builder_finish(&builder, &object->string) != 0) {
        beize_string_free(&object->string);
        beize_string_builder_free(&builder);
        free(object);
        return -1;
    }
    result->type = BEIZE_VALUE_STRING;
    result->as.string.bytes = object->string.bytes;
    result->as.string.length = object->string.length;
    result->as.string.owned = object;
    return 0;
}

int beize_value_concat(const beize_value* left, const beize_value* right, beize_value* result) {
    if (result == NULL) {
        return -1;
    }
    beize_value concatenated;
    int status = value_concat_build(left, right, &concatenated);
    *result = concatenated;
    return status;
}

int beize_value_concat_replace(const beize_value* left, const beize_value* right, beize_value* result) {
    if (result == NULL) {
        return -1;
    }
    beize_value concatenated;
    if (value_concat_build(left, right, &concatenated) != 0) {
        return -1;
    }
    beize_value_release(result);
    *result = concatenated;
    return 0;
}
