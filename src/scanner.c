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
    bool bol, active, lf_before, comment_tail;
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

static void newline(Scanner *s) {
    if (!s->parens && s->active) {
        emit(s, T_NEWLINE, "", 0, s->line, s->col);
        s->active = false;
    }
    advance(s);
    s->comment_tail = false;
}

static bool start_token(Scanner *s) {
    if (s->parens) {
        if (s->lf_before && s->physical_indent <= s->logical_indent) {
            fail(s->ctx, 2, s->line, s->col,
                "parenthesized continuation must be indented beyond its logical "
                "line");
            return false;
        }
        return true;
    }
    if (s->active)
        return true;
    size_t indent = s->physical_indent;
    if (indent > s->indents[s->level]) {
        s->indents[++s->level] = indent;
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

static TokenKind keyword(const char *s, size_t n) {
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
    if (at(s, 0) == '.') {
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
    if (letter(at(s, 0))) {
        lex_error(s, "invalid numeric suffix");
        return;
    }
    if (!floating && s->s[begin] == '0') {
        for (size_t i = begin + 1; i < s->pos; ++i)
            if (s->s[i] >= '1' && s->s[i] <= '9') {
                lex_error(s, "nonzero integer literal cannot begin with zero");
                return;
            }
    }
    emit(s, floating ? T_DOUBLE : T_INT, s->s + begin, s->pos - begin, line, col);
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

bool scan(Context *ctx, const char *source, size_t length, Tokens *out) {
    if (length > SIZE_MAX / sizeof(size_t) - 1) {
        fail(ctx, 99, 0, 0, "source too large");
        return false;
    }
    Scanner s = {0};
    s.ctx = ctx;
    s.s = source;
    s.n = length;
    s.line = s.col = 1;
    s.bol = true;
    s.out = out;
    s.indents = mem_alloc(ctx, (length + 1) * sizeof *s.indents);
    if (!s.indents)
        return false;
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
            fail(ctx, 2, s.line, s.col, "token after a multiline block comment");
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
        if (letter(c)) {
            do {
                advance(&s);
            } while (letter(at(&s, 0)) || digit(at(&s, 0)));
            size_t n = s.pos - begin;
            if (n == 1 && c == '_') {
                lex_error(&s, "standalone underscore");
                break;
            }
            emit(&s, keyword(source + begin, n), source + begin, n, line, col);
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
        switch (c) {
            case '@':
                if (length - s.pos >= 5 && !memcmp(source + s.pos, "@main", 5) &&
                    !letter(at(&s, 5)) && !digit(at(&s, 5))) {
                    kind = T_MAIN;
                    width = 5;
                } else
                    lex_error(&s, "only the contiguous annotation @main is supported");
                break;
            case '(':
                kind = T_LPAREN;
                ++s.parens;
                break;
            case ')':
                kind = T_RPAREN;
                if (!s.parens)
                    fail(ctx, 2, line, col, "unmatched closing parenthesis");
                else
                    --s.parens;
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
                if (at(&s, 1) == '=') {
                    kind = T_EQ;
                    width = 2;
                }
                break;
            case '!':
                if (at(&s, 1) == '=') {
                    kind = T_NE;
                    width = 2;
                } else
                    lex_error(&s, "unsupported operator !");
                break;
            case '<':
                kind = T_LT;
                if (at(&s, 1) == '=') {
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
    if (!ctx->error && s.parens)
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

void tokens_destroy(Tokens *tokens) {
    free(tokens->data);
    *tokens = (Tokens){0};
}

const char *token_name(TokenKind kind) {
    static const char *const names[] = {
        "EOF",    "NEWLINE",  "INDENT", "DEDENT", "ID",   "INT", "DOUBLE",
        "STRING", "def",      "do",     "Double", "else", "if",  "import",
        "Int",    "return",   "String", "then",   "Unit", "val", "var",
        "while",  "RESERVED", "@main",  "(",      ")",    ",",   ":",
        ";",      ".",        "=",      "+",      "-",    "*",   "/",
        "<",      "<=",       ">",      ">=",     "==",   "!="};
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
