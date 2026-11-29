// Author:  Lukáš Dvořák
// Login:   xdvora4d

#include "generator.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Záznam o jedné funkci, pro kterou se bude generovat kód.
 *
 * Funkce jsou spojeny do jednosměrného seznamu. Pole parameters obsahuje
 * všechny parametry v pořadí, v jakém se předávají, včetně případného
 * příjemce metody rozšíření.
 */
typedef struct Function Function;
struct Function {
    const Node *node;            // Uzel AST definice funkce
    const Node **parameters;     // Pole uzlů parametrů v pořadí předání
    size_t count;                // Počet parametrů (včetně příjemce)
    Function *next;              // Další funkce v seznamu
};

/**
 * @brief Stav generátoru cílového kódu.
 */
typedef struct {
    Context *ctx;                // Kontext překladu pro hlášení chyb
    FILE *out;                   // Výstupní proud, do kterého se zapisuje kód
    Function *functions, *last, *current;  // Seznam funkcí, poslední prvek a právě generovaná funkce
    size_t next_label;           // Počítadlo pro jedinečné návěstí ve výstupu
} Generator;

// Předběžné deklarace, výrazy a příkazy se volají navzájem
static bool expression(Generator *g, const Node *n);
static bool statement(Generator *g, const Node *n);

/**
 * @brief Zapíše formátovaný řetězec do výstupního proudu.
 *
 * Při chybě zápisu nastaví chybu v kontextu.
 *
 * @param g Stav generátoru.
 * @param format Formátovací řetězec v podobě printf.
 * @param ... Hodnoty pro formátovací řetězec.
 * @return bool true, pokud zápis proběhl.
 */
static bool emit(Generator *g, const char *format, ...) {
    va_list args;
    va_start(args, format);
    int result = vfprintf(g->out, format, args);
    va_end(args);
    // Záporný výsledek znamená chybu zápisu
    if (result < 0)
        fail(g->ctx, 99, 0, 0, "cannot write generated code");
    return result >= 0;
}

/**
 * @brief Nastaví chybu generátoru a vrátí false.
 *
 * Pozice chyby se převezme z uzlu, pokud je zadán.
 *
 * @param g Stav generátoru.
 * @param n Uzel, ke kterému se chyba vztahuje, nebo NULL.
 * @param message Textový popis chyby.
 * @return bool Vždy false.
 */
static bool error(Generator *g, const Node *n, const char *message) {
    fail(g->ctx, 99, n ? n->token.line : 0, n ? n->token.column : 0, message);
    return false;
}

/**
 * @brief Ověří, zda má uzel dané jméno tokenu.
 *
 * @param n Uzel, jehož jméno se kontroluje.
 * @param name Očekávané jméno.
 * @return bool true, pokud se text tokenu shoduje s jménem.
 */
static bool named(const Node *n, const char *name) {
    return n && n->token.length == strlen(name) && !memcmp(n->token.text, name, n->token.length);
}

/**
 * @brief Přetypuje celé číslo na desetinné, pokud je to potřeba.
 *
 * Instrukce INT2FLOATS se vydá jen tehdy, když se očekává Double a skutečný
 * typ je Int. Jinak nic nedělá.
 *
 * @param g Stav generátoru.
 * @param expected Očekávaný typ.
 * @param actual Skutečný typ hodnoty na zásobníku.
 * @return bool true, pokud generování proběhlo.
 */
static bool widen(Generator *g, Type expected, Type actual) {
    // Převod je nutný jen z Int na Double
    return expected != TYPE_DOUBLE || actual != TYPE_INT || emit(g, "INT2FLOATS\n");
}

/**
 * @brief Zjistí, zda je typ číselný.
 *
 * @param type Typ k ověření.
 * @return bool true pro Int a Double.
 */
static bool numeric(Type type) {
    return type == TYPE_INT || type == TYPE_DOUBLE;
}

/**
 * @brief Zaeviduje funkci nebo metodu rozšíření do seznamu funkcí.
 *
 * Sestaví pole parametrů. U metody rozšíření je příjemce prvním parametrem.
 * Seznamy parametrů (N_PARAMETERS) se rozbalí na jednotlivé uzly.
 *
 * @param g Stav generátoru.
 * @param n Uzel definice funkce.
 * @param receiver Uzel příjemce, nebo NULL u běžné funkce.
 * @return bool true, pokud se funkce zaevidovala.
 */
static bool add_function(Generator *g, const Node *n, const Node *receiver) {
    Function *f = mem_alloc(g->ctx, sizeof *f);
    if (!f)
        return false;
    f->node = n;
    // Příjemce se počítá jako jeden parametr navíc
    f->count = receiver ? 1 : 0;
    // Nejdřív spočítáme všechny parametry, včetně těch uvnitř seznamů
    for (const NodeList *p = n->children; p; p = p->next) {
        if (p->node->kind == N_PARAMETERS) {
            for (const NodeList *q = p->node->children; q; q = q->next)
                ++f->count;
        } else
            ++f->count;
    }
    // Alokace pole ukazatelů na parametry
    if (f->count) {
        f->parameters = mem_alloc(g->ctx, f->count * sizeof *f->parameters);
        if (!f->parameters)
            return false;
    }
    size_t i = 0;
    // Příjemce je vždy první
    if (receiver)
        f->parameters[i++] = receiver;
    // Naplnění pole parametry v pořadí jejich deklarace
    for (const NodeList *p = n->children; p; p = p->next) {
        if (p->node->kind == N_PARAMETERS) {
            for (const NodeList *q = p->node->children; q; q = q->next)
                f->parameters[i++] = q->node;
        } else
            f->parameters[i++] = p->node;
    }
    // Připojení na konec seznamu funkcí
    if (g->last)
        g->last->next = f;
    else
        g->functions = f;
    g->last = f;
    return true;
}

/**
 * @brief Najde záznam funkce podle jejího uzlu AST.
 *
 * @param g Stav generátoru.
 * @param n Uzel definice funkce.
 * @return Function* Nalezený záznam, nebo NULL.
 */
static Function *find_function(Generator *g, const Node *n) {
    for (Function *f = g->functions; f; f = f->next)
        if (f->node == n)
            return f;
    return NULL;
}

/**
 * @brief Vygeneruje deklarace DEFVAR pro všechny proměnné v podstromu.
 *
 * Projde celý podstrom rekurzivně a pro každý uzel N_VARIABLE vydá
 * deklaraci lokální proměnné v rámci funkce.
 *
 * @param g Stav generátoru.
 * @param n Kořen podstromu.
 * @return bool true, pokud generování proběhlo.
 */
static bool declarations(Generator *g, const Node *n) {
    if (!n)
        return true;
    // Deklarace lokální proměnné v tomto uzlu
    if (n->kind == N_VARIABLE &&
        !emit(g, "DEFVAR LF@var_%zu\n", n->variable_id))
        return false;
    // Rekurze do seznamu potomků a pevných větví
    for (const NodeList *p = n->children; p; p = p->next)
        if (!declarations(g, p->node))
            return false;
    return declarations(g, n->left) && declarations(g, n->right) && declarations(g, n->third);
}

/**
 * @brief Vygeneruje řetězcový literál na zásobník.
 *
 * Řídicí znaky, mezery, znak # a zpětné lomítko se zapisují jako trojmístná
 * oktalová escape sekvence, protože jsou v IFJcode26 jinak nepřípustné nebo
 * významové.
 *
 * @param g Stav generátoru.
 * @param t Token řetězcového literálu.
 * @return bool true, pokud generování proběhlo.
 */
static bool string_literal(Generator *g, const Token *t) {
    if (!emit(g, "PUSHS string@"))
        return false;
    for (size_t i = 0; i < t->length; ++i) {
        unsigned char c = (unsigned char)t->text[i];
        // Znaky, které je nutné escapovat v IFJcode26
        if (c <= 32 || c == '#' || c == '\\' || c >= 127) {
            if (!emit(g, "\\%03u", (unsigned)c))
                return false;
        } else if (!emit(g, "%c", c))
            return false;
    }
    return emit(g, "\n");
}

/**
 * @brief Vygeneruje spojení dvou řetězců ze zásobníku.
 *
 * Pravý operand je na vrcholu zásobníku, levý pod ním. Výsledek se vrátí
 * na zásobník.
 *
 * @param g Stav generátoru.
 * @return bool true, pokud generování proběhlo.
 */
static bool concatenate(Generator *g) {
    return emit(g, "POPS GF@concat_right\nPOPS GF@concat_left\n"
                   "CONCAT GF@concat_left GF@concat_left GF@concat_right\n"
                   "PUSHS GF@concat_left\n");
}

/**
 * @brief Převede hodnotu na zásobníku na řetězec podle jejího typu.
 *
 * Pro Unit se vypíše prázdné závorky "()", pro Boolean se volá pomocná
 * funkce builtin_boolString.
 *
 * @param g Stav generátoru.
 * @param type Typ hodnoty na zásobníku.
 * @return bool true, pokud generování proběhlo; false u neznámého typu.
 */
static bool stringify(Generator *g, Type type) {
    switch (type) {
    case TYPE_INT:
        return emit(g, "INT2STRS\n");
    case TYPE_DOUBLE:
        return emit(g, "FLOAT2STRS\n");
    // Řetězec už je řetězec, není třeba převádět
    case TYPE_STRING:
        return true;
    // Unit se zapíše jako prázdné závorky
    case TYPE_UNIT:
        return emit(g, "POPS GF@builtin_value\nPUSHS string@()\n");
    case TYPE_BOOL:
        return emit(g, "CALL $builtin_boolString\n");
    default:
        return error(g, NULL, "cannot convert unknown type to a string");
    }
}

/**
 * @brief Vygeneruje volání vestavěné funkce.
 *
 * Podporuje print, toStr, toInt, chr, strLength a funkce readLine, readInt,
 * readDouble, readBoolean, ord a subStr, které se volají jako pomocné rutiny.
 *
 * @param g Stav generátoru.
 * @param name Uzel se jménem funkce.
 * @param args Pole argumentů.
 * @param count Počet argumentů.
 * @return bool true, pokud generování proběhlo.
 */
static bool builtin(Generator *g, const Node *name, const Node **args,
                    size_t count) {
    // print vypíše hodnotu a na zásobník vrátí nil
    if (named(name, "print") && count == 1) {
        if (!expression(g, args[0]) || !emit(g, "POPS GF@print_arg\n"))
            return false;
        return (args[0]->type == TYPE_UNIT ? emit(g, "WRITE string@()\n") : emit(g, "WRITE GF@print_arg\n")) &&
               emit(g, "PUSHS nil@nil\n");
    }
    // toStr převede libovolný typ na řetězec
    if (named(name, "toStr") && count == 1)
        return expression(g, args[0]) && stringify(g, args[0]->type);
    // toInt převede Double na Int s omezením rozsahu
    if (named(name, "toInt") && count == 1)
        return expression(g, args[0]) && widen(g, TYPE_DOUBLE, args[0]->type) &&
               emit(g, "CALL $builtin_toInt\n");
    // chr vrátí znak s daným kódem
    if (named(name, "chr") && count == 1)
        return expression(g, args[0]) && emit(g, "INT2CHARS\n");
    // strLength vrátí délku řetězce
    if (named(name, "strLength") && count == 1)
        return expression(g, args[0]) &&
               emit(g, "POPS GF@builtin_value\n"
                       "STRLEN GF@builtin_value GF@builtin_value\nPUSHS "
                       "GF@builtin_value\n");
    // Ostatní vestavěné funkce se volají jako pomocné rutiny podle jména
    const char *routine = NULL;
    if (named(name, "readLine") && !count)
        routine = "readLine";
    else if (named(name, "readInt") && !count)
        routine = "readInt";
    else if (named(name, "readDouble") && !count)
        routine = "readDouble";
    else if (named(name, "readBoolean") && !count)
        routine = "readBoolean";
    else if (named(name, "ord") && count == 2)
        routine = "ord";
    else if (named(name, "subStr") && count == 3)
        routine = "subStr";
    // Neznámá funkce nebo špatný počet argumentů
    if (!routine)
        return error(g, name, "unknown built-in function or invalid arguments");
    // Argumenty se vyhodnotí zleva doprava a zůstanou na zásobníku
    for (size_t i = 0; i < count; ++i)
        if (!expression(g, args[i]))
            return false;
    return emit(g, "CALL $builtin_%s\n", routine);
}

/* Flatten lists only at the point of a complete call. Their boundaries and
 * arities have already been verified by semantics. Evaluation stays left to
 * right across all lists, and the receiver precedes explicit arguments. */
/**
 * @brief Vygeneruje volání uživatelské funkce, metody nebo vestavěné funkce.
 *
 * Řetězce volání (N_APPLY) se nejdřív rozbalí na jeden seznam argumentů.
 * Potom se argumenty vyhodnotí zleva doprava a předají se přes dočasný
 * rámec TF@arg_N.
 *
 * @param g Stav generátoru.
 * @param n Uzel volání nebo odkazu na funkci.
 * @return bool true, pokud generování proběhlo.
 */
static bool call(Generator *g, const Node *n) {
    const Node *base = n;
    size_t count = 0;
    // Procházení řetězce aplikací až ke jménu funkce a sčítání argumentů
    while (base->kind == N_APPLY) {
        if (!base->right || base->right->kind != N_ARGUMENTS)
            return error(g, n, "invalid argument-list AST");
        for (const NodeList *p = base->right->children; p; p = p->next)
            ++count;
        base = base->left;
        if (!base)
            return error(g, n, "missing callee");
    }
    if (n->kind == N_CALL)
        for (const NodeList *p = n->children; p; p = p->next)
            ++count;
    // Volání přes člen je metoda, příjemce je první argument
    bool receiver = base->kind == N_MEMBER;
    size_t total = count + (receiver ? 1u : 0u);
    const Node **args = total ? mem_alloc(g->ctx, total * sizeof *args) : NULL;
    if (total && !args)
        return false;
    size_t index = total;
    // Naplnění pole argumentů z jednotlivých seznamů
    if (n->kind == N_APPLY) {
        for (const Node *a = n; a->kind == N_APPLY; a = a->left) {
            size_t group_count = 0;
            for (const NodeList *p = a->right->children; p; p = p->next)
                ++group_count;
            index -= group_count;
            size_t j = index;
            for (const NodeList *p = a->right->children; p; p = p->next)
                args[j++] = p->node;
        }
    } else if (n->kind == N_CALL) {
        index = 0;
        for (const NodeList *p = n->children; p; p = p->next)
            args[index++] = p->node;
    }
    // Příjemce metody se uloží na začátek pole
    if (receiver)
        args[0] = base->left;
    // Volání bez deklarace je vestavěná funkce
    if (!n->declaration)
        return builtin(g, base, args, total);
    Function *f = find_function(g, n->declaration);
    if (!f || f->count != total)
        return error(g, n, "function binding or argument count is invalid");
    // Vyhodnocení argumentů a případné převedení Int na Double
    for (size_t i = 0; i < total; ++i)
        if (!expression(g, args[i]) || !widen(g, f->parameters[i]->type, args[i]->type))
            return false;
    // No temporary frame is kept alive while evaluating nested calls
    // Vytvoření nového rámce a přesun hodnot ze zásobníku do argumentů v obráceném pořadí
    if (!emit(g, "CREATEFRAME\n"))
        return false;
    for (size_t i = total; i > 0; --i)
        if (!emit(g, "DEFVAR TF@arg_%zu\nPOPS TF@arg_%zu\n", i - 1, i - 1))
            return false;
    return emit(g, "CALL $fn_%zu\n", f->node->variable_id);
}

/**
 * @brief Vygeneruje binární operaci.
 *
 * Logické and a or se vyhodnocují zkratově pomocí skoků. Aritmetické
 * operace se u smíšených typů převádí na Double. Porovnání <= a >= se
 * vyřeší kombinací < nebo > s rovností.
 *
 * @param g Stav generátoru.
 * @param n Uzel binární operace.
 * @return bool true, pokud generování proběhlo.
 */
static bool binary(Generator *g, const Node *n) {
    TokenKind op = n->token.kind;
    // Zkratové vyhodnocení logických operátorů
    if (op == T_AND || op == T_OR) {
        size_t id = g->next_label++;
        // Hodnota, při které se výsledek už zná bez vyhodnocení pravé strany
        const char *short_value = op == T_AND ? "false" : "true";
        return expression(g, n->left) &&
               emit(g, "PUSHS bool@%s\nJUMPIFEQS $short_%zu\n", short_value, id) &&
               expression(g, n->right) &&
               emit(g, "JUMP $logical_end_%zu\nLABEL $short_%zu\n"
                    "PUSHS bool@%s\nLABEL $logical_end_%zu\n", id, id, short_value, id);
    }
    // Pokud je aspoň jeden operand Double, počítá se v desetinných číslech
    bool use_double =
        numeric(n->left->type) && numeric(n->right->type) &&
        (n->left->type == TYPE_DOUBLE || n->right->type == TYPE_DOUBLE);
    // Vyhodnocení operandů a případné převedení na Double
    if (!expression(g, n->left) ||
        (use_double && !widen(g, TYPE_DOUBLE, n->left->type)) ||
        !expression(g, n->right) ||
        (use_double && !widen(g, TYPE_DOUBLE, n->right->type)))
        return false;
    // Spojení řetězců pomocí operátoru plus
    if (op == T_PLUS && n->type == TYPE_STRING)
        return concatenate(g);
    switch (op) {
    // Celočíselné operace se po výpočtu ořezávají na rozsah Int32
    case T_PLUS:
        return emit(g, use_double ? "ADDS\n" : "ADDS\nCALL $builtin_int32\n");
    case T_MINUS:
        return emit(g, use_double ? "SUBS\n" : "SUBS\nCALL $builtin_int32\n");
    case T_STAR:
        return emit(g, use_double ? "MULS\n" : "MULS\nCALL $builtin_int32\n");
    // Celočíselné dělení se provádí instrukcí IDIVS
    case T_SLASH:
        return emit(g, use_double ? "DIVS\n" : "IDIVS\nCALL $builtin_int32\n");
    case T_LT:
        return emit(g, "LTS\n");
    case T_GT:
        return emit(g, "GTS\n");
    case T_EQ:
        return emit(g, "EQS\n");
    // Nerovnost je negace rovnosti
    case T_NE:
        return emit(g, "EQS\nNOTS\n");
    // Menší nebo rovno a větší nebo rovno se skládají z ostré nerovnosti a rovnosti
    case T_LE:
    case T_GE:
        return emit(g,
                    "POPS GF@compare_right\nPOPS GF@compare_left\n"
                    "PUSHS GF@compare_left\nPUSHS GF@compare_right\n%s\n"
                    "PUSHS GF@compare_left\nPUSHS GF@compare_right\nEQS\nORS\n",
                    op == T_LE ? "LTS" : "GTS");
    default:
        return error(g, n, "unsupported binary operator");
    }
}

/**
 * @brief Vygeneruje kód pro výraz a jeho výsledek položí na zásobník.
 *
 * Zpracovává literály, proměnné, volání, členy, interpolaci, unární
 * a binární operace.
 *
 * @param g Stav generátoru.
 * @param n Uzel výrazu.
 * @return bool true, pokud generování proběhlo.
 */
static bool expression(Generator *g, const Node *n) {
    if (!n || g->ctx->error)
        return false;
    switch (n->kind) {
    // Číselné literály: odstranění podtržítek a přípony D, potom zápis do IFJcode26
    case N_INTEGER:
    case N_DOUBLE: {
        char *text = mem_alloc(g->ctx, n->token.length + 1);
        if (!text)
            return false;
        size_t length = 0;
        // Odstranění oddělovačů podtržítek
        for (size_t i = 0; i < n->token.length; ++i)
            if (n->token.text[i] != '_')
                text[length++] = n->token.text[i];
        // Odstranění přípony D u desetinných čísel
        if (n->kind == N_DOUBLE && length &&
            (text[length - 1] == 'd' || text[length - 1] == 'D'))
            --length;
        text[length] = '\0';
        // Celá čísla se zapíšou přímo, desetinná přes hexadecimální formát %a
        return n->kind == N_INTEGER ? emit(g, "PUSHS int@%s\n", text) : emit(g, "PUSHS float@%a\n", strtod(text, NULL));
    }
    case N_STRING:
        return string_literal(g, &n->token);
    // Hodnota Unit se reprezentuje jako nil
    case N_UNIT:
        return emit(g, "PUSHS nil@nil\n");
    case N_BOOLEAN:
        return emit(g, "PUSHS bool@%s\n", n->token.kind == T_TRUE ? "true" : "false");
    // Jméno může být odkaz na funkci bez parametrů, nebo na proměnnou
    case N_NAME:
        if (n->declaration && n->declaration->kind == N_FUNCTION)
            return call(g, n);
        if (!n->declaration)
            return error(g, n, "variable declaration is missing");
        return emit(g, "PUSHS LF@var_%zu\n", n->declaration->variable_id);
    case N_CALL:
    case N_APPLY:
        return call(g, n);
    // Přístup k členu: buď metoda rozšíření, nebo vestavěná vlastnost
    case N_MEMBER:
        if (n->declaration)
            return call(g, n);
        if (!expression(g, n->left))
            return false;
        if (named(n, "toString"))
            return stringify(g, n->left->type);
        if (named(n, "toInt"))
            return emit(g, "CALL $builtin_toInt\n");
        if (named(n, "floor"))
            return emit(g, "CALL $builtin_floor\n");
        if (named(n, "length"))
            return emit(g, "POPS GF@builtin_value\n"
                           "STRLEN GF@builtin_value GF@builtin_value\nPUSHS "
                           "GF@builtin_value\n");
        return error(g, n, "unsupported member");
    case N_BINARY:
        return binary(g, n);
    // Interpolovaný řetězec se složí z jednotlivých částí spojených konkatenací
    case N_INTERPOLATION:
        if (!emit(g, "PUSHS string@\n"))
            return false;
        for (const NodeList *p = n->children; p; p = p->next)
            if (!expression(g, p->node) || !stringify(g, p->node->type) ||
                !concatenate(g))
                return false;
        return true;
    // Unární minus se realizuje vynásobením -1, plus se nemění
    case N_UNARY:
        if (!expression(g, n->right))
            return false;
        if (n->token.kind == T_MINUS)
            return emit(g, n->type == TYPE_DOUBLE ? "PUSHS float@-0x1p+0\nMULS\n" : "PUSHS int@-1\nMULS\nCALL $builtin_int32\n");
        if (n->token.kind == T_NOT)
            return emit(g, "NOTS\n");
        return n->token.kind == T_PLUS || error(g, n, "unsupported unary operator");
    // Výraz použitý jako příkaz
    case N_EXPR_STMT:
        return expression(g, n->left);
    default:
        return error(g, n, "unsupported expression AST");
    }
}

/**
 * @brief Vygeneruje blok příkazů nebo jediný příkaz.
 *
 * @param g Stav generátoru.
 * @param n Uzel bloku nebo příkazu, může být NULL.
 * @return bool true, pokud generování proběhlo.
 */
static bool branch(Generator *g, const Node *n) {
    // Prázdná větev se nic negeneruje
    if (!n)
        return true;
    // Jediný příkaz bez bloku
    if (n->kind != N_BLOCK)
        return statement(g, n);
    for (const NodeList *p = n->children; p; p = p->next)
        if (!statement(g, p->node))
            return false;
    return true;
}

/**
 * @brief Vygeneruje kód pro jeden příkaz.
 *
 * Zpracovává bloky, deklarace a přiřazení, výrazy jako příkazy, podmínky
 * if, cyklus while a návrat z funkce.
 *
 * @param g Stav generátoru.
 * @param n Uzel příkazu.
 * @return bool true, pokud generování proběhlo.
 */
static bool statement(Generator *g, const Node *n) {
    switch (n->kind) {
    case N_BLOCK:
        return branch(g, n);
    // Deklarace i přiřazení uloží hodnotu do lokální proměnné
    case N_VARIABLE:
    case N_ASSIGN: {
        // Cílová proměnná je u deklarace sám uzel, u přiřazení jeho deklarace
        const Node *target = n->kind == N_VARIABLE ? n : n->declaration;
        if (!target)
            return error(g, n, "assignment binding is missing");
        return expression(g, n->left) && widen(g, n->type, n->left->type) &&
               emit(g, "POPS LF@var_%zu\n", target->variable_id);
    }
    // Výsledek výrazu se zahodí přes pomocnou proměnnou
    case N_EXPR_STMT:
        return expression(g, n->left) && emit(g, "POPS GF@builtin_value\n");
    // Podmíněný příkaz: skok na else, pokud je podmínka nepravdivá
    case N_IF: {
        size_t id = g->next_label++;
        return expression(g, n->left) &&
               emit(g, "PUSHS bool@false\nJUMPIFEQS $else_%zu\n", id) &&
               branch(g, n->right) &&
               emit(g, "JUMP $endif_%zu\nLABEL $else_%zu\n", id, id) &&
               branch(g, n->third) && emit(g, "LABEL $endif_%zu\n", id);
    }
    // Cyklus while: návěstí na začátku, skok za cyklus při nepravdivé podmínce
    case N_WHILE: {
        size_t id = g->next_label++;
        return emit(g, "LABEL $while_%zu\n", id) && expression(g, n->left) &&
               emit(g, "PUSHS bool@false\nJUMPIFEQS $endwhile_%zu\n", id) &&
               branch(g, n->right) &&
               emit(g, "JUMP $while_%zu\nLABEL $endwhile_%zu\n", id, id);
    }
    // Return: hodnota se převede na typ funkce a skočí se na společný návrat
    case N_RETURN: {
        const Node *f = g->current->node;
        if (n->left) {
            if (!expression(g, n->left) || !widen(g, f->type, n->left->type))
                return false;
            // Funkce typu Unit musí vrátit nil místo původní hodnoty
            if (f->type == TYPE_UNIT &&
                !emit(g, "POPS GF@builtin_value\nPUSHS nil@nil\n"))
                return false;
        } else if (!emit(g, "PUSHS nil@nil\n"))
            return false;
        return emit(g, "JUMP $return_%zu\n", f->variable_id);
    }
    default:
        return error(g, n, "unsupported statement AST");
    }
}

/**
 * @brief Vygeneruje kód celé funkce.
 *
 * Funkce začíná návěstím a rámcem. Parametry se přesunou z TF@arg_N do
 * lokálních proměnných. Výsledkem těla je poslední výraz nebo nil. Na konci
 * je společné návěstí návratu.
 *
 * @param g Stav generátoru.
 * @param f Záznam funkce, který se má vygenerovat.
 * @return bool true, pokud generování proběhlo.
 */
static bool function(Generator *g, Function *f) {
    g->current = f;
    const Node *n = f->node, *body = n->left;
    // Návěstí funkce a vytvoření nového lokálního rámce
    if (!emit(g, "LABEL $fn_%zu\nPUSHFRAME\n", n->variable_id))
        return false;
    // Parametry: deklarace a přesun hodnoty z argumentu do lokální proměnné
    for (size_t i = 0; i < f->count; ++i)
        if (!emit(g, "DEFVAR LF@var_%zu\nMOVE LF@var_%zu LF@arg_%zu\n",
                  f->parameters[i]->variable_id, f->parameters[i]->variable_id, i))
            return false;
    // Deklarace všech lokálních proměnných těla
    if (!declarations(g, body))
        return false;
    Type result = TYPE_UNIT;
    bool has_result = false;
    // Tělo jako blok: poslední výraz se bere jako návratová hodnota
    if (body->kind == N_BLOCK) {
        for (const NodeList *p = body->children; p; p = p->next) {
            if (!p->next && p->node->kind == N_EXPR_STMT) {
                if (!expression(g, p->node->left))
                    return false;
                result = p->node->left->type;
                has_result = true;
            } else if (!statement(g, p->node))
                return false;
        }
    // Tělo jako jednořádkový výraz
    } else {
        if (!expression(g, body))
            return false;
        result = body->type;
        has_result = true;
    }
    // Bez výsledku se na zásobník vloží nil
    if (!has_result && !emit(g, "PUSHS nil@nil\n"))
        return false;
    // Převedení návratové hodnoty na deklarovaný typ funkce
    if (!widen(g, n->type, result))
        return false;
    // Funkce typu Unit vrací nil
    if (n->type == TYPE_UNIT &&
        !emit(g, "POPS GF@builtin_value\nPUSHS nil@nil\n"))
        return false;
    // Společný návrat z funkce
    return emit(g, "LABEL $return_%zu\nPOPFRAME\nRETURN\n", n->variable_id);
}

/**
 * @brief Vygeneruje pomocné rutiny pro vestavěné funkce.
 *
 * Rutiny se zapisují jako návěstí IFJcode26 a volají se přes CALL. Patří
 * sem čtení vstupu, převody typů, rozsah Int32, funkce floor a boolString.
 *
 * @param g Stav generátoru.
 * @return bool true, pokud zápis proběhl.
 */
static bool runtime(Generator *g) {
    FILE *out = g->out;
    // Handle built-in function for reading a line from input
    // Načtení řádku ze vstupu, prázdný vstup se převede na prázdný řetězec
    if (fputs("LABEL $builtin_readLine\n"
              "READ GF@builtin_value string\n"
              "JUMPIFNEQ $builtin_readLine_done GF@builtin_value nil@nil\n"
              "MOVE GF@builtin_value string@\n"
              "LABEL $builtin_readLine_done\n"
              "PUSHS GF@builtin_value\n"
              "RETURN\n",
              out) == EOF)
        return false;
    // Decimal input with surrounding whitespace and Int32 boundsS
    // Čtení celého čísla s kontrolou mezer a rozsahu Int32, neplatný vstup vrátí 0
    if (!emit(g,
              "LABEL $builtin_readInt\n"
              "READ GF@builtin_text string\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@builtin_text nil@nil\n"
              "STRLEN GF@builtin_length GF@builtin_text\n"
              "MOVE GF@builtin_index int@0\n"
              "MOVE GF@builtin_value int@0\n"
              "MOVE GF@read_sign int@1\n"
              "MOVE GF@read_bound int@2147483647\n"
              "MOVE GF@read_seen bool@false\n"
              "LABEL $builtin_readInt_leading\n"
              "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@builtin_check bool@false\n"
              "STRI2INT GF@read_digit GF@builtin_text GF@builtin_index\n"
              "JUMPIFEQ $builtin_readInt_skip GF@read_digit int@32\n"
              "LT GF@builtin_check GF@read_digit int@9\n"
              "JUMPIFEQ $builtin_readInt_sign GF@builtin_check bool@true\n"
              "GT GF@builtin_check GF@read_digit int@13\n"
              "JUMPIFEQ $builtin_readInt_sign GF@builtin_check bool@true\n"
              "LABEL $builtin_readInt_skip\n"
              "ADD GF@builtin_index GF@builtin_index int@1\n"
              "JUMP $builtin_readInt_leading\n"
              "LABEL $builtin_readInt_sign\n"
              "JUMPIFEQ $builtin_readInt_negative GF@read_digit int@45\n"
              "JUMPIFNEQ $builtin_readInt_digits GF@read_digit int@43\n"
              "ADD GF@builtin_index GF@builtin_index int@1\n"
              "JUMP $builtin_readInt_digits\n"
              "LABEL $builtin_readInt_negative\n"
              "MOVE GF@read_sign int@-1\n"
              "MOVE GF@read_bound int@2147483648\n"
              "ADD GF@builtin_index GF@builtin_index int@1\n"
              "LABEL $builtin_readInt_digits\n"
              "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
              "JUMPIFEQ $builtin_readInt_done GF@builtin_check bool@false\n"
              "STRI2INT GF@read_digit GF@builtin_text GF@builtin_index\n"
              "LT GF@builtin_check GF@read_digit int@48\n"
              "JUMPIFEQ $builtin_readInt_trailing GF@builtin_check bool@true\n"
              "GT GF@builtin_check GF@read_digit int@57\n"
              "JUMPIFEQ $builtin_readInt_trailing GF@builtin_check bool@true\n"
              "SUB GF@read_digit GF@read_digit int@48\n"
              "MUL GF@builtin_value GF@builtin_value int@10\n"
              "ADD GF@builtin_value GF@builtin_value GF@read_digit\n"
              "GT GF@builtin_check GF@builtin_value GF@read_bound\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@builtin_check bool@true\n"
              "MOVE GF@read_seen bool@true\n"
              "ADD GF@builtin_index GF@builtin_index int@1\n"
              "JUMP $builtin_readInt_digits\n"
              "LABEL $builtin_readInt_trailing\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@read_seen bool@false\n"
              "JUMPIFEQ $builtin_readInt_tail_skip GF@read_digit int@32\n"
              "LT GF@builtin_check GF@read_digit int@9\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@builtin_check bool@true\n"
              "GT GF@builtin_check GF@read_digit int@13\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@builtin_check bool@true\n"
              "LABEL $builtin_readInt_tail_skip\n"
              "ADD GF@builtin_index GF@builtin_index int@1\n"
              "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
              "JUMPIFEQ $builtin_readInt_done GF@builtin_check bool@false\n"
              "STRI2INT GF@read_digit GF@builtin_text GF@builtin_index\n"
              "JUMP $builtin_readInt_trailing\n"
              "LABEL $builtin_readInt_done\n"
              "JUMPIFEQ $builtin_readInt_invalid GF@read_seen bool@false\n"
              "MUL GF@builtin_value GF@builtin_value GF@read_sign\n"
              "PUSHS GF@builtin_value\n"
              "RETURN\n"
              "LABEL $builtin_readInt_invalid\n"
              "PUSHS int@0\n"
              "RETURN\n"))
        return false;
    // Handle built-in function for reading a double from input
    // Čtení desetinného čísla, při neplatném vstupu se vrátí 0.0
    if (fputs("LABEL $builtin_readDouble\n"
              "READ GF@builtin_value float\n"
              "JUMPIFNEQ $builtin_readDouble_done GF@builtin_value nil@nil\n"
              "MOVE GF@builtin_value float@0x0p+0\n"
              "LABEL $builtin_readDouble_done\n"
              "PUSHS GF@builtin_value\n"
              "RETURN\n",
              out) == EOF)
        return false;
    // Handle built-in function for ord(text, index)
    // Kód znaku na dané pozici, mimo rozsah vrátí -1
    if (fputs("LABEL $builtin_ord\n"
              "POPS GF@builtin_index\n"
              "POPS GF@builtin_text\n"

              "LT GF@builtin_check GF@builtin_index int@0\n"
              "JUMPIFEQ $builtin_ord_invalid GF@builtin_check bool@true\n"

              "STRLEN GF@builtin_length GF@builtin_text\n"
              "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
              "JUMPIFEQ $builtin_ord_invalid GF@builtin_check bool@false\n"

              "STRI2INT GF@builtin_value GF@builtin_text GF@builtin_index\n"
              "JUMP $builtin_ord_done\n"

              "LABEL $builtin_ord_invalid\n"
              "MOVE GF@builtin_value int@-1\n"

              "LABEL $builtin_ord_done\n"
              "PUSHS GF@builtin_value\n"
              "RETURN\n",
              out) == EOF)
        return false;
    // Handle built-in function for substring extraction
    // Výřez řetězce od indexu po koncový index, neplatný rozsah ukončí program s chybou 40
    if (fputs("LABEL $builtin_subStr\n"
              "POPS GF@builtin_end\n"
              "POPS GF@builtin_index\n"
              "POPS GF@builtin_text\n"
              "STRLEN GF@builtin_length GF@builtin_text\n"

              "LT GF@builtin_check GF@builtin_index int@0\n"
              "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

              "LT GF@builtin_check GF@builtin_end int@0\n"
              "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

              "GT GF@builtin_check GF@builtin_index GF@builtin_end\n"
              "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

              "LT GF@builtin_check GF@builtin_index GF@builtin_length\n"
              "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@false\n"

              "GT GF@builtin_check GF@builtin_end GF@builtin_length\n"
              "JUMPIFEQ $builtin_subStr_invalid GF@builtin_check bool@true\n"

              "MOVE GF@builtin_value string@\n"
              "LABEL $builtin_subStr_loop\n"
              "JUMPIFEQ $builtin_subStr_done GF@builtin_index GF@builtin_end\n"
              "GETCHAR GF@builtin_character GF@builtin_text GF@builtin_index\n"
              "CONCAT GF@builtin_value GF@builtin_value GF@builtin_character\n"
              "ADD GF@builtin_index GF@builtin_index int@1\n"
              "JUMP $builtin_subStr_loop\n"

              "LABEL $builtin_subStr_done\n"
              "PUSHS GF@builtin_value\n"
              "RETURN\n"

              "LABEL $builtin_subStr_invalid\n"
              "EXIT int@40\n",
              out) == EOF)
        return false;
    // Převod celého čísla do rozsahu 32bitového znaménkového Int (zabalení přetečení)
    // a dále toInt, readBoolean, boolString, floor
    return emit(g,
                "LABEL $builtin_int32\n"
                "POPS GF@builtin_value\n"
                "IDIV GF@int_quotient GF@builtin_value int@4294967296\n"
                "MUL GF@int_quotient GF@int_quotient int@4294967296\n"
                "SUB GF@builtin_value GF@builtin_value GF@int_quotient\n"
                "GT GF@builtin_check GF@builtin_value int@2147483647\n"
                "JUMPIFEQ $builtin_int32_lower GF@builtin_check bool@false\n"
                "SUB GF@builtin_value GF@builtin_value int@4294967296\n"
                "LABEL $builtin_int32_lower\n"
                "LT GF@builtin_check GF@builtin_value int@-2147483648\n"
                "JUMPIFEQ $builtin_int32_done GF@builtin_check bool@false\n"
                "ADD GF@builtin_value GF@builtin_value int@4294967296\n"
                "LABEL $builtin_int32_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n"
                "LABEL $builtin_toInt\n"
                "POPS GF@builtin_value\n"
                "EQ GF@builtin_check GF@builtin_value GF@builtin_value\n"
                "JUMPIFEQ $builtin_toInt_nan GF@builtin_check bool@false\n"
                "GT GF@builtin_check GF@builtin_value float@0x1.fffffffcp+30\n"
                "JUMPIFEQ $builtin_toInt_high GF@builtin_check bool@true\n"
                "LT GF@builtin_check GF@builtin_value float@-0x1p+31\n"
                "JUMPIFEQ $builtin_toInt_low GF@builtin_check bool@true\n"
                "FLOAT2INT GF@builtin_value GF@builtin_value\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n"
                "LABEL $builtin_toInt_high\n"
                "PUSHS int@2147483647\n"
                "RETURN\n"
                "LABEL $builtin_toInt_low\n"
                "PUSHS int@-2147483648\n"
                "RETURN\n"
                "LABEL $builtin_toInt_nan\n"
                "PUSHS int@0\n"
                "RETURN\n"
                "LABEL $builtin_readBoolean\n"
                "READ GF@builtin_value bool\n"
                "JUMPIFNEQ $builtin_readBoolean_done GF@builtin_value nil@nil\n"
                "MOVE GF@builtin_value bool@false\n"
                "LABEL $builtin_readBoolean_done\n"
                "PUSHS GF@builtin_value\n"
                "RETURN\n"
                "LABEL $builtin_boolString\n"
                "POPS GF@builtin_value\n"
                "JUMPIFEQ $builtin_boolString_true GF@builtin_value bool@true\n"
                "PUSHS string@false\n"
                "RETURN\n"
                "LABEL $builtin_boolString_true\n"
                "PUSHS string@true\n"
                "RETURN\n"
                "LABEL $builtin_floor\n"
                "POPS GF@floor_value\n"
                "EQ GF@builtin_check GF@floor_value GF@floor_value\n"
                "JUMPIFEQ $builtin_floor_original GF@builtin_check bool@false\n"
                "JUMPIFEQ $builtin_floor_original GF@floor_value float@0x0p+0\n"
                "LT GF@builtin_check GF@floor_value float@0x1p+52\n"
                "JUMPIFEQ $builtin_floor_original GF@builtin_check bool@false\n"
                "GT GF@builtin_check GF@floor_value float@-0x1p+52\n"
                "JUMPIFEQ $builtin_floor_original GF@builtin_check bool@false\n"
                "FLOAT2INT GF@floor_int GF@floor_value\n"
                "INT2FLOAT GF@floor_rounded GF@floor_int\n"
                "LT GF@builtin_check GF@floor_value GF@floor_rounded\n"
                "JUMPIFEQ $builtin_floor_done GF@builtin_check bool@false\n"
                "SUB GF@floor_rounded GF@floor_rounded float@0x1p+0\n"
                "LABEL $builtin_floor_done\n"
                "PUSHS GF@floor_rounded\n"
                "RETURN\n"
                "LABEL $builtin_floor_original\n"
                "PUSHS GF@floor_value\n"
                "RETURN\n");
}

/**
 * @brief Vygeneruje kompletní program v jazyce IFJcode26.
 *
 * Nejdřív se zaevidují všechny funkce a metody rozšíření, potom se najde
 * vstupní funkce označená @main. Zapíše se hlavička, globální pomocné
 * proměnné, volání vstupní funkce, runtime a nakonec všechny funkce.
 *
 * @param ctx Kontext překladu.
 * @param root Kořen AST programu.
 * @param out Výstupní proud.
 * @return bool true, pokud generování proběhlo bez chyby.
 */
bool generate_program(Context *ctx, Node *root, FILE *out) {
    // Kontrola vstupů a stavu kontextu
    if (!ctx || !root || root->kind != N_PROGRAM || ctx->error)
        return false;
    Generator g = {0};
    g.ctx = ctx;
    g.out = out;
    const Node *entry = NULL;
    // Zaevidování všech funkcí a metod rozšíření
    for (const NodeList *p = root->children; p; p = p->next) {
        const Node *n = p->node;
        if (n->kind == N_FUNCTION) {
            if (!add_function(&g, n, NULL))
                return false;
            // Funkce označená @main je vstupní bod
            if (n->flag)
                entry = n;
        } else if (n->kind == N_EXTENSION) {
            // Příjemce rozšíření je první parametr každé jeho metody
            const Node *receiver =
                n->left && n->left->children ? n->left->children->node : NULL;
            if (!receiver)
                return error(&g, n, "extension receiver is missing");
            for (const NodeList *method = n->children; method;
                 method = method->next)
                if (!add_function(&g, method->node, receiver))
                    return false;
        } else
            return error(&g, n, "unsupported top-level declaration");
    }
    if (!entry)
        return error(&g, root, "entry function not found");
    // Hlavička souboru IFJcode26
    if (!emit(&g, ".IFJcode26\n"))
        return false;
    // Pomocné globální proměnné používané vygenerovaným kódem
    static const char *const scratch[] = {
        "print_arg",     "compare_left",   "compare_right", "builtin_check",
        "builtin_value", "concat_left",    "concat_right",  "builtin_text",
        "builtin_index", "builtin_length", "builtin_end",   "builtin_character",
        "floor_value",   "floor_int",      "floor_rounded", "int_quotient",
        "read_sign",     "read_bound",     "read_seen",     "read_digit"};
    for (size_t i = 0; i < sizeof scratch / sizeof *scratch; ++i)
        if (!emit(&g, "DEFVAR GF@%s\n", scratch[i]))
            return false;
    // Volání vstupní funkce, po jejím návratu se program ukončí s kódem 0
    if (!emit(&g, "CREATEFRAME\nCALL $fn_%zu\nPOPS GF@builtin_value\nEXIT int@0\n", entry->variable_id) || !runtime(&g))
        return false;
    // Generování kódu pro každou zaevidovanou funkci
    for (Function *f = g.functions; f; f = f->next)
        if (!function(&g, f))
            return false;
    return !ctx->error && !ferror(out);
}
