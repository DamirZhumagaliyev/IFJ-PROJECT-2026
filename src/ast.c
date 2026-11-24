// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdlib.h>

Node *node_new(Context *ctx, NodeKind kind, Token token) {
    Node *node = mem_alloc(ctx, sizeof *node);
    if (node) {
        node->kind = kind;
        node->token = token;
    }
    return node;
}

void node_append(Context *ctx, Node *parent, Node *child) {
    if (!parent || !child || ctx->error)
        return;
    NodeList *entry = mem_alloc(ctx, sizeof *entry);
    if (!entry)
        return;
    entry->node = child;
    if (parent->last)
        parent->last->next = entry;
    else
        parent->children = entry;
    parent->last = entry;
}

typedef struct {
    const Node *node;
    const NodeList *child;
    int phase;
} PrintFrame;

static void quoted(FILE *out, const char *s, size_t length) {
    fputc('"', out);
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\')
            fprintf(out, "\\%c", c);
        else if (c < 32 || c == 127)
            fprintf(out, "\\u%04x", c);
        else
            fputc(c, out);
    }
    fputc('"', out);
}

void ast_print(const Node *root, FILE *out) {
    static const char *const names[] = {"program",
                                        "function",
                                        "parameter",
                                        "block",
                                        "variable",
                                        "assign",
                                        "if",
                                        "while",
                                        "return",
                                        "expression",
                                        "integer",
                                        "double",
                                        "string",
                                        "unit",
                                        "name",
                                        "unary",
                                        "binary",
                                        "call",
                                        "boolean",
                                        "member",
                                        "apply",
                                        "arguments",
                                        "parameters",
                                        "for",
                                        "generator",
                                        "guard",
                                        "range",
                                        "lambda",
                                        "type-name",
                                        "union-type",
                                        "function-type",
                                        "list-type",
                                        "type-alias",
                                        "case-class",
                                        "match",
                                        "case",
                                        "pattern",
                                        "extension",
                                        "interpolation"};
    static const char *const types[] = {"?",      "Int",  "Double",
                                        "String", "Unit", "Boolean"};
    size_t count = 0, capacity = 32;
    PrintFrame *stack = malloc(capacity * sizeof *stack);

    if (!stack) {
        fputs("AST output: out of memory\n", stderr);
        exit(99);
    }
    stack[count++] = (PrintFrame){root, NULL, 0};

    while (count) {
        PrintFrame *f = &stack[count - 1];
        const Node *n = f->node;

        if (!f->phase) {
            fprintf(out, "(%s", names[n->kind]);
            if (n->kind == N_FUNCTION || n->kind == N_PARAMETER ||
                n->kind == N_VARIABLE || n->kind == N_ASSIGN ||
                n->kind == N_INTEGER || n->kind == N_DOUBLE ||
                n->kind == N_STRING || n->kind == N_NAME ||
                n->kind == N_UNARY || n->kind == N_BINARY ||
                n->kind == N_CALL || n->kind == N_BOOLEAN ||
                n->kind == N_MEMBER || n->kind == N_GENERATOR ||
                n->kind == N_RANGE || n->kind == N_TYPE_NAME ||
                n->kind == N_TYPE_ALIAS || n->kind == N_CASE_CLASS ||
                n->kind == N_PATTERN) {
                fputc(' ', out);
                quoted(out, n->token.text, n->token.length);
            }
            
            if (n->type != TYPE_UNKNOWN)
                fprintf(out, " :%s", types[n->type]);
            if (n->kind == N_FUNCTION && n->flag)
                fputs(" @main", out);
            if (n->kind == N_VARIABLE)
                fputs(n->flag ? " var" : " val", out);

            f->child = n->children;
            f->phase = 1;
        }

        const Node *next = NULL;
        if (f->child) {
            next = f->child->node;
            f->child = f->child->next;
        } else {
            while (f->phase <= 4 && !next) {
                next = f->phase == 1   ? n->left
                       : f->phase == 2 ? n->right
                       : f->phase == 3 ? n->third
                                       : n->annotation;
                ++f->phase;
            }
        }
        
        if (next) {
            fputc(' ', out);
            if (count == capacity) {
                capacity *= 2;
                PrintFrame *tmp = realloc(stack, capacity * sizeof *tmp);
                if (!tmp) {
                    free(stack);
                    fputs("AST output: out of memory\n", stderr);
                    exit(99);
                }
                stack = tmp;
            }
            stack[count++] = (PrintFrame){next, NULL, 0};
        } else {
            fputc(')', out);
            --count;
        }
    }
    fputc('\n', out);
    free(stack);
}
