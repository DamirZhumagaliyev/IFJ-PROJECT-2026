#include "bst.h"
#include "utils.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_bst_empty(void) {
    BstNode *root = NULL;
    void *val = bst_find(root, "nonexistent", 11);
    assert(val == NULL);

}

static void test_bst_insert_and_find(void) {
    Context ctx = {0};
    BstNode *root = NULL;
    bool inserted = false;
    int value = 42;

    bool ok = bst_insert(&ctx, &root, "myKey", 5, &value, &inserted);
    assert(ok == true);
    assert(inserted == true);
    assert(root != NULL);


    int *found = bst_find(root, "myKey", 5);
    assert(found != NULL);
    assert(*found == 42);

    assert(bst_find(root, "myK", 3) == NULL);
    assert(bst_find(root, "myKeyExtra", 10) == NULL);

    context_destroy(&ctx);
}

static void test_bst_insert_duplicate(void) {
    Context ctx = {0};
    BstNode *root = NULL;
    bool inserted = false;
    int val1 = 10;
    int val2 = 20;

    bst_insert(&ctx, &root, "key", 3, &val1, &inserted);
    assert(inserted == true);
    

    inserted = true;
    bst_insert(&ctx, &root, "key", 3, &val2, &inserted);
    assert(inserted == false);

    int *found = bst_find(root, "key", 3);
    assert(found != NULL);
    assert(*found == 10);

    context_destroy(&ctx);
}

static void test_bst_avl_balancing(void) {
    Context ctx = {0};
    BstNode *root = NULL;
    bool inserted = false;

    const char *keys[] = {"a", "b", "c", "d", "e", "f", "g"};
    int vals[] = {1, 2, 3, 4, 5, 6, 7};

    for (int i = 0; i < 7; ++i) {
        bst_insert(&ctx, &root, keys[i], 1, &vals[i], &inserted);
        assert(inserted == true);
    }

    assert(root != NULL);
    assert(root->height <= 4);

    for (int i = 0; i < 7; ++i) {
        int *val = bst_find(root, keys[i], 1);
        assert(val != NULL);
        assert(*val == vals[i]);
    }

    context_destroy(&ctx);
}

static void test_bst_remove(void) {
    Context ctx = {0};
    BstNode *root = NULL;
    bool inserted = false;

    const char *keys[] = {"m", "d", "r", "b", "f", "p", "z"};
    int vals[] = {1, 2, 3, 4, 5, 6, 7};

    for (int i = 0; i < 7; ++i) {
        bst_insert(&ctx, &root, keys[i], 1, &vals[i], &inserted);
    }

    assert(bst_remove(&root, "x", 1) == false);

    assert(bst_remove(&root, "b", 1) == true);
    assert(bst_find(root, "b", 1) == NULL);
    assert(bst_find(root, "d", 1) != NULL);

    assert(bst_remove(&root, "m", 1) == true);
    assert(bst_find(root, "m", 1) == NULL);

    assert(bst_find(root, "d", 1) != NULL);
    assert(bst_find(root, "r", 1) != NULL);
    assert(bst_find(root, "f", 1) != NULL);
    assert(bst_find(root, "p", 1) != NULL);
    assert(bst_find(root, "z", 1) != NULL);

    context_destroy(&ctx);
}

int main(void) {
    test_bst_empty();
    test_bst_insert_and_find();
    test_bst_insert_duplicate();
    test_bst_avl_balancing();
    test_bst_remove();
    printf("test_bst: OK\n");
    return 0;
}
