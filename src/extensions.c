// Authors: Damir Zhumagaliyev
// Logins: x264294

#include "utils.h"
#include <string.h>

static Node *expression(Parser *p, int minimum);
static Node *statement(Parser *p);
static Node *body(Parser *p);
static Node *type_syntax(Parser *p);
static Node *conditional(Parser *p, bool required_else);

/**
 * @brief Nahlásí syntaktickou chybu na pozici aktuálního tokenu.
 *
 * Řádek a sloupec aktuálního tokenu se předají funkci fail() s kódem chyby 2.
 * Stav chyby je uložen v kontextu a volající pak propaguje NULL nahoru.
 *
 * @param p Parser, jehož aktuální token určuje místo chyby.
 * @param message Text chybové zprávy.
 * @return Node * vždy NULL, aby volající mohl výsledek rovnou vrátit.
 */
static Node *error(Parser *p, const char *message) {
    Token *t = peek(p);
    fail(p->ctx, 2, t->line, t->column, message);
    return NULL;
}

/**
 * @brief Zvýší hloubku vnoření parseru a ověří limit.
 *
 * Každá rekurzivní konstrukce volá enter() před zanořením. Překročí-li hloubka
 * 256, nahlásí se chyba implementačního limitu (kód 99) a hloubka se vrátí zpět.
 *
 * @param p Parser, jehož hloubka vnoření se zvyšuje.
 * @return bool true, pokud je hloubka v povoleném limitu, jinak false.
 */
static bool enter(Parser *p) {
    // Zvýšení hloubky a kontrola limitu 256 úrovní vnoření.
    if (++p->depth <= 256)
        return true;
    // Limit je překročen: nahlásit chybu a hloubku vrátit zpět.
    fail(p->ctx, 99, peek(p)->line, peek(p)->column, "implementation limit: extension nesting exceeds 256");
    --p->depth;
    return false;
}

/**
 * @brief Ověří, zda token je identifikátor s daným textem.
 *
 * Porovnává token typu T_ID s řetězcem s. Délka se kontroluje dříve než obsah,
 * takže memcmp() se volá jen při shodné délce. Slouží k rozpoznávání kontextových
 * slov, jako jsou to, until, by nebo ifj26, která lexer nevyhrazuje.
 *
 * @param t Token, který se porovnává.
 * @param s Nulově ukončený řetězec, s nímž se token porovnává.
 * @return bool true, pokud je token identifikátor se stejným textem.
 */
static bool word(Token t, const char *s) {
    // Shoda musí sedět typ, délka i samotný obsah.
    return t.kind == T_ID && t.length == strlen(s) && !memcmp(t.text, s, t.length);
}

/**
 * @brief Zkontroluje konec řádku nebo bloku.
 *
 * Úspěšně končí, pokud následuje NEWLINE, který se spotřebuje. Úspěch nastává
 * také tehdy, když předchozí token byl DEDENT, protože ten konec bloku nahrazuje.
 * Jinak se přes expect() nahlásí chyba.
 *
 * @param p Parser, jehož aktuální pozice se kontroluje.
 * @return bool true, pokud byl nalezen konec řádku nebo DEDENT, jinak false.
 */
static bool line_end(Parser *p) {
    // Běžný konec řádku: NEWLINE se spotřebuje.
    if (accept(p, T_NEWLINE))
        return true;
    // Konec odsazeného bloku (DEDENT) nahrazuje chybějící NEWLINE.
    if (p->pos && p->tokens->data[p->pos - 1].kind == T_DEDENT)
        return true;
    // NEWLINE je povinný; expect() v případě chyby nahlásí.
    return expect(p, T_NEWLINE);
}

/**
 * @brief Vytvoří nový uzel abstraktního syntaktického stromu.
 *
 * Obal nad funkcí node_new(), který předává kontext parseru. Pozice uzlu
 * se převezme z tokenu t, takže chyby lze hlásit na správném místě.
 *
 * @param p Parser, jehož kontext se použije pro vytvoření uzlu.
 * @param k Druh vytvářeného uzlu.
 * @param t Token, z něhož se převezme zdrojová pozice uzlu.
 * @return Node * nově vytvořený uzel, případně NULL podle node_new().
 */
static Node *make(Parser *p, NodeKind k, Token t) {
    return node_new(p->ctx, k, t);
}

/**
 * @brief Převede token klíčového slova typu na interní typ.
 *
 * Mapuje tokeny primitivních typů (Int, Double, String, Unit, Bool) na hodnoty
 * výčtu Type. Pro všechny ostatní tokeny vrací TYPE_UNKNOWN.
 *
 * @param k Druh tokenu, který se převádí.
 * @return Type odpovídající primitivní typ, nebo TYPE_UNKNOWN.
 */
static Type primitive(TokenKind k) {
    // Mapování klíčových slov primitivních typů na interní typy.
    switch (k) {
    case T_TYPE_INT:
        return TYPE_INT;
    case T_TYPE_DOUBLE:
        return TYPE_DOUBLE;
    case T_TYPE_STRING:
        return TYPE_STRING;
    case T_TYPE_UNIT:
        return TYPE_UNIT;
    case T_TYPE_BOOL:
        return TYPE_BOOL;
    default:
        return TYPE_UNKNOWN;
    }
}

/**
 * @brief Zpracuje uzavírací závorku seznamu s koncovou čárkou.
 *
 * Pokud je aktuální token uzavírací závorka closing, spotřebuje ji. Závorka
 * musí být na novém řádku, jinak se nahlásí chyba. Pokud token závorka není,
 * vrací false bez chyby a seznam pokračuje dalším prvkem.
 *
 * @param p Parser, jehož aktuální token se kontroluje.
 * @param closing Druh uzavírací závorky, kterou funkce hledá.
 * @return bool true, pokud byla uzavírací závorka nalezena a spotřebována, jinak false.
 */
static bool trailing_close(Parser *p, TokenKind closing) {
    // Token není uzavírací závorka: seznam pokračuje.
    if (peek(p)->kind != closing)
        return false;
    // Koncová čárka je povolena jen tehdy, když je závorka na novém řádku.
    if (!peek(p)->newline_before) {
        error(p, "trailing comma requires a newline before closing delimiter");
        return false;
    }
    // Závorka je správná: spotřebovat ji.
    take(p);
    return true;
}

/**
 * @brief Načte volitelnou anotaci typu a nastaví typ uzlu.
 *
 * Zavolá type_syntax() a výsledek uloží do n->annotation. Pokud je anotace
 * pouhý název typu, převede se přes primitive() na n->type. U složených typů
 * se n->type nenastavuje.
 *
 * @param p Parser, z něhož se anotace čte.
 * @param n Uzel, jehož anotace a typ se nastavují.
 */
static void annotation(Parser *p, Node *n) {
    n->annotation = type_syntax(p);
    // Pro jednoduchý název typu se odvodí primitivní typ uzlu.
    if (n->annotation && n->annotation->kind == N_TYPE_NAME)
        n->type = primitive(n->annotation->token.kind);
}

/**
 * @brief Načte atomický typ bez operátoru sjednocení.
 *
 * Rozpozná n-tici typů v závorkách, funkční typ se šipkou =>, typ List[T]
 * nebo jednoduchý název typu. Závorka s jediným typem bez => je pouhé
 * seskupení. Neznámý začátek typu vede k chybě.
 *
 * @param p Parser, z něhož se typ čte.
 * @return Node * kořen podstromu typu, nebo NULL při chybě.
 */
static Node *type_atom(Parser *p) {
    Token t = *peek(p);
    // Typ začínající závorkou: n-tice typů, nebo funkční typ.
    if (accept(p, T_LPAREN)) {
        Node *args = make(p, N_PARAMETERS, t);
        if (!args) return NULL;

        // Prázdný seznam `()` se přeskočí, jinak se čtou typy oddělené čárkami.
        if (!accept(p, T_RPAREN)) {
            do {
                Node *a = type_syntax(p);
                if (!a)
                    return NULL;
                node_append(p->ctx, args, a);
                if (accept(p, T_RPAREN))
                    break;
                if (!expect(p, T_COMMA))
                    return NULL;
                if (trailing_close(p, T_RPAREN))
                    break;
            } while (!p->ctx->error);
        }
        // Bez => je platná jen závorka s jedním typem; jinak chyba.
        if (!accept(p, T_FAT_ARROW)) {
            if (args->children && !args->children->next)
                return args->children->node;
            return error(p, "type parameter tuple requires => and a result type");
        }
        // Funkční typ: levou stranu tvoří parametry, pravou návratový typ.
        Node *n = make(p, N_TYPE_FUNCTION, t);
        if (!n)
            return NULL;
        n->left = args;
        n->right = type_syntax(p);
        return n->right ? n : NULL;
    }
    // Typ List[T]: za klíčovým slovem následuje typ v hranatých závorkách.
    if (accept(p, T_LIST)) {
        Node *n = make(p, N_TYPE_LIST, t);
        if (!n || !expect(p, T_LBRACKET))
            return NULL;
        n->left = type_syntax(p);
        return n->left && expect(p, T_RBRACKET) ? n : NULL;
    }
    // Primitivní typ nebo identifikátor se převezme jako název typu.
    if (primitive(t.kind) != TYPE_UNKNOWN || t.kind == T_ID) {
        take(p);
        return make(p, N_TYPE_NAME, t);
    }
    return error(p, "expected a type name, List[T] or function type");
}

/**
 * @brief Načte typ včetně sjednocení typů (union).
 *
 * Nejprve načte atomický typ přes type_atom(). Poté v cyklu zpracovává operátor
 * `|`, z nichž každý obalí dosavadní typ do uzlu N_TYPE_UNION. Vnoření je
 * omezeno přes enter(). Při zaznamenané chybě vrací NULL.
 *
 * @param p Parser, z něhož se typ čte.
 * @return Node * kořen typového podstromu, nebo NULL při chybě.
 */
static Node *type_syntax(Parser *p) {
    // Omezení hloubky vnoření typových výrazů.
    if (!enter(p))
        return NULL;
    Node *n = type_atom(p);
    // Každý operátor `|` obalí dosavadní typ do uzlu sjednocení.
    while (n && accept(p, T_PIPE)) {
        Node *u = make(p, N_TYPE_UNION, p->tokens->data[p->pos - 1]);
        if (!u) {
            n = NULL;
            break;
        }
        u->left = n;
        u->right = type_atom(p);
        n = u->right ? u : NULL;
    }
    // Hloubka se vrací zpět i při chybě.
    --p->depth;
    return p->ctx->error ? NULL : n;
}

/**
 * @brief Načte seznam formálních parametrů funkce.
 *
 * Očekává otevírací závorku a dvojice `název: typ` oddělené čárkami. Povoluje
 * prázdný seznam `()` a koncovou čárku, ta však musí být na novém řádku.
 * Výsledkem je uzel N_PARAMETERS, jehož potomky jsou uzly N_PARAMETER.
 *
 * @param p Parser, z něhož se parametry čtou.
 * @return Node * uzel se seznamem parametrů, nebo NULL při chybě.
 */
static Node *parameters(Parser *p) {
    Token t = *peek(p);
    if (!expect(p, T_LPAREN))
        return NULL;
    Node *group = make(p, N_PARAMETERS, t);
    if (!group)
        return NULL;
    // Prázdný seznam parametrů `()`.
    if (accept(p, T_RPAREN))
        return group;
    do {
        // Každý parametr má tvar `název: typ`.
        Token name = *peek(p);
        if (!expect(p, T_ID) || !expect(p, T_COLON))
            return NULL;
        Node *n = make(p, N_PARAMETER, name);
        if (!n)
            return NULL;
        // Typ parametru se načte jako anotace.
        annotation(p, n);
        if (p->ctx->error)
            return NULL;
        node_append(p->ctx, group, n);
        // Konec seznamu; jinak musí následovat čárka.
        if (accept(p, T_RPAREN))
            return group;
        if (!expect(p, T_COMMA))
            return NULL;
        // Koncová čárka před závorkou na novém řádku.
        if (trailing_close(p, T_RPAREN))
            return group;
    } while (!p->ctx->error);
    return NULL;
}

/**
 * @brief Načte tělo bloku odsazeného o jednu úroveň.
 *
 * Očekává NEWLINE a INDENT, poté sekvenci příkazů. Každý příkaz musí být
 * ukončen středníkem nebo koncem řádku. Blok končí tokenem DEDENT. Prázdný blok
 * je chyba a příkaz, který nic nespotřeboval, také.
 *
 * @param p Parser, z něhož se blok čte.
 * @return Node * uzel N_BLOCK se seznamem příkazů, nebo NULL při chybě.
 */
static Node *block_inner(Parser *p) {
    // Blok začíná novým řádkem a odsazením.
    if (!expect(p, T_NEWLINE) || !expect(p, T_INDENT))
        return NULL;
    Node *n = make(p, N_BLOCK, *peek(p));
    if (!n)
        return NULL;
    // Odsazení bez příkazů je chyba.
    if (peek(p)->kind == T_DEDENT)
        return error(p, "empty block");
    // Načítání příkazů, dokud blok neskončí nebo nenastane chyba.
    while (!p->ctx->error && peek(p)->kind != T_DEDENT &&
           peek(p)->kind != T_EOF) {
        // Uložit pozici, aby šlo ověřit, zda příkaz něco spotřeboval.
        size_t before = p->pos;
        Node *s = statement(p);
        if (!s)
            return NULL;
        node_append(p->ctx, n, s);
        // Příkaz nic nespotřeboval: zamezení nekonečné smyčce.
        if (p->pos == before)
            return error(p, "statement made no progress");
        // Středník odděluje příkazy na jednom řádku; následující NEWLINE se přeskočí.
        if (accept(p, T_SEMI)) {
            accept(p, T_NEWLINE);
            continue;
        }
        // Bez středníku musí příkaz končit koncem řádku.
        if (!line_end(p))
            return NULL;
    }
    // Blok musí být ukončen tokenem DEDENT.
    return expect(p, T_DEDENT) ? n : NULL;
}

/**
 * @brief Načte blok s kontrolou hloubky vnoření.
 *
 * Obal nad block_inner(). Přes enter() zvýší hloubku, zavolá block_inner()
 * a hloubku vrátí zpět. Výsledek se zahodí, pokud během čtení vznikla chyba.
 *
 * @param p Parser, z něhož se blok čte.
 * @return Node * uzel N_BLOCK, nebo NULL při chybě.
 */
static Node *block(Parser *p) {
    if (!enter(p))
        return NULL;
    Node *n = block_inner(p);
    --p->depth;
    // Při zaznamenané chybě se výsledek zahodí.
    return p->ctx->error ? NULL : n;
}

/**
 * @brief Načte tělo větve nebo cyklu.
 *
 * Pokud následuje NEWLINE, načte se odsazený blok přes block(). Jinak jde
 * o jediný příkaz na stejném řádku, který se načte přes statement().
 *
 * @param p Parser, z něhož se tělo čte.
 * @return Node * uzel těla (blok nebo příkaz), nebo NULL při chybě.
 */
static Node *body(Parser *p) {
    // Odsazený blok na novém řádku, jinak jednořádkový příkaz.
    return peek(p)->kind == T_NEWLINE ? block(p) : statement(p);
}

/**
 * @brief Načte větvení if-then-else.
 *
 * Čte podmínku, klíčové slovo then, větev then a volitelnou větev else. Pokud
 * else chybí a je vyžadováno (if jako výraz), vrací chybu. Klíčové slovo else
 * smí být na novém řádku. Větev `else if` se zpracuje rekurzivně přes conditional().
 *
 * @param p Parser, z něhož se větvení čte.
 * @param required_else true, pokud musí být větev else přítomna.
 * @return Node * uzel N_IF, nebo NULL při chybě.
 */
static Node *conditional_inner(Parser *p, bool required_else) {
    // Spotřebovat `if` a vytvořit uzel větvení.
    Node *n = make(p, N_IF, *take(p));
    if (!n)
        return NULL;
    // Podmínka, za níž následuje klíčové slovo then.
    n->left = expression(p, 0);
    if (!n->left || !expect(p, T_THEN))
        return NULL;
    n->right = body(p);
    if (!n->right)
        return NULL;
    // Klíčové slovo else smí být na novém řádku; NEWLINE se pak spotřebuje.
    if (peek(p)->kind == T_NEWLINE && p->pos + 1 < p->tokens->count &&
        p->tokens->data[p->pos + 1].kind == T_ELSE)
        take(p);
    if (accept(p, T_ELSE)) {
        // Větev else: `else if` se zpracuje rekurzivně, jinak jde o tělo.
        n->third =
            peek(p)->kind == T_IF ? conditional(p, required_else) : body(p);
        if (!n->third)
            return NULL;
    } else if (required_else) {
        // Větvení použité jako výraz bez else nemá hodnotu.
        return error(p, "if expression requires else");
    }
    return n;
}

/**
 * @brief Načte větvení s kontrolou hloubky vnoření.
 *
 * Obal nad conditional_inner(), který omezuje hloubku přes enter(). Chyby
 * z vnitřní funkce se propagují jako NULL.
 *
 * @param p Parser, z něhož se větvení čte.
 * @param required_else true, pokud musí být větev else přítomna.
 * @return Node * uzel N_IF, nebo NULL při chybě.
 */
static Node *conditional(Parser *p, bool required_else) {
    if (!enter(p))
        return NULL;
    Node *n = conditional_inner(p, required_else);
    --p->depth;
    // Při zaznamenané chybě se výsledek zahodí.
    return p->ctx->error ? NULL : n;
}

/**
 * @brief Načte cyklus while nebo for.
 *
 * Cyklus while má tvar `while výraz do tělo`. Cyklus for má tvar
 * `for jméno <- výraz [if podmínka]* do tělo`. Pokud je hlavička for na více
 * řádcích, je odsazená a každá část končí koncem řádku. Podmínky za if se
 * ukládají jako potomci N_GUARD generátoru.
 *
 * @param p Parser, z něhož se cyklus čte.
 * @return Node * uzel N_WHILE nebo N_FOR, nebo NULL při chybě.
 */
static Node *loop(Parser *p) {
    // Spotřebovat klíčové slovo cyklu.
    Token t = *take(p);
    Node *n = make(p, t.kind == T_WHILE ? N_WHILE : N_FOR, t);
    if (!n)
        return NULL;
    // Cyklus while: podmínka, klíčové slovo do a tělo.
    if (t.kind == T_WHILE) {
        n->left = expression(p, 0);
        if (!n->left || !expect(p, T_DO))
            return NULL;
        n->right = body(p);
        return n->right ? n : NULL;
    }
    // Hlavička for může být na více řádcích; pak je odsazená.
    bool multiline = accept(p, T_NEWLINE);
    if (multiline && !expect(p, T_INDENT))
        return NULL;
    // Generátor ve tvaru `jméno <- výraz`.
    Token name = *peek(p);
    if (!expect(p, T_ID) || !expect(p, T_ARROW))
        return NULL;
    Node *g = make(p, N_GENERATOR, name);
    if (!g)
        return NULL;
    g->left = expression(p, 0);
    if (!g->left)
        return NULL;
    n->left = g;
    if (multiline && !expect(p, T_NEWLINE))
        return NULL;
    // Každý filtr if je uložen jako potomek N_GUARD generátoru.
    while (accept(p, T_IF)) {
        Node *guard = make(p, N_GUARD, p->tokens->data[p->pos - 1]);
        if (!guard)
            return NULL;
        guard->left = expression(p, 0);
        if (!guard->left)
            return NULL;
        node_append(p->ctx, g, guard);
        if (multiline && !expect(p, T_NEWLINE))
            return NULL;
    }
    // Na konci vícořádkové hlavičky musí přijít DEDENT.
    if (multiline && !expect(p, T_DEDENT))
        return NULL;
    if (!expect(p, T_DO))
        return NULL;
    n->right = body(p);
    return n->right ? n : NULL;
}

/**
 * @brief Rozpozná a načte jeden příkaz podle prvního tokenu.
 *
 * Podle prvního tokenu volá příslušnou konstrukci: if, cyklus, deklaraci val
 * nebo var, return, přiřazení identifikátoru, nebo výrazový příkaz. Přiřazení
 * se pozná podle tokenu `=` za identifikátorem. Příkaz return není dovolen
 * v těle lambdy.
 *
 * @param p Parser, z něhož se příkaz čte.
 * @return Node * uzel příkazu, nebo NULL při chybě.
 */
static Node *statement_inner(Parser *p) {
    Token t = *peek(p);
    if (t.kind == T_IF)
        return conditional(p, false);
    if (t.kind == T_WHILE || t.kind == T_FOR)
        return loop(p);
    // Deklarace val (neměnná) nebo var (měnná) s názvem, nepovinným typem a inicializací.
    if (t.kind == T_VAL || t.kind == T_VAR) {
        take(p);
        Token name = *peek(p);
        if (!expect(p, T_ID))
            return NULL;
        Node *n = make(p, N_VARIABLE, name);
        if (!n)
            return NULL;
        // Příznak rozlišuje var od val.
        n->flag = t.kind == T_VAR;
        // Nepovinná anotace typu.
        if (accept(p, T_COLON))
            annotation(p, n);
        if (!expect(p, T_ASSIGN))
            return NULL;
        n->left = expression(p, 0);
        return n->left ? n : NULL;
    }
    if (t.kind == T_RETURN) {
        // Uvnitř těla lambdy není návrat z funkce povolen.
        if (p->ctx->lambda_depth)
            return error(p, "return is not allowed in a lambda body");
        take(p);
        Node *n = make(p, N_RETURN, t);
        if (!n)
            return NULL;
        // Výraz za return je volitelný; bez něj jde o návrat bez hodnoty.
        TokenKind k = peek(p)->kind;
        if (k != T_NEWLINE && k != T_DEDENT && k != T_SEMI && k != T_EOF &&
            k != T_ELSE)
            n->left = expression(p, 0);
        return p->ctx->error ? NULL : n;
    }
    // Přiřazení ve tvaru `identifikátor = výraz` (bez val a var).
    if (t.kind == T_ID && p->pos + 1 < p->tokens->count &&
        p->tokens->data[p->pos + 1].kind == T_ASSIGN) {
        take(p);
        take(p);
        Node *n = make(p, N_ASSIGN, t);
        if (!n)
            return NULL;
        n->left = expression(p, 0);
        return n->left ? n : NULL;
    }
    // Ve všech ostatních případech je příkaz výraz.
    Node *n = make(p, N_EXPR_STMT, t);
    if (!n)
        return NULL;
    n->left = expression(p, 0);
    return n->left ? n : NULL;
}

/**
 * @brief Načte příkaz s kontrolou hloubky vnoření.
 *
 * Obal nad statement_inner(). Přes enter() omezuje hloubku vnoření příkazů.
 * Při zaznamenané chybě vrací NULL.
 *
 * @param p Parser, z něhož se příkaz čte.
 * @return Node * uzel příkazu, nebo NULL při chybě.
 */
static Node *statement(Parser *p) {
    if (!enter(p))
        return NULL;
    Node *n = statement_inner(p);
    --p->depth;
    // Při zaznamenané chybě se výsledek zahodí.
    return p->ctx->error ? NULL : n;
}

/**
 * @brief Zjistí, zda se od aktuální pozice nachází lambda výraz.
 *
 * Od otevírací závorky prochází tokeny a sleduje vnořování závorek. Pokud se
 * odpovídající uzavírací závorka najde na stejném řádku a následuje za ní `=>`,
 * jde o lambdu. Průchod se zastaví na konci řádku nebo souboru.
 *
 * @param p Parser, jehož aktuální pozice je na otevírací závorce.
 * @return bool true, pokud za uzavřenou závorkou následuje `=>`, jinak false.
 */
static bool lambda_ahead(Parser *p) {
    size_t level = 0;
    for (size_t i = p->pos; i < p->tokens->count; ++i) {
        TokenKind k = p->tokens->data[i].kind;
        // Otevírací závorka zvyšuje úroveň vnoření.
        if (k == T_LPAREN)
            ++level;
        // Závorka uzavírá výchozí úroveň: rozhodne se podle tokenu za ní.
        else if (k == T_RPAREN && --level == 0)
            return i + 1 < p->tokens->count &&
                   p->tokens->data[i + 1].kind == T_FAT_ARROW;
        // Konec řádku nebo souboru dřív, než se závorka uzavřela: není to lambda.
        else if (k == T_EOF || k == T_NEWLINE)
            return false;
    }
    return false;
}

/**
 * @brief Rozloží interpolovaný řetězec na textové části a vložené výrazy.
 *
 * Vytvoří uzel N_INTERPOLATION, jehož potomky jsou uzly N_STRING (textové části)
 * a vložené výrazy ve tvaru `$jméno` nebo `${výraz}`. Dvojité `$$` dává
 * literální znak `$`. Vložený výraz se znovu tokenizuje a parsuje vnořeným
 * parserem, který sdílí hloubku vnoření. Escape sekvence \n, \r a \t se
 * zpracují mimo trojité uvozovky a průběžně se sleduje řádek a sloupec.
 *
 * @param p Parser, který interpolaci zpracovává.
 * @param t Interpolovaný řetězcový token včetně prefixu a uvozovek.
 * @return Node * uzel N_INTERPOLATION, nebo NULL při chybě.
 */
static Node *interpolation(Parser *p, Token t) {
    Node *n = make(p, N_INTERPOLATION, t);
    if (!n)
        return NULL;
    // Trojité uvozovky: prefix a tři uvozovky na začátku, tři na konci.
    bool triple = t.length >= 4 && t.text[2] == '"' && t.text[3] == '"';
    // Začátek a konec obsahu řetězce bez prefixu a uvozovek.
    size_t i = triple ? 4 : 2, end = t.length - (triple ? 3 : 1), w = 0;
    size_t line = t.line, column = t.column + i;
    // Buffer pro aktuální textovou část (nejvýše délka tokenu).
    char *part = mem_alloc(p->ctx, t.length + 1);
    if (!part)
        return NULL;
    // Procházení obsahu řetězce po znacích.
    while (i < end && !p->ctx->error) {
        char c = t.text[i++];
        ++column;
        // Sledování řádku a sloupce kvůli přesnému hlášení chyb.
        if (c == '\n') {
            ++line;
            column = 1;
        }
        // Začátek vložení `$jméno` nebo `${výraz}`; jinak jde o běžný znak.
        if (c == '$' && i < end && t.text[i] != '$') {
            // Před vložením výrazu se nashromážděný text uloží jako N_STRING.
            if (w) {
                Token chunk = {T_STRING, mem_string(p->ctx, part, w), w, line, column, false};
                node_append(p->ctx, n, make(p, N_STRING, chunk));
                w = 0;
            }
            Node *value = NULL;
            // Vložení ve tvaru `${výraz}`: nejdřív se zjistí rozsah složených závorek.
            if (t.text[i] == '{') {
                size_t span = interpolation_expression_end( p->ctx, t.text + i, end - i, line, column);
                if (!span)
                    return NULL;
                Tokens embedded = {0};
                // Výraz se znovu tokenizuje a parsuje vnořeným parserem se sdílenou hloubkou.
                if (scan_fragment(p->ctx, t.text + i + 1, span - 2, line, column + 1, &embedded)) {
                    Parser q = {p->ctx, &embedded, 0, p->depth};
                    value = expression(&q, 0);
                    // Vložený výraz musí zabrat celý fragment (kontrola konce).
                    if (value && (!(accept(&q, T_NEWLINE) ||
                                    (q.pos && embedded.data[q.pos - 1].kind == T_DEDENT) ||
                                    expect(&q, T_NEWLINE)) ||
                                  !expect(&q, T_EOF)))
                        value = NULL;
                }
                tokens_destroy(&embedded);
                // Posun řádku a sloupce přes přeskočený fragment.
                for (size_t j = 0; j < span; ++j) {
                    if (t.text[i + j] == '\n') {
                        ++line;
                        column = 1;
                    } else
                        ++column;
                }
                i += span;
            } else {
                // Vložení ve tvaru `$jméno`: načte se posloupnost znaků identifikátoru.
                size_t begin = i;
                while (i < end && ((t.text[i] >= 'a' && t.text[i] <= 'z') ||
                                   (t.text[i] >= 'A' && t.text[i] <= 'Z') ||
                                   t.text[i] == '_' ||
                                   (t.text[i] >= '0' && t.text[i] <= '9')))
                    ++i;
                Tokens embedded = {0};
                if (scan_fragment(p->ctx, t.text + begin, i - begin, line, column, &embedded)) {
                    // Vložení smí být jen proměnná, tedy identifikátor.
                    if (embedded.data[0].kind != T_ID)
                        error(p, "interpolation requires a variable identifier");
                    else
                        value = make(p, N_NAME, embedded.data[0]);
                }
                tokens_destroy(&embedded);
                column += i - begin;
            }
            if (!value)
                return NULL;
            node_append(p->ctx, n, value);
        } else {
            // Dvojité `$$` dává jeden znak `$`.
            if (c == '$') {
                ++i;
                ++column;
            // Escape sekvence mimo trojité uvozovky.
            } else if (!triple && c == '\\') {
                c = t.text[i++];
                ++column;
                // Escape sekvence `\n`, `\r` a `\t` se převedou na řídicí znaky; ostatní znaky zůstanou.
                if (c == 'n')
                    c = '\n';
                else if (c == 'r')
                    c = '\r';
                else if (c == 't')
                    c = '\t';
            }
            part[w++] = c;
        }
    }
    // Poslední textová část se přidá i tehdy, je-li prázdná, pokud uzel nemá potomky.
    if (w || !n->children) {
        Token chunk = {T_STRING, mem_string(p->ctx, part, w), w, line, column, false};
        node_append(p->ctx, n, make(p, N_STRING, chunk));
    }
    return p->ctx->error ? NULL : n;
}

/**
 * @brief Načte primární výraz bez postfixových operací a binárních operátorů.
 *
 * Rozpoznává if výraz, unární operátory +, - a !, lambdu, závorkový výraz
 * nebo unit `()`, literály (celé číslo, desetinné číslo, řetězec, bool),
 * identifikátory, název typu List a interpolované řetězce. Jiný token vede k chybě.
 *
 * @param p Parser, z něhož se výraz čte.
 * @return Node * uzel primárního výrazu, nebo NULL při chybě.
 */
static Node *primary(Parser *p) {
    Token t = *peek(p);
    NodeKind k;
    if (t.kind == T_IF)
        return conditional(p, true);
    // Unární operátor: operand se načte s vysokou prioritou.
    if (t.kind == T_PLUS || t.kind == T_MINUS || t.kind == T_NOT) {
        take(p);
        Node *n = make(p, N_UNARY, t);
        if (!n)
            return NULL;
        n->right = expression(p, 8);
        return n->right ? n : NULL;
    }
    if (t.kind == T_LPAREN) {
        // Závorka následovaná `=>` je lambda; jinak jde o závorkový výraz.
        if (lambda_ahead(p)) {
            Node *n = make(p, N_LAMBDA, t);
            if (!n)
                return NULL;
            n->left = parameters(p);
            if (!n->left || !expect(p, T_FAT_ARROW))
                return NULL;
            // Uvnitř těla lambdy je zakázán return (počítá se hloubka).
            ++p->ctx->lambda_depth;
            n->right = peek(p)->kind == T_NEWLINE ? block(p) : expression(p, 0);
            --p->ctx->lambda_depth;
            return n->right ? n : NULL;
        }
        // Běžná závorka: spotřebovat `(` a načíst výraz uvnitř.
        take(p);
        // Prázdné `()` je hodnota typu Unit.
        if (accept(p, T_RPAREN))
            return make(p, N_UNIT, t);
        Node *n = expression(p, 0);
        return n && expect(p, T_RPAREN) ? n : NULL;
    }
    // Literály a identifikátory se mapují na odpovídající druh uzlu.
    switch (t.kind) {
    case T_INT:
        k = N_INTEGER;
        break;
    case T_DOUBLE:
        k = N_DOUBLE;
        break;
    case T_STRING:
        k = N_STRING;
        break;
    case T_TRUE:
    case T_FALSE:
        k = N_BOOLEAN;
        break;
    case T_ID:
    case T_LIST:
        k = N_NAME;
        break;
    case T_INTERPOLATED:
        // Interpolovaný řetězec se rozloží přes interpolation().
        take(p);
        return interpolation(p, t);
    default:
        return error(p, "expected an expression");
    }
    take(p);
    return make(p, k, t);
}

/**
 * @brief Načte vzor pro větev match.
 *
 * Podporuje zástupný znak _, číselné literály (i se znaménkem), řetězce,
 * booleany, unit (), pojmenovanou vazbu s anotací typu `jméno: Typ` a
 * konstruktorový vzor `Konstruktor(a, _, ...)`. Samotný identifikátor bez
 * anotace a bez závorek je chyba.
 *
 * @param p Parser, z něhož se vzor čte.
 * @return Node * uzel N_PATTERN, nebo NULL při chybě.
 */
static Node *pattern(Parser *p) {
    Token t = *peek(p);
    Node *n = make(p, N_PATTERN, t);
    if (!n)
        return NULL;
    // Zástupný vzor `_` se přijme beze změny.
    if (accept(p, T_WILDCARD))
        return n;
    // Znaménko před číselným literálem tvoří unární uzel.
    if (t.kind == T_MINUS || t.kind == T_PLUS) {
        take(p);
        Token lit = *peek(p);
        if (lit.kind != T_INT && lit.kind != T_DOUBLE)
            return error(p, "expected numeric literal pattern");
        take(p);
        Node *sign = make(p, N_UNARY, t);
        if (!sign)
            return NULL;
        sign->right = make(p, lit.kind == T_INT ? N_INTEGER : N_DOUBLE, lit);
        n->left = sign;
        return n;
    }
    // Literálový vzor (číslo, řetězec, bool nebo unit).
    if (t.kind == T_INT || t.kind == T_DOUBLE || t.kind == T_STRING ||
        t.kind == T_TRUE || t.kind == T_FALSE || t.kind == T_LPAREN) {
        if (t.kind == T_LPAREN) {
            take(p);
            if (!expect(p, T_RPAREN))
                return NULL;
            n->left = make(p, N_UNIT, t);
        } else {
            n->left = primary(p);
        }
        return n->left ? n : NULL;
    }
    // Ostatní vzory začínají identifikátorem.
    if (!expect(p, T_ID))
        return NULL;
    // Identifikátor s anotací typu je vazba na typ.
    if (accept(p, T_COLON)) {
        annotation(p, n);
        return p->ctx->error ? NULL : n;
    }
    if (!expect(p, T_LPAREN))
        return NULL;
    // Konstruktor bez argumentů.
    if (accept(p, T_RPAREN))
        return n;
    do {
        // Argumenty konstruktoru jsou identifikátory nebo zástupné znaky.
        Token field = *peek(p);
        if (!accept(p, T_ID) && !accept(p, T_WILDCARD))
            return error(p, "expected constructor pattern binding");
        node_append(p->ctx, n, make(p, N_PATTERN, field));
        // Konec seznamu argumentů; jinak musí následovat čárka.
        if (accept(p, T_RPAREN))
            return n;
        if (!expect(p, T_COMMA))
            return NULL;
        // Koncová čárka je povolena před závorkou na novém řádku.
        if (trailing_close(p, T_RPAREN))
            return n;
    } while (!p->ctx->error);
    return NULL;
}

/**
 * @brief Načte větve výrazu match.
 *
 * Za klíčovým slovem match následuje odsazený blok větví. Každá větev má tvar
 * `case vzor [if podmínka] => výraz`, nebo `=>` a blok na novém řádku. Větev
 * končí koncem řádku a blok končí tokenem DEDENT.
 *
 * @param p Parser, z něhož se větve čtou.
 * @param value Již načtený výraz, jehož hodnota se porovnává.
 * @return Node * uzel N_MATCH s větvemi jako potomky, nebo NULL při chybě.
 */
static Node *matching(Parser *p, Node *value) {
    // Spotřebovat `match` a očekávat odsazený blok větví.
    Node *n = make(p, N_MATCH, *take(p));
    if (!n || !expect(p, T_NEWLINE) || !expect(p, T_INDENT))
        return NULL;
    // Porovnávaný výraz je levým potomkem uzlu.
    n->left = value;
    do {
        Token t = *peek(p);
        if (!expect(p, T_CASE))
            return NULL;
        Node *c = make(p, N_CASE, t);
        if (!c)
            return NULL;
        c->left = pattern(p);
        if (!c->left)
            return NULL;
        // Volitelná podmínka větve (guard).
        if (accept(p, T_IF)) {
            c->third = expression(p, 0);
            if (!c->third)
                return NULL;
        }
        if (!expect(p, T_FAT_ARROW))
            return NULL;
        // Tělo větve: blok na novém řádku, jinak jednořádkový výraz.
        c->right = peek(p)->kind == T_NEWLINE ? block(p) : expression(p, 0);
        if (!c->right || !line_end(p))
            return NULL;
        // Větev se přidá do uzlu match.
        node_append(p->ctx, n, c);
    } while (peek(p)->kind == T_CASE && !p->ctx->error);
    return expect(p, T_DEDENT) ? n : NULL;
}

/**
 * @brief Načte postfixové operace nad výrazem.
 *
 * Opakovaně zpracovává volání funkce `f(argumenty)`, které vzniká jako uzel
 * N_APPLY s uzlem N_ARGUMENTS, a přístup k členu `.jméno` (uzel N_MEMBER).
 * Operace se řetězí zleva, takže například `a.b(c).d` vzniká postupně.
 *
 * @param p Parser, z něhož se operace čtou.
 * @param n Výraz, na který se postfixové operace aplikují.
 * @return Node * výsledný uzel, nebo NULL při chybě.
 */
static Node *postfix(Parser *p, Node *n) {
    while (n && !p->ctx->error) {
        // Volání funkce: závorka tvoří uzel N_APPLY s volanou funkcí jako levým potomkem.
        if (peek(p)->kind == T_LPAREN) {
            Token t = *take(p);
            Node *call = make(p, N_APPLY, t), *args = make(p, N_ARGUMENTS, t);
            if (!call || !args)
                return NULL;
            call->left = n;
            call->right = args;
            // Prázdné `()` nemá argumenty; jinak se čtou argumenty oddělené čárkami.
            if (!accept(p, T_RPAREN)) {
                do {
                    Node *arg = expression(p, 0);
                    if (!arg)
                        return NULL;
                    node_append(p->ctx, args, arg);
                    // Konec seznamu argumentů.
                    if (accept(p, T_RPAREN))
                        break;
                    if (!expect(p, T_COMMA))
                        return NULL;
                    if (trailing_close(p, T_RPAREN))
                        break;
                } while (!p->ctx->error);
            }
            n = call;
        } else if (accept(p, T_DOT)) {
            // Přístup k členu: za tečkou musí být identifikátor.
            Token name = *peek(p);
            if (!expect(p, T_ID))
                return NULL;
            Node *member = make(p, N_MEMBER, name);
            if (!member)
                return NULL;
            member->left = n;
            n = member;
        } else
            break;
    }
    return n;
}

/**
 * @brief Vrátí binární prioritu (sílu vazby) operátoru.
 *
 * Vyšší hodnota znamená silnější vazbu. Logický OR má prioritu 1, AND 2, rozsahy
 * to, until a by 3, rovnost 4, relační operátory 5, sčítání a zřetězení 6 a
 * násobení a dělení 7. Pro token, který není binárním operátorem, vrací 0.
 *
 * @param t Token, jehož priorita se zjišťuje.
 * @return int priorita operátoru, nebo 0, pokud token operátor není.
 */
static int priority(Token t) {
    // Tabulka priorit je levoasociativní. Porovnání jsou neasociativní a závorky
    // výslovně povolují vnořená porovnání. Postfixové operace váží nejsilněji.
    switch (t.kind) {
    case T_OR:
        return 1;
    case T_AND:
        return 2;
    case T_EQ:
    case T_NE:
        return 4;
    case T_LT:
    case T_LE:
    case T_GT:
    case T_GE:
        return 5;
    case T_PLUS:
    case T_MINUS:
    case T_CONCAT:
        return 6;
    case T_STAR:
    case T_SLASH:
        return 7;
    default:
        return word(t, "to") || word(t, "until") || word(t, "by") ? 3 : 0;
    }
}

/**
 * @brief Načte výraz pomocí precedenčního lezení (precedence climbing).
 *
 * Nejprve načte primární výraz s postfixovými operacemi a poté v cyklu přidává
 * binární operátory s prioritou alespoň minimum. Levou asociativitu zajišťuje
 * volání s prec + 1. Porovnání a rozsahy se nesmějí řetězit, operátor by připojí
 * krok k existujícímu rozsahu. Na nejvyšší úrovni (minimum == 0) se navíc
 * zpracuje případný match za výrazem.
 *
 * @param p Parser, z něhož se výraz čte.
 * @param minimum Nejnižší priorita operátoru, který se ještě smí načíst.
 * @return Node * kořen výrazu, nebo NULL při chybě.
 */
static Node *expression(Parser *p, int minimum) {
    // Omezení hloubky vnoření výrazů.
    if (!enter(p))
        return NULL;
    // Primární výraz a jeho postfixové operace tvoří levý operand.
    Node *n = postfix(p, primary(p));
    // Příznak, zda předchozí operátor byl porovnání (kvůli zákazu řetězení).
    bool compared = false;
    while (n && !p->ctx->error) {
        Token op = *peek(p);
        int prec = priority(op);
        // Konec výrazu: není operátor, nebo má nižší prioritu.
        if (!prec || prec < minimum)
            break;
        bool comparison = prec == 4 || prec == 5;
        // Porovnání nelze řetězit bez závorek.
        if (comparison && compared) {
            error(p, "comparison operators cannot be chained");
            n = NULL;
            break;
        }
        take(p);
        // Krok rozsahu: připojí se k existujícímu rozsahu, který ještě nemá krok.
        if (word(op, "by")) {
            if (n->kind != N_RANGE || n->third) {
                error(p, "by requires a range without a step");
                n = NULL;
                break;
            }
            n->third = expression(p, prec + 1);
            if (!n->third)
                n = NULL;
            continue;
        }
        // Pravý operand s vyšší prioritou zajišťuje levou asociativitu.
        Node *r = expression(p, prec + 1);
        if (!r) {
            n = NULL;
            break;
        }
        // Operátory to a until vytvářejí rozsah místo binárního uzlu.
        bool range = word(op, "to") || word(op, "until");
        // Rozsahy nelze řetězit.
        if (range && n->kind == N_RANGE) {
            error(p, "ranges cannot be chained");
            n = NULL;
            break;
        }
        Node *b = make(p, range ? N_RANGE : N_BINARY, op);
        if (!b) {
            n = NULL;
            break;
        }
        b->left = n;
        b->right = r;
        n = b;
        // Stav porovnání pro další iteraci.
        compared = comparison;
    }
    // Match se zpracuje jen na nejvyšší úrovni výrazu.
    if (n && minimum == 0 && peek(p)->kind == T_MATCH)
        n = matching(p, n);
    // Hloubka se vrací zpět i při chybě.
    --p->depth;
    return p->ctx->error ? NULL : n;
}

/**
 * @brief Veřejný vstupní bod pro parsování rozšířeného výrazu.
 *
 * Obal nad expression() s minimální prioritou 0, takže se načte celý výraz
 * včetně případného match. Jde o jedinou nestatickou funkci výrazů, je tedy
 * přístupná z jiných modulů.
 *
 * @param p Parser, z něhož se výraz čte.
 * @return Node * kořen výrazu, nebo NULL při chybě.
 */
Node *parse_extended_expression(Parser *p) { return expression(p, 0); }

/**
 * @brief Načte definici funkce.
 *
 * Volitelné klíčové slovo main označí hlavní funkci (příznak n->flag). Následuje
 * def, název, jedna nebo více skupin parametrů v závorkách, volitelná návratová
 * anotace a znak `=`. Tělo je odsazený blok nebo jediný výraz. Definice končí
 * koncem řádku.
 *
 * @param p Parser, z něhož se definice čte.
 * @return Node * uzel N_FUNCTION, nebo NULL při chybě.
 */
static Node *function(Parser *p) {
    // Volitelné main před def označí hlavní funkci; NEWLINE mezi nimi je povolen.
    bool main = accept(p, T_MAIN);
    if (main)
        accept(p, T_NEWLINE);
    if (!expect(p, T_DEF))
        return NULL;
    Token name = *peek(p);
    if (!expect(p, T_ID))
        return NULL;
    Node *n = make(p, N_FUNCTION, name);
    if (!n)
        return NULL;
    n->flag = main;
    // Každá skupina závorek je samostatný seznam parametrů, ukládá se jako další potomek.
    while (peek(p)->kind == T_LPAREN) {
        Node *group = parameters(p);
        if (!group)
            return NULL;
        node_append(p->ctx, n, group);
    }
    // Nepovinná návratová anotace typu.
    if (accept(p, T_COLON))
        annotation(p, n);
    if (!expect(p, T_ASSIGN))
        return NULL;
    // Tělo: odsazený blok, nebo jednořádkový výraz.
    n->left = peek(p)->kind == T_NEWLINE ? block(p) : expression(p, 0);
    return n->left && line_end(p) ? n : NULL;
}

/**
 * @brief Načte jednu deklaraci nejvyšší úrovně.
 *
 * Rozpoznává definici funkce (def nebo main), alias typu `type Jméno = typ`,
 * třídu `case class Jméno(parametry)` a rozšíření `extension (příjemce: Typ)`
 * s odsazeným seznamem metod. Jiný začátek deklarace je chyba.
 *
 * @param p Parser, z něhož se deklarace čte.
 * @return Node * uzel deklarace, nebo NULL při chybě.
 */
static Node *declaration(Parser *p) {
    Token t = *peek(p);
    if (t.kind == T_DEF || t.kind == T_MAIN)
        return function(p);
    // Alias typu: `type Jméno = typ`.
    if (accept(p, T_TYPE)) {
        Token name = *peek(p);
        if (!expect(p, T_ID) || !expect(p, T_ASSIGN))
            return NULL;
        Node *n = make(p, N_TYPE_ALIAS, name);
        if (!n)
            return NULL;
        n->left = type_syntax(p);
        return n->left && line_end(p) ? n : NULL;
    }
    // Třída case: `case class Jméno(parametry)`.
    if (accept(p, T_CASE)) {
        if (!expect(p, T_CLASS))
            return NULL;
        Token name = *peek(p);
        if (!expect(p, T_ID))
            return NULL;
        Node *n = make(p, N_CASE_CLASS, name);
        if (!n)
            return NULL;
        n->left = parameters(p);
        return n->left && line_end(p) ? n : NULL;
    }
    // Rozšíření: v závorkách musí být přesně jeden parametr určující příjemce.
    if (accept(p, T_EXTENSION)) {
        Node *n = make(p, N_EXTENSION, t);
        if (!n)
            return NULL;
        n->left = parameters(p);
        if (!n->left)
            return NULL;
        // Příjemce musí být právě jeden parametr.
        if (!n->left->children || n->left->children->next)
            return error(p, "extension requires exactly one receiver parameter");
        if (!expect(p, T_NEWLINE) || !expect(p, T_INDENT))
            return NULL;
        // Tělo rozšíření obsahuje jednu nebo více metod def.
        do {
            if (peek(p)->kind != T_DEF)
                return error(p, "extension body requires methods");
            // Každá metoda se načte jako definice funkce.
            Node *method = function(p);
            if (!method)
                return NULL;
            node_append(p->ctx, n, method);
        } while (peek(p)->kind != T_DEDENT && !p->ctx->error);
        // Konec odsazeného těla rozšíření.
        return expect(p, T_DEDENT) ? n : NULL;
    }
    return error(p, "expected a top-level declaration");
}

/**
 * @brief Parsuje celý program rozšíření.
 *
 * Vyžaduje hlavičku `import ifj26.*` zakončenou novým řádkem. Poté zpracovává
 * deklarace až do konce souboru a každou připojí jako potomka uzlu N_PROGRAM.
 * Prázdný seznam tokenů vrací NULL bez nahlášení chyby.
 *
 * @param ctx Kontext překladu, který přenáší stav chyb a paměť.
 * @param tokens Seznam tokenů vytvořený lexerem.
 * @return Node * kořen programu N_PROGRAM, nebo NULL při chybě.
 */
Node *parse_extended_program(Context *ctx, const Tokens *tokens) {
    if (ctx->error || !tokens->count)
        return NULL;
    // Parser začíná na prvním tokenu s nulovou hloubkou vnoření.
    Parser p = {ctx, tokens, 0, 0};
    Node *n = make(&p, N_PROGRAM, *peek(&p));
    if (!n || !expect(&p, T_IMPORT))
        return NULL;
    // Hlavička musí být `import ifj26.*` zakončená novým řádkem.
    Token name = *peek(&p);
    if (!expect(&p, T_ID) || !word(name, "ifj26"))
        return error(&p, "expected import ifj26.*");
    if (!expect(&p, T_DOT) || !expect(&p, T_STAR) || !expect(&p, T_NEWLINE))
        return NULL;
    // Načítání deklarací až do konce souboru.
    while (!ctx->error && peek(&p)->kind != T_EOF) {
        Node *d = declaration(&p);
        if (!d)
            return NULL;
        node_append(ctx, n, d);
    }
    return ctx->error ? NULL : n;
}
