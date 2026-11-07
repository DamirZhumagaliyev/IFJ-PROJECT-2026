// Author: Vladimir Kordonskiy
// Login: x264292

#ifndef IFJ26_BST_H
#define IFJ26_BST_H

#include "utils.h"

typedef struct BstNode {
  const char *key;
  size_t length;
  void *value;
  int height;
  struct BstNode *left, *right;
} BstNode;

void *bst_find(const BstNode *root, const char *key, size_t length);
bool bst_insert(Context *ctx, BstNode **root, const char *key, size_t length,
                void *value, bool *inserted);
bool bst_remove(BstNode **root, const char *key, size_t length);

#endif
