#include "utils.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_context_init(void) {
    Context ctx = {0};
    assert(ctx.error == 0);
    assert(ctx.allocations == NULL);
    assert(ctx.line == 0);
    assert(ctx.column == 0);
}

static void test_mem_alloc_basic(void) {
    Context ctx = {0};
    int *arr = mem_alloc(&ctx, 10 * sizeof(int));
    
    assert(arr != NULL);
    assert(ctx.allocations != NULL);

    for (int i = 0; i < 10; ++i) {
        assert(arr[i] == 0);
        arr[i] = i * 42;
    }

    for (int i = 0; i < 10; ++i) {
        assert(arr[i] == i * 42);
    }

    context_destroy(&ctx);
    assert(ctx.allocations == NULL);
}

static void test_mem_string(void) {
    Context ctx = {0};
    const char *source = "Hello IFJ26";
    char *copy = mem_string(&ctx, source, strlen(source));

    assert(copy != NULL);
    assert(strcmp(copy, "Hello IFJ26") == 0);
    assert(copy[strlen(source)] == '\0');

    char *empty = mem_string(&ctx, "", 0);

    assert(empty != NULL);
    assert(strcmp(empty, "") == 0);
    assert(empty[0] == '\0');

    context_destroy(&ctx);
}

static void test_fail_behavior(void) {
    Context ctx = {0};
    fail(&ctx, 2, 14, 5, "syntax error: unexpected token");
    assert(ctx.error == 2);
    assert(ctx.line == 14);
    assert(ctx.column == 5);
    assert(strcmp(ctx.message, "syntax error: unexpected token") == 0);

    fail(&ctx, 5, 20, 10, "type mismatch");
    assert(ctx.error == 2);
    assert(ctx.line == 14);
    assert(ctx.column == 5);
    assert(strcmp(ctx.message, "syntax error: unexpected token") == 0);

    void *ptr = mem_alloc(&ctx, 64);
    assert(ptr == NULL);

    context_destroy(&ctx);
}

static void test_multiple_allocations_cleanup(void) {
    Context ctx = {0};
    for (int i = 0; i < 100; ++i) {
        char *str = mem_string(&ctx, "test", 4);
        assert(str != NULL);
    }

    assert(ctx.allocations != NULL);
    context_destroy(&ctx);
    assert(ctx.allocations == NULL);
}

int main(void) {
    test_context_init();
    test_mem_alloc_basic();
    test_mem_string();
    test_fail_behavior();
    test_multiple_allocations_cleanup();

    printf("test_common: OK\n");
    return 0;
}
