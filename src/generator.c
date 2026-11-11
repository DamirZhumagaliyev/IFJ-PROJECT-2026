// Author:  Lukáš Dvořák
// Login:   xdvora4d

#include "generator.h"
#include "utils.h"

static bool gen_block(Context *ctx, const Node *block, FILE *out, unsigned *next_label);

static bool gen_declarations(Context *ctx, const Node *block, FILE *out)
{
    for (const NodeList *item = block->children; item != NULL; item = item->next) 
    {
        const Node *statement = item->node;
        if (statement->kind == N_VARIABLE) 
        {
            if (fprintf(out, "DEFVAR GF@var_%s\n", statement->token.text) < 0) return false;
        }

        if (statement->kind == N_IF) 
        {
            if (!gen_declarations(ctx, statement->right, out)) return false;
            if (!gen_declarations(ctx, statement->third, out)) return false;
        }
        if (statement->kind == N_WHILE) 
        {
            if (!gen_declarations(ctx, statement->right, out)) return false;
        }
    }

    return true;
}
static bool gen_expr(Context *ctx, const Node *expr, FILE *out)
{
    // Handle integer literals
    if (expr->kind == N_INTEGER) {
        return fprintf(out, "PUSHS int@%s\n", expr->token.text) >= 0;
    }
    if (expr->kind == N_UNARY && expr->token.kind == T_MINUS) {
        if (fputs("PUSHS int@0\n", out) == EOF) return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs("SUBS\n", out) == EOF)        return false;
        return true;
    }
    if (expr->kind == N_STRING)
    {
        if (fputs("PUSHS string@", out) == EOF) return false;

        for (size_t i = 0; i < expr->token.length; i++) 
        {
            unsigned char c = expr->token.text[i];

            if (c <= 32 || c == '#' || c == '\\' || c >= 127) 
                {if (fprintf(out, "\\%03u", (unsigned)c) < 0) return false;}
            else
                {if (fputc(c, out) == EOF) return false;}
        }
        if (fputc('\n', out) == EOF) return false;
        return true;
    }
    if (expr->kind == N_NAME) 
    {
        if (fprintf(out, "PUSHS GF@var_%s\n", expr->token.text) < 0) return false;
        return true;
    }
    // Handle binary operations for integer types
    if (expr->kind == N_BINARY && expr->type == TYPE_INT) 
    {
        const char *instruction;

        switch (expr->token.kind) {
            case T_PLUS:  instruction = "ADDS\n";  break;
            case T_MINUS: instruction = "SUBS\n";  break;
            case T_STAR:  instruction = "MULS\n";  break;
            case T_SLASH: instruction = "IDIVS\n"; break;
            default:
                fail(ctx, 99, expr->token.line, expr->token.column,
                    "binary operator is not supported yet");
                return false;
        }

        if (!gen_expr(ctx, expr->left, out))    return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs(instruction, out) == EOF)     return false;

        return true;
    }
    // Handle string concatenation
    if (expr->kind == N_BINARY && expr->type == TYPE_STRING && expr->token.kind == T_PLUS) 
    {
        if (!gen_expr(ctx, expr->left, out))    return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs(  "POPS GF@concat_right\n"
                    "POPS GF@concat_left\n"
                    "CONCAT GF@concat_left GF@concat_left GF@concat_right\n"
                    "PUSHS GF@concat_left\n",
                    out) == EOF)                return false;
        return true;
    }
    // Handle boolean comparisons for integer types
    if (expr->kind == N_BINARY && expr->type == TYPE_BOOL && expr->left->type == TYPE_INT && expr->right->type == TYPE_INT) 
    {
        const char *instruction;
        switch (expr->token.kind) {
            case T_LT: instruction = "LTS\n";        break;
            case T_GT: instruction = "GTS\n";        break;
            case T_EQ: instruction = "EQS\n";        break;
            case T_NE: instruction = "EQS\nNOTS\n";  break;
            case T_LE: instruction = "GTS\nNOTS\n";  break;
            case T_GE: instruction = "LTS\nNOTS\n";  break;
            default:
                fail(ctx, 99, expr->token.line, expr->token.column,
                    "comparison is not supported yet");
                return false;
        }
        if (!gen_expr(ctx, expr->left, out))    return false;
        if (!gen_expr(ctx, expr->right, out))   return false;
        if (fputs(instruction, out) == EOF)     return false;

        return true;
    }
    

    fail(ctx, 99, expr->token.line, expr->token.column,
         "expression is not supported yet");
    return false;
}
static bool gen_statement(Context *ctx, const Node *statement, FILE *out, unsigned *next_label)
{   
    // Handle if statements
    if (statement->kind == N_IF) 
    {
        unsigned label = *next_label;
        (*next_label)++;

        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fputs("PUSHS bool@false\n", out) == EOF)                        return false;
        if (fprintf(out, "JUMPIFEQS $else_%u\n", label) < 0)                return false;
        if (!gen_block(ctx, statement->right, out, next_label))             return false;
        if (fprintf(out, "JUMP $endif_%u\n"
                         "LABEL $else_%u\n", label, label) < 0)             return false;
        if (!gen_block(ctx, statement->third, out, next_label))             return false;
        if (fprintf(out, "LABEL $endif_%u\n", label) < 0)                   return false;
        return true;
    }
    // Handle while loops
    if (statement->kind == N_WHILE) 
    {
        unsigned label = *next_label;
        (*next_label)++;

        if (fprintf(out, "LABEL $while_%u\n", label) < 0)                   return false;
        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fputs("PUSHS bool@false\n", out) == EOF)                        return false;
        if (fprintf(out, "JUMPIFEQS $endwhile_%u\n", label) < 0)            return false;
        if (!gen_block(ctx, statement->right, out, next_label))             return false;
        if (fprintf(out, "JUMP $while_%u\n"
                         "LABEL $endwhile_%u\n", label, label) < 0)         return false;

        return true;
    }
    if (statement->kind == N_VARIABLE) \
    {
        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fprintf(out, "POPS GF@var_%s\n", statement->token.text) < 0)    return false;
        return true;
    }
    if (statement->kind == N_ASSIGN) 
    {
        if (!gen_expr(ctx, statement->left, out))                           return false;
        if (fprintf(out, "POPS GF@var_%s\n", statement->token.text) < 0)    return false;
        return true;
    }
    const Node *call = statement->left;
    const Node *arg = call->children->node;
    if (!gen_expr(ctx, arg, out)) return false;
    if (fputs(  "POPS GF@print_arg\n"
                "WRITE GF@print_arg\n",
                out) == EOF) return false;
    return true;
}
static bool gen_block(Context *ctx, const Node *block, FILE *out, unsigned *next_label)
{
    if (block == NULL || block->kind != N_BLOCK) 
    {
        fail(ctx, 99, 0, 0, "expected a block");
        return false;
    }

    for (const NodeList *item = block->children; item != NULL; item = item->next) 
    {
        if (!gen_statement(ctx, item->node, out, next_label)) return false;
    }

    return true;
}
bool generate_program(Context *ctx, Node *root, FILE *out)
{  
    // Find the entry function
    const Node *function = NULL;
    for (const NodeList *item = root->children; item != NULL; item = item->next) 
    {
        if (item->node->kind == N_FUNCTION && item->node->flag) 
        {
            function = item->node;
            break;
        }
    }

    if (function == NULL) 
    { 
        fail(ctx, 99, 0, 0, "entry function not found");
        return false;
    }

    const Node *block = function->left;

    if (fputs(".IFJcode26\nDEFVAR GF@print_arg\n", out) == EOF) return false;

    if (fputs(  "DEFVAR GF@concat_left\n"
                "DEFVAR GF@concat_right\n",
                out) == EOF) return false; //temporary variables for string concatenation
    unsigned next_label = 0;
    if (!gen_declarations(ctx, block, out))       return false; //temporary variable declarations
    if (!gen_block(ctx, block, out, &next_label)) return false; //temporary variable declarations

    if (!gen_block(ctx, block, out, &next_label)) return false;

    if (fputs("EXIT int@0\n", out) != EOF) return true;
    return false;
}