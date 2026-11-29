// Author: Vladimir Kordonskiy
// Login: x264292

#ifndef IFJ26_SYMTABLE_H
#define IFJ26_SYMTABLE_H

#include "utils.h"

/**
 * @brief Druh symbolu v tabulce symbolů.
 */
typedef enum { SYMBOL_VARIABLE, SYMBOL_FUNCTION } SymbolKind;

/**
 * @brief Informace o jednom symbolu (proměnná nebo funkce).
 */
typedef struct Symbol {
  SymbolKind kind;                 // Druh symbolu
  Type type;                       // Datový typ proměnné nebo návratový typ funkce
  Type *parameter_types;           // Pole typů parametrů funkce
  size_t parameter_count;          // Počet parametrů funkce
  size_t *parameter_group_counts;  // Počty parametrů v jednotlivých skupinách
  size_t parameter_group_count;    // Počet skupin parametrů
  bool parameterless;              // Příznak funkce bez parametrů
  bool extension_method;           // Příznak metody z rozšíření
  Type receiver_type;              // Typ příjemce u metody rozšíření
  const char *receiver_name;       // Jméno příjemce u metody rozšíření
  size_t receiver_name_length;     // Délka jména příjemce
  Node *receiver_declaration;      // Deklarace příjemce
  bool mutable;                    // Příznak proměnné deklarované přes var
  bool parameter;                  // Příznak, že jde o parametr funkce
  bool has_explicit_type;          // Příznak, že typ byl zapsán explicitně
  bool builtin;                    // Příznak vestavěné funkce
  bool is_main;                    // Příznak funkce main
  unsigned analysis_state;         // Stav sémantické analýzy symbolu
  Node *declaration;               // Uzel AST, ve kterém byl symbol deklarován
} Symbol;

/**
 * @brief Neprůhledný typ tabulky symbolů s odkazem na rodičovskou tabulku.
 */
typedef struct SymbolTable SymbolTable;

/**
 * @brief Vytvoří novou tabulku symbolů.
 *
 * @param ctx Kontext překladu.
 * @param parent Nadřazená tabulka pro vyhledávání, nebo NULL.
 * @return SymbolTable* Nová tabulka, nebo NULL při chybě.
 */
SymbolTable *symtable_create(Context *ctx, SymbolTable *parent);

/**
 * @brief Vyhledá symbol pouze v dané tabulce, bez rodičů.
 *
 * @param table Tabulka, ve které se hledá.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @return Symbol* Nalezený symbol, nebo NULL.
 */
Symbol *symtable_find_local(const SymbolTable *table, const char *name, size_t length);

/**
 * @brief Vyhledá symbol v dané tabulce a všech jejích nadřazených tabulkách.
 *
 * @param table Výchozí tabulka.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @return Symbol* Nalezený symbol, nebo NULL.
 */
Symbol *symtable_find(const SymbolTable *table, const char *name, size_t length);

/**
 * @brief Vloží symbol do lokální tabulky.
 *
 * @param ctx Kontext překladu.
 * @param table Tabulka, do které se symbol vkládá.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @param symbol Symbol, který se vkládá.
 * @return bool true, pokud byl symbol vložen (nebyl dříve definován).
 */
bool symtable_insert(Context *ctx, SymbolTable *table, const char *name, size_t length, Symbol *symbol);

/**
 * @brief Odstraní symbol z lokální tabulky.
 *
 * @param table Tabulka, ze které se symbol odstraňuje.
 * @param name Jméno symbolu.
 * @param length Délka jména.
 * @return bool true, pokud byl symbol odstraněn.
 */
bool symtable_remove_local(SymbolTable *table, const char *name, size_t length);

/* Metody rozšíření jsou indexovány dvojicí (typ příjemce, jméno metody). */
/**
 * @brief Vyhledá metodu rozšíření pro daný typ příjemce.
 *
 * @param table Tabulka, ve které se hledá.
 * @param receiver Typ příjemce.
 * @param name Jméno metody.
 * @param length Délka jména metody.
 * @return Symbol* Nalezená metoda, nebo NULL.
 */
Symbol *symtable_find_method(const SymbolTable *table, Type receiver, const char *name, size_t length);

/**
 * @brief Vloží metodu rozšíření do tabulky.
 *
 * @param ctx Kontext překladu.
 * @param table Tabulka, do které se metoda vkládá.
 * @param receiver Typ příjemce.
 * @param name Jméno metody.
 * @param length Délka jména metody.
 * @param symbol Symbol metody.
 * @return bool true, pokud byla metoda vložena.
 */
bool symtable_insert_method(Context *ctx, SymbolTable *table, Type receiver, const char *name, size_t length, Symbol *symbol);

#endif
