#include "utils.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_scanner_keywords(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *src = "def val var if else while return do import @main";

    bool ok = scan(&ctx, src, strlen(src), &tokens);
    assert(ok == true);
    assert(ctx.error == 0);

    TokenKind expected[] = {
        T_DEF, T_VAL, T_VAR, T_IF, T_ELSE, T_WHILE, T_RETURN, T_DO, T_IMPORT, T_MAIN, T_NEWLINE, T_EOF
    };
    size_t expected_count = sizeof(expected) / sizeof(expected[0]);

    assert(tokens.count == expected_count);
    for (size_t i = 0; i < expected_count; ++i) {
        assert(tokens.data[i].kind == expected[i]);
    }

    tokens_destroy(&tokens);
    context_destroy(&ctx);
}

static void test_scanner_types_and_ids(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *src = "Int Double String Unit myVar _temp func123";

    bool ok = scan(&ctx, src, strlen(src), &tokens);
    assert(ok == true);

    TokenKind expected_kinds[] = {
        T_TYPE_INT, T_TYPE_DOUBLE, T_TYPE_STRING, T_TYPE_UNIT,
        T_ID, T_ID, T_ID, T_NEWLINE, T_EOF
    };
    size_t expected_count = sizeof(expected_kinds) / sizeof(expected_kinds[0]);

    assert(tokens.count == expected_count);
    for (size_t i = 0; i < tokens.count; ++i) {
        assert(tokens.data[i].kind == expected_kinds[i]);
    }

    assert(strcmp(tokens.data[4].text, "myVar") == 0);
    assert(strcmp(tokens.data[5].text, "_temp") == 0);
    assert(strcmp(tokens.data[6].text, "func123") == 0);

    tokens_destroy(&tokens);
    context_destroy(&ctx);
}

static void test_scanner_literals(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *src = "123 3.1415 \"test string\"";

    bool ok = scan(&ctx, src, strlen(src), &tokens);
    assert(ok == true);

    assert(tokens.count == 5);
    assert(tokens.data[0].kind == T_INT);
    assert(strcmp(tokens.data[0].text, "123") == 0);

    assert(tokens.data[1].kind == T_DOUBLE);
    assert(strcmp(tokens.data[1].text, "3.1415") == 0);

    assert(tokens.data[2].kind == T_STRING);
    assert(strcmp(tokens.data[2].text, "test string") == 0);

    assert(tokens.data[3].kind == T_NEWLINE);
    assert(tokens.data[4].kind == T_EOF);

    tokens_destroy(&tokens);
    context_destroy(&ctx);
}

static void test_scanner_operators(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *src = "+ - * / = == != < <= > >= ( ) , : ; .";

    bool ok = scan(&ctx, src, strlen(src), &tokens);
    assert(ok == true);

    TokenKind expected[] = {
        T_PLUS, T_MINUS, T_STAR, T_SLASH, T_ASSIGN, T_EQ, T_NE,
        T_LT, T_LE, T_GT, T_GE, T_LPAREN, T_RPAREN, T_COMMA,
        T_COLON, T_SEMI, T_DOT, T_NEWLINE, T_EOF
    };
    size_t expected_count = sizeof(expected) / sizeof(expected[0]);

    assert(tokens.count == expected_count);
    for (size_t i = 0; i < expected_count; ++i) {
        assert(tokens.data[i].kind == expected[i]);
    }

    tokens_destroy(&tokens);
    context_destroy(&ctx);
}

static void test_scanner_comments(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *src = "// This is a single line comment\nval x = 1\n/* multi-line\ncomment */\nval y = 2\n";

    bool ok = scan(&ctx, src, strlen(src), &tokens);
    assert(ok == true);

    bool has_x = false;
    bool has_y = false;
    for (size_t i = 0; i < tokens.count; ++i) {
        if (tokens.data[i].kind == T_ID) {
            if (strcmp(tokens.data[i].text, "x") == 0) has_x = true;
            if (strcmp(tokens.data[i].text, "y") == 0) has_y = true;
        }
    }
    assert(has_x == true);
    assert(has_y == true);

    tokens_destroy(&tokens);
    context_destroy(&ctx);
}

static void test_scanner_lex_error(void) {
    Context ctx = {0};
    Tokens tokens = {0};
    const char *src = "val x = $";

    bool ok = scan(&ctx, src, strlen(src), &tokens);
    assert(ok == false);
    assert(ctx.error == 1);

    tokens_destroy(&tokens);
    context_destroy(&ctx);
}

int main(void) {
    test_scanner_keywords();
    test_scanner_types_and_ids();
    test_scanner_literals();
    test_scanner_operators();
    test_scanner_comments();
    test_scanner_lex_error();
    
    printf("test_scanner: OK\n");
    return 0;
}
