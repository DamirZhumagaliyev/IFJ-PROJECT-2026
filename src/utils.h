// Author: Damir Zhumagaliyev
// Login: x264294

#ifndef IFJ26_UTILS_H
#define IFJ26_UTILS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef struct Allocation Allocation;
typedef struct {
    Allocation *allocations;
    int error;
    size_t line, column;
    char message[256];
} Context;

void *mem_alloc(Context *ctx, size_t size);
char *mem_string(Context *ctx, const char *data, size_t length);
void context_destroy(Context *ctx);
void fail(Context *ctx, int code, size_t line, size_t column,
          const char *message);

typedef enum {
    T_EOF,
    T_NEWLINE,
    T_INDENT,
    T_DEDENT,
    T_ID,
    T_INT,
    T_DOUBLE,
    T_STRING,
    T_DEF,
    T_DO,
    T_TYPE_DOUBLE,
    T_ELSE,
    T_IF,
    T_IMPORT,
    T_TYPE_INT,
    T_RETURN,
    T_TYPE_STRING,
    T_THEN,
    T_TYPE_UNIT,
    T_VAL,
    T_VAR,
    T_WHILE,
    T_RESERVED,
    T_MAIN,
    T_LPAREN,
    T_RPAREN,
    T_COMMA,
    T_COLON,
    T_SEMI,
    T_DOT,
    T_ASSIGN,
    T_PLUS,
    T_MINUS,
    T_STAR,
    T_SLASH,
    T_LT,
    T_LE,
    T_GT,
    T_GE,
    T_EQ,
    T_NE
} TokenKind;

typedef struct {
    TokenKind kind;
    char *text;
    size_t length, line, column;
    bool newline_before;
} Token;

typedef struct {
    Token *data;
    size_t count, capacity;
} Tokens;

bool scan(Context *ctx, const char *source, size_t length, Tokens *out);
void tokens_destroy(Tokens *tokens);
const char *token_name(TokenKind kind);
void tokens_print(const Tokens *tokens, FILE *out);

typedef enum {
    TYPE_UNKNOWN,
    TYPE_INT,
    TYPE_DOUBLE,
    TYPE_STRING,
    TYPE_UNIT,
    TYPE_BOOL
} Type;
typedef enum {
    N_PROGRAM,
    N_FUNCTION,
    N_PARAMETER,
    N_BLOCK,
    N_VARIABLE,
    N_ASSIGN,
    N_IF,
    N_WHILE,
    N_RETURN,
    N_EXPR_STMT,
    N_INTEGER,
    N_DOUBLE,
    N_STRING,
    N_UNIT,
    N_NAME,
    N_UNARY,
    N_BINARY,
    N_CALL
} NodeKind;

typedef struct Node Node;
typedef struct NodeList {
    Node *node;
    struct NodeList *next;
} NodeList;

struct Node {
    NodeKind kind;
    Token token;
    Type type;
    bool flag;
    Node *left, *right, *third;
    NodeList *children, *last;
    size_t variable_id;
    Node *declaration;
};

Node *node_new(Context *ctx, NodeKind kind, Token token);
void node_append(Context *ctx, Node *parent, Node *child);
void ast_print(const Node *node, FILE *out);

typedef struct {
    Context *ctx;
    const Tokens *tokens;
    size_t pos;
    unsigned depth;
} Parser;

Token *peek(Parser *p);
Token *take(Parser *p);
bool accept(Parser *p, TokenKind kind);
bool expect(Parser *p, TokenKind kind);
Node *parse_program(Context *ctx, const Tokens *tokens);

Node *parse_expression(Parser *p);
Node *parse_value(Parser *p);
Node *parse_term(Parser *p);

typedef Type (*ResolveType)(void *user, Node *node);
Type expression_type(Context *ctx, Node *expression, ResolveType resolve,
                     void *user, bool condition);

#endif
