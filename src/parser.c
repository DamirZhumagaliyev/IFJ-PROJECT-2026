// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <string.h>

Token *peek(Parser *p) { return &p->tokens->data[p->pos]; }
Token *take(Parser *p) {
    Token *t = peek(p);
    if (t->kind != T_EOF)
      ++p->pos;
    return t;
}

bool accept(Parser *p, TokenKind kind) {
    if (p->ctx->error || peek(p)->kind != kind)
        return false;
    take(p);
    return true;
}

bool expect(Parser *p, TokenKind kind) {
    if (accept(p, kind))
        return true;
    char message[128];
    snprintf(message, sizeof message, "expected %s, found %s", token_name(kind),
            token_name(peek(p)->kind));
    fail(p->ctx, 2, peek(p)->line, peek(p)->column, message);
    return false;
}

static Type parse_type(Parser *p) {
    Type type;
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
    case T_ID:
        fail(p->ctx, 3, peek(p)->line, peek(p)->column, "undefined type");
        return TYPE_UNKNOWN;
    default:
        fail(p->ctx, 2, peek(p)->line, peek(p)->column,
            "expected Int, Double, String or Unit");
        return TYPE_UNKNOWN;
    }
    take(p);
    return type;
}

static Node *parse_block(Parser *p);

static Node *parse_control(Parser *p) {
    Token t = *take(p);
    Node *n = node_new(p->ctx, t.kind == T_IF ? N_IF : N_WHILE, t);
    if (!n)
        return NULL;
    n->left = parse_expression(p);
    if (!n->left || !expect(p, t.kind == T_IF ? T_THEN : T_DO))
        return NULL;
    n->right = parse_block(p);
    if (!n->right)
        return NULL;
    if (t.kind == T_IF) {
        if (!expect(p, T_ELSE))
            return NULL;
        n->third = parse_block(p);
        if (!n->third)
            return NULL;
    }
    return n;
}

static Node *parse_statement(Parser *p, bool *compound) {
    Token t = *peek(p);
    *compound = false;
    if (t.kind == T_IF || t.kind == T_WHILE) {
        *compound = true;
        return parse_control(p);
    }
    if (t.kind == T_VAL || t.kind == T_VAR) {
        take(p);
        Token name = *peek(p);
        if (!expect(p, T_ID))
            return NULL;
        Node *n = node_new(p->ctx, N_VARIABLE, name);
        if (!n)
            return NULL;
        n->flag = t.kind == T_VAR;
        if (accept(p, T_COLON))
            n->type = parse_type(p);
        if (!expect(p, T_ASSIGN))
            return NULL;
        n->left = parse_value(p);
        return n->left ? n : NULL;
    }
    if (t.kind == T_RETURN) {
        take(p);
        Node *n = node_new(p->ctx, N_RETURN, t);
        if (!n)
            return NULL;
        TokenKind next = peek(p)->kind;
        if (next != T_NEWLINE && next != T_SEMI && next != T_DEDENT &&
            next != T_EOF)
            n->left = parse_value(p);
        return p->ctx->error ? NULL : n;
    }
    if (t.kind == T_ID && p->tokens->data[p->pos + 1].kind == T_ASSIGN) {
        take(p);
        take(p);
        Node *n = node_new(p->ctx, N_ASSIGN, t);
        if (!n)
            return NULL;
        n->left = parse_value(p);
        return n->left ? n : NULL;
    }
    Node *n = node_new(p->ctx, N_EXPR_STMT, t);
    if (!n)
        return NULL;
    n->left = parse_value(p);
    return n->left ? n : NULL;
}

static Node *parse_block(Parser *p) {
    if (++p->depth > 256) {
        fail(p->ctx, 99, peek(p)->line, peek(p)->column,
            "implementation limit: more than 256 nested blocks");
        --p->depth;
        return NULL;
    }
    Node *block = NULL;
    if (!expect(p, T_NEWLINE) || !expect(p, T_INDENT)) {
        --p->depth;
        return block;
    }
    block = node_new(p->ctx, N_BLOCK, *peek(p));
    if (!block) {
        --p->depth;
        return block;
    }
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
        if (!compound) {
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
    if (!expect(p, T_DEDENT))
        block = NULL;
    --p->depth;
    return block;
}

static Node *parse_function(Parser *p) {
    bool main = accept(p, T_MAIN);
    if (main)
        accept(p, T_NEWLINE);
    if (!expect(p, T_DEF))
        return NULL;
    Token name = *peek(p);
    if (!expect(p, T_ID))
        return NULL;
    Node *function = node_new(p->ctx, N_FUNCTION, name);
    if (!function)
        return NULL;
    function->flag = main;
    if (!expect(p, T_LPAREN))
        return NULL;
    if (!accept(p, T_RPAREN)) {
        while (!p->ctx->error) {
            Token parameter = *peek(p);
            if (!expect(p, T_ID) || !expect(p, T_COLON))
                return NULL;
            Node *n = node_new(p->ctx, N_PARAMETER, parameter);
            if (!n)
                return NULL;
            n->type = parse_type(p);
            node_append(p->ctx, function, n);
            if (accept(p, T_RPAREN))
                break;
            if (!expect(p, T_COMMA))
                return NULL;
            if (peek(p)->kind == T_RPAREN) {
                if (!peek(p)->newline_before) {
                    fail(p->ctx, 2, peek(p)->line, peek(p)->column,
                        "trailing parameter comma requires a newline");
                    return NULL;
                }
                take(p);
                break;
            }
        }
    }
    if (accept(p, T_COLON))
        function->type = parse_type(p);
    if (!expect(p, T_ASSIGN))
        return NULL;
    if (peek(p)->kind == T_NEWLINE)
        function->left = parse_block(p);
    else {
        function->left = parse_value(p);
        if (!function->left || !expect(p, T_NEWLINE))
            return NULL;
    }
    return p->ctx->error || !function->left ? NULL : function;
}

Node *parse_program(Context *ctx, const Tokens *tokens) {
    if (ctx->extensions)
        return parse_extended_program(ctx, tokens);
    if (ctx->error || !tokens->count)
        return NULL;
    Parser p = {ctx, tokens, 0, 0};
    Node *program = node_new(ctx, N_PROGRAM, *peek(&p));
    if (!program || !expect(&p, T_IMPORT))
        return NULL;
    Token name = *peek(&p);
    if (!expect(&p, T_ID))
        return NULL;
    if (name.length != 5 || memcmp(name.text, "ifj26", 5)) {
        fail(ctx, 2, name.line, name.column, "expected import ifj26.*");
        return NULL;
    }
    if (!expect(&p, T_DOT) || !expect(&p, T_STAR) || !expect(&p, T_NEWLINE))
        return NULL;
    while (!ctx->error && peek(&p)->kind != T_EOF) {
        Node *function = parse_function(&p);
        if (!function)
            return NULL;
        node_append(ctx, program, function);
    }
    return ctx->error ? NULL : program;
}
