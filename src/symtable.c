// Author: Vladimir Kordonskiy
// Login: x264292

#include "symtable.h"
#include "bst.h"
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

/**
 * @brief Tabulka symbolů: strom symbolů a odkaz na nadřazenou tabulku.
 */
struct SymbolTable {
  BstNode *root;                  // Kořen vyhledávacího stromu symbolů
  struct SymbolTable *parent;     // Nadřazená tabulka (vnější rozsah)
};

/**
 * @brief Vytvoří novou prázdnou tabulku symbolů.
 *
 * @param ctx Kontext překladu.
 * @param parent Nadřazená tabulka, nebo NULL.
 * @return SymbolTable* Nová tabulka, nebo NULL při chybě.
 */
SymbolTable *symtable_create(Context *ctx, SymbolTable *parent) {
  // Při předchozí chybě se tabulka nevytváří
  if (!ctx || ctx->error)
    return NULL;
  SymbolTable *table = mem_alloc(ctx, sizeof *table);
  if (table)
    table->parent = parent;
  return table;
}

/**
 * @brief Vyhledá symbol pouze v lokálním stromu tabulky.
 *
 * @param table Tabulka, ve které se hledá.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @return Symbol* Nalezený symbol, nebo NULL.
 */
Symbol *symtable_find_local(const SymbolTable *table, const char *name, size_t length) {
  return table ? bst_find(table->root, name, length) : NULL;
}

/**
 * @brief Vyhledá symbol nejdříve lokálně a potom v nadřazených tabulkách.
 *
 * @param table Výchozí tabulka.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @return Symbol* Nalezený symbol, nebo NULL.
 */
Symbol *symtable_find(const SymbolTable *table, const char *name, size_t length) {
  // Procházíme řetězec tabulek od nejužšího rozsahu směrem ven
  for (; table; table = table->parent) {
    Symbol *symbol = symtable_find_local(table, name, length);
    if (symbol)
      return symbol;
  }
  return NULL;
}

/**
 * @brief Vloží symbol do tabulky, pokud ještě neexistuje.
 *
 * @param ctx Kontext překladu.
 * @param table Cílová tabulka.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @param symbol Vkládaný symbol.
 * @return bool true, pokud byl symbol skutečně vložen.
 */
bool symtable_insert(Context *ctx, SymbolTable *table, const char *name, size_t length, Symbol *symbol) {
  bool inserted = false;
  // Neplatné vstupy jsou interní chyba překladače
  if (!table || !symbol) {
    fail(ctx, 99, 0, 0, "invalid symbol table insertion");
    return false;
  }
  if (!bst_insert(ctx, &table->root, name, length, symbol, &inserted))
    return false;
  return inserted;
}

/**
 * @brief Odstraní symbol z lokálního stromu tabulky.
 *
 * @param table Tabulka, ze které se odstraňuje.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @return bool true, pokud byl symbol odstraněn.
 */
bool symtable_remove_local(SymbolTable *table, const char *name, size_t length) {
  return table && bst_remove(&table->root, name, length);
}


/**
 * @brief Vrátí textový název typu použitý v klíči metody rozšíření.
 *
 * @param type Typ, jehož název se hledá.
 * @return const char* Název typu, nebo "?" pro neznámý typ.
 */
static const char *type_key(Type type) {
  static const char *const names[] = {"?", "Int", "Double", "String", "Unit", "Boolean"};
  // Ochrana proti indexu mimo pole
  return (unsigned)type < sizeof names / sizeof names[0] ? names[type] : "?";
}

/**
 * @brief Vytvoří klíč metody složený z názvu typu, nulového bajtu a jména.
 *
 * @param ctx Kontext překladu.
 * @param receiver Typ příjemce.
 * @param name Jméno metody.
 * @param length Délka jména metody.
 * @param key_length Výstup: délka vytvořeného klíče.
 * @return char* Nově alokovaný klíč, nebo NULL při chybě.
 */
static char *method_key(Context *ctx, Type receiver, const char *name, size_t length, size_t *key_length) {
  const char *type = type_key(receiver);
  size_t type_length = strlen(type);
  // Kontrola přetečení délky klíče
  if (type_length > SIZE_MAX - length - 2) {
    fail(ctx, 99, 0, 0, "extension method key is too long");
    return NULL;
  }
  *key_length = type_length + 1 + length;
  char *key = mem_alloc(ctx, *key_length);
  if (!key)
    return NULL;
  // Složení klíče: typ, nulový oddělovač a jméno metody
  memcpy(key, type, type_length);
  key[type_length] = '\0';
  memcpy(key + type_length + 1, name, length);
  return key;
}

/**
 * @brief Vyhledá metodu rozšíření podle typu příjemce a jména.
 *
 * @param table Tabulka, ve které se hledá.
 * @param receiver Typ příjemce.
 * @param name Jméno metody.
 * @param length Délka jména.
 * @return Symbol* Nalezená metoda, nebo NULL.
 */
Symbol *symtable_find_method(const SymbolTable *table, Type receiver, const char *name, size_t length) {
  if (!table || !name)
    return NULL;
  const char *type = type_key(receiver);
  size_t type_length = strlen(type);
  // Kontrola přetečení délky klíče
  if (type_length > SIZE_MAX - length - 1)
    return NULL;
  size_t key_length = type_length + 1 + length;
  // Dočasný klíč, uvolní se hned po vyhledání
  char *key = malloc(key_length);
  if (!key)
    return NULL;
  // Složení klíče stejným způsobem jako v method_key
  memcpy(key, type, type_length);
  key[type_length] = '\0';
  memcpy(key + type_length + 1, name, length);
  Symbol *result = bst_find(table->root, key, key_length);
  free(key);
  return result;
}

/**
 * @brief Vloží metodu rozšíření do tabulky pod klíčem typ plus jméno.
 *
 * @param ctx Kontext překladu.
 * @param table Cílová tabulka.
 * @param receiver Typ příjemce.
 * @param name Jméno metody.
 * @param length Délka jména.
 * @param symbol Symbol metody.
 * @return bool true, pokud byla metoda vložena.
 */
bool symtable_insert_method(Context *ctx, SymbolTable *table, Type receiver, const char *name, size_t length, Symbol *symbol) {
  size_t key_length = 0;
  // Vytvoření klíče a následné vložení jen pokud se povedlo
  char *key = method_key(ctx, receiver, name, length, &key_length);
  return key && symtable_insert(ctx, table, key, key_length, symbol);
}
