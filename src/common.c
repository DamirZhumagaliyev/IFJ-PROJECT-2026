// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Záhlaví každé alokace, které tvoří jednosměrný seznam.
 *
 * Pole alignment slouží k zajištění správného zarovnání paměti
 * pro uživatelská data, která následují za záhlavím.
 */
struct Allocation {
    struct Allocation *next;   // Ukazatel na předchozí alokaci v seznamu
    max_align_t alignment;     // Vynucení zarovnání uživatelských dat
};

/**
 * @brief Uloží první chybu do kontextu.
 *
 * Pokud už chyba v kontextu existuje, funkce nic nepřepisuje, aby se
 * zachovala původní příčina problému.
 *
 * @param ctx Kontext překladu.
 * @param code Kód chyby.
 * @param line Řádek výskytu chyby.
 * @param column Sloupec výskytu chyby.
 * @param message Textový popis chyby.
 */
void fail(Context *ctx, int code, size_t line, size_t column,
          const char *message) {
    // Zachováváme pouze první chybu
    if (ctx->error)
        return;
    ctx->error = code;
    ctx->line = line;
    ctx->column = column;
    // Bezpečné zkopírování zprávy do pevně velkého pole
    snprintf(ctx->message, sizeof ctx->message, "%s", message);
}

/**
 * @brief Alokuje paměť a zaeviduje ji v kontextu.
 *
 * @param ctx Kontext překladu.
 * @param size Požadovaná velikost v bajtech.
 * @return void* Ukazatel na uživatelskou část alokace, nebo NULL při chybě.
 */
void *mem_alloc(Context *ctx, size_t size) {
    // Při předchozí chybě se už nic nealokuje
    if (ctx->error)
        return NULL;
    // Ochrana proti přetečení při přičtení velikosti záhlaví
    if (size > SIZE_MAX - sizeof(Allocation)) {
        fail(ctx, 99, 0, 0, "allocation size overflow");
        return NULL;
    }
    // Alokace záhlaví a uživatelských dat dohromady, vynulované
    Allocation *a = calloc(1, sizeof *a + size);
    if (!a) {
        fail(ctx, 99, 0, 0, "out of memory");
        return NULL;
    }
    // Zařazení nové alokace na začátek seznamu
    a->next = ctx->allocations;
    ctx->allocations = a;
    // Uživatel dostane ukazatel těsně za záhlaví
    return a + 1;
}

/**
 * @brief Vytvoří kopii řetězce v paměti kontextu.
 *
 * @param ctx Kontext překladu.
 * @param data Zdrojová data.
 * @param length Počet bajtů ke zkopírování.
 * @return char* Nová kopie s ukončovacím nulovým bajtem, nebo NULL při chybě.
 */
char *mem_string(Context *ctx, const char *data, size_t length) {
    // Ochrana proti přetečení při přičtení ukončovacího bajtu
    if (length == SIZE_MAX) {
        fail(ctx, 99, 0, 0, "string size overflow");
        return NULL;
    }
    // Místo pro data plus ukončovací nulu
    char *s = mem_alloc(ctx, length + 1);
    if (s)
        memcpy(s, data, length);
    return s;
}

/**
 * @brief Uvolní všechny alokace evidované v kontextu.
 *
 * @param ctx Kontext překladu.
 */
void context_destroy(Context *ctx) {
    Allocation *a = ctx->allocations;
    // Procházíme seznam a postupně uvolňujeme každou položku
    while (a) {
        Allocation *next = a->next;
        free(a);
        a = next;
    }
    ctx->allocations = NULL;
}
