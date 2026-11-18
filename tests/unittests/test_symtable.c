#include "symtable.h"
#include "utils.h"
#include <assert.h>
#include <stdio.h>

static void test_symtable_create(void) {
    Context ctx = {0};
    SymbolTable *global = symtable_create(&ctx, NULL);
    assert(global != NULL);

    SymbolTable *local = symtable_create(&ctx, global);
    assert(local != NULL);

    context_destroy(&ctx);
}

static void test_symtable_insert_variable(void) {
    Context ctx = {0};
    SymbolTable *table = symtable_create(&ctx, NULL);

    Symbol sym_x = {
        .kind = SYMBOL_VARIABLE,
        .type = TYPE_INT,
        .mutable = true,
        .parameter = false
    };

    bool ok = symtable_insert(&ctx, table, "x", 1, &sym_x);
    assert(ok == true);

    Symbol *found_local = symtable_find_local(table, "x", 1);
    assert(found_local != NULL);
    assert(found_local->kind == SYMBOL_VARIABLE);
    assert(found_local->type == TYPE_INT);
    assert(found_local->mutable == true);

    Symbol *found = symtable_find(table, "x", 1);
    assert(found != NULL);
    assert(found == found_local);

    context_destroy(&ctx);
}

static void test_symtable_duplicate_insertion(void) {
    Context ctx = {0};
    SymbolTable *table = symtable_create(&ctx, NULL);

    Symbol sym1 = {.kind = SYMBOL_VARIABLE, .type = TYPE_INT};
    Symbol sym2 = {.kind = SYMBOL_VARIABLE, .type = TYPE_DOUBLE};

    assert(symtable_insert(&ctx, table, "foo", 3, &sym1) == true);
    assert(symtable_insert(&ctx, table, "foo", 3, &sym2) == false);

    Symbol *found = symtable_find_local(table, "foo", 3);
    assert(found != NULL);
    assert(found->type == TYPE_INT);

    context_destroy(&ctx);
}

static void test_symtable_nested_lookup(void) {
    Context ctx = {0};
    SymbolTable *global = symtable_create(&ctx, NULL);
    SymbolTable *local = symtable_create(&ctx, global);

    Symbol sym_global = {.kind = SYMBOL_VARIABLE, .type = TYPE_STRING};
    symtable_insert(&ctx, global, "message", 7, &sym_global);

    assert(symtable_find_local(local, "message", 7) == NULL);

    Symbol *found = symtable_find(local, "message", 7);
    assert(found != NULL);
    assert(found->type == TYPE_STRING);

    context_destroy(&ctx);
}

static void test_symtable_shadowing(void) {
    Context ctx = {0};
    SymbolTable *global = symtable_create(&ctx, NULL);
    SymbolTable *local = symtable_create(&ctx, global);

    Symbol sym_outer = {.kind = SYMBOL_VARIABLE, .type = TYPE_INT};
    Symbol sym_inner = {.kind = SYMBOL_VARIABLE, .type = TYPE_DOUBLE};

    symtable_insert(&ctx, global, "count", 5, &sym_outer);
    symtable_insert(&ctx, local, "count", 5, &sym_inner);

    Symbol *found_local = symtable_find(local, "count", 5);
    assert(found_local != NULL);
    assert(found_local->type == TYPE_DOUBLE);

    Symbol *found_global = symtable_find(global, "count", 5);
    assert(found_global != NULL);
    assert(found_global->type == TYPE_INT);

    context_destroy(&ctx);
}

static void test_symtable_remove_local(void) {
    Context ctx = {0};
    SymbolTable *global = symtable_create(&ctx, NULL);
    SymbolTable *local = symtable_create(&ctx, global);

    Symbol sym_var = {.kind = SYMBOL_VARIABLE, .type = TYPE_INT};
    symtable_insert(&ctx, local, "temp", 4, &sym_var);

    assert(symtable_find_local(local, "temp", 4) != NULL);
    assert(symtable_remove_local(local, "temp", 4) == true);
    assert(symtable_find_local(local, "temp", 4) == NULL);

    context_destroy(&ctx);
}

int main(void) {
    test_symtable_create();
    test_symtable_insert_variable();
    test_symtable_duplicate_insertion();
    test_symtable_nested_lookup();
    test_symtable_shadowing();
    test_symtable_remove_local();
    printf("test_symtable: OK\n");
    return 0;
}
