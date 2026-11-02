// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct Allocation {
    struct Allocation *next;
    max_align_t alignment;
};

void fail(Context *ctx, int code, size_t line, size_t column,
          const char *message) {
    if (ctx->error)
        return;
    ctx->error = code;
    ctx->line = line;
    ctx->column = column;
    snprintf(ctx->message, sizeof ctx->message, "%s", message);
}

void *mem_alloc(Context *ctx, size_t size) {
    if (ctx->error)
        return NULL;
    if (size > SIZE_MAX - sizeof(Allocation)) {
        fail(ctx, 99, 0, 0, "allocation size overflow");
        return NULL;
    }
    Allocation *a = calloc(1, sizeof *a + size);
    if (!a) {
        fail(ctx, 99, 0, 0, "out of memory");
        return NULL;
    }
    a->next = ctx->allocations;
    ctx->allocations = a;
    return a + 1;
}

char *mem_string(Context *ctx, const char *data, size_t length) {
    if (length == SIZE_MAX) {
        fail(ctx, 99, 0, 0, "string size overflow");
        return NULL;
    }
    char *s = mem_alloc(ctx, length + 1);
    if (s)
        memcpy(s, data, length);
    return s;
}

void context_destroy(Context *ctx) {
    Allocation *a = ctx->allocations;
    while (a) {
        Allocation *next = a->next;
        free(a);
        a = next;
    }
    ctx->allocations = NULL;
}
