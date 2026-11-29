// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <string.h>

/**
 * @brief Vrátí ukazatel na aktuální token, aniž by se pozice posunula.
 *
 * @param p Stav parseru.
 * @return Token* Ukazatel na aktuální token v poli tokenů.
 */
Token *peek(Parser *p) { return &p->tokens->data[p->pos]; }

/**
 * @brief Vrátí aktuální token a posune pozici na další.
 *
 * Na konci vstupu (T_EOF) se pozice už neposouvá, aby nedošlo
 * k přečtení za hranice pole.
 *
 * @param p Stav parseru.
 * @return Token* Ukazatel na token, který byl právě přečten.
 */
Token *take(Parser *p) {
    Token *t = peek(p);
    // Na konci vstupu se pozice neposouvá
    if (t->kind != T_EOF)
      ++p->pos;
    return t;
}

/**
 * @brief Přijme aktuální token, pokud odpovídá očekávanému druhu.
 *
 * Pokud už v kontextu existuje chyba, funkce vždy vrátí false.
 *
 * @param p Stav parseru.
 * @param kind Očekávaný druh tokenu.
 * @return bool true, pokud byl token přijat a pozice posunuta.
 */
bool accept(Parser *p, TokenKind kind) {
    // Při předchozí chybě se nic nepřijímá
    if (p->ctx->error || peek(p)->kind != kind)
        return false;
    take(p);
    return true;
}

/**
 * @brief Vyžaduje konkrétní token a při jeho absenci nastaví chybu.
 *
 * Chybové hlášení obsahuje očekávaný a skutečně nalezený druh tokenu.
 *
 * @param p Stav parseru.
 * @param kind Požadovaný druh tokenu.
 * @return bool true, pokud byl token nalezen, jinak false.
 */
bool expect(Parser *p, TokenKind kind) {
    if (accept(p, kind))
        return true;
    // Sestavení chybové zprávy s názvy obou tokenů
    char message[128];
    snprintf(message, sizeof message, "expected %s, found %s", token_name(kind), token_name(peek(p)->kind));
    fail(p->ctx, 2, peek(p)->line, peek(p)->column, message);
    return false;
}

/**
 * @brief Přečte datový typ z aktuálního tokenu.
 *
 * Podporované typy jsou Int, Double, String a Unit. Identifikátor, který
 * není typem, vyvolá chybu nedefinovaného typu.
 *
 * @param p Stav parseru.
 * @return Type Přečtený typ, nebo TYPE_UNKNOWN při chybě.
 */
static Type parse_type(Parser *p) {
    Type type;
    // Převod klíčového slova typu na interní hodnotu Type
    switch (peek(p)->kind) {
    case T_TYPE_INT:
        type = TYPE_INT;
        break;
    case T_TYPE_DOUBLE:
        type = TYPE_DOUBLE;
        break;
    case T_TYPE_STRING:
        type = TYPE_STRING;
        break;
    case T_TYPE_UNIT:
        type = TYPE_UNIT;
        break;
    // Identifikátor na místě typu je chyba sémantiky (neznámý typ)
    case T_ID:
        fail(p->ctx, 3, peek(p)->line, peek(p)->column, "undefined type");
        return TYPE_UNKNOWN;
    // Cokoliv jiného je syntaktická chyba
    default:
        fail(p->ctx, 2, peek(p)->line, peek(p)->column,
            "expected Int, Double, String or Unit");
        return TYPE_UNKNOWN;
    }
    // Typ je platný, spotřebujeme jeho token
    take(p);
    return type;
}

// Předběžná deklarace, parse_block se volá z parse_control dříve, než je definována
static Node *parse_block(Parser *p);

/**
 * @brief Analyzuje řídicí příkaz if nebo while.
 *
 * Větev if obsahuje povinnou část else. Každá část je blok odsazených příkazů.
 *
 * @param p Stav parseru.
 * @return Node* Uzel N_IF nebo N_WHILE, nebo NULL při chybě.
 */
static Node *parse_control(Parser *p) {
    // Přečtení klíčového slova a vytvoření uzlu podle jeho druhu
    Token t = *take(p);
    Node *n = node_new(p->ctx, t.kind == T_IF ? N_IF : N_WHILE, t);
    if (!n)
        return NULL;
    // Podmínka výrazu, za níž následuje then (if) nebo do (while)
    n->left = parse_expression(p);
    if (!n->left || !expect(p, t.kind == T_IF ? T_THEN : T_DO))
        return NULL;
    // Tělo příkazu jako blok
    n->right = parse_block(p);
    if (!n->right)
        return NULL;
    // Větev if musí mít ještě část else
    if (t.kind == T_IF) {
        if (!expect(p, T_ELSE))
            return NULL;
        n->third = parse_block(p);
        if (!n->third)
            return NULL;
    }
    return n;
}

/**
 * @brief Analyzuje jeden příkaz uvnitř bloku.
 *
 * Podle prvního tokenu rozhodne, zda jde o řídicí příkaz, deklaraci
 * proměnné, return, přiřazení nebo samostatný výraz.
 *
 * @param p Stav parseru.
 * @param compound Výstup: true, pokud je příkaz složený (if nebo while)
 *                 a nevyžaduje ukončení středníkem nebo koncem řádku.
 * @return Node* Uzel příkazu, nebo NULL při chybě.
 */
static Node *parse_statement(Parser *p, bool *compound) {
    Token t = *peek(p);
    *compound = false;
    // Řídicí příkazy if a while
    if (t.kind == T_IF || t.kind == T_WHILE) {
        *compound = true;
        return parse_control(p);
    }
    // Deklarace proměnné val nebo var s volitelným typem
    if (t.kind == T_VAL || t.kind == T_VAR) {
        take(p);
        Token name = *peek(p);
        if (!expect(p, T_ID))
            return NULL;
        Node *n = node_new(p->ctx, N_VARIABLE, name);
        if (!n)
            return NULL;
        // Příznak rozlišuje var (true) a val (false)
        n->flag = t.kind == T_VAR;
        // Volitelná anotace typu za dvojtečkou
        if (accept(p, T_COLON))
            n->type = parse_type(p);
        if (!expect(p, T_ASSIGN))
            return NULL;
        n->left = parse_value(p);
        return n->left ? n : NULL;
    }
    // Příkaz return, hodnota je volitelná
    if (t.kind == T_RETURN) {
        take(p);
        Node *n = node_new(p->ctx, N_RETURN, t);
        if (!n)
            return NULL;
        // Hodnota se čte jen tehdy, pokud za return nenásleduje konec příkazu
        TokenKind next = peek(p)->kind;
        if (next != T_NEWLINE && next != T_SEMI && next != T_DEDENT &&
            next != T_EOF)
            n->left = parse_value(p);
        return p->ctx->error ? NULL : n;
    }
    // Přiřazení: identifikátor následovaný znakem rovnítka
    if (t.kind == T_ID && p->tokens->data[p->pos + 1].kind == T_ASSIGN) {
        // Spotřebování identifikátoru a rovnítka
        take(p);
        take(p);
        Node *n = node_new(p->ctx, N_ASSIGN, t);
        if (!n)
            return NULL;
        n->left = parse_value(p);
        return n->left ? n : NULL;
    }
    // Ostatní případy jsou samostatné výrazy, například volání funkce
    Node *n = node_new(p->ctx, N_EXPR_STMT, t);
    if (!n)
        return NULL;
    n->left = parse_value(p);
    return n->left ? n : NULL;
}

/**
 * @brief Analyzuje blok odsazených příkazů.
 *
 * Blok začíná novým řádkem a odsazením (T_INDENT) a končí odsazením
 * zpět (T_DEDENT). Hloubka vnoření bloků je omezena na 256.
 *
 * @param p Stav parseru.
 * @return Node* Uzel N_BLOCK se všemi příkazy, nebo NULL při chybě.
 */
static Node *parse_block(Parser *p) {
    // Kontrola maximální hloubky vnoření
    if (++p->depth > 256) {
        fail(p->ctx, 99, peek(p)->line, peek(p)->column, "implementation limit: more than 256 nested blocks");
        --p->depth;
        return NULL;
    }
    Node *block = NULL;
    // Blok musí začínat novým řádkem a odsazením
    if (!expect(p, T_NEWLINE) || !expect(p, T_INDENT)) {
        --p->depth;
        return block;
    }
    block = node_new(p->ctx, N_BLOCK, *peek(p));
    if (!block) {
        --p->depth;
        return block;
    }
    // Čtení příkazů, dokud nenarazíme na konec bloku nebo souboru
    do {
        bool compound;
        Node *statement = parse_statement(p, &compound);
        if (!statement) {
            block = NULL;
            --p->depth;
            return block;
        }
        node_append(p->ctx, block, statement);
        if (p->ctx->error) {
            block = NULL;
            --p->depth;
            return block;
        }
        // Jednoduchý příkaz musí končit středníkem nebo novým řádkem
        if (!compound) {
            // Středník může být následován dalším příkazem na stejném řádku
            if (accept(p, T_SEMI)) {
                if (peek(p)->kind != T_NEWLINE)
                    continue;
            }
            if (!expect(p, T_NEWLINE)) {
                block = NULL;
                --p->depth;
                return block;
            }
        }
    } while (peek(p)->kind != T_DEDENT && peek(p)->kind != T_EOF &&
            !p->ctx->error);
    // Blok musí být uzavřen odsazením zpět
    if (!expect(p, T_DEDENT))
        block = NULL;
    --p->depth;
    return block;
}

/**
 * @brief Analyzuje definici funkce včetně parametrů a těla.
 *
 * Funkce může být označena jako main. Tělo je buď blok, nebo jeden výraz
 * na stejném řádku.
 *
 * @param p Stav parseru.
 * @return Node* Uzel N_FUNCTION, nebo NULL při chybě.
 */
static Node *parse_function(Parser *p) {
    // Volitelné označení main, za nímž může následovat nový řádek
    bool main = accept(p, T_MAIN);
    if (main)
        accept(p, T_NEWLINE);
    if (!expect(p, T_DEF))
        return NULL;
    // Jméno funkce
    Token name = *peek(p);
    if (!expect(p, T_ID))
        return NULL;
    Node *function = node_new(p->ctx, N_FUNCTION, name);
    if (!function)
        return NULL;
    function->flag = main;
    if (!expect(p, T_LPAREN))
        return NULL;
    // Seznam parametrů, prázdný seznam je hned ukončen pravou závorkou
    if (!accept(p, T_RPAREN)) {
        while (!p->ctx->error) {
            // Každý parametr je ve tvaru jméno: typ
            Token parameter = *peek(p);
            if (!expect(p, T_ID) || !expect(p, T_COLON))
                return NULL;
            Node *n = node_new(p->ctx, N_PARAMETER, parameter);
            if (!n)
                return NULL;
            n->type = parse_type(p);
            node_append(p->ctx, function, n);
            // Konec seznamu parametrů
            if (accept(p, T_RPAREN))
                break;
            if (!expect(p, T_COMMA))
                return NULL;
            // Povolená čárka před uzavírací závorkou, ale jen na novém řádku
            if (peek(p)->kind == T_RPAREN) {
                if (!peek(p)->newline_before) {
                    fail(p->ctx, 2, peek(p)->line, peek(p)->column, "trailing parameter comma requires a newline");
                    return NULL;
                }
                take(p);
                break;
            }
        }
    }
    // Volitelný návratový typ za dvojtečkou
    if (accept(p, T_COLON))
        function->type = parse_type(p);
    if (!expect(p, T_ASSIGN))
        return NULL;
    // Tělo funkce jako blok, nebo jednořádkový výraz
    if (peek(p)->kind == T_NEWLINE)
        function->left = parse_block(p);
    else {
        function->left = parse_value(p);
        if (!function->left || !expect(p, T_NEWLINE))
            return NULL;
    }
    return p->ctx->error || !function->left ? NULL : function;
}

/**
 * @brief Syntaktická analýza celého programu v základním režimu.
 *
 * Program musí začínat řádkem import ifj26.*. Následují definice funkcí
 * až do konce vstupu.
 *
 * @param ctx Kontext překladu.
 * @param tokens Pole tokenů programu.
 * @return Node* Kořen AST typu N_PROGRAM, nebo NULL při chybě.
 */
Node *parse_program(Context *ctx, const Tokens *tokens) {
    // Rozšířený režim má vlastní parser
    if (ctx->extensions)
        return parse_extended_program(ctx, tokens);
    if (ctx->error || !tokens->count)
        return NULL;
    Parser p = {ctx, tokens, 0, 0};
    Node *program = node_new(ctx, N_PROGRAM, *peek(&p));
    if (!program || !expect(&p, T_IMPORT))
        return NULL;
    // Kontrola, že se importuje přesně modul ifj26
    Token name = *peek(&p);
    if (!expect(&p, T_ID))
        return NULL;
    if (name.length != 5 || memcmp(name.text, "ifj26", 5)) {
        fail(ctx, 2, name.line, name.column, "expected import ifj26.*");
        return NULL;
    }
    // Zbytek importu: tečka, hvězdička a konec řádku
    if (!expect(&p, T_DOT) || !expect(&p, T_STAR) || !expect(&p, T_NEWLINE))
        return NULL;
    // Čtení definic funkcí až do konce vstupu
    while (!ctx->error && peek(&p)->kind != T_EOF) {
        Node *function = parse_function(&p);
        if (!function)
            return NULL;
        node_append(ctx, program, function);
    }
    return ctx->error ? NULL : program;
}
