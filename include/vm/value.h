#ifndef BEIZE_VM_VALUE
#define BEIZE_VM_VALUE

#include <stdio.h>

#include "common/beize_string.h"
#include "common/types.h"

typedef enum {
    BEIZE_VALUE_NULL,
    BEIZE_VALUE_BOOLEAN,
    BEIZE_VALUE_NUMBER,
    BEIZE_VALUE_STRING,
} beize_value_type;

typedef struct beize_value_string_object beize_value_string_object;

typedef struct {
    beize_value_type type;
    union {
        bool boolean;
        double number;
        struct {
            const uint8_t* bytes;
            size_t length;
            beize_value_string_object* owned;
        } string;
    } as;
} beize_value;

void beize_value_init_null(beize_value* value);

void beize_value_init_boolean(beize_value* value, bool boolean);

void beize_value_init_number(beize_value* value, double number);

/* Borrowed strings are not reference-counted and must not outlive their source. */
void beize_value_init_string_borrowed(beize_value* value, const uint8_t* bytes, size_t length);

void beize_value_retain(beize_value* value);

void beize_value_release(beize_value* value);

bool beize_value_is_truthy(const beize_value* value);

bool beize_value_equals(const beize_value* left, const beize_value* right);

int beize_value_write(const beize_value* value, FILE* stream);

/* Concatenates the print conversion of both values into a new owned string.
 * result is fresh output storage: it need not be initialized, is not read or
 * released, and must not alias left or right. On success result owns a new
 * string; on failure result is initialized to null when result is non-NULL.
 */
int beize_value_concat(const beize_value* left, const beize_value* right, beize_value* result);

/* Like beize_value_concat, but result must be initialized with
 * beize_value_init_* or previously released, and may alias left or right. On
 * failure result is unchanged; on success any previous result value is released
 * and result owns the new string.
 */
int beize_value_concat_replace(const beize_value* left, const beize_value* right, beize_value* result);

#endif
