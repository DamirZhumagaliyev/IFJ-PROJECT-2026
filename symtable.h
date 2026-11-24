// Author: Vladimir Kordonskiy
// Login: x264292

#ifndef IFJ26_SYMTABLE_H
#define IFJ26_SYMTABLE_H

#include "utils.h"

typedef enum { SYMBOL_VARIABLE, SYMBOL_FUNCTION } SymbolKind;

typedef struct Symbol {
  SymbolKind kind;
  Type type;
  Type *parameter_types;
  size_t parameter_count;
  size_t *parameter_group_counts;
  size_t parameter_group_count;
  bool parameterless;
  bool extension_method;
  Type receiver_type;
  const char *receiver_name;
  size_t receiver_name_length;
  Node *receiver_declaration;
  bool mutable;
  bool parameter;
  bool has_explicit_type;
  bool builtin;
  bool is_main;
  unsigned analysis_state;
  Node *declaration;
} Symbol;

typedef struct SymbolTable SymbolTable;

SymbolTable *symtable_create(Context *ctx, SymbolTable *parent);
Symbol *symtable_find_local(const SymbolTable *table, const char *name,
                            size_t length);
Symbol *symtable_find(const SymbolTable *table, const char *name,
                      size_t length);
bool symtable_insert(Context *ctx, SymbolTable *table, const char *name,
                     size_t length, Symbol *symbol);
bool symtable_remove_local(SymbolTable *table, const char *name,
                           size_t length);
/* Extension methods are indexed by the pair (receiver type, method name). */
Symbol *symtable_find_method(const SymbolTable *table, Type receiver,
                             const char *name, size_t length);
bool symtable_insert_method(Context *ctx, SymbolTable *table, Type receiver,
                            const char *name, size_t length, Symbol *symbol);

#endif
