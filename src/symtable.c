// Author: Vladimir Kordonskiy
// Login: x264292

#include "symtable.h"
#include "bst.h"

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
