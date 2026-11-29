// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Stav lexikálního analyzátoru (scanneru).
 *
 * Struktura drží zdrojový text, aktuální pozici, údaje o odsazení a závorkách
 * a výstupní pole tokenů. Odsazení se zpracovává jako zásobník úrovní, takže
 * scanner dokáže generovat tokeny INDENT, DEDENT a NEWLINE podobně jako
 * u jazyka Python.
 */
typedef struct {
    Context *ctx;                 // Kontext překladu pro hlášení chyb
    const char *s;                // Ukazatel na zdrojový text
    size_t n, pos, line, col, physical_indent, logical_indent;  // Délka, pozice, řádek, sloupec, fyzické a logické odsazení
    size_t *indents, level, parens;  // Zásobník odsazení, aktuální úroveň a počet otevřených závorek
    bool bol, active, lf_before, comment_tail, fragment;  // Příznaky: začátek řádku, aktivní řádek, předchozí konec řádku, konec za víceřádkovým komentářem, fragment
    char *delimiters;             // Zásobník otevřených závorek ( a [
    size_t *layout_parens;        // Pro každou úroveň odsazení počet závorek, ve kterých vznikla
    bool pending_block;           // Příznak, že čekáme na odsazené tělo bloku
    size_t pending_indent;        // Odsazení řádku, za kterým tělo bloku čekáme
    Tokens *out;                  // Výstupní pole tokenů
} Scanner;

/**
 * @brief Ověří, zda znak je číslice.
 *
 * @param c Znak jako celé číslo.
 * @return bool true, pokud je znak číslice 0 až 9.
 */
static bool digit(int c) { return c >= '0' && c <= '9'; }

/**
 * @brief Ověří, zda znak může začínat identifikátor nebo pokračovat v něm.
 *
 * Písmena a podtržítko jsou povolena.
 *
 * @param c Znak jako celé číslo.
 * @return bool true, pokud jde o písmeno nebo podtržítko.
 */
static bool letter(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

/**
 * @brief Vrátí znak na zadaném posunu od aktuální pozice, aniž by se pozice změnila.
 *
 * @param s Stav scanneru.
 * @param offset Posun od aktuální pozice.
 * @return int Hodnota znaku bez znaménka, nebo -1 za koncem vstupu.
 */
static int at(Scanner *s, size_t offset) {
    // Za koncem vstupu vrací -1 jako značku konce
    return offset < s->n - s->pos ? (unsigned char)s->s[s->pos + offset] : -1;
}

/**
 * @brief Posune se o jeden znak dál a aktualizuje řádek a sloupec.
 *
 * Při přechodu na nový řádek se nastaví příznaky bol a lf_before.
 *
 * @param s Stav scanneru.
 * @return int Přečtený znak, nebo -1 na konci vstupu.
 */
static int advance(Scanner *s) {
    int c = at(s, 0);
    if (c < 0)
        return c;
    ++s->pos;
    // Konec řádku: přechod na další řádek a sloupec 1
    if (c == '\n') {
        ++s->line;
        s->col = 1;
        s->bol = true;
        s->lf_before = true;
    } else {
        ++s->col;
    }
    return c;
}

/**
 * @brief Zapíše lexikální chybu na aktuální pozici scanneru.
 *
 * @param s Stav scanneru.
 * @param message Textový popis chyby.
 */
static void lex_error(Scanner *s, const char *message) {
    fail(s->ctx, 1, s->line, s->col, message);
}

/**
 * @brief Přidá nový token do výstupního pole.
 *
 * Pole se v případě potřeby zvětší a text tokenu se zkopíruje do paměti kontextu.
 * Příznak konce řádku se po vydání tokenu vynuluje, kromě INDENT a DEDENT.
 *
 * @param s Stav scanneru.
 * @param kind Druh nového tokenu.
 * @param text Text tokenu.
 * @param length Délka textu.
 * @param line Řádek tokenu.
 * @param column Sloupec tokenu.
 * @return Token* Ukazatel na nový token, nebo NULL při chybě.
 */
static Token *emit(Scanner *s, TokenKind kind, const char *text, size_t length, size_t line, size_t column) {
    // Po chybě se již nic nevydává
    if (s->ctx->error)
        return NULL;
    // Zvětšení pole tokenů, pokud je plné
    if (s->out->count == s->out->capacity) {
        size_t cap = s->out->capacity ? s->out->capacity * 2 : 128;
        // Ochrana proti přetečení kapacity
        if (cap < s->out->capacity || cap > SIZE_MAX / sizeof(Token)) {
            fail(s->ctx, 99, line, column, "too many tokens");
            return NULL;
        }
        Token *data = realloc(s->out->data, cap * sizeof *data);
        if (!data) {
            fail(s->ctx, 99, line, column, "out of memory");
            return NULL;
        }
        s->out->data = data;
        s->out->capacity = cap;
    }
    // Kopie textu tokenu, aby zůstal platný i po skončení analýzy
    char *copy = mem_string(s->ctx, text, length);
    if (!copy)
        return NULL;
    Token *t = &s->out->data[s->out->count++];
    *t = (Token){kind, copy, length, line, column, s->lf_before};
    // Příznak konce řádku se ruší až po skutečném tokenu, ne po INDENT nebo DEDENT
    if (kind != T_INDENT && kind != T_DEDENT)
        s->lf_before = false;
    return t;
}

/**
 * @brief Zjistí, zda je aktuální řádek ve vnořené vrstvě závorek.
 *
 * Používá se pro rozšířený režim, kde se uvnitř závorek mohou otevírat
 * bloky s odsazením.
 *
 * @param s Stav scanneru.
 * @return bool true, pokud úroveň odsazení vznikla ve stejné úrovni závorek.
 */
static bool nested_layout(Scanner *s) {
    return s->level && s->layout_parens[s->level] == s->parens;
}

/**
 * @brief Zpracuje konec řádku a vydá případný token NEWLINE.
 *
 * Token NEWLINE se vydá jen tehdy, není-li řádek uvnitř závorek, pokud
 * uvnitř závorek nezačíná vnořený blok. V rozšířeném režimu za šipkou =>,
 * klíčovými slovy then, else, do nebo match začíná blok, který čeká na odsazení.
 *
 * @param s Stav scanneru.
 */
static void newline(Scanner *s) {
    bool starter = false;
    // Rozpoznání začátku bloku uvnitř závorek v rozšířeném režimu
    if (s->ctx->extensions && s->parens && s->out->count) {
        TokenKind k = s->out->data[s->out->count - 1].kind;
        starter = k == T_FAT_ARROW || k == T_THEN || k == T_ELSE || k == T_DO || k == T_MATCH;
    }
    // Vydání NEWLINE, pokud řádek je aktivní a není uvnitř obyčejných závorek
    if (s->active && (!s->parens || nested_layout(s) || starter)) {
        emit(s, T_NEWLINE, "", 0, s->line, s->col);
        s->active = false;
        // Blok začne čekat na odsazené tělo
        if (starter) {
            s->pending_block = true;
            s->pending_indent = s->physical_indent;
        }
    }
    // Přeskočení znaku nového řádku
    advance(s);
    s->comment_tail = false;
}

/**
 * @brief Zpracuje začátek logického řádku a porovná odsazení.
 *
 * Při větším odsazení vydá INDENT, při menším DEDENT, dokud se odsazení
 * neshoduje s některou úrovní. Pokud neodpovídá žádné úrovni, je to chyba.
 *
 * @param s Stav scanneru.
 * @return bool true, pokud je token možné zpracovat, jinak false.
 */
static bool start_token(Scanner *s) {
    // Uvnitř obyčejných závorek se odsazení neřeší, jen kontroluje posun
    if (s->parens && !s->pending_block && !nested_layout(s)) {
        // Pokračovací řádek v závorkách musí být odsazen víc než jeho logický řádek
        if (s->lf_before && s->physical_indent <= s->logical_indent &&
            !(s->ctx->extensions && (at(s, 0) == ')' || at(s, 0) == ']'))) {
            fail(s->ctx, 2, s->line, s->col,
                 "parenthesized continuation must be indented beyond its "
                 "logical "
                 "line");
            return false;
        }
        return true;
    }
    // Řádek už je aktivní, odsazení se nemění
    if (s->active)
        return true;
    size_t indent = s->physical_indent;
    // Po blokovém začátku musí přijít větší odsazení
    if (s->pending_block && indent <= s->pending_indent) {
        fail(s->ctx, 2, s->line, s->col, "expected an indented body");
        return false;
    }
    s->pending_block = false;
    // Větší odsazení: nová úroveň a token INDENT
    if (indent > s->indents[s->level]) {
        s->indents[++s->level] = indent;
        s->layout_parens[s->level] = s->parens;
        emit(s, T_INDENT, "", 0, s->line, s->col);
    } else {
        // Menší odsazení: odebíráme úrovně a vydáváme DEDENT
        while (indent < s->indents[s->level]) {
            --s->level;
            emit(s, T_DEDENT, "", 0, s->line, s->col);
        }
        // Odsazení musí přesně odpovídat některé uložené úrovni
        if (indent != s->indents[s->level]) {
            fail(s->ctx, 2, s->line, s->col, "dedent does not match an enclosing block");
            return false;
        }
    }
    s->logical_indent = indent;
    s->active = true;
    return !s->ctx->error;
}

/**
 * @brief Rozpozná, zda je identifikátor klíčové slovo.
 *
 * V rozšířeném režimu se nejdřív prohledají rozšiřující klíčová slova.
 * Potom se hledají základní klíčová slova a vestavěné typy. Pokud žádné
 * neodpovídá, vrací se T_ID.
 *
 * @param s Ukazatel na text identifikátoru.
 * @param n Délka identifikátoru.
 * @param extensions Příznak rozšířeného režimu.
 * @return TokenKind Druh klíčového slova, nebo T_ID pro běžný identifikátor.
 */
static TokenKind keyword(const char *s, size_t n, bool extensions) {
    // Klíčová slova platná jen v rozšířeném režimu
    if (extensions) {
        static const struct {
            const char *name;
            TokenKind kind;
        } extra[] = {{"Boolean", T_TYPE_BOOL},   {"true", T_TRUE},
                     {"false", T_FALSE},         {"for", T_FOR},
                     {"case", T_CASE},           {"class", T_CLASS},
                     {"type", T_TYPE},           {"match", T_MATCH},
                     {"extension", T_EXTENSION}, {"List", T_LIST},
                     {"_", T_WILDCARD}};
        // Porovnání délky a obsahu se jménem klíčového slova
        for (size_t i = 0; i < sizeof extra / sizeof *extra; ++i)
            if (strlen(extra[i].name) == n && !memcmp(extra[i].name, s, n))
                return extra[i].kind;
    }
    // Klíčová slova základního jazyka, v rozšířeném režimu vyhrazená slova
    static const struct {
        const char *name;
        TokenKind kind;
    } words[] = {
        {"def", T_DEF},       {"do", T_DO},          {"Double", T_TYPE_DOUBLE},
        {"else", T_ELSE},     {"if", T_IF},          {"import", T_IMPORT},
        {"Int", T_TYPE_INT},  {"return", T_RETURN},  {"String", T_TYPE_STRING},
        {"then", T_THEN},     {"Unit", T_TYPE_UNIT}, {"val", T_VAL},
        {"var", T_VAR},       {"while", T_WHILE},    {"Boolean", T_RESERVED},
        {"case", T_RESERVED}, {"class", T_RESERVED}, {"extension", T_RESERVED},
        {"for", T_RESERVED},  {"List", T_RESERVED},  {"match", T_RESERVED},
        {"type", T_RESERVED}};
    for (size_t i = 0; i < sizeof words / sizeof *words; ++i)
        if (strlen(words[i].name) == n && !memcmp(words[i].name, s, n))
            return words[i].kind;
    // Nenalezeno, jde o běžný identifikátor
    return T_ID;
}

/**
 * @brief Načte posloupnost číslic, případně s podtržítky jako oddělovači.
 *
 * Podtržítko musí být vždy mezi dvěma číslicemi.
 *
 * @param s Stav scanneru.
 * @return bool true, pokud byla načtena alespoň jedna platná číslice.
 */
static bool digits(Scanner *s) {
    // Musí začínat číslicí
    if (!digit(at(s, 0))) {
        lex_error(s, "expected a digit");
        return false;
    }
    do {
        advance(s);
        // Podtržítko je povoleno jen mezi číslicemi
        if (at(s, 0) == '_') {
            advance(s);
            if (!digit(at(s, 0))) {
                lex_error(s, "underscore must separate digits");
                return false;
            }
        }
    } while (digit(at(s, 0)));
    return true;
}

/**
 * @brief Načte číselný literál a vydá token INT nebo DOUBLE.
 *
 * Podporuje desetinnou část, exponent a příponu D. Celé číslo nesmí začínat
 * nulou, pokud má další nenulové číslice.
 *
 * @param s Stav scanneru.
 */
static void number(Scanner *s) {
    size_t begin = s->pos, line = s->line, col = s->col;
    bool floating = false;
    // Začátek celou částí, pokud nezačíná tečkou
    if (at(s, 0) != '.' && !digits(s))
        return;
    // Desetinná část, v rozšířeném režimu jen pokud za tečkou následuje číslice
    if (at(s, 0) == '.' && (!s->ctx->extensions || digit(at(s, 1)))) {
        floating = true;
        advance(s);
        if (!digits(s))
            return;
    }
    // Exponent s volitelným znaménkem
    if (at(s, 0) == 'e' || at(s, 0) == 'E') {
        floating = true;
        advance(s);
        if (at(s, 0) == '+' || at(s, 0) == '-')
            advance(s);
        if (!digits(s))
            return;
    }
    // Volitelná přípona D u desetinných čísel
    if (floating && (at(s, 0) == 'd' || at(s, 0) == 'D'))
        advance(s);
    /* Identifiers may follow a numeric token without whitespace. For example,
     * val 1name is rejected by the parser as an invalid declaration name (2),
     * rather than becoming an unrelated numeric-suffix error (1). Malformed
     * fractions, exponents and digit separators are still lexical errors. */
    // Celé číslo začínající nulou nesmí obsahovat nenulové číslice
    if (!floating && s->s[begin] == '0') {
        for (size_t i = begin + 1; i < s->pos; ++i)
            if (s->s[i] >= '1' && s->s[i] <= '9') {
                lex_error(s, "nonzero integer literal cannot begin with zero");
                return;
            }
    }
    // Vydání tokenu s typem podle toho, zda jde o desetinné číslo
    emit(s, floating ? T_DOUBLE : T_INT, s->s + begin, s->pos - begin, line, col);
}

/**
 * @brief Načte řetězcový literál a převede jeho escape sekvence.
 *
 * Podporuje běžné řetězce v uvozovkách i trojité uvozovky. Ve výsledném
 * tokenu jsou escape sekvence \\, \", \n, \r a \t již nahrazeny skutečnými znaky.
 *
 * @param s Stav scanneru.
 */
static void string_literal(Scanner *s) {
    size_t line = s->line, col = s->col;
    bool initial_lf = s->lf_before;
    // Detekce trojitých uvozovek
    bool triple = at(s, 1) == '"' && at(s, 2) == '"';
    advance(s);
    if (triple) {
        advance(s);
        advance(s);
    }
    size_t begin = s->pos, end = begin;
    // Čtení obsahu řetězce až do ukončující sekvence
    while (true) {
        int c = at(s, 0);
        // Neukončený řetězec na konci vstupu
        if (c < 0) {
            lex_error(s, "unterminated string");
            return;
        }
        // Povolen je jen ASCII znak bez nulového bajtu
        if (c > 127 || c == 0) {
            lex_error(s, "invalid source byte in string");
            return;
        }
        // Nalezení ukončující uvozovky (u trojitých tři za sebou)
        if (c == '"' && (!triple || (at(s, 1) == '"' && at(s, 2) == '"'))) {
            end = s->pos;
            advance(s);
            if (triple) {
                advance(s);
                advance(s);
            }
            s->bol = false;
            break;
        }
        // Obyčejný řetězec nesmí obsahovat konec řádku
        if (!triple && (c == '\n' || c == '\r')) {
            lex_error(s, "newline in normal string");
            return;
        }
        // Kontrola povolených escape sekvencí v obyčejném řetězci
        if (!triple && c == '\\') {
            advance(s);
            c = at(s, 0);
            if (c != '\\' && c != '"' && c != 'n' && c != 'r' && c != 't') {
                lex_error(s, "unsupported escape sequence");
                return;
            }
        }
        advance(s);
    }

    // Token řetězce nemění příznak konce řádku
    s->lf_before = initial_lf;
    Token *t = emit(s, T_STRING, s->s + begin, end - begin, line, col);
    if (!t || triple)
        return;
    // Dekódování escape sekvencí přímo v textu tokenu
    size_t w = 0;
    for (size_t r = 0; r < t->length; ++r) {
        int c = (unsigned char)t->text[r];
        if (c == '\\') {
            c = (unsigned char)t->text[++r];
            if (c == 'n')
                c = '\n';
            else if (c == 'r')
                c = '\r';
            else if (c == 't')
                c = '\t';
        }
        t->text[w++] = (char)c;
    }
    // Ukončení řetězce nulou a aktualizace délky
    t->text[w] = '\0';
    t->length = w;
}

/**
 * @brief Přeskočí blokový komentář, který může být vnořený.
 *
 * Pokud komentář zasahuje přes více řádků, nastaví se příznak comment_tail,
 * aby následující token na stejném řádku vyvolal chybu.
 *
 * @param s Stav scanneru.
 */
static void block_comment(Scanner *s) {
    size_t depth = 1;
    bool multiline = false;
    // Přeskočení úvodní sekvence
    advance(s);
    advance(s);
    // Počítání vnoření komentářů do chvíle, kdy se úroveň vrátí na nulu
    while (depth && !s->ctx->error) {
        // Komentář nebyl ukončen do konce vstupu
        if (at(s, 0) < 0) {
            lex_error(s, "unterminated block comment");
            return;
        }
        // Nepovolený znak v komentáři
        if (at(s, 0) > 127 || at(s, 0) == 0) {
            lex_error(s, "invalid source byte in comment");
            return;
        }
        // Otevření vnořeného komentáře
        if (at(s, 0) == '/' && at(s, 1) == '*') {
            ++depth;
            advance(s);
            advance(s);
        // Uzavření komentáře
        } else if (at(s, 0) == '*' && at(s, 1) == '/') {
            --depth;
            advance(s);
            advance(s);
        // Konec řádku uvnitř komentáře
        } else if (at(s, 0) == '\n') {
            multiline = true;
            newline(s);
        } else
            advance(s);
    }
    // Komentář přes více řádků zanechá příznak pro kontrolu tokenu za ním
    if (multiline)
        s->comment_tail = true;
}

/**
 * @brief Předběžná deklarace funkce pro zpracování uvozovek v interpolaci.
 *
 * @param s Stav scanneru.
 * @param interpolated true, pokud řetězec obsahuje interpolaci.
 * @param depth Aktuální hloubka vnoření.
 * @return bool true, pokud byl řetězec správně načten.
 */
static bool interpolation_quote(Scanner *s, bool interpolated, unsigned depth);

/**
 * @brief Přeskočí výraz uvnitř složených závorek v interpolovaném řetězci.
 *
 * Správně přeskakuje vnořené závorky, řetězce, řádkové a blokové komentáře.
 *
 * @param s Stav scanneru.
 * @param depth Aktuální hloubka vnoření, nejvýše 128.
 * @return bool true, pokud byl výraz správně uzavřen.
 */
static bool interpolation_brace(Scanner *s, unsigned depth) {
    // Ochrana proti příliš hlubokému vnoření
    if (depth > 128) {
        lex_error(s, "interpolation nesting limit");
        return false;
    }
    advance(s); /* { */
    while (at(s, 0) >= 0 && !s->ctx->error) {
        int c = at(s, 0);
        // Uzavření výrazu
        if (c == '}') {
            advance(s);
            return true;
        }
        // Vnořená složená závorka
        if (c == '{') {
            if (!interpolation_brace(s, depth + 1))
                return false;
        // Vnořený řetězec, případně interpolovaný řetězec s předponou s
        } else if (c == '"' || (c == 's' && at(s, 1) == '"')) {
            bool nested = c == 's';
            if (nested)
                advance(s);
            if (!interpolation_quote(s, nested, depth + 1))
                return false;
        // Řádkový komentář až do konce řádku
        } else if (c == '/' && at(s, 1) == '/') {
            while (at(s, 0) >= 0 && at(s, 0) != '\n')
                advance(s);
        // Blokový komentář s vnořením
        } else if (c == '/' && at(s, 1) == '*') {
            size_t comments = 1;
            advance(s);
            advance(s);
            while (comments && at(s, 0) >= 0) {
                if (at(s, 0) == '/' && at(s, 1) == '*') {
                    ++comments;
                    advance(s);
                    advance(s);
                } else if (at(s, 0) == '*' && at(s, 1) == '/') {
                    --comments;
                    advance(s);
                    advance(s);
                } else
                    advance(s);
            }
            if (comments) {
                lex_error(s, "unterminated interpolation comment");
                return false;
            }
        // Ostatní znaky výrazu, kontrola povoleného rozsahu
        } else {
            if (c == 0 || c > 127) {
                lex_error(s, "invalid interpolation byte");
                return false;
            }
            advance(s);
        }
    }
    lex_error(s, "unterminated interpolation expression");
    return false;
}

/**
 * @brief Načte obsah řetězce včetně interpolovaných částí.
 *
 * U interpolovaného řetězce se $identifikátor, ${výraz} a $$ zpracují zvlášť.
 * Obyčejné escape sekvence jsou povoleny stejně jako u běžných řetězců.
 *
 * @param s Stav scanneru.
 * @param interpolated true, pokud jde o interpolovaný řetězec s předponou s.
 * @param depth Aktuální hloubka vnoření.
 * @return bool true, pokud byl řetězec správně ukončen.
 */
static bool interpolation_quote(Scanner *s, bool interpolated, unsigned depth) {
    // Ochrana proti příliš hlubokému vnoření
    if (depth > 128) {
        lex_error(s, "interpolation nesting limit");
        return false;
    }
    // Detekce trojitých uvozovek
    bool triple = at(s, 1) == '"' && at(s, 2) == '"';
    advance(s);
    if (triple) {
        advance(s);
        advance(s);
    }
    while (at(s, 0) >= 0 && !s->ctx->error) {
        int c = at(s, 0);
        // Ukončující uvozovka
        if (c == '"' && (!triple || (at(s, 1) == '"' && at(s, 2) == '"'))) {
            advance(s);
            if (triple) {
                advance(s);
                advance(s);
            }
            return true;
        }
        // Nepovolený znak nebo konec řádku v obyčejném řetězci
        if (c == 0 || c > 127 || (!triple && (c == '\n' || c == '\r'))) {
            lex_error(s, "invalid character in interpolated string");
            return false;
        }
        // Escape sekvence v obyčejném řetězci
        if (!triple && c == '\\') {
            advance(s);
            c = at(s, 0);
            if (c != '\\' && c != '"' && c != 'n' && c != 'r' && c != 't') {
                lex_error(s, "unsupported escape sequence");
                return false;
            }
            advance(s);
        // Interpolace začínající znakem dolar
        } else if (interpolated && c == '$') {
            advance(s);
            // Dvojitý dolar znamená jeden dolar v textu
            if (at(s, 0) == '$')
                advance(s);
            // ${ výraz } s vnořenou kontrolou
            else if (at(s, 0) == '{') {
                if (!interpolation_brace(s, depth + 1))
                    return false;
            // $identifikátor
            } else if (letter(at(s, 0))) {
                do {
                    advance(s);
                } while (letter(at(s, 0)) || digit(at(s, 0)));
            } else {
                lex_error(s, "expected identifier, { or $ after $");
                return false;
            }
        } else
            advance(s);
    }
    lex_error(s, "unterminated interpolated string");
    return false;
}

/**
 * @brief Zjistí, kde končí výraz uvnitř interpolace řetězce.
 *
 * Vytvoří dočasný scanner a přeskočí celý výraz uzavřený ve složených závorkách.
 *
 * @param ctx Kontext překladu.
 * @param source Zdrojový text.
 * @param length Délka zdrojového textu.
 * @param line Řádek začátku výrazu.
 * @param column Sloupec začátku výrazu.
 * @return size_t Pozice za uzavírací závorkou, nebo 0 při chybě.
 */
size_t interpolation_expression_end(Context *ctx, const char *source, size_t length, size_t line, size_t column) {
    // Dočasný scanner pouze pro přeskočení výrazu
    Scanner s = {0};
    s.ctx = ctx;
    s.s = source;
    s.n = length;
    s.line = line;
    s.col = column;
    return interpolation_brace(&s, 0) ? s.pos : 0;
}

/**
 * @brief Načte interpolovaný řetězcový literál s předponou s a vydá token INTERPOLATED.
 *
 * @param s Stav scanneru.
 */
static void interpolated_literal(Scanner *s) {
    size_t begin = s->pos, line = s->line, column = s->col;
    bool lf = s->lf_before;
    advance(s); /* s */
    // Načtení celého řetězce včetně interpolací
    if (!interpolation_quote(s, true, 0))
        return;
    s->bol = false;
    s->lf_before = lf;
    emit(s, T_INTERPOLATED, s->s + begin, s->pos - begin, line, column);
}

/**
 * @brief Hlavní smyčka lexikální analýzy.
 *
 * Zpracovává vstup znak po znaku. Na začátku řádku počítá odsazení a volá
 * start_token. Rozpozná identifikátory, klíčová slova, čísla, řetězce,
 * komentáře a operátory. Na konci vydá případné dedenty, NEWLINE a EOF.
 *
 * @param ctx Kontext překladu.
 * @param source Zdrojový text.
 * @param length Délka zdrojového textu.
 * @param out Výstupní pole tokenů.
 * @param fragment true, pokud jde o fragment z interpolace.
 * @param line Počáteční řádek.
 * @param column Počáteční sloupec.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
static bool scan_internal(Context *ctx, const char *source, size_t length, Tokens *out, bool fragment, size_t line, size_t column) {
    // Ochrana proti přetečení při alokaci pomocných polí
    if (length > SIZE_MAX / sizeof(size_t) - 1) {
        fail(ctx, 99, 0, 0, "source too large");
        return false;
    }
    // Inicializace stavu scanneru
    Scanner s = {0};
    s.ctx = ctx;
    s.s = source;
    s.n = length;
    s.line = line;
    s.col = column;
    s.fragment = fragment;
    // Fragment začíná uvnitř složených závorek, proto má jednu otevřenou závorku
    if (fragment) {
        s.parens = 1;
        s.active = true;
    }
    s.bol = true;
    s.out = out;
    // Pomocná pole pro odsazení, vrstvy závorek a závorky, dimenzovaná podle délky vstupu
    s.indents = mem_alloc(ctx, (length + 1) * sizeof *s.indents);
    s.layout_parens = mem_alloc(ctx, (length + 1) * sizeof *s.layout_parens);
    s.delimiters = mem_alloc(ctx, length + 1);
    if (!s.indents || !s.delimiters || !s.layout_parens)
        return false;
    // Fragment má na dně zásobníku závorku {
    if (fragment)
        s.delimiters[0] = '{';
    while (s.pos < s.n && !ctx->error) {
        // Zpracování odsazení na začátku řádku
        if (s.bol) {
            s.physical_indent = 0;
            bool tab = false;
            // Mezery se počítají, tabulátor se jen zaznamená
            while (at(&s, 0) == ' ' || at(&s, 0) == '\t' || at(&s, 0) == '\r') {
                if (at(&s, 0) == ' ')
                    ++s.physical_indent;
                if (at(&s, 0) == '\t')
                    tab = true;
                advance(&s);
            }
            // Tabulátor v odsazení je chyba, pokud na řádku není jen komentář nebo konec
            if (tab && at(&s, 0) != '\n' && at(&s, 0) >= 0) {
                lex_error(&s, "tab in indentation");
                break;
            }
            s.bol = false;
        }
        if (s.pos == s.n)
            break;
        int c = at(&s, 0);
        // Konec řádku
        if (c == '\n') {
            newline(&s);
            continue;
        }
        // Bílé znaky mimo odsazení se přeskakují
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            advance(&s);
            continue;
        }
        // Token těsně za víceřádkovým komentářem na stejném řádku je chyba
        if (s.comment_tail) {
            fail(ctx, 2, s.line, s.col, "token after a multiline block comment");
            break;
        }
        // Řádkový komentář až do konce řádku
        if (c == '/' && at(&s, 1) == '/') {
            while (at(&s, 0) >= 0 && at(&s, 0) != '\n') {
                if (at(&s, 0) > 127 || at(&s, 0) == 0) {
                    lex_error(&s, "invalid source byte in comment");
                    break;
                }
                advance(&s);
            }
            continue;
        }
        // Blokový komentář
        if (c == '/' && at(&s, 1) == '*') {
            block_comment(&s);
            continue;
        }
        // Před každým skutečným tokenem se zpracuje odsazení
        if (!start_token(&s))
            break;
        size_t begin = s.pos, line = s.line, col = s.col;
        // Interpolovaný řetězec s předponou s (pouze rozšířený režim)
        if (ctx->extensions && c == 's' && at(&s, 1) == '"') {
            interpolated_literal(&s);
            continue;
        }
        // Identifikátor nebo klíčové slovo
        if (letter(c)) {
            do {
                advance(&s);
            } while (letter(at(&s, 0)) || digit(at(&s, 0)));
            size_t n = s.pos - begin;
            /* A lone underscore is a recognized reserved symbol, not an
             * identifier. This lets import ifj26._ fail in the grammar (2). */
            // Samotné podtržítko je v základním režimu vyhrazené slovo
            TokenKind id_kind = n == 1 && c == '_' && !ctx->extensions ? T_RESERVED : keyword(source + begin, n, ctx->extensions);
            emit(&s, id_kind, source + begin, n, line, col);
            continue;
        }
        // Číselný literál, včetně začátku tečkou za číslicí
        if (digit(c) || (c == '.' && digit(at(&s, 1)))) {
            number(&s);
            continue;
        }
        // Řetězcový literál
        if (c == '"') {
            string_literal(&s);
            continue;
        }
        TokenKind kind = T_EOF;
        size_t width = 1;
        /* The delimiter belongs to the surrounding argument list, so first
         * finish any indented lambda/match/control body inside that list. */
        // Oddělovač ukončí všechny bloky vnořené uvnitř argumentů
        if (ctx->extensions && s.parens && (c == ',' || c == ')' || c == ']') &&
            nested_layout(&s)) {
            if (s.active)
                emit(&s, T_NEWLINE, "", 0, line, col);
            // Vydání DEDENT pro všechny úrovně uzavřené tímto oddělovačem
            while (s.level && s.layout_parens[s.level] >= s.parens) {
                --s.level;
                emit(&s, T_DEDENT, "", 0, line, col);
            }
            s.logical_indent = s.indents[s.level];
            s.active = true;
        }
        // Rozpoznání operátorů, oddělovačů a speciálních znaků
        switch (c) {
        // Anotace @main
        case '@':
            if (length - s.pos >= 5 && !memcmp(source + s.pos, "@main", 5) &&
                !letter(at(&s, 5)) && !digit(at(&s, 5))) {
                kind = T_MAIN;
                width = 5;
            } else
                lex_error(&s, "only the contiguous annotation @main is supported");
            break;
        // Levá kulatá závorka se ukládá na zásobník závorek
        case '(':
            kind = T_LPAREN;
            s.delimiters[s.parens++] = '(';
            break;
        // Pravá kulatá závorka musí odpovídat poslední otevřené kulaté
        case ')':
            kind = T_RPAREN;
            if (!s.parens || s.delimiters[s.parens - 1] != '(')
                fail(ctx, 2, line, col, "unmatched closing parenthesis");
            else
                --s.parens;
            break;
        // Hranatá závorka je povolena jen v rozšířeném režimu
        case '[':
            if (!ctx->extensions) {
                lex_error(&s, "unsupported character [");
                break;
            }
            kind = T_LBRACKET;
            s.delimiters[s.parens++] = '[';
            break;
        // Pravá hranatá závorka musí odpovídat poslední otevřené hranaté
        case ']':
            if (!ctx->extensions) {
                lex_error(&s, "unsupported character ]");
                break;
            }
            kind = T_RBRACKET;
            if (!s.parens || s.delimiters[s.parens - 1] != '[')
                fail(ctx, 2, line, col, "unmatched closing bracket");
            else
                --s.parens;
            break;
        // Logické and, jen v rozšířeném režimu a jako &&
        case '&':
            if (ctx->extensions && at(&s, 1) == '&') {
                kind = T_AND;
                width = 2;
            } else
                lex_error(&s, "unsupported operator &");
            break;
        // Svislítko nebo logické or
        case '|':
            if (!ctx->extensions) {
                lex_error(&s, "unsupported operator |");
                break;
            }
            kind = T_PIPE;
            if (at(&s, 1) == '|') {
                kind = T_OR;
                width = 2;
            }
            break;
        case ',':
            kind = T_COMMA;
            break;
        case ':':
            kind = T_COLON;
            break;
        case ';':
            kind = T_SEMI;
            break;
        case '.':
            kind = T_DOT;
            break;
        // Plus nebo spojení ++ v rozšířeném režimu
        case '+':
            kind = T_PLUS;
            if (ctx->extensions && at(&s, 1) == '+') {
                kind = T_CONCAT;
                width = 2;
            }
            break;
        case '-':
            kind = T_MINUS;
            break;
        case '*':
            kind = T_STAR;
            break;
        case '/':
            kind = T_SLASH;
            break;
        // Přiřazení, rovnost, nebo tlustá šipka v rozšířeném režimu
        case '=':
            kind = T_ASSIGN;
            if (ctx->extensions && at(&s, 1) == '>') {
                kind = T_FAT_ARROW;
                width = 2;
            } else if (at(&s, 1) == '=') {
                kind = T_EQ;
                width = 2;
            }
            break;
        // Nerovnost nebo negace v rozšířeném režimu
        case '!':
            if (at(&s, 1) == '=') {
                kind = T_NE;
                width = 2;
            } else if (ctx->extensions)
                kind = T_NOT;
            else
                lex_error(&s, "unsupported operator !");
            break;
        // Menší než, menší nebo rovno, nebo šipka <- v rozšířeném režimu
        case '<':
            kind = T_LT;
            if (ctx->extensions && at(&s, 1) == '-') {
                kind = T_ARROW;
                width = 2;
            } else if (at(&s, 1) == '=') {
                kind = T_LE;
                width = 2;
            }
            break;
        // Větší než nebo větší nebo rovno
        case '>':
            kind = T_GT;
            if (at(&s, 1) == '=') {
                kind = T_GE;
                width = 2;
            }
            break;
        // Neznámý znak
        default:
            lex_error(&s, "unknown source character");
            break;
        }
        // Posun o šířku operátoru a vydání tokenu
        for (size_t i = 0; i < width; ++i)
            advance(&s);
        emit(&s, kind, source + begin, width, line, col);
    }
    // Kontrola, zda jsou všechny závorky uzavřené
    if (!ctx->error && s.parens != (fragment ? 1u : 0u))
        fail(ctx, 2, s.line, s.col, "unclosed parenthesis");
    // Na konci vstupu se uzavřou aktivní řádek, odsazení a vydá se EOF
    if (!ctx->error) {
        if (s.active)
            emit(&s, T_NEWLINE, "", 0, s.line, s.col);
        while (s.level) {
            --s.level;
            emit(&s, T_DEDENT, "", 0, s.line, s.col);
        }
        emit(&s, T_EOF, "", 0, s.line, s.col);
    }
    return !ctx->error;
}

/**
 * @brief Lexikální analýza celého zdrojového kódu.
 *
 * @param ctx Kontext překladu.
 * @param source Zdrojový text.
 * @param length Délka zdrojového textu.
 * @param out Výstupní pole tokenů.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
bool scan(Context *ctx, const char *source, size_t length, Tokens *out) {
    return scan_internal(ctx, source, length, out, false, 1, 1);
}

/**
 * @brief Lexikální analýza fragmentu zdrojového kódu s pevnou pozicí.
 *
 * @param ctx Kontext překladu.
 * @param source Text fragmentu.
 * @param length Délka fragmentu.
 * @param line Řádek začátku fragmentu.
 * @param column Sloupec začátku fragmentu.
 * @param out Výstupní pole tokenů.
 * @return bool true, pokud analýza proběhla bez chyby.
 */
bool scan_fragment(Context *ctx, const char *source, size_t length, size_t line, size_t column, Tokens *out) {
    return scan_internal(ctx, source, length, out, true, line, column);
}

/**
 * @brief Uvolní pole tokenů a vynuluje jeho strukturu.
 *
 * Texty tokenů jsou uvolněny samostatně přes kontext, zde se uvolňuje jen pole.
 *
 * @param tokens Pole tokenů k uvolnění.
 */
void tokens_destroy(Tokens *tokens) {
    free(tokens->data);
    *tokens = (Tokens){0};
}

/**
 * @brief Vrátí textový název druhu tokenu pro chybová hlášení a výpis.
 *
 * @param kind Druh tokenu.
 * @return const char* Název tokenu z pevné tabulky.
 */
const char *token_name(TokenKind kind) {
    // Názvy musí být ve stejném pořadí jako výčet TokenKind
    static const char *const names[] = {
        "EOF",    "NEWLINE",     "INDENT", "DEDENT", "ID",        "INT",
        "DOUBLE", "STRING",      "def",    "do",     "Double",    "else",
        "if",     "import",      "Int",    "return", "String",    "then",
        "Unit",   "val",         "var",    "while",  "RESERVED",  "@main",
        "(",      ")",           ",",      ":",      ";",         ".",
        "=",      "+",           "-",      "*",      "/",         "<",
        "<=",     ">",           ">=",     "==",     "!=",        "Boolean",
        "true",   "false",       "!",      "&&",     "||",        "for",
        "<-",     "=>",          "[",      "]",      "|",         "++",
        "case",   "class",       "type",   "match",  "extension", "List",
        "_",      "INTERPOLATED"};
    return names[kind];
}

/**
 * @brief Vypíše všechny tokeny na zadaný výstup.
 *
 * Každý řádek obsahuje pozici, název tokenu a jeho text. Speciální znaky
 * v textu se vypisují jako escape sekvence.
 *
 * @param tokens Pole tokenů.
 * @param out Výstupní proud.
 */
void tokens_print(const Tokens *tokens, FILE *out) {
    for (size_t i = 0; i < tokens->count; ++i) {
        const Token *t = &tokens->data[i];
        fprintf(out, "%zu:%zu %s \"", t->line, t->column, token_name(t->kind));
        // Výpis textu s escapováním zpětného lomítka, uvozovek a řídicích znaků
        for (size_t j = 0; j < t->length; ++j) {
            unsigned char c = (unsigned char)t->text[j];
            if (c == '\\' || c == '"')
                fprintf(out, "\\%c", c);
            else if (c < 32 || c == 127)
                fprintf(out, "\\x%02x", c);
            else
                fputc(c, out);
        }
        fputs("\"\n", out);
    }
}
