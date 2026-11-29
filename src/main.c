// Authors: Damir Zhumagaliyev, Vladimir Kordonskiy
// Logins: x264294, x264292

#include "generator.h"
#include "semantic.h"
#include "utils.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Načte celý zdrojový kód ze standardního vstupu.
 *
 * Buffer se zvětšuje zdvojnásobením kapacity, dokud se nevejde celý vstup.
 *
 * @param ctx Kontext překladu, do kterého se zapíše případná chyba.
 * @param length Výstup: počet přečtených bajtů.
 * @return char* Načtený text, nebo NULL při chybě.
 */
static char *read_source(Context *ctx, size_t *length) {
    // Počáteční kapacita bufferu
    size_t capacity = 4096;
    char *source = malloc(capacity);
    if (!source) {
        fail(ctx, 99, 0, 0, "out of memory");
        return NULL;
    }
    int c;
    // Čtení po jednom znaku, dokud nenastane konec souboru
    while ((c = fgetc(stdin)) != EOF) {
        // Buffer je plný, potřebujeme zvětšit kapacitu
        if (*length == capacity) {
            // Ochrana proti přetečení při zdvojnásobení
            if (capacity > SIZE_MAX / 2) {
                fail(ctx, 99, 0, 0, "source too large");
                free(source);
                return NULL;
            }
            capacity *= 2;
            char *next = realloc(source, capacity);
            if (!next) {
                fail(ctx, 99, 0, 0, "out of memory");
                free(source);
                return NULL;
            }
            source = next;
        }
        source[(*length)++] = (char)c;
    }
    // Rozlišení skutečné chyby čtení od běžného konce souboru
    if (ferror(stdin)) {
        fail(ctx, 99, 0, 0, "stdin read error");
        free(source);
        return NULL;
    }
    return source;
}

/**
 * @brief Vstupní bod překladače.
 *
 * Zpracuje argumenty příkazové řádky, načte zdrojový kód a podle zvoleného
 * režimu spustí lexikální, syntaktickou, sémantickou analýzu nebo generování
 * kódu. Na konci vypíše případnou chybu a vrátí kód ukončení.
 *
 * @param argc Počet argumentů.
 * @param argv Pole argumentů.
 * @return int Kód chyby, 0 při úspěchu.
 */
int main(int argc, char **argv) {
    // Příznaky režimů překladu, výchozí hodnoty jsou vypnuté
    bool dump_tokens = false, dump_ast = false, semantic = false, expr = false;
    bool expr_type = false, condition_type = false, syntax = false,
         extensions = false, base = false;
    unsigned modes = 0;
    // Zpracování argumentů příkazové řádky
    for (int i = 1; i < argc; ++i) {
        // Přepínače --base a --extensions smějí být zadány nejvýše jednou
        if (!strcmp(argv[i], "--base") && !base) {
            base = true;
            continue;
        }
        if (!strcmp(argv[i], "--extensions") && !extensions) {
            extensions = true;
            continue;
        }
        // Ostatní přepínače určují režim, ten může být jen jeden
        if (!strcmp(argv[i], "--tokens"))
            dump_tokens = true;
        else if (!strcmp(argv[i], "--ast"))
            dump_ast = true;
        else if (!strcmp(argv[i], "--syntax"))
            syntax = true;
        else if (!strcmp(argv[i], "--semantic"))
            semantic = true;
        else if (!strcmp(argv[i], "--expression"))
            expr = true;
        else if (!strcmp(argv[i], "--expression-type"))
            expr_type = true;
        else if (!strcmp(argv[i], "--condition-type"))
            condition_type = true;
        else {
            // Neznámý argument, označíme jako chybu použití
            modes = 2;
            break;
        }
        ++modes;
    }
    // Kontrola kombinací přepínačů, které nejsou povolené
    if (modes > 1 || (base && extensions) ||
        (extensions && (expr_type || condition_type))) {
        fputs("usage: ifj26 [--extensions|--base] "
              "[--tokens|--ast|--syntax|--semantic|--expression|--expression-"
              "type|--condition-type]\n"
              "--extensions enables extended syntax, semantics and code generation.\n",
              stderr);
        return 99;
    }
    // Inicializace kontextu, rozšířený režim je zapnutý implicitně
    Context ctx = {0};
    ctx.extensions = extensions || (!base && !expr_type && !condition_type);
    Tokens tokens = {0};
    size_t length = 0;
    char *source = read_source(&ctx, &length);
    Node *root = NULL;
    // Lexikální analýza, pokud se podařilo načíst vstup
    if (source && scan(&ctx, source, length, &tokens)) {
        // Režim pouze výpisu tokenů
        if (dump_tokens)
            tokens_print(&tokens, stdout);
        // Režim analýzy jednoho výrazu nebo podmínky
        else if (expr || expr_type || condition_type) {
            Parser p = {&ctx, &tokens, 0, 0};
            root = parse_expression(&p);
            // Výraz musí být ukončen novým řádkem nebo koncem vstupu
            if (root &&
                (accept(&p, T_NEWLINE) ||
                 (ctx.extensions && p.pos &&
                  tokens.data[p.pos - 1].kind == T_DEDENT) ||
                 expect(&p, T_NEWLINE)) &&
                expect(&p, T_EOF)) {
                // Určení typu výrazu, pokud je požadováno
                if (expr_type || condition_type)
                    expression_type(&ctx, root, NULL, NULL, condition_type);
                if (!ctx.error)
                    ast_print(root, stdout);
            }
        } else {
            // Režim celého programu: syntaktická analýza
            root = parse_program(&ctx, &tokens);
            // Výpis AST, pokud je požadován
            if (root && dump_ast)
                ast_print(root, stdout);
            // Sémantická analýza a následné generování kódu
            else if (root && !syntax && semantic_analyze(&ctx, root)) {
                if (!semantic)
                    generate_program(&ctx, root, stdout);
            }
        }
    }
    // Kontrola, zda nedošlo k chybě při zápisu na stdout
    if (!ctx.error && ferror(stdout))
        fail(&ctx, 99, 0, 0, "stdout write error");
    // Výpis chyby na stderr ve formátu řádek:sloupec
    if (ctx.error)
        fprintf(stderr, "%zu:%zu: error %d: %s\n", ctx.line, ctx.column,
                ctx.error, ctx.message);
    // Úklid všech zdrojů
    free(source);
    tokens_destroy(&tokens);
    int result = ctx.error;
    context_destroy(&ctx);
    return result;
}
