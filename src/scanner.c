// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Context *ctx;
    const char *s;
    size_t n, pos, line, col, physical_indent, logical_indent;
    size_t *indents, level, parens;
    bool bol, active, lf_before, comment_tail, fragment;
    char *delimiters;
    size_t *layout_parens;
    bool pending_block;
    size_t pending_indent;
    Tokens *out;
} Scanner;

static bool digit(int c) { return c >= '0' && c <= '9'; }

static bool letter(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int at(Scanner *s, size_t offset) {
    return offset < s->n - s->pos ? (unsigned char)s->s[s->pos + offset] : -1;
}

static int advance(Scanner *s) {
    int c = at(s, 0);
    if (c < 0)
        return c;
    ++s->pos;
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

static void lex_error(Scanner *s, const char *message) {
    fail(s->ctx, 1, s->line, s->col, message);
}

static Token *emit(Scanner *s, TokenKind kind, const char *text, size_t length,
                   size_t line, size_t column) {
    if (s->ctx->error)
        return NULL;
    if (s->out->count == s->out->capacity) {
        size_t cap = s->out->capacity ? s->out->capacity * 2 : 128;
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
    char *copy = mem_string(s->ctx, text, length);
    if (!copy)
        return NULL;
    Token *t = &s->out->data[s->out->count++];
    *t = (Token){kind, copy, length, line, column, s->lf_before};
    if (kind != T_INDENT && kind != T_DEDENT)
        s->lf_before = false;
    return t;
}

static bool nested_layout(Scanner *s) {
    return s->level && s->layout_parens[s->level] == s->parens;
}

static void newline(Scanner *s) {
    bool starter = false;
    if (s->ctx->extensions && s->parens && s->out->count) {
        TokenKind k = s->out->data[s->out->count - 1].kind;
        starter = k == T_FAT_ARROW || k == T_THEN || k == T_ELSE || k == T_DO ||
                  k == T_MATCH;
    }
    if (s->active && (!s->parens || nested_layout(s) || starter)) {
        emit(s, T_NEWLINE, "", 0, s->line, s->col);
        s->active = false;
        if (starter) {
            s->pending_block = true;
            s->pending_indent = s->physical_indent;
        }
    }
    advance(s);
    s->comment_tail = false;
}

static bool start_token(Scanner *s) {
    if (s->parens && !s->pending_block && !nested_layout(s)) {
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
    if (s->active)
        return true;
    size_t indent = s->physical_indent;
    if (s->pending_block && indent <= s->pending_indent) {
        fail(s->ctx, 2, s->line, s->col, "expected an indented body");
        return false;
    }
    s->pending_block = false;
    if (indent > s->indents[s->level]) {
        s->indents[++s->level] = indent;
        s->layout_parens[s->level] = s->parens;
        emit(s, T_INDENT, "", 0, s->line, s->col);
    } else {
        while (indent < s->indents[s->level]) {
            --s->level;
            emit(s, T_DEDENT, "", 0, s->line, s->col);
        }
        if (indent != s->indents[s->level]) {
            fail(s->ctx, 2, s->line, s->col,
                 "dedent does not match an enclosing block");
            return false;
        }
    }
    s->logical_indent = indent;
    s->active = true;
    return !s->ctx->error;
}

static TokenKind keyword(const char *s, size_t n, bool extensions) {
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
        for (size_t i = 0; i < sizeof extra / sizeof *extra; ++i)
            if (strlen(extra[i].name) == n && !memcmp(extra[i].name, s, n))
                return extra[i].kind;
    }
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
    return T_ID;
}

static bool digits(Scanner *s) {
    if (!digit(at(s, 0))) {
        lex_error(s, "expected a digit");
        return false;
    }
    do {
        advance(s);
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

static void number(Scanner *s) {
    size_t begin = s->pos, line = s->line, col = s->col;
    bool floating = false;
    if (at(s, 0) != '.' && !digits(s))
        return;
    if (at(s, 0) == '.' && (!s->ctx->extensions || digit(at(s, 1)))) {
        floating = true;
        advance(s);
        if (!digits(s))
            return;
    }
    if (at(s, 0) == 'e' || at(s, 0) == 'E') {
        floating = true;
        advance(s);
        if (at(s, 0) == '+' || at(s, 0) == '-')
            advance(s);
        if (!digits(s))
            return;
    }
    if (floating && (at(s, 0) == 'd' || at(s, 0) == 'D'))
        advance(s);
    /* Identifiers may follow a numeric token without whitespace. For example,
     * val 1name is rejected by the parser as an invalid declaration name (2),
     * rather than becoming an unrelated numeric-suffix error (1). Malformed
     * fractions, exponents and digit separators are still lexical errors. */
    if (!floating && s->s[begin] == '0') {
        for (size_t i = begin + 1; i < s->pos; ++i)
            if (s->s[i] >= '1' && s->s[i] <= '9') {
                lex_error(s, "nonzero integer literal cannot begin with zero");
                return;
            }
    }
    emit(s, floating ? T_DOUBLE : T_INT, s->s + begin, s->pos - begin, line,
         col);
}

static void string_literal(Scanner *s) {
    size_t line = s->line, col = s->col;
    bool initial_lf = s->lf_before;
    bool triple = at(s, 1) == '"' && at(s, 2) == '"';
    advance(s);
    if (triple) {
        advance(s);
        advance(s);
    }
    size_t begin = s->pos, end = begin;
    while (true) {
        int c = at(s, 0);
        if (c < 0) {
            lex_error(s, "unterminated string");
            return;
        }
        if (c > 127 || c == 0) {
            lex_error(s, "invalid source byte in string");
            return;
        }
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
        if (!triple && (c == '\n' || c == '\r')) {
            lex_error(s, "newline in normal string");
            return;
        }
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

    s->lf_before = initial_lf;
    Token *t = emit(s, T_STRING, s->s + begin, end - begin, line, col);
    if (!t || triple)
        return;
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
    t->text[w] = '\0';
    t->length = w;
}

static void block_comment(Scanner *s) {
    size_t depth = 1;
    bool multiline = false;
    advance(s);
    advance(s);
    while (depth && !s->ctx->error) {
        if (at(s, 0) < 0) {
            lex_error(s, "unterminated block comment");
            return;
        }
        if (at(s, 0) > 127 || at(s, 0) == 0) {
            lex_error(s, "invalid source byte in comment");
            return;
        }
        if (at(s, 0) == '/' && at(s, 1) == '*') {
            ++depth;
            advance(s);
            advance(s);
        } else if (at(s, 0) == '*' && at(s, 1) == '/') {
            --depth;
            advance(s);
            advance(s);
        } else if (at(s, 0) == '\n') {
            multiline = true;
            newline(s);
        } else
            advance(s);
    }
    if (multiline)
        s->comment_tail = true;
}

static bool interpolation_quote(Scanner *s, bool interpolated, unsigned depth);

static bool interpolation_brace(Scanner *s, unsigned depth) {
    if (depth > 128) {
        lex_error(s, "interpolation nesting limit");
        return false;
    }
    advance(s); /* { */
    while (at(s, 0) >= 0 && !s->ctx->error) {
        int c = at(s, 0);
        if (c == '}') {
            advance(s);
            return true;
        }
        if (c == '{') {
            if (!interpolation_brace(s, depth + 1))
                return false;
        } else if (c == '"' || (c == 's' && at(s, 1) == '"')) {
            bool nested = c == 's';
            if (nested)
                advance(s);
            if (!interpolation_quote(s, nested, depth + 1))
                return false;
        } else if (c == '/' && at(s, 1) == '/') {
            while (at(s, 0) >= 0 && at(s, 0) != '\n')
                advance(s);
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

static bool interpolation_quote(Scanner *s, bool interpolated, unsigned depth) {
    if (depth > 128) {
        lex_error(s, "interpolation nesting limit");
        return false;
    }
    bool triple = at(s, 1) == '"' && at(s, 2) == '"';
    advance(s);
    if (triple) {
        advance(s);
        advance(s);
    }
    while (at(s, 0) >= 0 && !s->ctx->error) {
        int c = at(s, 0);
        if (c == '"' && (!triple || (at(s, 1) == '"' && at(s, 2) == '"'))) {
            advance(s);
            if (triple) {
                advance(s);
                advance(s);
            }
            return true;
        }
        if (c == 0 || c > 127 || (!triple && (c == '\n' || c == '\r'))) {
            lex_error(s, "invalid character in interpolated string");
            return false;
        }
        if (!triple && c == '\\') {
            advance(s);
            c = at(s, 0);
            if (c != '\\' && c != '"' && c != 'n' && c != 'r' && c != 't') {
                lex_error(s, "unsupported escape sequence");
                return false;
            }
            advance(s);
        } else if (interpolated && c == '$') {
            advance(s);
            if (at(s, 0) == '$')
                advance(s);
            else if (at(s, 0) == '{') {
                if (!interpolation_brace(s, depth + 1))
                    return false;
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

size_t interpolation_expression_end(Context *ctx, const char *source,
                                    size_t length, size_t line, size_t column) {
    Scanner s = {0};
    s.ctx = ctx;
    s.s = source;
    s.n = length;
    s.line = line;
    s.col = column;
    return interpolation_brace(&s, 0) ? s.pos : 0;
}

static void interpolated_literal(Scanner *s) {
    size_t begin = s->pos, line = s->line, column = s->col;
    bool lf = s->lf_before;
    advance(s); /* s */
    if (!interpolation_quote(s, true, 0))
        return;
    s->bol = false;
    s->lf_before = lf;
    emit(s, T_INTERPOLATED, s->s + begin, s->pos - begin, line, column);
}

static bool scan_internal(Context *ctx, const char *source, size_t length,
                          Tokens *out, bool fragment, size_t line,
                          size_t column) {
    if (length > SIZE_MAX / sizeof(size_t) - 1) {
        fail(ctx, 99, 0, 0, "source too large");
        return false;
    }
    Scanner s = {0};
    s.ctx = ctx;
    s.s = source;
    s.n = length;
    s.line = line;
    s.col = column;
    s.fragment = fragment;
    if (fragment) {
        s.parens = 1;
        s.active = true;
    }
    s.bol = true;
    s.out = out;
    s.indents = mem_alloc(ctx, (length + 1) * sizeof *s.indents);
    s.layout_parens = mem_alloc(ctx, (length + 1) * sizeof *s.layout_parens);
    s.delimiters = mem_alloc(ctx, length + 1);
    if (!s.indents || !s.delimiters || !s.layout_parens)
        return false;
    if (fragment)
        s.delimiters[0] = '{';
    while (s.pos < s.n && !ctx->error) {
        if (s.bol) {
            s.physical_indent = 0;
            bool tab = false;
            while (at(&s, 0) == ' ' || at(&s, 0) == '\t' || at(&s, 0) == '\r') {
                if (at(&s, 0) == ' ')
                    ++s.physical_indent;
                if (at(&s, 0) == '\t')
                    tab = true;
                advance(&s);
            }
            if (tab && at(&s, 0) != '\n' && at(&s, 0) >= 0) {
                lex_error(&s, "tab in indentation");
                break;
            }
            s.bol = false;
        }
        if (s.pos == s.n)
            break;
        int c = at(&s, 0);
        if (c == '\n') {
            newline(&s);
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            advance(&s);
            continue;
        }
        if (s.comment_tail) {
            fail(ctx, 2, s.line, s.col,
                 "token after a multiline block comment");
            break;
        }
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
        if (c == '/' && at(&s, 1) == '*') {
            block_comment(&s);
            continue;
        }
        if (!start_token(&s))
            break;
        size_t begin = s.pos, line = s.line, col = s.col;
        if (ctx->extensions && c == 's' && at(&s, 1) == '"') {
            interpolated_literal(&s);
            continue;
        }
        if (letter(c)) {
            do {
                advance(&s);
            } while (letter(at(&s, 0)) || digit(at(&s, 0)));
            size_t n = s.pos - begin;
            /* A lone underscore is a recognized reserved symbol, not an
             * identifier. This lets import ifj26._ fail in the grammar (2). */
            TokenKind id_kind =
                n == 1 && c == '_' && !ctx->extensions
                    ? T_RESERVED
                    : keyword(source + begin, n, ctx->extensions);
            emit(&s, id_kind, source + begin, n, line, col);
            continue;
        }
        if (digit(c) || (c == '.' && digit(at(&s, 1)))) {
            number(&s);
            continue;
        }
        if (c == '"') {
            string_literal(&s);
            continue;
        }
        TokenKind kind = T_EOF;
        size_t width = 1;
        /* The delimiter belongs to the surrounding argument list, so first
         * finish any indented lambda/match/control body inside that list. */
        if (ctx->extensions && s.parens && (c == ',' || c == ')' || c == ']') &&
            nested_layout(&s)) {
            if (s.active)
                emit(&s, T_NEWLINE, "", 0, line, col);
            while (s.level && s.layout_parens[s.level] >= s.parens) {
                --s.level;
                emit(&s, T_DEDENT, "", 0, line, col);
            }
            s.logical_indent = s.indents[s.level];
            s.active = true;
        }
        switch (c) {
        case '@':
            if (length - s.pos >= 5 && !memcmp(source + s.pos, "@main", 5) &&
                !letter(at(&s, 5)) && !digit(at(&s, 5))) {
                kind = T_MAIN;
                width = 5;
            } else
                lex_error(&s,
                          "only the contiguous annotation @main is supported");
            break;
        case '(':
            kind = T_LPAREN;
            s.delimiters[s.parens++] = '(';
            break;
        case ')':
            kind = T_RPAREN;
            if (!s.parens || s.delimiters[s.parens - 1] != '(')
                fail(ctx, 2, line, col, "unmatched closing parenthesis");
            else
                --s.parens;
            break;
        case '[':
            if (!ctx->extensions) {
                lex_error(&s, "unsupported character [");
                break;
            }
            kind = T_LBRACKET;
            s.delimiters[s.parens++] = '[';
            break;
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
        case '&':
            if (ctx->extensions && at(&s, 1) == '&') {
                kind = T_AND;
                width = 2;
            } else
                lex_error(&s, "unsupported operator &");
            break;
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
        case '!':
            if (at(&s, 1) == '=') {
                kind = T_NE;
                width = 2;
            } else if (ctx->extensions)
                kind = T_NOT;
            else
                lex_error(&s, "unsupported operator !");
            break;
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
        case '>':
            kind = T_GT;
            if (at(&s, 1) == '=') {
                kind = T_GE;
                width = 2;
            }
            break;
        default:
            lex_error(&s, "unknown source character");
            break;
        }
        for (size_t i = 0; i < width; ++i)
            advance(&s);
        emit(&s, kind, source + begin, width, line, col);
    }
    if (!ctx->error && s.parens != (fragment ? 1u : 0u))
        fail(ctx, 2, s.line, s.col, "unclosed parenthesis");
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

bool scan(Context *ctx, const char *source, size_t length, Tokens *out) {
    return scan_internal(ctx, source, length, out, false, 1, 1);
}

bool scan_fragment(Context *ctx, const char *source, size_t length, size_t line,
                   size_t column, Tokens *out) {
    return scan_internal(ctx, source, length, out, true, line, column);
}

void tokens_destroy(Tokens *tokens) {
    free(tokens->data);
    *tokens = (Tokens){0};
}

const char *token_name(TokenKind kind) {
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

void tokens_print(const Tokens *tokens, FILE *out) {
    for (size_t i = 0; i < tokens->count; ++i) {
        const Token *t = &tokens->data[i];
        fprintf(out, "%zu:%zu %s \"", t->line, t->column, token_name(t->kind));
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
