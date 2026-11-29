// Author: Vladimir Kordonskiy
// Login: x264292

#include "semantic.h"
#include "symtable.h"
#include <stdint.h>
#include <string.h>

/**
 * @brief Zásobníkový rámec aktivní analýzy funkce.
 *
 * Rámce tvoří spojový seznam od nejnovější analyzované funkce k nejstarší.
 * Slouží k odhalení rekurze a ke kontrole, že každá funkce v cyklu
 * má explicitní návratový typ.
 */
typedef struct AnalysisFrame {
  Symbol *function;                  // Právě analyzovaná funkce
  struct AnalysisFrame *previous;    // Rámec funkce, která tuto funkci zavolala
} AnalysisFrame;

/**
 * @brief Stav sémantické analýzy.
 */
typedef struct {
  Context *ctx;                 // Kontext překladu pro hlášení chyb
  AnalysisFrame *active;        // Zásobník aktivně analyzovaných funkcí
  SymbolTable *functions;       // Tabulka globálních funkcí a vestavěných funkcí
  SymbolTable *variables;       // Aktuální tabulka lokálních proměnných (rozsah)
  SymbolTable *methods;         // Tabulka metod rozšíření indexovaná typem příjemce
  Symbol *current_function;     // Funkce, jejíž tělo se právě analyzuje
  bool saw_return;              // Příznak, že se v těle funkce vyskytl return
  size_t next_variable_id;      // Počítadlo pro jedinečná čísla proměnných
} Semantic;

/**
 * @brief Výsledek analýzy bloku nebo příkazu.
 */
typedef struct {
  Type type;                    // Typ hodnoty bloku (poslední výraz)
  bool always_returns;          // Příznak, že blok vždy skončí příkazem return
  Node *last;                   // Poslední příkaz bloku
} BlockResult;

// Předběžná deklarace, funkce se volá dříve, než je definována
static bool analyze_function(Semantic *s, Symbol *function);

/**
 * @brief Ověří, zda je typ skutečné hodnoty kompatibilní s očekávaným typem.
 *
 * Neznámý očekávaný typ se bere jako volný. Int se implicitně převádí na Double.
 *
 * @param expected Očekávaný typ.
 * @param actual Skutečný typ.
 * @return bool true, pokud je přiřazení nebo předání platné.
 */
static bool compatible(Type expected, Type actual) {
  // Stejný typ, neznámý očekávaný typ nebo povolený převod Int na Double
  return expected == TYPE_UNKNOWN || expected == actual || (expected == TYPE_DOUBLE && actual == TYPE_INT);
}

/**
 * @brief Nastaví sémantickou chybu na pozici uzlu.
 *
 * @param s Stav analýzy.
 * @param code Kód chyby.
 * @param node Uzel, na kterém chyba vznikla.
 * @param message Textový popis chyby.
 */
static void semantic_error(Semantic *s, int code, Node *node, const char *message) {
  fail(s->ctx, code, node->token.line, node->token.column, message);
}

/**
 * @brief Callback pro výraz, který zjistí typ proměnné podle jejího jména.
 *
 * Vyplní i deklaraci v uzlu, aby generátor věděl, kterou proměnnou použít.
 *
 * @param user Ukazatel na stav analýzy.
 * @param node Uzel identifikátoru.
 * @return Type Typ proměnné, nebo TYPE_UNKNOWN, pokud proměnná neexistuje.
 */
static Type resolve_variable(void *user, Node *node)
{
    Semantic *s = user;
    // Hledání proměnné v aktuálním rozsahu a v nadřazených rozsazích
    Symbol *symbol = symtable_find(s->variables, node->token.text, node->token.length);

    // Jen proměnné jsou platné, funkce ani neznámé jméno nevrací typ
    if (symbol == NULL || symbol->kind != SYMBOL_VARIABLE) {
        return TYPE_UNKNOWN;
    }

    // Propojení uzlu s deklarací a návrat typu proměnné
    node->declaration = symbol->declaration;
    return symbol->type;
}

// Předběžná deklarace, hodnota se analyzuje až po definici analyze_expression
static Type analyze_value(Semantic *s, Node *node);

/**
 * @brief Vytvoří nový symbol s daným druhem a typem.
 *
 * @param s Stav analýzy.
 * @param kind Druh symbolu (proměnná nebo funkce).
 * @param type Typ symbolu.
 * @return Symbol* Nový symbol, nebo NULL při chybě alokace.
 */
static Symbol *make_symbol(Semantic *s, SymbolKind kind, Type type) {
  Symbol *symbol = mem_alloc(s->ctx, sizeof *symbol);
  if (symbol) {
    symbol->kind = kind;
    symbol->type = type;
  }
  return symbol;
}

/**
 * @brief Zaregistruje vestavěnou funkci s jejím podpisem do tabulky funkcí.
 *
 * @param s Stav analýzy.
 * @param name Jméno vestavěné funkce.
 * @param result Návratový typ.
 * @param parameters Pole typů parametrů.
 * @param count Počet parametrů.
 * @return bool true, pokud se funkce zaregistrovala.
 */
static bool add_builtin(Semantic *s, const char *name, Type result, const Type *parameters, size_t count) {
  Symbol *symbol = make_symbol(s, SYMBOL_FUNCTION, result);
  if (!symbol)
    return false;
  // Vestavěná funkce je hotová, nemá tělo k analýze
  symbol->builtin = true;
  symbol->has_explicit_type = true;
  symbol->analysis_state = 2;
  // Jediná skupina parametrů s definovaným počtem
  symbol->parameter_count = count;
  symbol->parameter_group_count = 1;
  symbol->parameter_group_counts = mem_alloc(s->ctx, sizeof(size_t));
  if (!symbol->parameter_group_counts)
    return false;
  symbol->parameter_group_counts[0] = count;
  // Kopie typů parametrů
  if (count) {
    symbol->parameter_types = mem_alloc(s->ctx, count * sizeof(Type));
    if (!symbol->parameter_types)
      return false;
    memcpy(symbol->parameter_types, parameters, count * sizeof(Type));
  }
  // Vložení do tabulky, duplicitní jméno je interní chyba
  if (!symtable_insert(s->ctx, s->functions, name, strlen(name), symbol)) {
    if (!s->ctx->error)
      fail(s->ctx, 99, 0, 0, "duplicate built-in function");
    return false;
  }
  return !s->ctx->error;
}

/**
 * @brief Zaregistruje všechny vestavěné funkce jazyka.
 *
 * @param s Stav analýzy.
 * @return bool true, pokud se všechny funkce zaregistrovaly.
 */
static bool add_builtins(Semantic *s) {
  // Pomocná pole typů parametrů jednotlivých vestavěných funkcí
  const Type any1[] = {TYPE_UNKNOWN};
  const Type string1[] = {TYPE_STRING};
  const Type double1[] = {TYPE_DOUBLE};
  const Type int1[] = {TYPE_INT};
  const Type substring[] = {TYPE_STRING, TYPE_INT, TYPE_INT};
  const Type ord[] = {TYPE_STRING, TYPE_INT};
  // Registrace se zastaví při první chybě díky zkrácenému vyhodnocení &&
  return add_builtin(s, "print", TYPE_UNIT, any1, 1) &&
         add_builtin(s, "readLine", TYPE_STRING, NULL, 0) &&
         add_builtin(s, "readInt", TYPE_INT, NULL, 0) &&
         add_builtin(s, "readDouble", TYPE_DOUBLE, NULL, 0) &&
         add_builtin(s, "readBoolean", TYPE_BOOL, NULL, 0) &&
         add_builtin(s, "toStr", TYPE_STRING, any1, 1) &&
         add_builtin(s, "toInt", TYPE_INT, double1, 1) &&
         add_builtin(s, "strLength", TYPE_INT, string1, 1) &&
         add_builtin(s, "subStr", TYPE_STRING, substring, 3) &&
         add_builtin(s, "ord", TYPE_INT, ord, 2) &&
         add_builtin(s, "chr", TYPE_STRING, int1, 1);
}

/**
 * @brief Spočítá počet skupin parametrů (uzlů N_PARAMETERS) v definici.
 *
 * @param declaration Uzel definice funkce.
 * @return size_t Počet skupin parametrů.
 */
static size_t parameter_groups(Node *declaration) {
  size_t groups = 0;
  for (NodeList *p = declaration->children; p; p = p->next)
    if (p->node->kind == N_PARAMETERS)
      ++groups;
  return groups;
}

/**
 * @brief Naplní podpis symbolu funkce počty a typy parametrů.
 *
 * Podporuje dva tvary: starý tvar, kde jsou parametry uloženy přímo jako
 * jedna skupina, a nový tvar se skupinami N_PARAMETERS.
 *
 * @param s Stav analýzy.
 * @param symbol Symbol, který se naplňuje.
 * @param declaration Uzel definice funkce nebo metody.
 * @return bool true, pokud se podpis naplnil.
 */
static bool fill_signature(Semantic *s, Symbol *symbol, Node *declaration) {
  size_t groups = parameter_groups(declaration);
  /* The original parser stores parameters directly, as one legacy group. */
  // Starý tvar: parametry jsou přímo potomky bez skupin
  bool legacy = groups == 0 && (!s->ctx->extensions || declaration->children != NULL);
  // Funkce bez parametrů v rozšířeném režimu se označí jako parameterless
  symbol->parameterless = groups == 0 && !legacy;
  symbol->parameter_group_count = groups + (legacy ? 1u : 0u);
  if (symbol->parameter_group_count) {
    symbol->parameter_group_counts = mem_alloc(
        s->ctx, symbol->parameter_group_count * sizeof(size_t));
    if (!symbol->parameter_group_counts)
      return false;
  }
  size_t total = 0, gi = 0;
  // Počty parametrů v jednotlivých skupinách
  if (legacy) {
    for (NodeList *p = declaration->children; p; p = p->next)
      ++total;
    symbol->parameter_group_counts[gi++] = total;
  } else {
    for (NodeList *p = declaration->children; p; p = p->next) {
      size_t count = 0;
      for (NodeList *q = p->node->children; q; q = q->next)
        ++count;
      symbol->parameter_group_counts[gi++] = count;
      total += count;
    }
  }
  symbol->parameter_count = total;
  // Naplnění pole typů všech parametrů v pořadí deklarace
  if (total) {
    symbol->parameter_types = mem_alloc(s->ctx, total * sizeof(Type));
    if (!symbol->parameter_types)
      return false;
    size_t i = 0;
    if (legacy) {
      for (NodeList *p = declaration->children; p; p = p->next)
        symbol->parameter_types[i++] = p->node->type;
    } else {
      for (NodeList *p = declaration->children; p; p = p->next)
        for (NodeList *q = p->node->children; q; q = q->next)
          symbol->parameter_types[i++] = q->node->type;
    }
  }
  return true;
}

/**
 * @brief Zaregistruje všechny funkce a metody rozšíření programu.
 *
 * Nejdřív se registrují běžné funkce, aby byla dostupná i dopředná volání.
 * Potom se registrují metody rozšíření. Nakonec se kontroluje, že existuje
 * právě jedna funkce @main bez parametrů.
 *
 * @param s Stav analýzy.
 * @param program Kořen AST programu.
 * @return bool true, pokud registrace proběhla bez chyby.
 */
static bool register_functions(Semantic *s, Node *program) {
  size_t main_count = 0;
  Node *first_main = NULL;
  /* Register ordinary functions first, so forward calls remain available. */
  // První průchod: běžné funkce
  for (NodeList *item = program->children; item && !s->ctx->error;
       item = item->next) {
    Node *declaration = item->node;
    // Rozšíření se zpracuje až v dalším průchodu
    if (declaration->kind == N_EXTENSION)
      continue;
    if (declaration->kind != N_FUNCTION) {
      semantic_error(s, 99, declaration, "unsupported top-level declaration");
      return false;
    }
    Symbol *symbol = make_symbol(s, SYMBOL_FUNCTION, declaration->type);
    if (!symbol)
      return false;
    // Každé funkci se přidělí jedinečné číslo pro generování kódu
    declaration->variable_id = s->next_variable_id++;
    symbol->declaration = declaration;
    symbol->is_main = declaration->flag;
    symbol->has_explicit_type = declaration->type != TYPE_UNKNOWN;
    symbol->analysis_state = 0;
    if (!fill_signature(s, symbol, declaration))
      return false;
    // Evidence funkcí označených @main
    if (symbol->is_main) {
      ++main_count;
      if (!first_main)
        first_main = declaration;
    }
    // Duplicitní jméno funkce je chyba
    if (!symtable_insert(s->ctx, s->functions, declaration->token.text,
                         declaration->token.length, symbol)) {
      if (!s->ctx->error)
        semantic_error(s, 4, declaration, "function is already defined");
      return false;
    }
  }
  /* Extension declarations are global and independent of source order. */
  // Druhý průchod: metody rozšíření, které nezávisí na pořadí v souboru
  for (NodeList *item = program->children; item && !s->ctx->error;
       item = item->next) {
    Node *extension = item->node;
    if (extension->kind != N_EXTENSION)
      continue;
    // Příjemce je první parametr rozšíření a musí mít podporovaný typ
    Node *receiver = extension->left && extension->left->children ? extension->left->children->node : NULL;
    if (!receiver || receiver->type == TYPE_UNKNOWN) {
      semantic_error(s, 3, extension, "extension receiver needs a supported type");
      return false;
    }
    // Každá metoda rozšíření se zaregistruje pod dvojicí typ a jméno
    for (NodeList *m = extension->children; m; m = m->next) {
      Node *method = m->node;
      Symbol *symbol = make_symbol(s, SYMBOL_FUNCTION, method->type);
      if (!symbol)
        return false;
      method->variable_id = s->next_variable_id++;
      symbol->declaration = method;
      symbol->has_explicit_type = method->type != TYPE_UNKNOWN;
      symbol->extension_method = true;
      symbol->receiver_type = receiver->type;
      symbol->receiver_name = receiver->token.text;
      symbol->receiver_name_length = receiver->token.length;
      symbol->receiver_declaration = receiver;
      if (!fill_signature(s, symbol, method))
        return false;
      if (!symtable_insert_method(s->ctx, s->methods, receiver->type, method->token.text, method->token.length, symbol)) {
        if (!s->ctx->error)
          semantic_error(s, 4, method, "extension method is already defined for this type");
        return false;
      }
    }
  }
  if (s->ctx->error)
    return false;
  // Program musí mít vstupní funkci @main, a to právě jednu
  if (main_count == 0) {
    semantic_error(s, 3, program, "missing function annotated with @main");
    return false;
  }
  if (main_count > 1) {
    semantic_error(s, 4, first_main, "more than one function is annotated with @main");
    return false;
  }
  // Funkce @main nesmí mít parametry
  for (NodeList *item = program->children; item; item = item->next) {
    Node *d = item->node;
    if (d->kind != N_FUNCTION)
      continue;
    Symbol *symbol = symtable_find_local(s->functions, d->token.text, d->token.length);
    if (symbol && symbol->is_main && symbol->parameter_count != 0) {
      semantic_error(s, 5, d, "function annotated with @main cannot have parameters");
      return false;
    }
  }
  return true;
}

// Předběžné deklarace funkcí, které se volají navzájem
static Type analyze_value(Semantic *s, Node *node);
static bool analyze_function(Semantic *s, Symbol *function);

/**
 * @brief Spočítá prvky spojového seznamu uzlů.
 *
 * @param list Začátek seznamu.
 * @return size_t Počet prvků.
 */
static size_t list_count(const NodeList *list) {
  size_t n = 0;
  for (; list; list = list->next)
    ++n;
  return n;
}

/**
 * @brief Zkontroluje jednu skupinu argumentů volání proti podpisu funkce.
 *
 * Ověří počet argumentů a typ každého argumentu. Typy se kontrolují
 * proti odpovídajícímu parametru ve správném posunu.
 *
 * @param s Stav analýzy.
 * @param function Volaná funkce.
 * @param arguments Seznam argumentů skupiny.
 * @param group Index skupiny argumentů.
 * @param call Uzel volání, na který se hlásí chyba.
 * @return bool true, pokud skupina odpovídá podpisu.
 */
static bool check_argument_group(Semantic *s, Symbol *function, const NodeList *arguments, size_t group, Node *call) {
  // Počet skupin musí odpovídat podpisu
  if (group >= function->parameter_group_count) {
    semantic_error(s, 5, call, "wrong number of argument lists");
    return false;
  }
  size_t count = list_count(arguments);
  if (count != function->parameter_group_counts[group]) {
    semantic_error(s, 5, call, "wrong number of arguments in parameter list");
    return false;
  }
  // Posun v poli typů parametrů, kde začínají parametry této skupiny
  size_t offset = 0;
  for (size_t i = 0; i < group; ++i)
    offset += function->parameter_group_counts[i];
  // Kontrola typu každého argumentu
  for (const NodeList *arg = arguments; arg && !s->ctx->error;
       arg = arg->next, ++offset) {
    Type actual = analyze_value(s, arg->node);
    if (!s->ctx->error && !compatible(function->parameter_types[offset], actual))
      semantic_error(s, 5, arg->node, "function argument has an incompatible type");
  }
  return !s->ctx->error;
}

/**
 * @brief Sesbírá skupiny argumentů z řetězce aplikací (N_APPLY).
 *
 * Rekurzivně prochází řetězec od nejvnitřnějšího volání a ukládá
 * ukazatele na uzly argumentů do dynamicky rostoucího pole.
 *
 * @param node Uzel aplikace.
 * @param groups Výstup: pole ukazatelů na skupiny argumentů.
 * @param count Výstup: počet nasbíraných skupin.
 * @param capacity Výstup: kapacita pole.
 * @param ctx Kontext překladu pro alokace.
 * @return bool true, pokud sběr proběhl bez chyby.
 */
static bool collect_apply_groups(Node *node, Node ***groups, size_t *count, size_t *capacity, Context *ctx) {
  if (!node || node->kind != N_APPLY)
    return true;
  // Nejdřív se zpracují vnitřní skupiny, aby zůstalo zachováno pořadí
  if (node->left && node->left->kind == N_APPLY && !collect_apply_groups(node->left, groups, count, capacity, ctx))
    return false;
  // Zvětšení pole ukazatelů, je-li plné
  if (*count == *capacity) {
    size_t next_capacity = *capacity ? *capacity * 2 : 4;
    Node **next = mem_alloc(ctx, next_capacity * sizeof *next);
    if (!next)
      return false;
    if (*count)
      memcpy(next, *groups, *count * sizeof *next);
    *groups = next;
    *capacity = next_capacity;
  }
  (*groups)[(*count)++] = node->right;
  return true;
}

/**
 * @brief Zkontroluje volání funkce nebo metody a určí jeho typ.
 *
 * Ověří existenci symbolu, počet skupin argumentů, typ příjemce u metody
 * rozšíření a typy všech argumentů. Pokud funkce ještě nebyla analyzována,
 * analyzuje ji.
 *
 * @param s Stav analýzy.
 * @param function Symbol volané funkce, může být NULL.
 * @param call Uzel volání.
 * @param groups Pole skupin argumentů.
 * @param group_count Počet skupin.
 * @param receiver Typ příjemce u metody, jinak TYPE_UNKNOWN.
 * @return Type Návratový typ volání, nebo TYPE_UNKNOWN při chybě.
 */
static Type call_symbol(Semantic *s, Symbol *function, Node *call, Node **groups, size_t group_count, Type receiver) {
  if (!function || function->kind != SYMBOL_FUNCTION) {
    semantic_error(s, 3, call, "undefined function or extension method");
    return TYPE_UNKNOWN;
  }
  // Funkce bez parametrů nesmí dostat žádné argumenty
  if (function->parameterless) {
    if (group_count != 0) {
      semantic_error(s, 5, call, "parameterless function cannot take arguments");
      return TYPE_UNKNOWN;
    }
  // Ostatní funkce musí mít stejný počet skupin argumentů
  } else if (group_count != function->parameter_group_count) {
    semantic_error(s, 5, call, "wrong number of argument lists");
    return TYPE_UNKNOWN;
  }
  // Metoda rozšíření musí být volána na příjemci správného typu
  if (function->extension_method && receiver != function->receiver_type) {
    semantic_error(s, 6, call, "extension receiver has an incompatible type");
    return TYPE_UNKNOWN;
  }
  // Kontrola každé skupiny argumentů
  for (size_t i = 0; i < group_count && !s->ctx->error; ++i) {
    Node *group = groups[i];
    if (!group || group->kind != N_ARGUMENTS) {
      semantic_error(s, 99, call, "invalid argument-list AST");
      break;
    }
    if (!check_argument_group(s, function, group->children, i, call))
      break;
  }
  // Uživatelská funkce, která ještě nebyla analyzována, se analyzuje nyní
  if (!s->ctx->error && function->analysis_state != 2 &&
      !function->builtin)
    analyze_function(s, function);
  // Volání se propojí s deklarací a získá typ funkce
  call->declaration = function->declaration;
  call->type = function->type;
  return s->ctx->error ? TYPE_UNKNOWN : call->type;
}

/**
 * @brief Analyzuje výraz a nastaví jeho typ a případnou deklaraci.
 *
 * Zpracovává literály, proměnné a volání funkcí, členy, interpolaci,
 * unární a binární operace. Ostatní uzly předá obecnému určení typu výrazu.
 *
 * @param s Stav analýzy.
 * @param node Uzel výrazu.
 * @return Type Typ výrazu, nebo TYPE_UNKNOWN při chybě.
 */
static Type analyze_expression(Semantic *s, Node *node) {
  if (!node || s->ctx->error)
    return TYPE_UNKNOWN;
  Type a = TYPE_UNKNOWN, b = TYPE_UNKNOWN;
  switch (node->kind) {
  // Literály mají pevně dané typy
  case N_INTEGER: node->type = TYPE_INT; return node->type;
  case N_DOUBLE: node->type = TYPE_DOUBLE; return node->type;
  case N_STRING: node->type = TYPE_STRING; return node->type;
  case N_BOOLEAN: node->type = TYPE_BOOL; return node->type;
  case N_UNIT: node->type = TYPE_UNIT; return node->type;
  // Jméno může být proměnná, nebo funkce bez parametrů
  case N_NAME: {
    Symbol *symbol = symtable_find(s->variables, node->token.text, node->token.length);
    if (symbol && symbol->kind == SYMBOL_VARIABLE) {
      node->declaration = symbol->declaration;
      node->type = symbol->type;
      return node->type;
    }
    // Není proměnná, zkusíme funkci bez parametrů
    Symbol *function = symtable_find_local(s->functions, node->token.text, node->token.length);
    if (function) {
      Node *groups[1] = {NULL};
      return call_symbol(s, function, node, groups, 0, TYPE_UNKNOWN);
    }
    semantic_error(s, 3, node, "undefined variable or parameterless function");
    return TYPE_UNKNOWN;
  }
  // Volání funkce se zápisem f(a, b)
  case N_CALL: {
    Symbol *function = symtable_find_local(s->functions, node->token.text, node->token.length);
    // Argumenty se zabalí do dočasného uzlu, aby je bylo možné předat stejnému kontrolnímu kódu
    Node args = {0};
    args.kind = N_ARGUMENTS;
    args.children = node->children;
    Node *groups[1] = {&args};
    return call_symbol(s, function, node, groups, 1, TYPE_UNKNOWN);
  }
  // Řetězec aplikací, může jít o funkci nebo o metodu rozšíření
  case N_APPLY: {
    Node **groups = NULL;
    size_t count = 0, capacity = 0;
    if (!collect_apply_groups(node, &groups, &count, &capacity, s->ctx))
      return TYPE_UNKNOWN;
    // Najde se základ řetězce, tedy jméno funkce nebo člen
    Node *base = node;
    while (base && base->kind == N_APPLY)
      base = base->left;
    Symbol *function = NULL;
    Type receiver = TYPE_UNKNOWN;
    if (base && base->kind == N_NAME) {
      function = symtable_find_local(s->functions, base->token.text, base->token.length);
    // Člen znamená metodu rozšíření, hledá se podle typu příjemce
    } else if (base && base->kind == N_MEMBER) {
      receiver = analyze_value(s, base->left);
      if (!s->ctx->error)
        function = symtable_find_method(s->methods, receiver, base->token.text, base->token.length);
    }
    Type result = call_symbol(s, function, node, groups, count, receiver);
    node->declaration = function ? function->declaration : NULL;
    return result;
  }
  // Člen hodnoty: vestavěné vlastnosti nebo metody rozšíření
  case N_MEMBER: {
    a = analyze_value(s, node->left);
    if (s->ctx->error) return TYPE_UNKNOWN;
    // Vestavěné členy podle názvu a typu příjemce
    if (node->token.length == 8 && !memcmp(node->token.text, "toString", 8))
      node->type = TYPE_STRING;
    else if (node->token.length == 5 && !memcmp(node->token.text, "toInt", 5) && a == TYPE_DOUBLE)
      node->type = TYPE_INT;
    else if (node->token.length == 5 && !memcmp(node->token.text, "floor", 5) && a == TYPE_DOUBLE)
      node->type = TYPE_DOUBLE;
    else if (node->token.length == 6 && !memcmp(node->token.text, "length", 6) && a == TYPE_STRING)
      node->type = TYPE_INT;
    // Jinak hledáme metodu rozšíření pro typ hodnoty
    else {
      Symbol *method = symtable_find_method(s->methods, a, node->token.text, node->token.length);
      if (!method) {
        semantic_error(s, 3, node, "unsupported value member");
        return TYPE_UNKNOWN;
      }
      Node *none[1] = {NULL};
      return call_symbol(s, method, node, none, 0, a);
    }
    return node->type;
  }
  // Interpolovaný řetězec: každá část musí mít známý typ
  case N_INTERPOLATION:
    for (NodeList *part = node->children; part && !s->ctx->error; part = part->next) {
      Type part_type = analyze_value(s, part->node);
      if (part_type == TYPE_UNKNOWN && !s->ctx->error)
        semantic_error(s, 6, part->node, "cannot interpolate an unknown value");
    }
    node->type = TYPE_STRING;
    return node->type;
  // Unární operace: plus a minus pro čísla, negace pro Boolean
  case N_UNARY:
    b = analyze_value(s, node->right);
    if ((node->token.kind == T_PLUS || node->token.kind == T_MINUS) && (b == TYPE_INT || b == TYPE_DOUBLE)) node->type = b;
    else if (node->token.kind == T_NOT && b == TYPE_BOOL) node->type = TYPE_BOOL;
    else semantic_error(s, 6, node, "invalid unary operand type");
    return s->ctx->error ? TYPE_UNKNOWN : node->type;
  // Binární operace, typ výsledku závisí na typech operandů
  case N_BINARY: {
    a = analyze_value(s, node->left);
    b = analyze_value(s, node->right);
    if (s->ctx->error) return TYPE_UNKNOWN;
    TokenKind op = node->token.kind;
    // Číselné operandy: Int nebo Double
    bool numeric = (a == TYPE_INT || a == TYPE_DOUBLE) && (b == TYPE_INT || b == TYPE_DOUBLE);
    // Logické operace vyžadují Boolean na obou stranách
    if ((op == T_AND || op == T_OR) && a == TYPE_BOOL && b == TYPE_BOOL)
      node->type = TYPE_BOOL;
    // Aritmetika: výsledek je Double, pokud je aspoň jeden operand Double
    else if ((op == T_PLUS || op == T_MINUS || op == T_STAR || op == T_SLASH) && numeric)
      node->type = (a == TYPE_DOUBLE || b == TYPE_DOUBLE) ? TYPE_DOUBLE : TYPE_INT;
    // Spojení dvou řetězců operátorem plus
    else if (op == T_PLUS && a == TYPE_STRING && b == TYPE_STRING)
      node->type = TYPE_STRING;
    // Rovnost je povolena pro stejné typy nebo pro čísla
    else if ((op == T_EQ || op == T_NE) && (a == b || numeric))
      node->type = TYPE_BOOL;
    // Porovnání uspořádání: čísla nebo řetězce
    else if ((op == T_LT || op == T_LE || op == T_GT || op == T_GE) && (numeric || (a == TYPE_STRING && b == TYPE_STRING)))
      node->type = TYPE_BOOL;
    else
      semantic_error(s, 6, node, "incompatible expression operand types");
    return s->ctx->error ? TYPE_UNKNOWN : node->type;
  }
  // Ostatní uzly se zpracují obecným určením typu výrazu
  default:
    return expression_type(s->ctx, node, resolve_variable, s, false);
  }
}

/**
 * @brief Obalovací funkce pro analýzu hodnoty, která deleguje na analyze_expression.
 *
 * @param s Stav analýzy.
 * @param node Uzel hodnoty.
 * @return Type Typ hodnoty.
 */
static Type analyze_value(Semantic *s, Node *node) {
  return analyze_expression(s, node);
}

/**
 * @brief Přidá proměnnou nebo parametr do zadané tabulky rozsahu.
 *
 * Každé proměnné se přidělí jedinečné číslo pro generování kódu. Duplicitní
 * jméno ve stejném bloku je chyba.
 *
 * @param s Stav analýzy.
 * @param scope Tabulka rozsahu, do které se proměnná vkládá.
 * @param declaration Uzel deklarace.
 * @param type Typ proměnné.
 * @param mutable true pro var, false pro val.
 * @param parameter true, pokud jde o parametr funkce.
 * @return bool true, pokud se proměnná přidala.
 */
static bool add_variable(Semantic *s, SymbolTable *scope, Node *declaration, Type type, bool mutable, bool parameter) {
  // Kontrola duplicity v lokálním rozsahu
  if (symtable_find_local(scope, declaration->token.text, declaration->token.length)) {
    semantic_error(s, 4, declaration, "variable is already defined in this block");
    return false;
  }
  Symbol *symbol = make_symbol(s, SYMBOL_VARIABLE, type);
  if (!symbol)
    return false;
  symbol->mutable = mutable;
  symbol->parameter = parameter;
  // Přidělení jedinečného čísla proměnné
  declaration->variable_id = s->next_variable_id;
  s->next_variable_id++;
  symbol->declaration = declaration;
  return symtable_insert(s->ctx, scope, declaration->token.text, declaration->token.length, symbol);
}

// Předběžné deklarace, bloky a příkazy se volají navzájem
static BlockResult analyze_block(Semantic *s, Node *block, bool new_scope);
static BlockResult analyze_statement(Semantic *s, Node *node);

/**
 * @brief Analyzuje větev příkazu if nebo while.
 *
 * Blok se analyzuje ve vlastním rozsahu, jiný příkaz přímo.
 *
 * @param s Stav analýzy.
 * @param branch Uzel větve.
 * @return BlockResult Výsledek analýzy větve.
 */
static BlockResult analyze_branch(Semantic *s, Node *branch) {
  if (branch && branch->kind == N_BLOCK)
    return analyze_block(s, branch, true);
  return analyze_statement(s, branch);
}

/**
 * @brief Analyzuje podmíněný příkaz if včetně obou větví.
 *
 * Podmínka musí být Boolean. Každá větev má vlastní rozsah. Výsledný typ
 * se odvodí podle toho, které větve vždy vracejí hodnotu.
 *
 * @param s Stav analýzy.
 * @param node Uzel if.
 * @param always_returns Výstup: true, pokud obě větve vždy vrací hodnotu.
 * @param then_type Výstup: typ hodnoty větve then.
 * @param else_type Výstup: typ hodnoty větve else.
 * @return Type Typ výsledku if, nebo TYPE_UNKNOWN při chybě.
 */
static Type analyze_if(Semantic *s, Node *node, bool *always_returns, Type *then_type, Type *else_type) {
  // Podmínka musí být typu Boolean
  Type condition = analyze_value(s, node->left);
  if (!s->ctx->error && condition != TYPE_BOOL)
    semantic_error(s, 6, node->left, "condition must have Boolean type");
  if (s->ctx->error)
    return TYPE_UNKNOWN;
  SymbolTable *outer = s->variables;
  // Větev then ve vlastním rozsahu
  SymbolTable *then_scope = symtable_create(s->ctx, outer);
  if (!then_scope)
    return TYPE_UNKNOWN;
  s->variables = then_scope;
  BlockResult yes = analyze_branch(s, node->right);
  s->variables = outer;
  if (s->ctx->error)
    return TYPE_UNKNOWN;
  *then_type = yes.type;
  // Bez větve else je výsledek Unit a nevrací se
  if (!node->third) {
    *else_type = TYPE_UNIT;
    *always_returns = false;
    return TYPE_UNIT;
  }
  // Větev else ve vlastním rozsahu
  SymbolTable *else_scope = symtable_create(s->ctx, outer);
  if (!else_scope)
    return TYPE_UNKNOWN;
  s->variables = else_scope;
  BlockResult no = analyze_branch(s, node->third);
  s->variables = outer;
  if (s->ctx->error)
    return TYPE_UNKNOWN;
  // Příkaz vrací jen tehdy, pokud oboje větve vrací
  *always_returns = yes.always_returns && no.always_returns;
  *else_type = no.type;
  if (*always_returns)
    return TYPE_UNIT;
  // Pokud jedna větev vrací, výsledkem je typ té druhé
  if (yes.always_returns)
    return no.type;
  if (no.always_returns)
    return yes.type;
  // Jinak musí být typy kompatibilní
  if (compatible(yes.type, no.type))
    return yes.type;
  if (compatible(no.type, yes.type))
    return no.type;
  return TYPE_UNKNOWN;
}

/**
 * @brief Analyzuje jeden příkaz uvnitř bloku.
 *
 * Zpracovává deklaraci proměnné, přiřazení, if, while, return a výraz jako
 * příkaz. Každá kontrola nastaví chybu s kódem odpovídajícím druhu problému.
 *
 * @param s Stav analýzy.
 * @param node Uzel příkazu.
 * @return BlockResult Typ příkazu a příznak, zda vždy vrací hodnotu.
 */
static BlockResult analyze_statement(Semantic *s, Node *node) {
  BlockResult result = {TYPE_UNIT, false, node};
  switch (node->kind) {
  // Deklarace proměnné: kontrola duplicity, typu inicializátoru a přidání do rozsahu
  case N_VARIABLE: {
    if (symtable_find_local(s->variables, node->token.text, node->token.length)) {
      semantic_error(s, 4, node, "variable is already defined in this block");
      break;
    }
    Type actual = analyze_value(s, node->left);
    if (s->ctx->error)
      break;
    // Bez anotace typu se převezme typ inicializátoru
    Type declared = node->type;
    if (declared == TYPE_UNKNOWN)
      declared = actual;
    else if (!compatible(declared, actual)) {
      semantic_error(s, 6, node, "initializer type is incompatible");
      break;
    }
    node->type = declared;
    add_variable(s, s->variables, node, declared, node->flag, false);
    break;
  }
  // Přiřazení: proměnná musí existovat, být var a mít kompatibilní typ
  case N_ASSIGN: {
    Symbol *target = symtable_find(s->variables, node->token.text, node->token.length);
    if (!target) {
      semantic_error(s, 3, node, "undefined variable");
      break;
    }
    if (target->kind != SYMBOL_VARIABLE) {
      semantic_error(s, 3, node, "assignment target is not a variable");
      break;
    }
    if (!target->mutable) {
      semantic_error(s, 7, node, "cannot assign to an immutable variable");
      break;
    }
    node->type = target->type;
    node->declaration = target->declaration;
    Type actual = analyze_value(s, node->left);
    if (!s->ctx->error && !compatible(target->type, actual))
      semantic_error(s, 6, node, "assigned value has an incompatible type");
    break;
  }
  // Podmíněný příkaz se deleguje na analyze_if
  case N_IF: {
    Type yes = TYPE_UNKNOWN, no = TYPE_UNKNOWN;
    result.type = analyze_if(s, node, &result.always_returns, &yes, &no);
    break;
  }
  // Cyklus while: podmínka Boolean a tělo v novém rozsahu
  case N_WHILE: {
    Type condition = analyze_value(s, node->left);
    if (!s->ctx->error && condition != TYPE_BOOL)
      semantic_error(s, 6, node->left, "condition must have Boolean type");
    if (!s->ctx->error) {
      SymbolTable *outer = s->variables;
      SymbolTable *loop_scope = symtable_create(s->ctx, outer);
      if (loop_scope) {
        s->variables = loop_scope;
        (void)analyze_branch(s, node->right);
        s->variables = outer;
      }
    }
    result.type = TYPE_UNIT;
    break;
  }
  // Return: funkce musí mít explicitní typ a typ návratové hodnoty musí odpovídat
  case N_RETURN: {
    node->declaration = s->current_function->declaration;
    node->type = s->current_function->type;
    s->saw_return = true;
    if (!s->current_function->has_explicit_type) {
      semantic_error(s, 6, node, "return requires an explicit function result type");
      break;
    }
    // Return bez hodnoty je platný jen u funkce typu Unit
    if (!node->left) {
      if (s->current_function->type != TYPE_UNIT)
        semantic_error(s, 6, node, "return without a value requires Unit result type");
    } else {
      Type actual = analyze_value(s, node->left);
      if (!s->ctx->error && s->current_function->type != TYPE_UNIT &&
          !compatible(s->current_function->type, actual))
        semantic_error(s, 6, node, "return value has an incompatible type");
    }
    result.type = TYPE_UNIT;
    result.always_returns = true;
    break;
  }
  // Výraz jako příkaz: jeho typ je typ celého příkazu
  case N_EXPR_STMT:
    result.type = analyze_value(s, node->left);
    break;
  default:
    semantic_error(s, 99, node, "unexpected AST node in statement");
    break;
  }
  return result;
}

/**
 * @brief Analyzuje blok příkazů.
 *
 * Pokud je požadován nový rozsah, vytvoří se pro blok vlastní tabulka. Po
 * příkazu, který vždy vrací hodnotu, se další příkazy již nepočítají
 * do výsledného typu.
 *
 * @param s Stav analýzy.
 * @param block Uzel bloku.
 * @param new_scope true, pokud má blok vlastní rozsah.
 * @return BlockResult Výsledek analýzy bloku.
 */
static BlockResult analyze_block(Semantic *s, Node *block, bool new_scope) {
  BlockResult result = {TYPE_UNIT, false, NULL};
  if (!block || block->kind != N_BLOCK) {
    semantic_error(s, 99, block ? block : s->current_function->declaration, "expected block AST");
    return result;
  }
  SymbolTable *outer = s->variables;
  // Vytvoření nového rozsahu pro blok
  if (new_scope) {
    s->variables = symtable_create(s->ctx, outer);
    if (!s->variables)
      return result;
  }
  bool terminated = false;
  // Analýza příkazů, výsledek se bere z posledního příkazu před ukončením
  for (NodeList *item = block->children; item && !s->ctx->error;
       item = item->next) {
    BlockResult statement = analyze_statement(s, item->node);
    if (!terminated) {
      result.type = statement.type;
      result.last = statement.last;
      result.always_returns = statement.always_returns;
      terminated = statement.always_returns;
    }
  }
  // Návrat k vnějšímu rozsahu
  if (new_scope)
    s->variables = outer;
  return result;
}

/* Walk iteratively so long expressions cannot exhaust the C stack. */
/**
 * @brief Předem analyzuje funkce, na které tělo funkce odkazuje.
 *
 * Prochází strom iterativně se zásobníkem, aby dlouhé výrazy nevyčerpaly
 * zásobník C. Pro každé volání funkce bez explicitního typu zajistí její
 * analýzu a kontroluje rekurzi.
 *
 * @param s Stav analýzy.
 * @param function Funkce, jejíž závislosti se prohledávají.
 * @return bool true, pokud závislosti proběhly bez chyby.
 */
static bool analyze_dependencies(Semantic *s, Symbol *function) {
  Node *root = function->declaration->left;
  size_t count = 0, capacity = 64;
  Node **stack = mem_alloc(s->ctx, capacity * sizeof *stack);
  if (!stack)
    return false;
  stack[count++] = root;
  while (count && !s->ctx->error) {
    Node *node = stack[--count];
    if (!node)
      continue;
    // Volání funkce bez explicitního typu se musí analyzovat předem
    if (node->kind == N_CALL) {
      Symbol *callee = symtable_find_local(s->functions, node->token.text, node->token.length);
      if (!callee) {
        semantic_error(s, 3, node, "undefined function");
        break;
      }
      if (callee->kind == SYMBOL_FUNCTION && !callee->builtin &&
          !callee->has_explicit_type) {
        // Funkce je právě analyzovaná, jde o rekurzi bez explicitního typu
        if (callee->analysis_state == 1) {
          semantic_error(s, 6, node, "recursive functions require explicit result types");
          break;
        }
        // Nezpracovaná funkce se analyzuje hned
        if (callee->analysis_state == 0 && !analyze_function(s, callee))
          break;
      }
    }
    // Spočítání potomků pro kontrolu velikosti zásobníku
    size_t child_count = 0;
    for (NodeList *child = node->children; child; child = child->next)
      ++child_count;
    if (count > SIZE_MAX - 3 || child_count > SIZE_MAX - count - 3) {
      semantic_error(s, 99, node, "semantic AST stack overflow");
      break;
    }
    size_t needed = count + 3 + child_count;
    // Zvětšení zásobníku podle potřeby
    if (needed > capacity) {
      size_t grown_capacity = capacity;
      while (grown_capacity < needed) {
        if (grown_capacity > SIZE_MAX / 2 / sizeof *stack) {
          semantic_error(s, 99, node, "semantic AST stack overflow");
          break;
        }
        grown_capacity *= 2;
      }
      if (s->ctx->error)
        break;
      Node **grown = mem_alloc(s->ctx, grown_capacity * sizeof *grown);
      if (!grown)
        break;
      memcpy(grown, stack, count * sizeof *grown);
      stack = grown;
      capacity = grown_capacity;
    }
    // Vložení všech potomků na zásobník
    if (node->left)
      stack[count++] = node->left;
    if (node->right)
      stack[count++] = node->right;
    if (node->third)
      stack[count++] = node->third;
    for (NodeList *child = node->children; child; child = child->next)
      stack[count++] = child->node;
  }
  return !s->ctx->error;
}

/**
 * @brief Vnitřní část analýzy jedné funkce.
 *
 * Nastaví rozsah parametrů, analyzuje tělo a ověří návratový typ. U funkce
 * bez explicitního typu odvodí typ z těla. Kontroluje, že @main vrací Unit
 * a že poslední if je v případě potřeby správně typovaný.
 *
 * @param s Stav analýzy.
 * @param function Analyzovaná funkce.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
static bool analyze_function_inner(Semantic *s, Symbol *function) {
  // Vestavěné funkce a již analyzované funkce se přeskočí
  if (!function || function->builtin || function->analysis_state == 2)
    return true;
  // Funkce v procesu analýzy: rekurze je povolena jen s explicitním typem
  if (function->analysis_state == 1) {
    if (!function->has_explicit_type) {
      semantic_error(s, 6, function->declaration, "recursive functions require explicit result types");
      return false;
    }
    return true;
  }
  function->analysis_state = 1;
  if (!analyze_dependencies(s, function))
    return false;

  // Uložení stavu nadřazené funkce, aby se mohla obnovit
  Symbol *outer_function = s->current_function;
  SymbolTable *outer_scope = s->variables;
  bool old_saw_return = s->saw_return;
  SymbolTable *scope = symtable_create(s->ctx, NULL);
  if (!scope)
    return false;
  s->variables = scope;
  s->current_function = function;
  s->saw_return = false;
  Node *declaration = function->declaration;
  // Příjemce metody rozšíření je prvním parametrem
  if (function->extension_method && function->receiver_declaration)
    add_variable(s, scope, function->receiver_declaration, function->receiver_type, false, true);
  // Parametry funkce, včetně skupin N_PARAMETERS
  for (NodeList *group = declaration->children; group && !s->ctx->error; group = group->next) {
    if (group->node->kind == N_PARAMETERS) {
      for (NodeList *param = group->node->children; param && !s->ctx->error; param = param->next)
        add_variable(s, scope, param->node, param->node->type, false, true);
    } else {
      add_variable(s, scope, group->node, group->node->type, false, true);
    }
  }

  // Analýza těla: blok, nebo jednořádkový výraz
  BlockResult body = {TYPE_UNKNOWN, false, declaration->left};
  if (!s->ctx->error) {
    if (declaration->left->kind == N_BLOCK)
      body = analyze_block(s, declaration->left, false);
    else
      body.type = analyze_value(s, declaration->left);
  }

  // Funkce @main musí vracet Unit
  if (!s->ctx->error && function->is_main && body.type != TYPE_UNIT &&
      !body.always_returns && function->type != TYPE_UNIT) {
    semantic_error(s, 6, declaration, "@main function must return Unit");
  }
  // Return v těle vyžaduje explicitní návratový typ
  if (!s->ctx->error && !function->has_explicit_type && s->saw_return)
    semantic_error(s, 6, declaration, "functions containing return need an explicit result type");

  // Posledním příkazem je if, který nevrací všude hodnotu
  if (!s->ctx->error && declaration->left->kind == N_BLOCK && body.last && body.last->kind == N_IF && !body.always_returns) {
    // Funkce Unit zahazuje hodnoty větví
    if (function->has_explicit_type && function->type == TYPE_UNIT) {
      /* An explicitly Unit function discards branch values. */
    // Bez explicitního typu a s typem Unit z větví se výsledek nastaví na Unit
    } else if (!function->has_explicit_type && body.type == TYPE_UNIT) {
      function->type = TYPE_UNIT;
    } else {
      semantic_error(
          s, 6, body.last,
          "a final if must return on every branch or have Unit branches");
    }
  }

  // Bez explicitního typu se návratový typ převezme z těla
  if (!s->ctx->error && !function->has_explicit_type) {
    function->type = body.type;
    declaration->type = body.type;
  }
  if (!s->ctx->error && function->is_main && function->type != TYPE_UNIT)
    semantic_error(s, 6, declaration, "@main function must return Unit");
  // Typ těla musí odpovídat explicitnímu návratovému typu
  if (!s->ctx->error && function->has_explicit_type &&
      function->type != TYPE_UNIT && !body.always_returns &&
      !compatible(function->type, body.type))
    semantic_error(s, 6, declaration, "function body result is incompatible with its result type");
  if (!s->ctx->error && !function->has_explicit_type &&
      function->type == TYPE_UNKNOWN)
    semantic_error(s, 6, declaration, "could not infer function result type");

  // Obnovení stavu nadřazené funkce
  s->variables = outer_scope;
  s->current_function = outer_function;
  s->saw_return = old_saw_return;
  if (!s->ctx->error)
    function->analysis_state = 2;
  return !s->ctx->error;
}

/**
 * @brief Analyzuje funkci a sleduje aktivní zásobník kvůli rekurzi.
 *
 * Pokud je funkce už v zásobníku aktivních analýz, prochází se celý cyklus
 * a každá funkce v něm musí mít explicitní návratový typ.
 *
 * @param s Stav analýzy.
 * @param function Funkce k analýze.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
static bool analyze_function(Semantic *s, Symbol *function) {
  // Vestavěné a hotové funkce se přeskočí
  if (!function || function->builtin || function->analysis_state == 2)
    return true;
  // Rozpracovaná funkce: kontrola cyklu v zásobníku aktivních analýz
  if (function->analysis_state == 1) {
    /* Every function on the recursive cycle needs an explicit result type,
     * including inferred functions between two annotated calls. */
    for (AnalysisFrame *frame = s->active; frame; frame = frame->previous) {
      if (!frame->function->has_explicit_type) {
        semantic_error(s, 6, frame->function->declaration, "recursive functions require explicit result types");
        return false;
      }
      if (frame->function == function)
        return true;
    }
    semantic_error(s, 99, function->declaration, "missing active function analysis");
    return false;
  }
  // Přidání rámce na zásobník aktivních analýz
  AnalysisFrame frame = {function, s->active};
  s->active = &frame;
  bool result = analyze_function_inner(s, function);
  s->active = frame.previous;
  return result;
}

/**
 * @brief Provede sémantickou analýzu celého programu.
 *
 * Nejdřív se vytvoří tabulky, zaregistrují vestavěné funkce a všechny
 * deklarace. Potom se analyzuje každá funkce a metoda rozšíření.
 *
 * @param ctx Kontext překladu.
 * @param program Kořen AST programu.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
bool semantic_analyze(Context *ctx, Node *program) {
  // Kontrola vstupů a stavu kontextu
  if (!ctx || !program || program->kind != N_PROGRAM || ctx->error)
    return false;
  Semantic semantic = {0};
  semantic.ctx = ctx;
  semantic.functions = symtable_create(ctx, NULL);
  semantic.methods = symtable_create(ctx, NULL);
  // Příprava tabulek, vestavěných funkcí a registrace deklarací
  if (!semantic.functions || !semantic.methods || !add_builtins(&semantic) || !register_functions(&semantic, program))
    return false;
  // Analýza těl všech funkcí a metod rozšíření
  for (NodeList *item = program->children; item && !ctx->error; item = item->next) {
    Node *declaration = item->node;
    if (declaration->kind == N_FUNCTION) {
      Symbol *function = symtable_find_local( semantic.functions, declaration->token.text, declaration->token.length);
      if (!analyze_function(&semantic, function))
        break;
    } else if (declaration->kind == N_EXTENSION) {
      // Každá metoda rozšíření se hledá podle typu příjemce a jména
      Node *receiver = declaration->left->children->node;
      for (NodeList *method = declaration->children; method && !ctx->error; method = method->next) {
        Symbol *symbol = symtable_find_method(semantic.methods, receiver->type, method->node->token.text, method->node->token.length);
        if (!analyze_function(&semantic, symbol))
          break;
      }
    }
  }
  return !ctx->error;
}
