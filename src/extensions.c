// Authors: Damir Zhumagaliyev
// Logins: x264294

#include "utils.h"
#include <string.h>

static Node *expression(Parser *p, int minimum);
static Node *statement(Parser *p);
static Node *body(Parser *p);
static Node *type_syntax(Parser *p);
static Node *conditional(Parser *p, bool required_else);

static Node *error(Parser *p, const char *message) {
    Token *t = peek(p);
    fail(p->ctx, 2, t->line, t->column, message);
    return NULL;
}

static bool enter(Parser *p) {
    if (++p->depth <= 256)
        return true;
    fail(p->ctx, 99, peek(p)->line, peek(p)->column,
         "implementation limit: extension nesting exceeds 256");
    --p->depth;
    return false;
}

static bool word(Token t, const char *s) {
    return t.kind == T_ID && t.length == strlen(s) &&
           !memcmp(t.text, s, t.length);
}

static bool line_end(Parser *p) {
    if (accept(p, T_NEWLINE))
        return true;
    if (p->pos && p->tokens->data[p->pos - 1].kind == T_DEDENT)
        return true;
    return expect(p, T_NEWLINE);
}

static Node *make(Parser *p, NodeKind k, Token t) {
    return node_new(p->ctx, k, t);
}

static Type primitive(TokenKind k) {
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

static bool trailing_close(Parser *p, TokenKind closing) {
    if (peek(p)->kind != closing)
        return false;
    if (!peek(p)->newline_before) {
        error(p, "trailing comma requires a newline before closing delimiter");
        return false;
    }
    take(p);
    return true;
}

static void annotation(Parser *p, Node *n) {
    n->annotation = type_syntax(p);
    if (n->annotation && n->annotation->kind == N_TYPE_NAME)
        n->type = primitive(n->annotation->token.kind);
}

static Node *type_atom(Parser *p) {
    Token t = *peek(p);
    if (accept(p, T_LPAREN)) {
        Node *args = make(p, N_PARAMETERS, t);
        if (!args) return NULL;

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
        if (!accept(p, T_FAT_ARROW)) {
            if (args->children && !args->children->next)
                return args->children->node;
            return error(p,
                         "type parameter tuple requires => and a result type");
        }
        Node *n = make(p, N_TYPE_FUNCTION, t);
        if (!n)
            return NULL;
        n->left = args;
        n->right = type_syntax(p);
        return n->right ? n : NULL;
    }
    if (accept(p, T_LIST)) {
        Node *n = make(p, N_TYPE_LIST, t);
        if (!n || !expect(p, T_LBRACKET))
            return NULL;
        n->left = type_syntax(p);
        return n->left && expect(p, T_RBRACKET) ? n : NULL;
    }
    if (primitive(t.kind) != TYPE_UNKNOWN || t.kind == T_ID) {
        take(p);
        return make(p, N_TYPE_NAME, t);
    }
    return error(p, "expected a type name, List[T] or function type");
}

static Node *type_syntax(Parser *p) {
    if (!enter(p))
        return NULL;
    Node *n = type_atom(p);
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
    --p->depth;
    return p->ctx->error ? NULL : n;
}

static Node *parameters(Parser *p) {
    Token t = *peek(p);
    if (!expect(p, T_LPAREN))
        return NULL;
    Node *group = make(p, N_PARAMETERS, t);
    if (!group)
        return NULL;
    if (accept(p, T_RPAREN))
        return group;
    do {
        Token name = *peek(p);
        if (!expect(p, T_ID) || !expect(p, T_COLON))
            return NULL;
        Node *n = make(p, N_PARAMETER, name);
        if (!n)
            return NULL;
        annotation(p, n);
        if (p->ctx->error)
            return NULL;
        node_append(p->ctx, group, n);
        if (accept(p, T_RPAREN))
            return group;
        if (!expect(p, T_COMMA))
            return NULL;
        if (trailing_close(p, T_RPAREN))
            return group;
    } while (!p->ctx->error);
    return NULL;
}

static Node *block_inner(Parser *p) {
    if (!expect(p, T_NEWLINE) || !expect(p, T_INDENT))
        return NULL;
    Node *n = make(p, N_BLOCK, *peek(p));
    if (!n)
        return NULL;
    if (peek(p)->kind == T_DEDENT)
        return error(p, "empty block");
    while (!p->ctx->error && peek(p)->kind != T_DEDENT &&
           peek(p)->kind != T_EOF) {
        size_t before = p->pos;
        Node *s = statement(p);
        if (!s)
            return NULL;
        node_append(p->ctx, n, s);
        if (p->pos == before)
            return error(p, "statement made no progress");
        if (accept(p, T_SEMI)) {
            accept(p, T_NEWLINE);
            continue;
        }
        if (!line_end(p))
            return NULL;
    }
    return expect(p, T_DEDENT) ? n : NULL;
}

static Node *block(Parser *p) {
    if (!enter(p))
        return NULL;
    Node *n = block_inner(p);
    --p->depth;
    return p->ctx->error ? NULL : n;
}

static Node *body(Parser *p) {
    return peek(p)->kind == T_NEWLINE ? block(p) : statement(p);
}

static Node *conditional_inner(Parser *p, bool required_else) {
    Node *n = make(p, N_IF, *take(p));
    if (!n)
        return NULL;
    n->left = expression(p, 0);
    if (!n->left || !expect(p, T_THEN))
        return NULL;
    n->right = body(p);
    if (!n->right)
        return NULL;
    if (peek(p)->kind == T_NEWLINE && p->pos + 1 < p->tokens->count &&
        p->tokens->data[p->pos + 1].kind == T_ELSE)
        take(p);
    if (accept(p, T_ELSE)) {
        n->third =
            peek(p)->kind == T_IF ? conditional(p, required_else) : body(p);
        if (!n->third)
            return NULL;
    } else if (required_else) {
        return error(p, "if expression requires else");
    }
    return n;
}

static Node *conditional(Parser *p, bool required_else) {
    if (!enter(p))
        return NULL;
    Node *n = conditional_inner(p, required_else);
    --p->depth;
    return p->ctx->error ? NULL : n;
}

static Node *loop(Parser *p) {
    Token t = *take(p);
    Node *n = make(p, t.kind == T_WHILE ? N_WHILE : N_FOR, t);
    if (!n)
        return NULL;
    if (t.kind == T_WHILE) {
        n->left = expression(p, 0);
        if (!n->left || !expect(p, T_DO))
            return NULL;
        n->right = body(p);
        return n->right ? n : NULL;
    }
    bool multiline = accept(p, T_NEWLINE);
    if (multiline && !expect(p, T_INDENT))
        return NULL;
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
    if (multiline && !expect(p, T_DEDENT))
        return NULL;
    if (!expect(p, T_DO))
        return NULL;
    n->right = body(p);
    return n->right ? n : NULL;
}

static Node *statement_inner(Parser *p) {
    Token t = *peek(p);
    if (t.kind == T_IF)
        return conditional(p, false);
    if (t.kind == T_WHILE || t.kind == T_FOR)
        return loop(p);
    if (t.kind == T_VAL || t.kind == T_VAR) {
        take(p);
        Token name = *peek(p);
        if (!expect(p, T_ID))
            return NULL;
        Node *n = make(p, N_VARIABLE, name);
        if (!n)
            return NULL;
        n->flag = t.kind == T_VAR;
        if (accept(p, T_COLON))
            annotation(p, n);
        if (!expect(p, T_ASSIGN))
            return NULL;
        n->left = expression(p, 0);
        return n->left ? n : NULL;
    }
    if (t.kind == T_RETURN) {
        if (p->ctx->lambda_depth)
            return error(p, "return is not allowed in a lambda body");
        take(p);
        Node *n = make(p, N_RETURN, t);
        if (!n)
            return NULL;
        TokenKind k = peek(p)->kind;
        if (k != T_NEWLINE && k != T_DEDENT && k != T_SEMI && k != T_EOF &&
            k != T_ELSE)
            n->left = expression(p, 0);
        return p->ctx->error ? NULL : n;
    }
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
    Node *n = make(p, N_EXPR_STMT, t);
    if (!n)
        return NULL;
    n->left = expression(p, 0);
    return n->left ? n : NULL;
}

static Node *statement(Parser *p) {
    if (!enter(p))
        return NULL;
    Node *n = statement_inner(p);
    --p->depth;
    return p->ctx->error ? NULL : n;
}

static bool lambda_ahead(Parser *p) {
    size_t level = 0;
    for (size_t i = p->pos; i < p->tokens->count; ++i) {
        TokenKind k = p->tokens->data[i].kind;
        if (k == T_LPAREN)
            ++level;
        else if (k == T_RPAREN && --level == 0)
            return i + 1 < p->tokens->count &&
                   p->tokens->data[i + 1].kind == T_FAT_ARROW;
        else if (k == T_EOF || k == T_NEWLINE)
            return false;
    }
    return false;
}

static Node *interpolation(Parser *p, Token t) {
    Node *n = make(p, N_INTERPOLATION, t);
    if (!n)
        return NULL;
    bool triple = t.length >= 4 && t.text[2] == '"' && t.text[3] == '"';
    size_t i = triple ? 4 : 2, end = t.length - (triple ? 3 : 1), w = 0;
    size_t line = t.line, column = t.column + i;
    char *part = mem_alloc(p->ctx, t.length + 1);
    if (!part)
        return NULL;
    while (i < end && !p->ctx->error) {
        char c = t.text[i++];
        ++column;
        if (c == '\n') {
            ++line;
            column = 1;
        }
        if (c == '$' && i < end && t.text[i] != '$') {
            if (w) {
                Token chunk = {T_STRING, mem_string(p->ctx, part, w),
                               w,        line,
                               column,   false};
                node_append(p->ctx, n, make(p, N_STRING, chunk));
                w = 0;
            }
            Node *value = NULL;
            if (t.text[i] == '{') {
                size_t span = interpolation_expression_end(
                    p->ctx, t.text + i, end - i, line, column);
                if (!span)
                    return NULL;
                Tokens embedded = {0};
                if (scan_fragment(p->ctx, t.text + i + 1, span - 2, line,
                                  column + 1, &embedded)) {
                    Parser q = {p->ctx, &embedded, 0, p->depth};
                    value = expression(&q, 0);
                    if (value && (!(accept(&q, T_NEWLINE) ||
                                    (q.pos && embedded.data[q.pos - 1].kind ==
                                                  T_DEDENT) ||
                                    expect(&q, T_NEWLINE)) ||
                                  !expect(&q, T_EOF)))
                        value = NULL;
                }
                tokens_destroy(&embedded);
                for (size_t j = 0; j < span; ++j) {
                    if (t.text[i + j] == '\n') {
                        ++line;
                        column = 1;
                    } else
                        ++column;
                }
                i += span;
            } else {
                size_t begin = i;
                while (i < end && ((t.text[i] >= 'a' && t.text[i] <= 'z') ||
                                   (t.text[i] >= 'A' && t.text[i] <= 'Z') ||
                                   t.text[i] == '_' ||
                                   (t.text[i] >= '0' && t.text[i] <= '9')))
                    ++i;
                Tokens embedded = {0};
                if (scan_fragment(p->ctx, t.text + begin, i - begin, line,
                                  column, &embedded)) {
                    if (embedded.data[0].kind != T_ID)
                        error(p,
                              "interpolation requires a variable identifier");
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
            if (c == '$') {
                ++i;
                ++column;
            } else if (!triple && c == '\\') {
                c = t.text[i++];
                ++column;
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
    if (w || !n->children) {
        Token chunk = {T_STRING, mem_string(p->ctx, part, w), w, line, column,
                       false};
        node_append(p->ctx, n, make(p, N_STRING, chunk));
    }
    return p->ctx->error ? NULL : n;
}

static Node *primary(Parser *p) {
    Token t = *peek(p);
    NodeKind k;
    if (t.kind == T_IF)
        return conditional(p, true);
    if (t.kind == T_PLUS || t.kind == T_MINUS || t.kind == T_NOT) {
        take(p);
        Node *n = make(p, N_UNARY, t);
        if (!n)
            return NULL;
        n->right = expression(p, 8);
        return n->right ? n : NULL;
    }
    if (t.kind == T_LPAREN) {
        if (lambda_ahead(p)) {
            Node *n = make(p, N_LAMBDA, t);
            if (!n)
                return NULL;
            n->left = parameters(p);
            if (!n->left || !expect(p, T_FAT_ARROW))
                return NULL;
            ++p->ctx->lambda_depth;
            n->right = peek(p)->kind == T_NEWLINE ? block(p) : expression(p, 0);
            --p->ctx->lambda_depth;
            return n->right ? n : NULL;
        }
        take(p);
        if (accept(p, T_RPAREN))
            return make(p, N_UNIT, t);
        Node *n = expression(p, 0);
        return n && expect(p, T_RPAREN) ? n : NULL;
    }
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
        take(p);
        return interpolation(p, t);
    default:
        return error(p, "expected an expression");
    }
    take(p);
    return make(p, k, t);
}

static Node *pattern(Parser *p) {
    Token t = *peek(p);
    Node *n = make(p, N_PATTERN, t);
    if (!n)
        return NULL;
    if (accept(p, T_WILDCARD))
        return n;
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
    if (!expect(p, T_ID))
        return NULL;
    if (accept(p, T_COLON)) {
        annotation(p, n);
        return p->ctx->error ? NULL : n;
    }
    if (!expect(p, T_LPAREN))
        return NULL;
    if (accept(p, T_RPAREN))
        return n;
    do {
        Token field = *peek(p);
        if (!accept(p, T_ID) && !accept(p, T_WILDCARD))
            return error(p, "expected constructor pattern binding");
        node_append(p->ctx, n, make(p, N_PATTERN, field));
        if (accept(p, T_RPAREN))
            return n;
        if (!expect(p, T_COMMA))
            return NULL;
        if (trailing_close(p, T_RPAREN))
            return n;
    } while (!p->ctx->error);
    return NULL;
}

static Node *matching(Parser *p, Node *value) {
    Node *n = make(p, N_MATCH, *take(p));
    if (!n || !expect(p, T_NEWLINE) || !expect(p, T_INDENT))
        return NULL;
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
        if (accept(p, T_IF)) {
            c->third = expression(p, 0);
            if (!c->third)
                return NULL;
        }
        if (!expect(p, T_FAT_ARROW))
            return NULL;
        c->right = peek(p)->kind == T_NEWLINE ? block(p) : expression(p, 0);
        if (!c->right || !line_end(p))
            return NULL;
        node_append(p->ctx, n, c);
    } while (peek(p)->kind == T_CASE && !p->ctx->error);
    return expect(p, T_DEDENT) ? n : NULL;
}

static Node *postfix(Parser *p, Node *n) {
    while (n && !p->ctx->error) {
        if (peek(p)->kind == T_LPAREN) {
            Token t = *take(p);
            Node *call = make(p, N_APPLY, t), *args = make(p, N_ARGUMENTS, t);
            if (!call || !args)
                return NULL;
            call->left = n;
            call->right = args;
            if (!accept(p, T_RPAREN)) {
                do {
                    Node *arg = expression(p, 0);
                    if (!arg)
                        return NULL;
                    node_append(p->ctx, args, arg);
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

/* Left-associative precedence table. Comparisons are non-associative;
 * parentheses explicitly permit nested comparisons. Postfix binds strongest. */
static int priority(Token t) {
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

static Node *expression(Parser *p, int minimum) {
    if (!enter(p))
        return NULL;
    Node *n = postfix(p, primary(p));
    bool compared = false;
    while (n && !p->ctx->error) {
        Token op = *peek(p);
        int prec = priority(op);
        if (!prec || prec < minimum)
            break;
        bool comparison = prec == 4 || prec == 5;
        if (comparison && compared) {
            error(p, "comparison operators cannot be chained");
            n = NULL;
            break;
        }
        take(p);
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
        Node *r = expression(p, prec + 1);
        if (!r) {
            n = NULL;
            break;
        }
        bool range = word(op, "to") || word(op, "until");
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
        compared = comparison;
    }
    if (n && minimum == 0 && peek(p)->kind == T_MATCH)
        n = matching(p, n);
    --p->depth;
    return p->ctx->error ? NULL : n;
}

Node *parse_extended_expression(Parser *p) { return expression(p, 0); }

static Node *function(Parser *p) {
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
    while (peek(p)->kind == T_LPAREN) {
        Node *group = parameters(p);
        if (!group)
            return NULL;
        node_append(p->ctx, n, group);
    }
    if (accept(p, T_COLON))
        annotation(p, n);
    if (!expect(p, T_ASSIGN))
        return NULL;
    n->left = peek(p)->kind == T_NEWLINE ? block(p) : expression(p, 0);
    return n->left && line_end(p) ? n : NULL;
}

static Node *declaration(Parser *p) {
    Token t = *peek(p);
    if (t.kind == T_DEF || t.kind == T_MAIN)
        return function(p);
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
    if (accept(p, T_EXTENSION)) {
        Node *n = make(p, N_EXTENSION, t);
        if (!n)
            return NULL;
        n->left = parameters(p);
        if (!n->left)
            return NULL;
        if (!n->left->children || n->left->children->next)
            return error(p,
                         "extension requires exactly one receiver parameter");
        if (!expect(p, T_NEWLINE) || !expect(p, T_INDENT))
            return NULL;
        do {
            if (peek(p)->kind != T_DEF)
                return error(p, "extension body requires methods");
            Node *method = function(p);
            if (!method)
                return NULL;
            node_append(p->ctx, n, method);
        } while (peek(p)->kind != T_DEDENT && !p->ctx->error);
        return expect(p, T_DEDENT) ? n : NULL;
    }
    return error(p, "expected a top-level declaration");
}

Node *parse_extended_program(Context *ctx, const Tokens *tokens) {
    if (ctx->error || !tokens->count)
        return NULL;
    Parser p = {ctx, tokens, 0, 0};
    Node *n = make(&p, N_PROGRAM, *peek(&p));
    if (!n || !expect(&p, T_IMPORT))
        return NULL;
    Token name = *peek(&p);
    if (!expect(&p, T_ID) || !word(name, "ifj26"))
        return error(&p, "expected import ifj26.*");
    if (!expect(&p, T_DOT) || !expect(&p, T_STAR) || !expect(&p, T_NEWLINE))
        return NULL;
    while (!ctx->error && peek(&p)->kind != T_EOF) {
        Node *d = declaration(&p);
        if (!d)
            return NULL;
        node_append(ctx, n, d);
    }
    return ctx->error ? NULL : n;
}