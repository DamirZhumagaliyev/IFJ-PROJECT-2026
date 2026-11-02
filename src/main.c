// Author: Damir Zhumagaliyev
// Login: x264294

#include "utils.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static char *read_source(Context *ctx, size_t *length) {
    size_t capacity = 4096;
    char *source = malloc(capacity);
    if (!source) {
        fail(ctx, 99, 0, 0, "out of memory");
        return NULL;
    }
    int c;
    while ((c = fgetc(stdin)) != EOF) {
        if (*length == capacity) {
            if (capacity > SIZE_MAX / 2) {
                fail(ctx, 99, 0, 0, "source too large");
                free(source);
                return NULL;
            }
            capacity *= 2;
            char *next = realloc(source, capacity);
            if (!next) {
                fail(ctx, 99, 0, 0, "out of memory");
                free(source);
                return NULL;
            }
            source = next;
        }
        source[(*length)++] = (char)c;
    }
    if (ferror(stdin)) {
        fail(ctx, 99, 0, 0, "stdin read error");
        free(source);
        return NULL;
    }
    return source;
}

int main(int argc, char **argv) {
    bool dump_tokens = argc == 2 && !strcmp(argv[1], "--tokens");
    bool dump_ast = argc == 2 && !strcmp(argv[1], "--ast");
    bool expr = argc == 2 && !strcmp(argv[1], "--expression");
    bool expr_type = argc == 2 && !strcmp(argv[1], "--expression-type");
    bool condition_type = argc == 2 && !strcmp(argv[1], "--condition-type");
    if (argc > 1 && !dump_tokens && !dump_ast && !expr && !expr_type &&
        !condition_type) {
        fputs("usage: ifj26 "
              "[--tokens|--ast|--expression|--expression-type|--condition-type]\n",
              stderr);
        return 99;
    }
    Context ctx = {0};
    Tokens tokens = {0};
    size_t length = 0;
    char *source = read_source(&ctx, &length);
    Node *root = NULL;
    if (source && scan(&ctx, source, length, &tokens)) {
        if (dump_tokens)
            tokens_print(&tokens, stdout);
        else if (expr || expr_type || condition_type) {
            Parser p = {&ctx, &tokens, 0, 0};
            root = parse_expression(&p);
            if (root && expect(&p, T_NEWLINE) && expect(&p, T_EOF)) {
                if (expr_type || condition_type)
                    expression_type(&ctx, root, NULL, NULL, condition_type);
                if (!ctx.error)
                    ast_print(root, stdout);
            }
        } else {
            root = parse_program(&ctx, &tokens);
            if (root && dump_ast)
                ast_print(root, stdout);
        }
    }
    if (!ctx.error && ferror(stdout))
        fail(&ctx, 99, 0, 0, "stdout write error");
    if (ctx.error)
        fprintf(stderr, "%zu:%zu: error %d: %s\n", ctx.line, ctx.column, ctx.error,
                ctx.message);
    free(source);
    tokens_destroy(&tokens);
    int result = ctx.error;
    context_destroy(&ctx);
    return result;
}
