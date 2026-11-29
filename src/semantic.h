// Author: Vladimir Kordonskiy
// Login: x264292

#ifndef IFJ26_SEMANTIC_H
#define IFJ26_SEMANTIC_H

#include "utils.h"

/**
 * @brief Provede sémantickou analýzu programu.
 *
 * Kontroluje deklarace, typy a použití symbolů nad stromem AST.
 *
 * @param ctx Kontext překladu.
 * @param program Kořen AST programu.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
bool semantic_analyze(Context *ctx, Node *program);

#endif
