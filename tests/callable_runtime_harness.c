#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union test_default_alignment {
    long double floating;
    void *pointer;
    uint64_t integer;
} test_default_alignment;

struct vex_allocator {
    void *context;
    void *(*allocate)(void *context, size_t size, size_t alignment);
    void *(*resize)(void *context, void *pointer, size_t old_size,
                    size_t new_size, size_t alignment);
    void (*deallocate)(void *context, void *pointer, size_t size,
                       size_t alignment);
};

int vex_run_with_allocator(const struct vex_allocator *allocator);

typedef struct test_allocation {
    void *pointer;
    size_t size;
    size_t alignment;
    int active;
} test_allocation;

typedef struct test_allocator_context {
    size_t calls;
    size_t fail_at;
    size_t live_blocks;
    test_allocation allocations[256];
} test_allocator_context;

static int should_fail(test_allocator_context *context) {
    ++context->calls;
    if (context->fail_at != 0u && context->calls == context->fail_at) {
        (void)fprintf(stderr, "VEX_ALLOCATOR_FAILURE_INJECTED=%zu\n", context->calls);
        (void)fflush(stderr);
        return 1;
    }
    return 0;
}

static test_allocation *find_allocation(test_allocator_context *context,
                                        void *pointer) {
    for (size_t index = 0u; index < 256u; ++index) {
        if (context->allocations[index].active &&
            context->allocations[index].pointer == pointer) {
            return &context->allocations[index];
        }
    }
    return NULL;
}

static test_allocation *find_empty_record(test_allocator_context *context) {
    for (size_t index = 0u; index < 256u; ++index) {
        if (!context->allocations[index].active) {
            return &context->allocations[index];
        }
    }
    return NULL;
}

static void *test_allocate(void *opaque, size_t size, size_t alignment) {
    test_allocator_context *context = (test_allocator_context *)opaque;
    if (size == 0u || alignment == 0u ||
        alignment > _Alignof(test_default_alignment) || should_fail(context)) {
        return NULL;
    }
    test_allocation *record = find_empty_record(context);
    if (record == NULL) return NULL;
    void *pointer = malloc(size);
    if (pointer == NULL) return NULL;
    if ((uintptr_t)pointer % alignment != 0u) abort();
    record->pointer = pointer;
    record->size = size;
    record->alignment = alignment;
    record->active = 1;
    ++context->live_blocks;
    return pointer;
}

static void *test_resize(void *opaque, void *pointer, size_t old_size,
                         size_t new_size, size_t alignment) {
    test_allocator_context *context = (test_allocator_context *)opaque;
    if (new_size == 0u || alignment == 0u ||
        alignment > _Alignof(test_default_alignment)) {
        return NULL;
    }

    test_allocation *record = NULL;
    if (pointer == NULL) {
        if (old_size != 0u) abort();
        record = find_empty_record(context);
        if (record == NULL) return NULL;
    } else {
        record = find_allocation(context, pointer);
        if (record == NULL || record->size != old_size ||
            record->alignment != alignment) {
            abort();
        }
    }

    if (should_fail(context)) return NULL;
    void *next = realloc(pointer, new_size);
    if (next == NULL) return NULL;
    if ((uintptr_t)next % alignment != 0u) abort();

    if (pointer == NULL) {
        record->pointer = next;
        record->size = new_size;
        record->alignment = alignment;
        record->active = 1;
        ++context->live_blocks;
    } else {
        record->pointer = next;
        record->size = new_size;
    }
    return next;
}

static void test_deallocate(void *opaque, void *pointer, size_t size,
                            size_t alignment) {
    test_allocator_context *context = (test_allocator_context *)opaque;
    if (pointer == NULL) return;
    test_allocation *record = find_allocation(context, pointer);
    if (record == NULL || record->size != size ||
        record->alignment != alignment) {
        abort();
    }
    record->active = 0;
    record->pointer = NULL;
    if (context->live_blocks == 0u) abort();
    --context->live_blocks;
    free(pointer);
}

int main(int argc, char **argv) {
    test_allocator_context context = {0};
    const struct vex_allocator allocator = {
        &context, test_allocate, test_resize, test_deallocate
    };

    int count_mode = 0;
    int failure_mode = 0;
    if (argc == 2 && strcmp(argv[1], "--count") == 0) {
        count_mode = 1;
    } else if (argc == 2) {
        char *end = NULL;
        const unsigned long long requested = strtoull(argv[1], &end, 10);
        if (argv[1][0] == '\0' || end == argv[1] || *end != '\0' ||
            requested == 0u || requested > (unsigned long long)SIZE_MAX) {
            return 85;
        }
        context.fail_at = (size_t)requested;
        failure_mode = 1;
    } else if (argc != 1) {
        return 85;
    }

    const int first = vex_run_with_allocator(&allocator);
    if (context.live_blocks != 0u) return 84;
    if (first != 0) return 2;

    if (count_mode) {
        (void)printf("ALLOCATOR_CALLS=%zu\n", context.calls);
        return 0;
    }
    if (failure_mode) return 86;

    const int second = vex_run_with_allocator(&allocator);
    if (second != 0 || context.live_blocks != 0u) return 3;
    return 0;
}
