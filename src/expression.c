// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <string.h>

enum { C_END, C_LP, C_UNARY, C_MUL, C_ADD, C_CMP, C_EQ, C_COUNT };
static const char precedence[C_COUNT][C_COUNT] = {
    {'=', '<', '<', '<', '<', '<', '<'},
    {'=', '<', '<', '<', '<', '<', '<'},
    {'>', '<', '<', '>', '>', '>', '>'},
    {'>', '<', '<', '>', '>', '>', '>'},
    {'>', '<', '<', '<', '>', '>', '>'},
    {'>', '<', '<', '<', '<', 'x', 'x'},
    {'>', '<', '<', '<', '<', 'x', 'x'}};

typedef struct {
    Token token;
    int category;
    size_t base;
} Operator;

typedef struct {
    Node **values;
    Operator *operators;
    size_t vn, on, capacity;
} ExprStack;

static bool reserve(Parser *p, ExprStack *s) {
    if (s->vn < s->capacity && s->on < s->capacity)
        return true;
    size_t n = s->capacity ? s->capacity * 2 : 16;
    if (n < s->capacity || n > SIZE_MAX / sizeof(Operator)) {
        fail(p->ctx, 99, 0, 0, "expression stack overflow");
        return false;
    }
    Node **v = mem_alloc(p->ctx, n * sizeof *v);
    Operator *o = mem_alloc(p->ctx, n * sizeof *o);
    if (!v || !o)
        return false;
    if (s->vn)
        memcpy(v, s->values, s->vn * sizeof *v);
    if (s->on)
        memcpy(o, s->operators, s->on * sizeof *o);
    s->values = v;
    s->operators = o;
    s->capacity = n;
    return true;
}

static int category(TokenKind k) {
    switch (k) {
    case T_STAR:
    case T_SLASH:
        return C_MUL;
    case T_PLUS:
    case T_MINUS:
      return C_ADD;
    case T_LT:
    case T_LE:
    case T_GT:
    case T_GE:
        return C_CMP;
    case T_EQ:
    case T_NE:
        return C_EQ;
    default:
        return C_END;
    }
}

Node *parse_term(Parser *p) {
    Token t = *peek(p);
    NodeKind kind;
    switch (t.kind) {
    case T_INT:
        kind = N_INTEGER;
        break;
    case T_DOUBLE:
        kind = N_DOUBLE;
        break;
    case T_STRING:
        kind = N_STRING;
        break;
    case T_ID:
        kind = N_NAME;
        break;
    case T_LPAREN:
        take(p);
        if (!expect(p, T_RPAREN))
            return NULL;
        return node_new(p->ctx, N_UNIT, t);
    default:
        fail(p->ctx, 2, t.line, t.column, "expected a literal or variable name");
        return NULL;
    }
    take(p);
    return node_new(p->ctx, kind, t);
}

static bool reduce(Parser *p, ExprStack *s) {
    Operator op = s->operators[--s->on];
    bool unary = op.category == C_UNARY;
    if (s->vn < (unary ? 1u : 2u)) {
        fail(p->ctx, 2, op.token.line, op.token.column, "missing operand");
        return false;
    }
    Node *node = node_new(p->ctx, unary ? N_UNARY : N_BINARY, op.token);
    if (!node)
        return false;
    node->right = s->values[--s->vn];
    if (!unary)
        node->left = s->values[--s->vn];
    s->values[s->vn++] = node;
    return true;
}

static bool expression_end(TokenKind kind) {
    switch (kind) {
        case T_EOF:
        case T_NEWLINE:
        case T_DEDENT:
        case T_SEMI:
        case T_COMMA:
        case T_RPAREN:
        case T_THEN:
        case T_DO:
            return true;
        default:
            return false;
    }
}

Node *parse_expression(Parser *p) {
    if (p->ctx->extensions)
        return parse_extended_expression(p);
    ExprStack s = {0};
    bool operand = true;
    size_t groups = 0;
    while (!p->ctx->error) {
        if (!reserve(p, &s))
            return NULL;
        Token t = *peek(p);
        if (operand) {
            if (t.kind == T_PLUS || t.kind == T_MINUS) {
                s.operators[s.on++] = (Operator){*take(p), C_UNARY, 0};
                continue;
            }
            if (t.kind == T_LPAREN && p->tokens->data[p->pos + 1].kind != T_RPAREN) {
                s.operators[s.on++] = (Operator){*take(p), C_LP, s.vn};
                ++groups;
                continue;
            }
            Node *atom = parse_term(p);
            if (!atom)
                return NULL;
            s.values[s.vn++] = atom;
            operand = false;
            continue;
        }
        int incoming = category(t.kind);
        if (incoming == C_END && !expression_end(t.kind)) {
            fail(p->ctx, 2, t.line, t.column,
                 "expected a binary operator or end of expression");
            return NULL;
        }
        if (incoming == C_END && t.kind != T_RPAREN && groups) {
            fail(p->ctx, 2, t.line, t.column, "expected closing parenthesis");
            return NULL;
        }
        int top = s.on ? s.operators[s.on - 1].category : C_END;
        char relation = precedence[top][incoming];
        if (relation == '>') {
            if (!reduce(p, &s))
                return NULL;
            continue;
        }
        if (relation == 'x') {
            fail(p->ctx, 2, t.line, t.column,
                "comparison operators cannot be chained");
            return NULL;
        }
        if (incoming == C_END) {
          if (t.kind == T_RPAREN && groups) {
              if (top != C_LP || s.vn != s.operators[s.on - 1].base + 1) {
                  fail(p->ctx, 2, t.line, t.column, "invalid parenthesized expression");
                  return NULL;
              }
              --s.on;
              --groups;
              take(p);
              continue;
          }
          if (s.on || s.vn != 1) {
              fail(p->ctx, 2, t.line, t.column, "invalid expression");
              return NULL;
          }
          return s.values[0];
        }
        s.operators[s.on++] = (Operator){*take(p), incoming, 0};
        operand = true;
    }
    return NULL;
}

Node *parse_value(Parser *p) {
    if (p->ctx->extensions)
        return parse_extended_expression(p);
    if (peek(p)->kind != T_ID || p->tokens->data[p->pos + 1].kind != T_LPAREN)
        return parse_expression(p);
    Token name = *take(p);
    take(p);
    Node *call = node_new(p->ctx, N_CALL, name);
    if (!call)
        return NULL;
    if (accept(p, T_RPAREN))
        return call;
    while (!p->ctx->error) {
        Node *arg;
        if (peek(p)->kind == T_MINUS || peek(p)->kind == T_PLUS) {
            Token sign = *take(p);
            if (peek(p)->kind != T_INT && peek(p)->kind != T_DOUBLE) {
                fail(p->ctx, 2, sign.line, sign.column,
                    "signed argument must be numeric literal");
                return NULL;
            }
            arg = node_new(p->ctx, N_UNARY, sign);
            Node *number = parse_term(p);
            if (!arg || !number)
                return NULL;
            arg->right = number;
        } else
            arg = parse_term(p);
        if (!arg)
            return NULL;
        node_append(p->ctx, call, arg);
        if (accept(p, T_RPAREN))
            return p->ctx->error ? NULL : call;
        if (!expect(p, T_COMMA))
            return NULL;
        if (peek(p)->kind == T_RPAREN) {
            if (!peek(p)->newline_before) {
                fail(p->ctx, 2, peek(p)->line, peek(p)->column,
                    "trailing comma requires a newline before closing parenthesis");
                return NULL;
            }
            take(p);
            return call;
        }
    }
    return NULL;
}

typedef struct {
    Node *node;
    bool visited;
} TypeFrame;

static Type infer(Context *ctx, Node *n, ResolveType resolve, void *user) {
    Type a = n->left ? n->left->type : TYPE_UNKNOWN;
    Type b = n->right ? n->right->type : TYPE_UNKNOWN;
    switch (n->kind) {
    case N_INTEGER:
        return TYPE_INT;
    case N_DOUBLE:
        return TYPE_DOUBLE;
    case N_STRING:
        return TYPE_STRING;
    case N_UNIT:
        return TYPE_UNIT;
    case N_NAME:
        a = resolve ? resolve(user, n) : TYPE_UNKNOWN;
        if (a == TYPE_UNKNOWN)
            fail(ctx, 3, n->token.line, n->token.column, "undefined variable");
        return a;
    case N_UNARY:
        if (b == TYPE_INT || b == TYPE_DOUBLE)
            return b;
        break;
    case N_BINARY: {
        bool numeric = (a == TYPE_INT || a == TYPE_DOUBLE) &&
                      (b == TYPE_INT || b == TYPE_DOUBLE);
        TokenKind op = n->token.kind;
        if (op == T_PLUS && a == TYPE_STRING && b == TYPE_STRING)
            return TYPE_STRING;
        if (op == T_PLUS || op == T_MINUS || op == T_STAR || op == T_SLASH) {
            if (numeric)
                return a == TYPE_DOUBLE || b == TYPE_DOUBLE ? TYPE_DOUBLE : TYPE_INT;
        } else if (numeric || (a == TYPE_STRING && b == TYPE_STRING) ||
                  ((op == T_EQ || op == T_NE) && a == TYPE_UNIT &&
                    b == TYPE_UNIT)) {
            return TYPE_BOOL;
        }
        break;
    }
    default:
        fail(ctx, 99, n->token.line, n->token.column, "expected an expression AST");
        return TYPE_UNKNOWN;
    }
    fail(ctx, 6, n->token.line, n->token.column,
        "incompatible expression operand types");
    return TYPE_UNKNOWN;
}

Type expression_type(Context *ctx, Node *root, ResolveType resolve, void *user,
                     bool condition) {
    if (!root || ctx->error)
        return TYPE_UNKNOWN;
    size_t count = 0, capacity = 32;
    TypeFrame *stack = mem_alloc(ctx, capacity * sizeof *stack);
    if (!stack)
        return TYPE_UNKNOWN;
    stack[count++] = (TypeFrame){root, false};
    while (count && !ctx->error) {
        TypeFrame f = stack[--count];
        if (f.visited) {
            f.node->type = infer(ctx, f.node, resolve, user);
            continue;
        }
        if (count + 3 > capacity) {
            if (capacity > SIZE_MAX / 2 / sizeof *stack) {
                fail(ctx, 99, 0, 0, "type stack overflow");
                break;
            }
            capacity *= 2;
            TypeFrame *next = mem_alloc(ctx, capacity * sizeof *next);
            if (!next)
                break;
            memcpy(next, stack, count * sizeof *next);
            stack = next;
        }
        stack[count++] = (TypeFrame){f.node, true};
        if (f.node->right)
            stack[count++] = (TypeFrame){f.node->right, false};
        if (f.node->left)
            stack[count++] = (TypeFrame){f.node->left, false};
    }
    if (!ctx->error && ((condition && root->type != TYPE_BOOL) ||
                        (!condition && root->type == TYPE_BOOL)))
        fail(ctx, 6, root->token.line, root->token.column,
          "Boolean expression is allowed only as an if/while condition");
    return ctx->error ? TYPE_UNKNOWN : root->type;
}
