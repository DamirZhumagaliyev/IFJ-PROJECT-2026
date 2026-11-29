// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdlib.h>


/**
 * @brief Vytvoří nový uzel AST a nastaví jeho druh a token.
 *
 * @param ctx Kontext překladu.
 * @param kind Druh nového uzlu.
 * @param token Token, který uzel reprezentuje.
 * @return Node* Nový uzel, nebo NULL při chybě alokace.
 */
Node *node_new(Context *ctx, NodeKind kind, Token token) {
    Node *node = mem_alloc(ctx, sizeof *node);
    if (node) {
        node->kind = kind;
        node->token = token;
    }
    return node;
}

/**
 * @brief Připojí potomka na konec seznamu potomků rodičovského uzlu.
 *
 * Seznam je udržován jako jednosměrný seznam s ukazatelem na poslední prvek,
 * takže přidání je konstantní.
 *
 * @param ctx Kontext překladu.
 * @param parent Rodičovský uzel.
 * @param child Připojovaný uzel.
 */
void node_append(Context *ctx, Node *parent, Node *child) {
    // Neplatné vstupy nebo již nastalá chyba: nic se nedělá
    if (!parent || !child || ctx->error)
        return;
    NodeList *entry = mem_alloc(ctx, sizeof *entry);
    if (!entry)
        return;
    entry->node = child;
    // Připojení za poslední položku, nebo jako první, pokud seznam je prázdný
    if (parent->last)
        parent->last->next = entry;
    else
        parent->children = entry;
    parent->last = entry;
}

/**
 * @brief Zásobníkový rámec pro iterativní výpis stromu AST.
 *
 * Iterativní přístup místo rekurze zabraňuje přetečení zásobníku u hlubokých
 * stromů.
 */
typedef struct {
    const Node *node;          // Uzel, který se právě zpracovává
    const NodeList *child;     // Aktuální potomek v seznamu children
    int phase;                 // Fáze výpisu: 0 hlavička, 1-4 pevné větve
} PrintFrame;

/**
 * @brief Vypíše řetězec v uvozovkách s escapováním speciálních znaků.
 *
 * Uvozovky a zpětná lomítka se escapují, řídicí znaky se zapíší jako \\uXXXX.
 *
 * @param out Výstupní proud.
 * @param s Vstupní řetězec.
 * @param length Délka řetězce.
 */
static void quoted(FILE *out, const char *s, size_t length) {
    fputc('"', out);
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)s[i];
        // Uvozovka a zpětné lomítko se musí escapovat
        if (c == '"' || c == '\\')
            fprintf(out, "\\%c", c);
        // Řídicí znaky a znak DEL se vypisují jako unicode escape
        else if (c < 32 || c == 127)
            fprintf(out, "\\u%04x", c);
        else
            fputc(c, out);
    }
    fputc('"', out);
}

/**
 * @brief Vypíše celý strom AST do S-výrazové podoby.
 *
 * Výpis probíhá iterativně se zásobníkem rámců. Každý uzel se vypíše
 * jako závorka s názvem druhu, volitelně tokenem, typem a dalšími
 * příznaky, potom následují potomci.
 *
 * @param root Kořen stromu.
 * @param out Výstupní proud.
 */
void ast_print(const Node *root, FILE *out) {
    // Názvy druhů uzlů ve stejném pořadí jako výčet NodeKind
    static const char *const names[] = {"program",
                                        "function",
                                        "parameter",
                                        "block",
                                        "variable",
                                        "assign",
                                        "if",
                                        "while",
                                        "return",
                                        "expression",
                                        "integer",
                                        "double",
                                        "string",
                                        "unit",
                                        "name",
                                        "unary",
                                        "binary",
                                        "call",
                                        "boolean",
                                        "member",
                                        "apply",
                                        "arguments",
                                        "parameters",
                                        "for",
                                        "generator",
                                        "guard",
                                        "range",
                                        "lambda",
                                        "type-name",
                                        "union-type",
                                        "function-type",
                                        "list-type",
                                        "type-alias",
                                        "case-class",
                                        "match",
                                        "case",
                                        "pattern",
                                        "extension",
                                        "interpolation"};
    // Názvy typů, index 0 odpovídá neznámému typu
    static const char *const types[] = {"?",      "Int",  "Double", "String", "Unit", "Boolean"};
    size_t count = 0, capacity = 32;
    PrintFrame *stack = malloc(capacity * sizeof *stack);

    if (!stack) {
        fputs("AST output: out of memory\n", stderr);
        exit(99);
    }
    // Na zásobník vložíme kořen
    stack[count++] = (PrintFrame){root, NULL, 0};

    while (count) {
        PrintFrame *f = &stack[count - 1];
        const Node *n = f->node;

        // Fáze 0: vypíšeme hlavičku uzlu
        if (!f->phase) {
            fprintf(out, "(%s", names[n->kind]);
            // U těchto druhů uzlů se vypisuje i text tokenu v uvozovkách
            if (n->kind == N_FUNCTION || n->kind == N_PARAMETER ||
                n->kind == N_VARIABLE || n->kind == N_ASSIGN ||
                n->kind == N_INTEGER || n->kind == N_DOUBLE ||
                n->kind == N_STRING || n->kind == N_NAME ||
                n->kind == N_UNARY || n->kind == N_BINARY ||
                n->kind == N_CALL || n->kind == N_BOOLEAN ||
                n->kind == N_MEMBER || n->kind == N_GENERATOR ||
                n->kind == N_RANGE || n->kind == N_TYPE_NAME ||
                n->kind == N_TYPE_ALIAS || n->kind == N_CASE_CLASS ||
                n->kind == N_PATTERN) {
                fputc(' ', out);
                quoted(out, n->token.text, n->token.length);
            }
            
            // Typ se vypíše jen tehdy, je-li známý
            if (n->type != TYPE_UNKNOWN)
                fprintf(out, " :%s", types[n->type]);
            // Příznak main u funkce
            if (n->kind == N_FUNCTION && n->flag)
                fputs(" @main", out);
            // U proměnné se vypisuje, zda je var, nebo val
            if (n->kind == N_VARIABLE)
                fputs(n->flag ? " var" : " val", out);

            // Příprava na procházení potomků a přechod do další fáze
            f->child = n->children;
            f->phase = 1;
        }

        // Výběr dalšího potomka k vypsání
        const Node *next = NULL;
        if (f->child) {
            // Nejdřív se berou potomci ze seznamu children
            next = f->child->node;
            f->child = f->child->next;
        } else {
            // Potom pevné větve left, right, third a annotation
            while (f->phase <= 4 && !next) {
                next = f->phase == 1   ? n->left
                       : f->phase == 2 ? n->right
                       : f->phase == 3 ? n->third
                                       : n->annotation;
                ++f->phase;
            }
        }
        
        if (next) {
            fputc(' ', out);
            // Zvětšení zásobníku, je-li plný
            if (count == capacity) {
                capacity *= 2;
                PrintFrame *tmp = realloc(stack, capacity * sizeof *tmp);
                if (!tmp) {
                    free(stack);
                    fputs("AST output: out of memory\n", stderr);
                    exit(99);
                }
                stack = tmp;
            }
            // Vložení potomka na zásobník
            stack[count++] = (PrintFrame){next, NULL, 0};
        } else {
            // Všichni potomci vypsáni, uzavřeme závorku a rámec odebereme
            fputc(')', out);
            --count;
        }
    }
    fputc('\n', out);
    free(stack);
}
