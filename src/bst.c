// Author: Vladimir Kordonskiy
// Login: x264292

#include "bst.h"
#include <string.h>

static int height(const BstNode *node) { return node ? node->height : 0; }

static int max(int a, int b) { return a > b ? a : b; }

static int compare(const char *a, size_t an, const char *b, size_t bn) {
  size_t common = an < bn ? an : bn;
  int order = memcmp(a, b, common);
  if (order)
    return order < 0 ? -1 : 1;
  return an < bn ? -1 : an > bn ? 1 : 0;
}

static void update_height(BstNode *node) {
  node->height = 1 + max(height(node->left), height(node->right));
}

static int balance(const BstNode *node) {
  return node ? height(node->left) - height(node->right) : 0;
}

static BstNode *rotate_right(BstNode *root) {
  BstNode *pivot = root->left;
  BstNode *middle = pivot->right;
  pivot->right = root;
  root->left = middle;
  update_height(root);
  update_height(pivot);
  return pivot;
}

static BstNode *rotate_left(BstNode *root) {
  BstNode *pivot = root->right;
  BstNode *middle = pivot->left;
  pivot->left = root;
  root->right = middle;
  update_height(root);
  update_height(pivot);
  return pivot;
}

void *bst_find(const BstNode *root, const char *key, size_t length) {
  while (root) {
    int order = compare(key, length, root->key, root->length);
    if (!order)
      return root->value;
    root = order < 0 ? root->left : root->right;
  }
  return NULL;
}

static BstNode *insert_node(Context *ctx, BstNode *root, const char *key,
                            size_t length, void *value, bool *inserted) {
  if (!root) {
    BstNode *node = mem_alloc(ctx, sizeof *node);
    if (!node)
      return NULL;
    node->key = key;
    node->length = length;
    node->value = value;
    node->height = 1;
    *inserted = true;
    return node;
  }

  int order = compare(key, length, root->key, root->length);
  if (!order)
    return root;
  if (order < 0)
    root->left = insert_node(ctx, root->left, key, length, value, inserted);
  else
    root->right = insert_node(ctx, root->right, key, length, value, inserted);
  if (ctx->error)
    return root;

  update_height(root);
  int factor = balance(root);
  if (factor > 1) {
    if (compare(key, length, root->left->key, root->left->length) > 0)
      root->left = rotate_left(root->left);
    return rotate_right(root);
  }
  if (factor < -1) {
    if (compare(key, length, root->right->key, root->right->length) < 0)
      root->right = rotate_right(root->right);
    return rotate_left(root);
  }
  return root;
}

bool bst_insert(Context *ctx, BstNode **root, const char *key, size_t length,
                void *value, bool *inserted) {
  if (inserted)
    *inserted = false;
  if (!ctx || !root || !key || !inserted || ctx->error)
    return false;
  *root = insert_node(ctx, *root, key, length, value, inserted);
  return !ctx->error;
}

static BstNode *minimum(BstNode *root) {
  while (root && root->left)
    root = root->left;
  return root;
}

static BstNode *rebalance(BstNode *root) {
  if (!root)
    return NULL;
  update_height(root);
  int factor = balance(root);
  if (factor > 1) {
    if (balance(root->left) < 0)
      root->left = rotate_left(root->left);
    return rotate_right(root);
  }
  if (factor < -1) {
    if (balance(root->right) > 0)
      root->right = rotate_right(root->right);
    return rotate_left(root);
  }
  return root;
}

static BstNode *remove_node(BstNode *root, const char *key, size_t length,
                            bool *removed) {
  if (!root)
    return NULL;
  int order = compare(key, length, root->key, root->length);
  if (order < 0)
    root->left = remove_node(root->left, key, length, removed);
  else if (order > 0)
    root->right = remove_node(root->right, key, length, removed);
  else {
    *removed = true;
    if (!root->left)
      return root->right;
    if (!root->right)
      return root->left;
    BstNode *next = minimum(root->right);
    root->key = next->key;
    root->length = next->length;
    root->value = next->value;
    bool successor_removed = false;
    root->right = remove_node(root->right, next->key, next->length,
                               &successor_removed);
  }
  return rebalance(root);
}

bool bst_remove(BstNode **root, const char *key, size_t length) {
  if (!root || !key)
    return false;
  bool removed = false;
  *root = remove_node(*root, key, length, &removed);
  return removed;
}
