// Authors: Damir Zhumagaliyev, Vladimir Kordonskiy
// Logins: x264294, x264292

#include "generator.h"
#include "semantic.h"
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
    bool dump_tokens = false, dump_ast = false, semantic = false, expr = false;
    bool expr_type = false, condition_type = false, syntax = false,
         extensions = false;
    unsigned modes = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--extensions") && !extensions) {
            extensions = true;
            continue;
        }
        if (!strcmp(argv[i], "--tokens"))
            dump_tokens = true;
        else if (!strcmp(argv[i], "--ast"))
            dump_ast = true;
        else if (!strcmp(argv[i], "--syntax"))
            syntax = true;
        else if (!strcmp(argv[i], "--semantic"))
            semantic = true;
        else if (!strcmp(argv[i], "--expression"))
            expr = true;
        else if (!strcmp(argv[i], "--expression-type"))
            expr_type = true;
        else if (!strcmp(argv[i], "--condition-type"))
            condition_type = true;
        else {
            modes = 2;
            break;
        }
        ++modes;
    }
    if (modes > 1 ||
        (extensions && !(dump_tokens || dump_ast || syntax || expr || semantic))) {
        fputs("usage: ifj26 [--extensions] "
              "[--tokens|--ast|--syntax|--semantic|--expression|--expression-"
              "type|--condition-type]\n"
              "--extensions enables extended syntax and semantic analysis; "
              "extended code generation is not enabled.\n",
              stderr);
        return 99;
    }
    Context ctx = {0};
    ctx.extensions = extensions;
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
            if (root &&
                (accept(&p, T_NEWLINE) ||
                 (ctx.extensions && p.pos &&
                  tokens.data[p.pos - 1].kind == T_DEDENT) ||
                 expect(&p, T_NEWLINE)) &&
                expect(&p, T_EOF)) {
                if (expr_type || condition_type)
                    expression_type(&ctx, root, NULL, NULL, condition_type);
                if (!ctx.error)
                    ast_print(root, stdout);
            }
        } else {
            root = parse_program(&ctx, &tokens);
            if (root && dump_ast)
                ast_print(root, stdout);
            else if (root && !syntax && semantic_analyze(&ctx, root)) {
                if (!semantic)
                    generate_program(&ctx, root, stdout);
            }
        }
    }
    if (!ctx.error && ferror(stdout))
        fail(&ctx, 99, 0, 0, "stdout write error");
    if (ctx.error)
        fprintf(stderr, "%zu:%zu: error %d: %s\n", ctx.line, ctx.column,
                ctx.error, ctx.message);
    free(source);
    tokens_destroy(&tokens);
    int result = ctx.error;
    context_destroy(&ctx);
    return result;
}
