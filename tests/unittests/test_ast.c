#include "utils.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_node_new(void) {
    Context ctx = {0};
    Token tok = {.kind = T_INT, .text = "42", .length = 2, .line = 1, .column = 1};
    Node *node = node_new(&ctx, N_INTEGER, tok);

    assert(node != NULL);
    assert(node->kind == N_INTEGER);
    assert(node->token.kind == T_INT);
    assert(strcmp(node->token.text, "42") == 0);
    assert(node->children == NULL);
    assert(node->last == NULL);
    assert(node->left == NULL);
    assert(node->right == NULL)
    
    ;

    context_destroy(&ctx);
}

static void test_node_append(void) {
    Context ctx = {0};
    Token tok_root = {.kind = T_DEF, .text = "def", .length = 3};
    Node *parent = node_new(&ctx, N_FUNCTION, tok_root);
    assert(parent != NULL);

    Token tok1 = {.kind = T_ID, .text = "param1", .length = 6};
    Node *child1 = node_new(&ctx, N_PARAMETER, tok1);

    Token tok2 = {.kind = T_ID, .text = "param2", .length = 6};
    Node *child2 = node_new(&ctx, N_PARAMETER, tok2);


    node_append(&ctx, parent, child1);
    assert(parent->children != NULL);
    assert(parent->children->node == child1);
    assert(parent->last == parent->children);
    assert(parent->children->next == NULL);

    node_append(&ctx, parent, child2);
    assert(parent->children->node == child1);
    assert(parent->children->next != NULL);
    assert(parent->children->next->node == child2);
    assert(parent->last == parent->children->next);

    context_destroy(&ctx);
}

int main(void) {
    test_node_new();
    test_node_append();
    printf("test_ast: OK\n");
    return 0;
}
