// Author: Damir Zhumagaliyev
// Login: x264294

#ifndef IFJ26_UTILS_H
#define IFJ26_UTILS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/**
 * @brief Neprůhledný typ záznamu o jedné alokaci paměti.
 *
 * Všechny alokace provedené přes mem_alloc() jsou spojeny do jednosměrného
 * seznamu, aby je bylo možné na konci překladu uvolnit jedním průchodem.
 */
typedef struct Allocation Allocation;

/**
 * @brief Kontext překladu, který nese stav celého běhu.
 *
 * Kontext si uchovává seznam všech alokací, informaci o chybě (kód, pozice
 * a zprávu) a příznaky pro rozšířený režim jazyka.
 */
typedef struct {
    Allocation *allocations;   // Začátek seznamu všech alokací pro pozdější uvolnění
    int error;                 // Kód chyby; 0 znamená, že žádná chyba nenastala
    unsigned lambda_depth;     // Hloubka vnoření lambda výrazů
    bool extensions;           // Příznak, zda je zapnutý rozšířený režim jazyka
    size_t line, column;       // Řádek a sloupec, kde chyba vznikla
    char message[256];         // Textový popis chyby pro uživatele
} Context;

/**
 * @brief Alokuje paměť pomocí kontextu, aby ji bylo možné uvolnit společně.
 *
 * Paměť je vynulována a záznam o ní je uložen do seznamu alokací kontextu.
 * Pokud už v kontextu chyba existuje, funkce nic nealokuje.
 *
 * @param ctx Kontext překladu.
 * @param size Počet bajtů, které se mají alokovat.
 * @return void* Ukazatel na nově alokovanou paměť, nebo NULL při chybě.
 */
void *mem_alloc(Context *ctx, size_t size);

/**
 * @brief Vytvoří kopii řetězce v paměti spravované kontextem.
 *
 * Výsledek je ukončen nulovým bajtem, i když zdrojová data nulový bajt
 * neobsahují.
 *
 * @param ctx Kontext překladu.
 * @param data Ukazatel na zdrojová data.
 * @param length Počet bajtů, které se mají zkopírovat.
 * @return char* Nový řetězec, nebo NULL při chybě.
 */
char *mem_string(Context *ctx, const char *data, size_t length);

/**
 * @brief Uvolní veškerou paměť alokovanou přes kontext.
 *
 * @param ctx Kontext překladu, jehož alokace se mají uvolnit.
 */
void context_destroy(Context *ctx);

/**
 * @brief Nastaví chybu do kontextu, pokud tam ještě žádná není.
 *
 * Zachovává se vždy první chyba, další volání se ignorují.
 *
 * @param ctx Kontext překladu.
 * @param code Kód chyby.
 * @param line Řádek, na kterém chyba nastala.
 * @param column Sloupec, na kterém chyba nastala.
 * @param message Textový popis chyby.
 */
void fail(Context *ctx, int code, size_t line, size_t column,
          const char *message);

/**
 * @brief Druhy lexikálních tokenů jazyka.
 *
 * Výčet obsahuje klíčová slova, identifikátory, literály, operátory,
 * oddělovače a speciální tokeny pro odsazení a konec souboru.
 */
typedef enum {
    T_EOF,              // Konec vstupu
    T_NEWLINE,          // Konec řádku
    T_INDENT,           // Zvýšení odsazení
    T_DEDENT,           // Snížení odsazení
    T_ID,               // Identifikátor
    T_INT,              // Celočíselný literál
    T_DOUBLE,           // Desetinný literál
    T_STRING,           // Řetězcový literál
    T_DEF,              // Klíčové slovo def
    T_DO,               // Klíčové slovo do
    T_TYPE_DOUBLE,      // Typ Double
    T_ELSE,             // Klíčové slovo else
    T_IF,               // Klíčové slovo if
    T_IMPORT,           // Klíčové slovo import
    T_TYPE_INT,         // Typ Int
    T_RETURN,           // Klíčové slovo return
    T_TYPE_STRING,      // Typ String
    T_THEN,             // Klíčové slovo then
    T_TYPE_UNIT,        // Typ Unit
    T_VAL,              // Klíčové slovo val
    T_VAR,              // Klíčové slovo var
    T_WHILE,            // Klíčové slovo while
    T_RESERVED,         // Rezervované slovo
    T_MAIN,             // Klíčové slovo main
    T_LPAREN,           // Levá kulatá závorka
    T_RPAREN,           // Pravá kulatá závorka
    T_COMMA,            // Čárka
    T_COLON,            // Dvojtečka
    T_SEMI,             // Středník
    T_DOT,              // Tečka
    T_ASSIGN,           // Přiřazení
    T_PLUS,             // Sčítání nebo unární plus
    T_MINUS,            // Odčítání nebo unární minus
    T_STAR,             // Násobení
    T_SLASH,            // Dělení
    T_LT,               // Menší než
    T_LE,               // Menší nebo rovno
    T_GT,               // Větší než
    T_GE,               // Větší nebo rovno
    T_EQ,               // Rovnost
    T_NE,               // Nerovnost
    T_TYPE_BOOL,        // Typ Boolean
    T_TRUE,             // Literál true
    T_FALSE,            // Literál false
    T_NOT,              // Logická negace
    T_AND,              // Logické and
    T_OR,               // Logické or
    T_FOR,              // Klíčové slovo for
    T_ARROW,            // Šipka ->
    T_FAT_ARROW,        // Tlustá šipka =>
    T_LBRACKET,         // Levá hranatá závorka
    T_RBRACKET,         // Pravá hranatá závorka
    T_PIPE,             // Svislítko
    T_CONCAT,           // Operátor spojení
    T_CASE,             // Klíčové slovo case
    T_CLASS,            // Klíčové slovo class
    T_TYPE,             // Klíčové slovo type
    T_MATCH,            // Klíčové slovo match
    T_EXTENSION,        // Klíčové slovo extension
    T_LIST,             // Klíčové slovo List
    T_WILDCARD,         // Zástupný znak _
    T_INTERPOLATED      // Interpolovaný řetězec
} TokenKind;

/**
 * @brief Jeden lexikální token.
 */
typedef struct {
    TokenKind kind;        // Druh tokenu
    char *text;            // Ukazatel na text tokenu ve zdrojovém kódu
    size_t length, line, column;  // Délka textu a jeho pozice ve zdroji
    bool newline_before;   // Příznak, zda před tokenem byl konec řádku
} Token;

/**
 * @brief Dynamické pole tokenů.
 */
typedef struct {
    Token *data;           // Pole tokenů
    size_t count, capacity; // Počet použitých a celková kapacita pole
} Tokens;

/**
 * @brief Rozdělí zdrojový kód na tokeny.
 *
 * @param ctx Kontext překladu, do kterého se zapíše případná chyba.
 * @param source Zdrojový text.
 * @param length Délka zdrojového textu.
 * @param out Výstupní pole tokenů.
 * @return bool true, pokud lexikální analýza proběhla bez chyby.
 */
bool scan(Context *ctx, const char *source, size_t length, Tokens *out);

/**
 * @brief Uvolní paměť pole tokenů.
 *
 * @param tokens Pole tokenů, které se má uvolnit.
 */
void tokens_destroy(Tokens *tokens);

/**
 * @brief Rozdělí na tokeny jen část zdrojového kódu.
 *
 * Používá se pro části řetězců s interpolací, kde je potřeba začít
 * s předem známou pozicí.
 *
 * @param ctx Kontext překladu.
 * @param source Text fragmentu.
 * @param length Délka fragmentu.
 * @param line Řádek, na kterém fragment začíná.
 * @param column Sloupec, na kterém fragment začíná.
 * @param out Výstupní pole tokenů.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
bool scan_fragment(Context *ctx, const char *source, size_t length, size_t line,
                   size_t column, Tokens *out);

/**
 * @brief Najde konec výrazu uvnitř interpolace řetězce.
 *
 * @param ctx Kontext překladu.
 * @param source Zdrojový text.
 * @param length Délka zdrojového textu.
 * @param line Řádek začátku výrazu.
 * @param column Sloupec začátku výrazu.
 * @return size_t Pozice, na které výraz v interpolaci končí.
 */
size_t interpolation_expression_end(Context *ctx, const char *source,
                                    size_t length, size_t line, size_t column);

/**
 * @brief Vrátí čitelný název druhu tokenu pro chybová hlášení.
 *
 * @param kind Druh tokenu.
 * @return const char* Textový název tokenu.
 */
const char *token_name(TokenKind kind);

/**
 * @brief Vypíše všechny tokeny na zadaný výstup.
 *
 * @param tokens Pole tokenů k vypsání.
 * @param out Výstupní proud, například stdout.
 */
void tokens_print(const Tokens *tokens, FILE *out);

/**
 * @brief Typy hodnot, které jazyk podporuje.
 *
 * TYPE_UNKNOWN znamená, že typ ještě nebyl určen nebo je chybný.
 */
typedef enum {
    TYPE_UNKNOWN,   // Typ není znám
    TYPE_INT,       // Celé číslo
    TYPE_DOUBLE,    // Desetinné číslo
    TYPE_STRING,    // Řetězec
    TYPE_UNIT,      // Typ bez hodnoty
    TYPE_BOOL       // Logická hodnota
} Type;

/**
 * @brief Druhy uzlů abstraktního syntaktického stromu (AST).
 */
typedef enum {
    N_PROGRAM,          // Kořen celého programu
    N_FUNCTION,         // Definice funkce
    N_PARAMETER,        // Parametr funkce
    N_BLOCK,            // Blok příkazů
    N_VARIABLE,         // Deklarace proměnné val nebo var
    N_ASSIGN,           // Přiřazení hodnoty
    N_IF,               // Podmíněný příkaz if
    N_WHILE,            // Cyklus while
    N_RETURN,           // Příkaz return
    N_EXPR_STMT,        // Výraz použitý jako příkaz
    N_INTEGER,          // Celočíselný literál
    N_DOUBLE,           // Desetinný literál
    N_STRING,           // Řetězcový literál
    N_UNIT,             // Hodnota Unit
    N_NAME,             // Odkaz na proměnnou
    N_UNARY,            // Unární operace
    N_BINARY,           // Binární operace
    N_CALL,             // Volání funkce
    N_BOOLEAN,          // Logický literál
    N_MEMBER,           // Přístup k členu
    N_APPLY,            // Aplikace
    N_ARGUMENTS,        // Seznam argumentů
    N_PARAMETERS,       // Seznam parametrů
    N_FOR,              // Cyklus for
    N_GENERATOR,        // Generátor v cyklu for
    N_GUARD,            // Podmínka guard
    N_RANGE,            // Rozsah hodnot
    N_LAMBDA,           // Lambda výraz
    N_TYPE_NAME,        // Jméno typu
    N_TYPE_UNION,       // Sjednocení typů
    N_TYPE_FUNCTION,    // Typ funkce
    N_TYPE_LIST,        // Typ seznamu
    N_TYPE_ALIAS,       // Alias typu
    N_CASE_CLASS,       // Třída case
    N_MATCH,            // Příkaz match
    N_CASE,             // Větev case v match
    N_PATTERN,          // Vzor
    N_EXTENSION,        // Rozšíření metody
    N_INTERPOLATION     // Interpolace v řetězci
} NodeKind;

typedef struct Node Node;

/**
 * @brief Spojový seznam ukazatelů na potomky uzlu AST.
 */
typedef struct NodeList {
    Node *node;              // Ukazatel na uzel potomka
    struct NodeList *next;   // Další položka seznamu
} NodeList;

/**
 * @brief Uzel abstraktního syntaktického stromu.
 *
 * Každý uzel má druh, token se zdrojovým textem a typ. Levý, pravý a třetí
 * potomek slouží pro pevně dané větve, seznam children pro libovolný počet
 * potomků.
 */
struct Node {
    NodeKind kind;          // Druh uzlu
    Token token;            // Token, ze kterého uzel vznikl
    Type type;              // Určený datový typ uzlu
    bool flag;              // Pomocný příznak, význam závisí na druhu uzlu
    Node *left, *right, *third;  // Pevné větve uzlu
    NodeList *children, *last;   // Seznam potomků a ukazatel na poslední položku
    size_t variable_id;     // Identifikátor proměnné pro generování kódu
    Node *declaration;      // Odkaz na deklaraci, na kterou uzel odkazuje
    Node *annotation;       // Doplňující anotace uzlu
};

/**
 * @brief Vytvoří nový uzel AST.
 *
 * @param ctx Kontext překladu.
 * @param kind Druh nového uzlu.
 * @param token Token, který uzel reprezentuje.
 * @return Node* Nový uzel, nebo NULL při chybě alokace.
 */
Node *node_new(Context *ctx, NodeKind kind, Token token);

/**
 * @brief Připojí potomka na konec seznamu potomků rodiče.
 *
 * @param ctx Kontext překladu.
 * @param parent Rodičovský uzel.
 * @param child Uzel, který se má připojit.
 */
void node_append(Context *ctx, Node *parent, Node *child);

/**
 * @brief Vypíše strom AST ve formě S-výrazů.
 *
 * @param node Kořen stromu, který se má vypsat.
 * @param out Výstupní proud.
 */
void ast_print(const Node *node, FILE *out);

/**
 * @brief Stav syntaktického analyzátoru.
 */
typedef struct {
    Context *ctx;          // Kontext překladu
    const Tokens *tokens;  // Pole tokenů, které se zpracovává
    size_t pos;            // Index aktuálního tokenu
    unsigned depth;        // Aktuální hloubka vnořených bloků
} Parser;

/**
 * @brief Vrátí ukazatel na aktuální token, aniž by se posunul.
 *
 * @param p Stav parseru.
 * @return Token* Ukazatel na aktuální token.
 */
Token *peek(Parser *p);

/**
 * @brief Vrátí aktuální token a posune se na další.
 *
 * Na konci vstupu (T_EOF) se pozice už neposouvá.
 *
 * @param p Stav parseru.
 * @return Token* Ukazatel na token, který byl přečten.
 */
Token *take(Parser *p);

/**
 * @brief Pokud aktuální token odpovídá danému druhu, přijme jej.
 *
 * @param p Stav parseru.
 * @param kind Očekávaný druh tokenu.
 * @return bool true, pokud byl token přijat.
 */
bool accept(Parser *p, TokenKind kind);

/**
 * @brief Vyžaduje konkrétní token a při nesouladu nastaví chybu.
 *
 * @param p Stav parseru.
 * @param kind Požadovaný druh tokenu.
 * @return bool true, pokud byl token nalezen.
 */
bool expect(Parser *p, TokenKind kind);

/**
 * @brief Syntaktická analýza celého programu.
 *
 * Podle příznaku rozšíření deleguje na základní nebo rozšířený parser.
 *
 * @param ctx Kontext překladu.
 * @param tokens Pole tokenů.
 * @return Node* Kořen AST, nebo NULL při chybě.
 */
Node *parse_program(Context *ctx, const Tokens *tokens);

/**
 * @brief Syntaktická analýza programu v rozšířeném režimu.
 *
 * @param ctx Kontext překladu.
 * @param tokens Pole tokenů.
 * @return Node* Kořen AST, nebo NULL při chybě.
 */
Node *parse_extended_program(Context *ctx, const Tokens *tokens);

/**
 * @brief Syntaktická analýza výrazu v rozšířeném režimu.
 *
 * @param p Stav parseru.
 * @return Node* Kořen podstromu výrazu, nebo NULL při chybě.
 */
Node *parse_extended_expression(Parser *p);

/**
 * @brief Syntaktická analýza výrazu.
 *
 * @param p Stav parseru.
 * @return Node* Kořen podstromu výrazu, nebo NULL při chybě.
 */
Node *parse_expression(Parser *p);

/**
 * @brief Syntaktická analýza hodnoty, která může být i volání funkce.
 *
 * @param p Stav parseru.
 * @return Node* Kořen podstromu, nebo NULL při chybě.
 */
Node *parse_value(Parser *p);

/**
 * @brief Syntaktická analýza elementárního členu výrazu (literál nebo identifikátor).
 *
 * @param p Stav parseru.
 * @return Node* Uzel členu, nebo NULL při chybě.
 */
Node *parse_term(Parser *p);

/**
 * @brief Funkce, která vrací typ identifikátoru během sémantické kontroly.
 *
 * @param user Uživatelská data předaná volajícím.
 * @param node Uzel identifikátoru.
 * @return Type Typ identifikátoru, nebo TYPE_UNKNOWN.
 */
typedef Type (*ResolveType)(void *user, Node *node);

/**
 * @brief Určí typ výrazu a ověří jeho správnost.
 *
 * @param ctx Kontext překladu.
 * @param expression Kořen výrazu.
 * @param resolve Funkce pro zjištění typu identifikátoru, nebo NULL.
 * @param user Uživatelská data pro funkci resolve.
 * @param condition true, pokud se výraz používá jako podmínka.
 * @return Type Typ výrazu, nebo TYPE_UNKNOWN při chybě.
 */
Type expression_type(Context *ctx, Node *expression, ResolveType resolve, void *user, bool condition);

#endif
