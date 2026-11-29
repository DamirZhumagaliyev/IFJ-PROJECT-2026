// Author:  Lukáš Dvořák
// Login:   xdvora4d

#ifndef IFJ26_GENERATOR_H
#define IFJ26_GENERATOR_H

#include "utils.h"
    /**
     * @brief Vygeneruje cílový kód pro celý program.
     *
     * @param ctx Kontext překladu.
     * @param root Kořen AST programu.
     * @param out Výstupní proud, do kterého se kód zapíše.
     * @return bool true, pokud generování proběhlo bez chyby.
     */
    bool generate_program(Context *ctx, Node *root, FILE *out);
#endif
