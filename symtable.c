// Author: Vladimir Kordonskiy
// Login: x264292

#include "symtable.h"
#include "bst.h"
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

struct SymbolTable {
  BstNode *root;
  struct SymbolTable *parent;
};

SymbolTable *symtable_create(Context *ctx, SymbolTable *parent) {
  if (!ctx || ctx->error)
    return NULL;
  SymbolTable *table = mem_alloc(ctx, sizeof *table);
  if (table)
    table->parent = parent;
  return table;
}

Symbol *symtable_find_local(const SymbolTable *table, const char *name,
                            size_t length) {
  return table ? bst_find(table->root, name, length) : NULL;
}

Symbol *symtable_find(const SymbolTable *table, const char *name,
                      size_t length) {
  for (; table; table = table->parent) {
    Symbol *symbol = symtable_find_local(table, name, length);
    if (symbol)
      return symbol;
  }
  return NULL;
}

bool symtable_insert(Context *ctx, SymbolTable *table, const char *name,
                     size_t length, Symbol *symbol) {
  bool inserted = false;
  if (!table || !symbol) {
    fail(ctx, 99, 0, 0, "invalid symbol table insertion");
    return false;
  }
  if (!bst_insert(ctx, &table->root, name, length, symbol, &inserted))
    return false;
  return inserted;
}

bool symtable_remove_local(SymbolTable *table, const char *name,
                           size_t length) {
  return table && bst_remove(&table->root, name, length);
}


static const char *type_key(Type type) {
  static const char *const names[] = {"?", "Int", "Double", "String", "Unit", "Boolean"};
  return (unsigned)type < sizeof names / sizeof names[0] ? names[type] : "?";
}

static char *method_key(Context *ctx, Type receiver, const char *name,
                        size_t length, size_t *key_length) {
  const char *type = type_key(receiver);
  size_t type_length = strlen(type);
  if (type_length > SIZE_MAX - length - 2) {
    fail(ctx, 99, 0, 0, "extension method key is too long");
    return NULL;
  }
  *key_length = type_length + 1 + length;
  char *key = mem_alloc(ctx, *key_length);
  if (!key)
    return NULL;
  memcpy(key, type, type_length);
  key[type_length] = '\0';
  memcpy(key + type_length + 1, name, length);
  return key;
}

Symbol *symtable_find_method(const SymbolTable *table, Type receiver,
                             const char *name, size_t length) {
  if (!table || !name)
    return NULL;
  const char *type = type_key(receiver);
  size_t type_length = strlen(type);
  if (type_length > SIZE_MAX - length - 1)
    return NULL;
  size_t key_length = type_length + 1 + length;
  char *key = malloc(key_length);
  if (!key)
    return NULL;
  memcpy(key, type, type_length);
  key[type_length] = '\0';
  memcpy(key + type_length + 1, name, length);
  Symbol *result = bst_find(table->root, key, key_length);
  free(key);
  return result;
}

bool symtable_insert_method(Context *ctx, SymbolTable *table, Type receiver,
                            const char *name, size_t length, Symbol *symbol) {
  size_t key_length = 0;
  char *key = method_key(ctx, receiver, name, length, &key_length);
  return key && symtable_insert(ctx, table, key, key_length, symbol);
}
