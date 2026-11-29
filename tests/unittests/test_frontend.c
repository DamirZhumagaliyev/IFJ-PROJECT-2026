#include "utils.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned checks;

static void program_case(const char *source, int expected) {
    Context ctx = {0};
    Tokens tokens = {0};
    if (scan(&ctx, source, strlen(source), &tokens)) {
        Node *program = parse_program(&ctx, &tokens);
        assert(program != NULL || ctx.error != 0);
    }
    if (ctx.error != expected)
        fprintf(stderr, "expected %d, got %d: %s\nsource:\n%s\n", expected,
                ctx.error, ctx.message, source);
    assert(ctx.error == expected);
    tokens_destroy(&tokens);
    context_destroy(&ctx);
    ++checks;
}

static void expression_case(const char *source, int expected, TokenKind end) {
    Context ctx = {0};
    Tokens tokens = {0};
    if (scan(&ctx, source, strlen(source), &tokens)) {
        Parser parser = {&ctx, &tokens, 0, 0};
        Node *expression = parse_expression(&parser);
        if (!expected) {
            assert(expression);
            assert(peek(&parser)->kind == end);
        } else {
            assert(!expression);
        }
    }
    assert(ctx.error == expected);
    tokens_destroy(&tokens);
    context_destroy(&ctx);
    ++checks;
}

static void scanner_boundaries(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *source = "_ _name 123abc 1.25f 2then";
    assert(scan(&ctx, source, strlen(source), &tokens));
    const TokenKind kinds[] = {T_RESERVED, T_ID,  T_INT,  T_ID,      T_DOUBLE,
                               T_ID,       T_INT, T_THEN, T_NEWLINE, T_EOF};
    assert(tokens.count == sizeof kinds / sizeof *kinds);
    for (size_t i = 0; i < tokens.count; ++i)
        assert(tokens.data[i].kind == kinds[i]);
    assert(!strcmp(tokens.data[0].text, "_"));
    assert(!strcmp(tokens.data[1].text, "_name"));
    assert(!strcmp(tokens.data[2].text, "123"));
    assert(!strcmp(tokens.data[3].text, "abc"));
    tokens_destroy(&tokens);
    context_destroy(&ctx);
    ++checks;
}

int main(void) {
    scanner_boundaries();
    program_case("import ifj26._\n@main def start(): Unit = ()\n", 2);
    program_case("import ifj26.*\n@main def start(): Unit =\n  val _ = 1\n", 2);
    program_case("import ifj26.*\n@main def start(): Unit =\n  val 1name = 1\n",
                 2);
    program_case(
        "import ifj26.*\n@main def start(): Unit =\n  var 123abc = 1\n", 2);
    program_case("import ifj26.*\ndef 1name(): Unit = ()\n", 2);
    program_case("import ifj26.*\n@main def start(): Unit =\n  val _name = 1\n",
                 0);
    program_case(
        "import ifj26.*\n@main def start(): Unit =\n  val x: Missing = 1\n", 3);
    program_case("import ifj26.*\ndef f(x: Missing): Unit = ()\n", 3);
    program_case("import ifj26.*\ndef f(): Missing = 1\n", 3);
    program_case("import ifj26.*\n@main def start(): Unit =\n  val x: = 1\n",
                 2);
    program_case(
        "import ifj26.*\n@main def start(): Unit =\n  val x: Boolean = 1\n", 2);
    program_case("import ifj26.*\n@main def start(): Unit =\n"
                 "  if 1<2then\n    ()\n  else\n    ()\n",
                 0);
    program_case("import ifj26.*\n@main def start(): Unit =\n"
                 "  var x = 0\n  while x<3do\n    x=x+1\n",
                 0);
    program_case("import ifj26.*\ndef f(x: Int): Int = x\n"
                 "@main def start(): Unit =\n  val x = f(-1)\n",
                 0);
    program_case("import ifj26.*\n@main def start(): Unit =\n  print(1 + 2)\n",
                 2);
    program_case(
        "import ifj26.*\n@main def start(): Unit =\n  val x = readInt() + 1\n",
        2);
    program_case(
        "import ifj26.*\n@main def start(): Unit =\n  val x = 1 + readInt()\n",
        2);
    program_case(
        "import ifj26.*\n@main def start(): Unit =\n  print(print(1))\n", 2);
    expression_case("1 2", 2, T_EOF);
    expression_case("1abc", 2, T_EOF);
    expression_case("1 = 2", 2, T_EOF);
    expression_case("x.length", 2, T_EOF);
    expression_case("f(1)", 2, T_EOF);
    expression_case("1 + 2 * 3", 0, T_NEWLINE);
    expression_case("-(1 + 2) / 3", 0, T_NEWLINE);
    expression_case("1<2then", 0, T_THEN);
    expression_case("1<2do", 0, T_DO);
    expression_case("1+2,3", 0, T_COMMA);
    expression_case("1+2;3", 0, T_SEMI);
    expression_case("1<2<3", 2, T_EOF);
    expression_case("1e+", 1, T_EOF);
    expression_case("1__2", 1, T_EOF);
    expression_case("012", 1, T_EOF);
    expression_case("\"bad\\q\"", 1, T_EOF);
    printf("test_frontend: %u checks passed\n", checks);
    return 0;
}
