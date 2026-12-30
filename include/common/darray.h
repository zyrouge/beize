#ifndef BEIZE_DARRARY
#define BEIZE_DARRARY

#include "common/types.h"

#define DARRAY_GROW_CAPACITY(capacity) ((size_t)(capacity) < (size_t)8 ? (size_t)8 : (((size_t)(capacity) * (size_t)2) < (size_t)(capacity) ? (size_t)0 : (size_t)(capacity) * (size_t)2))

#define DARRAY_GROW(type, pointer, oldCount, newCount) \
    ((type*)darrary_grow_impl((pointer), sizeof(type), (size_t)(oldCount), (size_t)(newCount)))

#define DARRAY_FREE(type, pointer, oldCount) \
    ((void)darrary_reallocate_impl((pointer), 0, 0))

void* darrary_grow_impl(void* pointer, size_t element_size, size_t old_count, size_t new_count);

void* darrary_reallocate_impl(void* pointer, size_t old_size, size_t new_size);

#endif
