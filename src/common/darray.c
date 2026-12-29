#include "common/darray.h"

#include <stdlib.h>

void* darrary_grow_impl(void* pointer, size_t element_size, size_t old_count, size_t new_count) {
    if (element_size == 0) {
        return NULL;
    }
    if (new_count == 0 || new_count < old_count) {
        return NULL;
    }
    if (old_count > SIZE_MAX / element_size) {
        return NULL;
    }
    if (new_count > SIZE_MAX / element_size) {
        return NULL;
    }
    size_t old_size = element_size * old_count;
    size_t new_size = element_size * new_count;
    return darrary_reallocate_impl(pointer, old_size, new_size);
}

void* darrary_reallocate_impl(void* pointer, size_t old_size, size_t new_size) {
    (void)old_size;
    if (new_size == 0) {
        free(pointer);
        return NULL;
    }
    void* result = realloc(pointer, new_size);
    return result;
}
